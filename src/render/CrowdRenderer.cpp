#include "render/CrowdRenderer.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>
#include <utility>

#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "render/PlayerModel.hpp"
#include "render/SignArt.hpp"
#include "rlgl.h"

namespace rsf::render {

namespace {

constexpr int kFlagCols = 5, kFlagRows = 3;  // vertices along / across a flag
constexpr int kFlagVerts = kFlagCols * kFlagRows;
constexpr float kFlagLen = 1.15f, kFlagHeight = 0.72f;

struct Rng32 {
  uint32_t s;
  explicit Rng32(uint32_t seed) : s(seed ? seed : 0x9E3779B9u) {}
  uint32_t next() {
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
  }
  float uni() { return static_cast<float>(next() >> 8) * (1.0f / 16777216.0f); }
  float range(float a, float b) { return a + (b - a) * uni(); }
};

const Rgb kCasual[] = {{40, 48, 70},   {30, 30, 34},   {210, 210, 212}, {120, 124, 130}, {150, 30, 40},  {40, 80, 140},
                       {190, 170, 140}, {70, 90, 60},  {232, 232, 226}, {90, 60, 40},    {200, 120, 40}, {60, 110, 150},
                       {160, 160, 70},  {110, 40, 90}};

Rgb vary(Rgb c, Rng32& r, float amount) { return shade(c, r.range(-amount, amount)); }

Rgb shirtFor(const CrowdSide& side, bool clubFan, Rng32& r) {
  if (clubFan) return vary(r.uni() < 0.65f ? side.colorA : side.colorB, r, 0.1f);
  return vary(kCasual[r.next() % (sizeof(kCasual) / sizeof(kCasual[0]))], r, 0.08f);
}

Rgb distinctFrom(Rgb a, Rgb b) {
  if (colorDistance(a, b) >= 70.0f) return b;
  return a.isLight() ? Rgb{20, 22, 28} : Rgb{245, 245, 245};
}

void paintFlag(Image& img, int x0, int w, int h, Rgb a, Rgb b, int pattern) {
  b = distinctFrom(a, b);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      float u = (x + 0.5f) / w, v = (y + 0.5f) / h;
      bool useB = false;
      switch (pattern) {
        case 1: useB = v > 1.0f / 3.0f && v < 2.0f / 3.0f; break;
        case 2: useB = u + v > 1.0f; break;
        case 3: useB = (u < 0.5f) != (v < 0.5f); break;
        case 4: useB = std::fabs(u - 0.38f) < 0.09f || std::fabs(v - 0.5f) < 0.12f; break;
        default: useB = u > 1.0f / 3.0f && u < 2.0f / 3.0f; break;
      }
      Rgb c = useB ? b : a;
      ImageDrawPixel(&img, x0 + x, y, Color{c.r, c.g, c.b, 255});
    }
}

// Box with only some of its faces (bit 0 +X, 1 -X, 2 +Y, 3 -Y, 4 +Z, 5 -Z):
// far spectators are only seen from the front and above.
constexpr int kFxp = 1, kFxn = 2, kFyp = 4, kFyn = 8, kFzp = 16, kFzn = 32;
void boxFaces(gfx::MeshBuilder& b, Vector3 lo, Vector3 hi, int faces, Color c) {
  if (faces & kFzp) b.quad({lo.x, lo.y, hi.z}, {hi.x, lo.y, hi.z}, {hi.x, hi.y, hi.z}, {lo.x, hi.y, hi.z}, c);
  if (faces & kFyp) b.quad({lo.x, hi.y, hi.z}, {hi.x, hi.y, hi.z}, {hi.x, hi.y, lo.z}, {lo.x, hi.y, lo.z}, c);
  if (faces & kFxp) b.quad({hi.x, lo.y, hi.z}, {hi.x, lo.y, lo.z}, {hi.x, hi.y, lo.z}, {hi.x, hi.y, hi.z}, c);
  if (faces & kFxn) b.quad({lo.x, lo.y, lo.z}, {lo.x, lo.y, hi.z}, {lo.x, hi.y, hi.z}, {lo.x, hi.y, lo.z}, c);
  if (faces & kFyn) b.quad({lo.x, lo.y, lo.z}, {hi.x, lo.y, lo.z}, {hi.x, lo.y, hi.z}, {lo.x, lo.y, hi.z}, c);
  if (faces & kFzn) b.quad({hi.x, lo.y, lo.z}, {lo.x, lo.y, lo.z}, {lo.x, hi.y, lo.z}, {hi.x, hi.y, lo.z}, c);
}

// Part of an ellipsoid between two latitudes (-pi/2..pi/2) and two
// longitudes (0 = front, +Z; pi/2 = +X; pi = back): hair over the back and
// sides of the head, not the face.
void shell(gfx::MeshBuilder& b, Vector3 c, Vector3 r, float lat0, float lat1, float lon0, float lon1, int rings, int segs,
           Color col) {
  size_t first = b.vertexCount();
  for (int j = 0; j <= rings; ++j) {
    float lat = lat0 + (lat1 - lat0) * static_cast<float>(j) / static_cast<float>(rings);
    for (int i = 0; i <= segs; ++i) {
      float lon = lon0 + (lon1 - lon0) * static_cast<float>(i) / static_cast<float>(segs);
      Vector3 u{std::cos(lat) * std::sin(lon), std::sin(lat), std::cos(lat) * std::cos(lon)};
      Vector3 p{c.x + r.x * u.x, c.y + r.y * u.y, c.z + r.z * u.z};
      Vector3 n = Vector3Normalize({u.x / r.x, u.y / r.y, u.z / r.z});
      b.vertex(p, n, {0.0f, 0.0f}, col);
    }
  }
  for (int j = 0; j < rings; ++j)
    for (int i = 0; i < segs; ++i) {
      auto a = static_cast<uint16_t>(first + static_cast<size_t>(j * (segs + 1) + i));
      auto up = static_cast<uint16_t>(a + segs + 1);
      // counter-clockwise from outside: longitude grows towards +X seen from the front
      b.quadIdx(a, static_cast<uint16_t>(up), static_cast<uint16_t>(up + 1), static_cast<uint16_t>(a + 1));
    }
}

float smoothstep01(float t) {
  t = std::clamp(t, 0.0f, 1.0f);
  return t * t * (3.0f - 2.0f * t);
}

// Hair over the top of the head down to a hairline that runs from the
// forehead (latFront) over the temples (latSide) to the nape (latBack).
void hairShell(gfx::MeshBuilder& b, Vector3 c, Vector3 r, float latFront, float latSide, float latBack, int rings, int segs,
               Color col) {
  const float pi = PI;
  size_t first = b.vertexCount();
  for (int j = 0; j <= rings; ++j) {
    float t = static_cast<float>(j) / static_cast<float>(rings);
    for (int i = 0; i <= segs; ++i) {
      float lon = 2.0f * pi * static_cast<float>(i) / static_cast<float>(segs);
      float a = lon <= pi ? lon : 2.0f * pi - lon;  // 0 front .. pi back
      float lat0 = a < pi * 0.5f ? latFront + (latSide - latFront) * smoothstep01(a / (pi * 0.5f))
                                 : latSide + (latBack - latSide) * smoothstep01((a - pi * 0.5f) / (pi * 0.5f));
      float lat = lat0 + (pi * 0.5f - lat0) * t;
      Vector3 u{std::cos(lat) * std::sin(lon), std::sin(lat), std::cos(lat) * std::cos(lon)};
      Vector3 p{c.x + r.x * u.x, c.y + r.y * u.y, c.z + r.z * u.z};
      Vector3 n = Vector3Normalize({u.x / r.x, u.y / r.y, u.z / r.z});
      b.vertex(p, n, {0.0f, 0.0f}, col);
    }
  }
  for (int j = 0; j < rings; ++j)
    for (int i = 0; i < segs; ++i) {
      auto a = static_cast<uint16_t>(first + static_cast<size_t>(j * (segs + 1) + i));
      auto up = static_cast<uint16_t>(a + segs + 1);
      b.quadIdx(a, static_cast<uint16_t>(up), static_cast<uint16_t>(up + 1), static_cast<uint16_t>(a + 1));
    }
}

// The shirt under an open jacket: a strip down the front of a torso made by
// MeshBuilder::cylinder (a vertex at the front, `segs` sides, radius r0 at
// y0 to r1 at y1, depth scaled by zScale), just off its two front faces.
void frontStrip(gfx::MeshBuilder& b, float y0, float y1, float r0, float r1, int segs, float zScale, float halfWidth, float yLo,
                float yHi, Color col) {
  float step = 2.0f * PI / static_cast<float>(segs);
  float k = (1.0f - std::cos(step)) / std::sin(step);  // depth lost per unit of x on a front face
  auto at = [&](float x, float y) {
    float r = r0 + (r1 - r0) * (y - y0) / (y1 - y0);
    return Vector3{x, y, zScale * (r - k * std::fabs(x)) + 0.003f};
  };
  b.quad(at(-halfWidth, yLo), at(0.0f, yLo), at(0.0f, yHi), at(-halfWidth, yHi), col);
  b.quad(at(0.0f, yLo), at(halfWidth, yLo), at(halfWidth, yHi), at(0.0f, yHi), col);
}

Color mat(CrowdMat m) { return Color{static_cast<unsigned char>(m), 0, 0, 255}; }

struct PieceBuilder {
  gfx::MeshBuilder b;
  // adds what `make` builds as one piece of `part`
  template <class F>
  void piece(int part, float style, F&& make) {
    size_t f = b.vertexCount();
    make(b);
    b.setUv(f, {static_cast<float>(part), style});
  }
};

// Near level: rounded limbs, hands, a face (nose, ears, eyes, brows,
// mouth), five hair styles, a scarf.
gfx::MeshBuilder nearSpectator() {
  PieceBuilder pb;
  for (int s = -1; s <= 1; s += 2) {
    float x = static_cast<float>(s);
    int thigh = s < 0 ? kPartThighL : kPartThighR, shin = s < 0 ? kPartShinL : kPartShinR;
    int upper = s < 0 ? kPartUpperArmL : kPartUpperArmR, fore = s < 0 ? kPartForearmL : kPartForearmR;
    pb.piece(shin, 0, [&](gfx::MeshBuilder& b) {
      b.box(Vector3{x * 0.1f, 0.042f, 0.055f}, Vector3{0.048f, 0.042f, 0.105f}, mat(kMatShoes));
      b.cylinder({x * 0.095f, 0.48f, 0.02f}, {x * 0.1f, 0.08f, 0.0f}, 0.058f, 0.046f, 7, mat(kMatTrousers), false);
      b.ellipsoid({x * 0.095f, 0.48f, 0.02f}, {0.06f, 0.06f, 0.06f}, 3, 6, mat(kMatTrousers));
    });
    pb.piece(thigh, 0, [&](gfx::MeshBuilder& b) {
      b.cylinder({x * 0.09f, 0.9f, 0.0f}, {x * 0.095f, 0.47f, 0.02f}, 0.082f, 0.062f, 7, mat(kMatTrousers), false);
    });
    pb.piece(upper, 0, [&](gfx::MeshBuilder& b) {
      b.cylinder({x * 0.2f, 1.385f, 0.0f}, {x * 0.207f, 1.24f, 0.0f}, 0.056f, 0.051f, 7, mat(kMatShirt), false);
      b.cylinder({x * 0.207f, 1.24f, 0.0f}, {x * 0.215f, 1.09f, 0.0f}, 0.051f, 0.046f, 7, mat(kMatSleeve), false);
    });
    pb.piece(fore, 0, [&](gfx::MeshBuilder& b) {
      b.ellipsoid({x * 0.215f, 1.09f, 0.0f}, {0.047f, 0.047f, 0.047f}, 3, 6, mat(kMatSleeve));
      b.cylinder({x * 0.215f, 1.09f, 0.0f}, {x * 0.225f, 0.86f, 0.02f}, 0.045f, 0.036f, 7, mat(kMatSleeve), false);
      b.ellipsoid({x * 0.227f, 0.805f, 0.025f}, {0.03f, 0.055f, 0.04f}, 3, 6, mat(kMatSkin));
    });
  }
  pb.piece(kPartHips, 0, [&](gfx::MeshBuilder& b) {
    size_t f = b.vertexCount();
    b.cylinder({0.0f, 0.8f, 0.0f}, {0.0f, 0.97f, 0.0f}, 0.165f, 0.16f, 8, mat(kMatTrousers), true);
    b.transform(f, MatrixScale(1.0f, 1.0f, 0.62f));
  });
  pb.piece(kPartTorso, 0, [&](gfx::MeshBuilder& b) {
    size_t f = b.vertexCount();
    b.cylinder({0.0f, 0.95f, 0.0f}, {0.0f, 1.4f, 0.0f}, 0.155f, 0.185f, 10, mat(kMatShirt), true);
    b.transform(f, MatrixScale(1.0f, 1.0f, 0.6f));
    frontStrip(b, 0.95f, 1.4f, 0.155f, 0.185f, 10, 0.6f, 0.045f, 0.97f, 1.37f, mat(kMatInner));  // under an open jacket
    for (int s = -1; s <= 1; s += 2) b.ellipsoid({s * 0.165f, 1.385f, 0.0f}, {0.07f, 0.055f, 0.075f}, 3, 6, mat(kMatShirt));
    b.cylinder({0.0f, 1.385f, 0.0f}, {0.0f, 1.425f, 0.003f}, 0.074f, 0.063f, 8, mat(kMatInner), false);  // collar
    b.cylinder({0.0f, 1.38f, 0.0f}, {0.0f, 1.52f, 0.008f}, 0.056f, 0.052f, 7, mat(kMatSkin), false);    // neck
  });
  pb.piece(kPartHead, 0, [&](gfx::MeshBuilder& b) {
    b.ellipsoid({0.0f, 1.6f, 0.01f}, {0.083f, 0.106f, 0.094f}, 6, 10, mat(kMatSkin));
    b.ellipsoid({0.0f, 1.518f, 0.042f}, {0.05f, 0.036f, 0.05f}, 3, 6, mat(kMatSkin));                // chin and jaw
    b.cylinder({0.0f, 1.605f, 0.09f}, {0.0f, 1.58f, 0.112f}, 0.014f, 0.011f, 4, mat(kMatSkin), true);  // nose
    for (int s = -1; s <= 1; s += 2) {
      float x = static_cast<float>(s);
      b.ellipsoid({x * 0.083f, 1.6f, 0.0f}, {0.014f, 0.026f, 0.018f}, 2, 4, mat(kMatSkin));          // ear
      b.ellipsoid({x * 0.03f, 1.615f, 0.086f}, {0.012f, 0.0085f, 0.005f}, 2, 4, mat(kMatFace));      // eye
      b.box(Vector3{x * 0.032f, 1.64f, 0.089f}, Vector3{0.017f, 0.0025f, 0.004f}, mat(kMatBrow));   // brow
    }
    b.box(Vector3{0.0f, 1.553f, 0.09f}, Vector3{0.021f, 0.0035f, 0.004f}, mat(kMatLips));
  });
  // hair down to a natural hairline (forehead, temples, nape)
  const Vector3 hc{0.0f, 1.607f, 0.002f};
  const float pi = PI;
  pb.piece(kPartHair, kCrowdHairShort, [&](gfx::MeshBuilder& b) {
    hairShell(b, hc, {0.089f, 0.111f, 0.1f}, 0.66f, 0.18f, -0.4f, 4, 12, mat(kMatHair));
  });
  pb.piece(kPartHair, kCrowdHairMedium, [&](gfx::MeshBuilder& b) {
    hairShell(b, hc, {0.093f, 0.115f, 0.104f}, 0.6f, -0.25f, -0.8f, 4, 12, mat(kMatHair));
  });
  pb.piece(kPartHair, kCrowdHairLong, [&](gfx::MeshBuilder& b) {
    hairShell(b, hc, {0.095f, 0.116f, 0.106f}, 0.58f, -0.8f, -1.0f, 5, 12, mat(kMatHair));
    b.box(Vector3{0.0f, 1.45f, -0.07f}, Vector3{0.085f, 0.09f, 0.03f}, mat(kMatHair));
  });
  pb.piece(kPartHair, kCrowdHairCap, [&](gfx::MeshBuilder& b) {
    hairShell(b, {0.0f, 1.612f, 0.002f}, {0.095f, 0.104f, 0.106f}, 0.36f, 0.2f, 0.1f, 3, 12, mat(kMatCap));
    b.box(Vector3{0.0f, 1.65f, 0.13f}, Vector3{0.068f, 0.005f, 0.045f}, mat(kMatCap));  // visor
    shell(b, hc, {0.091f, 0.112f, 0.102f}, -0.45f, 0.12f, pi * 0.6f, pi * 1.4f, 2, 5, mat(kMatHair));
  });
  pb.piece(kPartScarf, 0, [&](gfx::MeshBuilder& b) {
    b.cylinder({0.0f, 1.385f, 0.0f}, {0.0f, 1.445f, 0.0f}, 0.082f, 0.072f, 8, mat(kMatScarfA), false);
    for (int k = 0; k < 3; ++k) {
      CrowdMat m = k % 2 == 0 ? kMatScarfA : kMatScarfB;
      b.box(Vector3{-0.035f, 1.335f - 0.07f * k, 0.122f}, Vector3{0.028f, 0.035f, 0.01f}, mat(m));
      b.box(Vector3{0.03f, 1.315f - 0.07f * k, 0.125f}, Vector3{0.028f, 0.035f, 0.01f}, mat(m));
    }
  });
  return std::move(pb.b);
}

// Middle level: the same body with fewer sides, no face or hands.
gfx::MeshBuilder middleSpectator() {
  PieceBuilder pb;
  for (int s = -1; s <= 1; s += 2) {
    float x = static_cast<float>(s);
    int thigh = s < 0 ? kPartThighL : kPartThighR, shin = s < 0 ? kPartShinL : kPartShinR;
    int upper = s < 0 ? kPartUpperArmL : kPartUpperArmR, fore = s < 0 ? kPartForearmL : kPartForearmR;
    pb.piece(shin, 0, [&](gfx::MeshBuilder& b) {
      b.box(Vector3{x * 0.1f, 0.042f, 0.05f}, Vector3{0.048f, 0.042f, 0.1f}, mat(kMatShoes));
      b.cylinder({x * 0.095f, 0.5f, 0.02f}, {x * 0.1f, 0.08f, 0.0f}, 0.06f, 0.047f, 5, mat(kMatTrousers), true);
    });
    pb.piece(thigh, 0, [&](gfx::MeshBuilder& b) {
      b.cylinder({x * 0.09f, 0.9f, 0.0f}, {x * 0.095f, 0.46f, 0.02f}, 0.082f, 0.064f, 5, mat(kMatTrousers), true);
    });
    pb.piece(upper, 0, [&](gfx::MeshBuilder& b) {
      b.cylinder({x * 0.2f, 1.39f, 0.0f}, {x * 0.215f, 1.08f, 0.0f}, 0.056f, 0.048f, 5, mat(kMatShirt), false);
    });
    pb.piece(fore, 0, [&](gfx::MeshBuilder& b) {
      b.cylinder({x * 0.215f, 1.1f, 0.0f}, {x * 0.226f, 0.79f, 0.022f}, 0.046f, 0.036f, 5, mat(kMatSleeve), true);
    });
  }
  pb.piece(kPartHips, 0, [&](gfx::MeshBuilder& b) {
    b.box(Vector3{0.0f, 0.88f, 0.0f}, Vector3{0.16f, 0.08f, 0.1f}, mat(kMatTrousers));
  });
  pb.piece(kPartTorso, 0, [&](gfx::MeshBuilder& b) {
    size_t f = b.vertexCount();
    b.cylinder({0.0f, 0.92f, 0.0f}, {0.0f, 1.42f, 0.0f}, 0.16f, 0.19f, 6, mat(kMatShirt), true);
    b.transform(f, MatrixScale(1.0f, 1.0f, 0.6f));
    frontStrip(b, 0.92f, 1.42f, 0.16f, 0.19f, 6, 0.6f, 0.045f, 0.95f, 1.39f, mat(kMatInner));
    b.cylinder({0.0f, 1.4f, 0.0f}, {0.0f, 1.52f, 0.0f}, 0.056f, 0.052f, 5, mat(kMatSkin), false);
  });
  pb.piece(kPartHead, 0, [&](gfx::MeshBuilder& b) {
    b.ellipsoid({0.0f, 1.6f, 0.01f}, {0.085f, 0.108f, 0.095f}, 4, 6, mat(kMatSkin));
    b.ellipsoid({0.0f, 1.52f, 0.042f}, {0.05f, 0.036f, 0.05f}, 2, 4, mat(kMatSkin));
  });
  const Vector3 hc{0.0f, 1.607f, 0.002f};
  pb.piece(kPartHair, kCrowdHairShort, [&](gfx::MeshBuilder& b) {
    hairShell(b, hc, {0.091f, 0.113f, 0.102f}, 0.66f, 0.18f, -0.4f, 2, 6, mat(kMatHair));
  });
  pb.piece(kPartHair, kCrowdHairMedium, [&](gfx::MeshBuilder& b) {
    hairShell(b, hc, {0.094f, 0.116f, 0.105f}, 0.6f, -0.25f, -0.8f, 2, 6, mat(kMatHair));
  });
  pb.piece(kPartHair, kCrowdHairLong, [&](gfx::MeshBuilder& b) {
    hairShell(b, hc, {0.096f, 0.117f, 0.107f}, 0.58f, -0.8f, -1.0f, 3, 6, mat(kMatHair));
    b.box(Vector3{0.0f, 1.45f, -0.07f}, Vector3{0.085f, 0.09f, 0.03f}, mat(kMatHair));
  });
  pb.piece(kPartHair, kCrowdHairCap, [&](gfx::MeshBuilder& b) {
    hairShell(b, {0.0f, 1.612f, 0.002f}, {0.097f, 0.106f, 0.108f}, 0.36f, 0.2f, 0.1f, 2, 6, mat(kMatCap));
    b.box(Vector3{0.0f, 1.65f, 0.13f}, Vector3{0.068f, 0.006f, 0.045f}, mat(kMatCap));
  });
  pb.piece(kPartScarf, 0, [&](gfx::MeshBuilder& b) {
    b.cylinder({0.0f, 1.385f, 0.0f}, {0.0f, 1.445f, 0.0f}, 0.083f, 0.073f, 6, mat(kMatScarfA), false);
    b.box(Vector3{-0.035f, 1.27f, 0.123f}, Vector3{0.028f, 0.1f, 0.01f}, mat(kMatScarfB));
  });
  return std::move(pb.b);
}

// Far level: boxes with only the faces that can be seen (the thighs swing
// forward when the spectator sits, so theirs are the front, the knee end
// and the sides).
gfx::MeshBuilder farSpectator() {
  PieceBuilder pb;
  const int sides = kFxp | kFxn;
  pb.piece(kPartShinL, 0, [&](gfx::MeshBuilder& b) {
    boxFaces(b, {-0.15f, 0.0f, -0.06f}, {0.15f, 0.48f, 0.09f}, sides | kFzp, mat(kMatTrousers));
  });
  pb.piece(kPartThighL, 0, [&](gfx::MeshBuilder& b) {
    boxFaces(b, {-0.155f, 0.46f, -0.08f}, {0.155f, 0.9f, 0.09f}, sides | kFzp | kFyn, mat(kMatTrousers));
  });
  pb.piece(kPartTorso, 0, [&](gfx::MeshBuilder& b) {
    boxFaces(b, {-0.19f, 0.84f, -0.11f}, {0.19f, 1.43f, 0.11f}, sides | kFzp | kFyp, mat(kMatShirt));
  });
  pb.piece(kPartHead, 0, [&](gfx::MeshBuilder& b) {
    boxFaces(b, {-0.085f, 1.45f, -0.09f}, {0.085f, 1.68f, 0.1f}, sides | kFzp | kFyp, mat(kMatSkin));
  });
  pb.piece(kPartHair, kCrowdAnyHair, [&](gfx::MeshBuilder& b) {
    boxFaces(b, {-0.092f, 1.64f, -0.1f}, {0.092f, 1.74f, 0.065f}, sides | kFzp | kFyp, mat(kMatHair));
  });
  for (int s = -1; s <= 1; s += 2) {
    float x = static_cast<float>(s) * 0.215f;
    pb.piece(s < 0 ? kPartUpperArmL : kPartUpperArmR, 0, [&](gfx::MeshBuilder& b) {
      boxFaces(b, {x - 0.045f, 1.09f, -0.045f}, {x + 0.045f, 1.38f, 0.045f}, sides | kFzp, mat(kMatShirt));
    });
    pb.piece(s < 0 ? kPartForearmL : kPartForearmR, 0, [&](gfx::MeshBuilder& b) {
      boxFaces(b, {x - 0.04f, 0.8f, -0.04f}, {x + 0.04f, 1.09f, 0.04f}, sides | kFzp | kFyn, mat(kMatSleeve));
    });
  }
  return std::move(pb.b);
}

Rng32 lookRng(uint32_t seed) { return Rng32(seed * 2654435761u + 17u); }

}  // namespace

CrowdLayout layoutCrowd(const std::vector<Seat>& seats, const CrowdSetup& setup) {
  CrowdLayout out;
  Rng32 rng = lookRng(setup.seed);
  std::array<std::array<std::vector<CrowdInstance>, 2>, kSectionCount> groups;
  for (size_t i = 0; i < seats.size(); ++i) {
    const Seat& s = seats[i];
    float occ = s.zone == 1 ? setup.awayFill : s.zone == 2 ? setup.fill * 0.92f : setup.fill;
    if (rng.uni() >= occ * setup.density) continue;
    const CrowdSide& side = s.zone == 1 ? setup.away : setup.home;
    bool clubFan = s.zone == 2 ? rng.uni() < 0.2f : rng.uni() < side.clubShare;
    Rgb shirt = shirtFor(side, clubFan, rng);
    CrowdInstance in{};
    float jitter = rng.range(-0.06f, 0.06f);
    in.px = s.pos.x + std::cos(s.yaw) * jitter;
    in.py = s.pos.y;
    in.pz = s.pos.z - std::sin(s.yaw) * jitter;
    in.yaw = s.yaw + rng.range(-0.18f, 0.18f);
    in.r = shirt.r / 255.0f;
    in.g = shirt.g / 255.0f;
    in.b = shirt.b / 255.0f;
    in.phase = rng.uni();
    float skinRoll = rng.uni();
    in.skin = skinRoll < 0.45f ? rng.range(0.0f, 0.35f) : skinRoll < 0.8f ? rng.range(0.3f, 0.65f) : rng.range(0.6f, 1.0f);
    in.side = static_cast<float>(std::min<int>(s.zone, 2));
    // body: about one in five a woman, one in twenty a child; builds from slim to heavy
    bool child = rng.uni() < 0.05f, woman = !child && rng.uni() < 0.22f;
    in.scale = child ? rng.range(0.74f, 0.84f) : woman ? rng.range(0.9f, 1.0f) : rng.range(0.94f, 1.08f);
    float buildRoll = rng.uni();
    in.build = child ? rng.range(0.82f, 0.9f)
               : woman ? rng.range(0.86f, 1.0f)
                       : (buildRoll < 0.15f ? rng.range(0.88f, 0.95f) : buildRoll < 0.8f ? rng.range(0.95f, 1.08f) : rng.range(1.08f, 1.24f));
    float h = rng.uni();
    int hair = woman ? (h < 0.6f ? kCrowdHairLong : h < 0.85f ? kCrowdHairMedium : h < 0.95f ? kCrowdHairCap : kCrowdHairShort)
                     : (h < 0.45f ? kCrowdHairShort : h < 0.6f ? kCrowdHairMedium : h < 0.75f ? kCrowdHairShaved : h < 0.92f ? kCrowdHairCap
                                                                                                                       : kCrowdHairLong);
    in.hair = static_cast<float>(hair);
    // hair colour (the shader's palette): black, dark brown, brown, blond, red, grey (older fans)
    in.hairTone = rng.uni();
    int clothes = 0;
    if (rng.uni() < 0.4f) clothes += 1;                               // long sleeves
    if (s.zone != 2 && rng.uni() < (clubFan ? 0.35f : 0.08f)) clothes += 2;  // scarf in the club colours
    if (rng.uni() < (clubFan ? 0.1f : 0.25f)) clothes += 4;          // jacket over the shirt
    if (rng.uni() < 0.5f) clothes += 8;                               // claps rather than waves
    in.clothes = static_cast<float>(clothes);
    in.standing = (s.standing || rng.uni() < 0.025f) ? 1.0f : 0.0f;
    bool holdsFlag = setup.flags && s.zone != 2 && rng.uni() < side.flags;
    if (holdsFlag) in.standing = 1.0f;
    int tierGroup = s.tier == 0 ? 0 : 1;
    auto& g = groups[std::min<size_t>(s.section, kSectionCount - 1)][static_cast<size_t>(tierGroup)];
    if (holdsFlag) out.flagSeats.push_back({i, s.zone == 1 ? 1 : 0});
    g.push_back(in);
  }
  // blocks: the spectators of a group by cells of 8 m (rows of seats are
  // tens of metres long; a block of a cell spans a few metres of a few rows)
  constexpr float kCell = 8.0f;
  constexpr size_t kBlockMax = 192;
  for (int s = 0; s < kSectionCount; ++s)
    for (int t = 0; t < 2; ++t) {
      auto& g = groups[static_cast<size_t>(s)][static_cast<size_t>(t)];
      auto cell = [&](const CrowdInstance& in) {
        return std::pair<int, int>{static_cast<int>(std::floor(in.px / kCell)), static_cast<int>(std::floor(in.pz / kCell))};
      };
      std::stable_sort(g.begin(), g.end(), [&](const CrowdInstance& a, const CrowdInstance& b) { return cell(a) < cell(b); });
      CrowdLayout::Range& range = out.groups[static_cast<size_t>(s)][static_cast<size_t>(t)];
      range.first = static_cast<uint32_t>(out.blocks.size());
      size_t k = 0;
      while (k < g.size()) {
        size_t end = k + 1;
        while (end < g.size() && end - k < kBlockMax && cell(g[end]) == cell(g[k])) ++end;
        CrowdLayout::Block blk;
        blk.first = static_cast<uint32_t>(out.spectators.size() + k);
        blk.count = static_cast<uint32_t>(end - k);
        Vector3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
        for (size_t q = k; q < end; ++q) {
          lo = Vector3Min(lo, Vector3{g[q].px, g[q].py, g[q].pz});
          hi = Vector3Max(hi, Vector3{g[q].px, g[q].py + 1.8f, g[q].pz});
        }
        blk.centre = Vector3Scale(Vector3Add(lo, hi), 0.5f);
        blk.radius = Vector3Distance(lo, hi) * 0.5f + 0.6f;
        out.blocks.push_back(blk);
        k = end;
      }
      range.count = static_cast<uint32_t>(out.blocks.size()) - range.first;
      out.spectators.insert(out.spectators.end(), g.begin(), g.end());
    }
  return out;
}

bool sphereInView(const Camera3D& cam, float aspect, Vector3 centre, float radius) {
  if (cam.projection != CAMERA_PERSPECTIVE) return true;
  Vector3 f = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
  Vector3 r = Vector3Normalize(Vector3CrossProduct(f, cam.up));
  Vector3 u = Vector3CrossProduct(r, f);
  Vector3 d = Vector3Subtract(centre, cam.position);
  float x = Vector3DotProduct(d, r), y = Vector3DotProduct(d, u), z = Vector3DotProduct(d, f);
  if (z < -radius) return false;  // behind the camera
  float ty = std::tan(cam.fovy * DEG2RAD * 0.5f), tx = ty * aspect;
  // distance beyond each side plane (planes through the eye)
  float kx = 1.0f / std::sqrt(1.0f + tx * tx), ky = 1.0f / std::sqrt(1.0f + ty * ty);
  if ((std::fabs(x) - z * tx) * kx > radius) return false;
  if ((std::fabs(y) - z * ty) * ky > radius) return false;
  return true;
}

int crowdLevel(int current, float heightPx, const CrowdSetup& setup) {
  if (!setup.detailed) return 2;
  constexpr float kMargin = 0.08f;
  // each limit moves away from the current level
  float nearLim = setup.nearPx * (current == 0 ? 1.0f - kMargin : current > 0 ? 1.0f + kMargin : 1.0f);
  float midLim = setup.middlePx * (current == 0 || current == 1 ? 1.0f - kMargin : current > 1 ? 1.0f + kMargin : 1.0f);
  if (heightPx >= nearLim) return 0;
  if (heightPx >= midLim) return 1;
  return 2;
}

bool CrowdRenderer::init(const StadiumModel& stadium, const CrowdSetup& setup, const SceneFont& font, const ShaderLib& lib,
                         std::string* warning) {
  shutdown();
  material_ = LoadMaterialDefault();
  instanced_ = !gfx::glslEs() && lib.crowd.id != 0 && lib.crowd.id != rlGetShaderIdDefault() && lib.crowdU.instA >= 0 &&
               lib.crowdU.instB >= 0 && lib.crowdU.instC >= 0 && lib.crowdU.instD >= 0;
  lod_ = CrowdSetup{};
  lod_.detailed = setup.detailed;
  lod_.nearPx = setup.nearPx;
  lod_.middlePx = setup.middlePx;
  locs_[0] = lib.crowdU.instA;
  locs_[1] = lib.crowdU.instB;
  locs_[2] = lib.crowdU.instC;
  locs_[3] = lib.crowdU.instD;
  auto v3 = [](Rgb c) { return Vector3{c.r / 255.0f, c.g / 255.0f, c.b / 255.0f}; };
  colA_ = {v3(setup.home.colorA), v3(setup.away.colorA), v3(setup.home.colorA)};
  colB_ = {v3(distinctFrom(setup.home.colorA, setup.home.colorB)), v3(distinctFrom(setup.away.colorA, setup.away.colorB)),
           v3(distinctFrom(setup.home.colorA, setup.home.colorB))};

  // ---- spectators, grouped by section and tier, in blocks ----
  layout_ = layoutCrowd(stadium.seats(), setup);
  blockLevel_.assign(layout_.blocks.size(), -1);
  blockNext_.assign(layout_.blocks.size(), -1);
  const auto& seats = stadium.seats();
  Rng32 rng(setup.seed * 40503u + 911u);

  if (instanced_ && !layout_.spectators.empty()) {
    buildMeshes();
    instVbo_ = rlLoadVertexBuffer(layout_.spectators.data(), static_cast<int>(layout_.spectators.size() * sizeof(Instance)), false);
    if (instVbo_ == 0) {
      instanced_ = false;
    } else {
      for (const Mesh& m : meshes_) {
        if (!m.vaoId) continue;
        rlEnableVertexArray(m.vaoId);
        rlEnableVertexBuffer(instVbo_);
        for (int k = 0; k < 4; ++k) {
          rlSetVertexAttribute(static_cast<unsigned>(locs_[k]), 4, RL_FLOAT, false, sizeof(Instance), k * 16);
          rlEnableVertexAttribute(static_cast<unsigned>(locs_[k]));
          rlSetVertexAttributeDivisor(static_cast<unsigned>(locs_[k]), 1);
        }
        rlDisableVertexBuffer();
        rlDisableVertexArray();
      }
    }
  }
  if (!instanced_) {
    buildFallback(lib);
    if (warning) *warning = "Torcida simplificada: o driver de vídeo não oferece desenho instanciado.";
  }

  // ---- flags ----
  const auto& flagCandidates = layout_.flagSeats;
  if (setup.flags && !flagCandidates.empty()) {
    // spread the flags over the stands when there are more candidates than allowed
    size_t maxFlags = static_cast<size_t>(std::max(0, setup.maxFlags));
    size_t step = std::max<size_t>(1, (flagCandidates.size() + maxFlags - 1) / std::max<size_t>(1, maxFlags));
    for (size_t k = 0; k < flagCandidates.size() && flags_.size() < maxFlags; k += step) {
      const Seat& s = seats[flagCandidates[k].first];
      Flag f;
      f.forward = {std::sin(s.yaw), 0.0f, std::cos(s.yaw)};
      f.right = {-f.forward.z, 0.0f, f.forward.x};
      f.hand = Vector3Add(Vector3Add(s.pos, {0.0f, 2.55f, 0.0f}), Vector3Scale(f.forward, 0.12f));
      f.phase = rng.range(0.0f, 6.2831f);
      f.rate = rng.range(2.2f, 3.4f);
      f.side = flagCandidates[k].second;
      f.section = s.section;
      flags_.push_back(f);
    }
    buildFlags(setup);
  }
  buildBanners(stadium, setup, font);
  return true;
}

void CrowdRenderer::shutdown() {
  for (Mesh& m : meshes_) gfx::unloadMesh(m);
  if (instVbo_) rlUnloadVertexBuffer(instVbo_);
  instVbo_ = 0;
  for (auto& b : fallback_) b.unload();
  gfx::unloadMesh(flagMesh_);
  gfx::unloadMesh(bannerMesh_);
  if (flagTex_.id) UnloadTexture(flagTex_);
  if (bannerTex_.id) UnloadTexture(bannerTex_);
  flagTex_ = bannerTex_ = Texture2D{};
  if (material_.maps) MemFree(material_.maps);
  material_ = Material{};
  layout_ = CrowdLayout{};
  blockLevel_.clear();
  blockNext_.clear();
  drawnByLevel_ = {};
  flags_.clear();
  flagVerts_.clear();
  flagNormals_.clear();
  drawnTriangles_ = 0;
}

// The three levels of the spectator (see nearSpectator, middleSpectator,
// farSpectator), animated by the crowd shader.
void buildCrowdMeshes(std::array<gfx::MeshBuilder, kCrowdLevels>& out) {
  out[0] = nearSpectator();
  out[1] = middleSpectator();
  out[2] = farSpectator();
}

void CrowdRenderer::buildMeshes() {
  std::array<gfx::MeshBuilder, kCrowdLevels> levels;
  buildCrowdMeshes(levels);
  for (size_t k = 0; k < levels.size(); ++k) meshes_[k] = levels[k].build(false);
}

// Static crowd for drivers without instancing: two coloured cards per spectator.
void CrowdRenderer::buildFallback(const ShaderLib&) {
  for (int s = 0; s < kSectionCount; ++s)
    for (int t = 0; t < 2; ++t) {
      const Range& g = layout_.groups[static_cast<size_t>(s)][static_cast<size_t>(t)];
      for (uint32_t bi = g.first; bi < g.first + g.count; ++bi) {
        const CrowdLayout::Block& blk = layout_.blocks[bi];
        for (uint32_t k = 0; k < blk.count; ++k) {
          const Instance& in = layout_.spectators[blk.first + k];
          gfx::MeshBuilder& b = fallback_[static_cast<size_t>(s)].reserve(8);
          Vector3 fwd{std::sin(in.yaw), 0.0f, std::cos(in.yaw)};
          Vector3 right{fwd.z, 0.0f, -fwd.x};
          Vector3 base{in.px, in.py, in.pz};
          float sc = in.scale;
          float y0 = in.standing > 0.5f ? 0.0f : 0.4f;
          float top = (in.standing > 0.5f ? 1.43f : 1.03f) * sc;
          float w = 0.19f * in.build;
          auto P = [&](float x, float y) { return Vector3Add(Vector3Add(base, Vector3Scale(right, x * sc)), {0.0f, y, 0.0f}); };
          Color shirt{static_cast<unsigned char>(in.r * 255), static_cast<unsigned char>(in.g * 255),
                      static_cast<unsigned char>(in.b * 255), 255};
          float sk = in.skin;
          Color skin{static_cast<unsigned char>(242 - 160 * sk), static_cast<unsigned char>(199 - 148 * sk),
                     static_cast<unsigned char>(163 - 130 * sk), 255};
          b.quad(P(-w, y0 + 0.45f * sc), P(w, y0 + 0.45f * sc), P(w, top), P(-w, top), shirt);
          float h0 = top + 0.03f * sc, h1 = h0 + 0.24f * sc;
          b.quad(P(-0.085f, h0), P(0.085f, h0), P(0.085f, h1), P(-0.085f, h1), skin);
        }
      }
    }
  for (auto& b : fallback_) b.finish();
}

void CrowdRenderer::buildFlags(const CrowdSetup& setup) {
  // texture: home flag on the left half, away flag on the right half
  Image img = GenImageColor(128, 64, BLANK);
  paintFlag(img, 0, 64, 64, setup.home.colorA, setup.home.colorB, setup.home.flagPattern);
  paintFlag(img, 64, 64, 64, setup.away.colorA, setup.away.colorB, setup.away.flagPattern);
  flagTex_ = gfx::textureFromImage(img, true, false, false);
  UnloadImage(img);
  gfx::MeshBuilder b;
  for (const Flag& f : flags_) {
    size_t first = b.vertexCount();
    float u0 = f.side == 0 ? 0.01f : 0.51f;
    for (int j = 0; j < kFlagRows; ++j)
      for (int i = 0; i < kFlagCols; ++i)
        b.vertex(f.hand, {0, 1, 0}, {u0 + 0.48f * i / (kFlagCols - 1), 0.02f + 0.96f * j / (kFlagRows - 1)}, WHITE);
    for (int j = 0; j < kFlagRows - 1; ++j)
      for (int i = 0; i < kFlagCols - 1; ++i) {
        auto a = static_cast<uint16_t>(first + static_cast<size_t>(j * kFlagCols + i));
        b.quadIdx(a, static_cast<uint16_t>(a + 1), static_cast<uint16_t>(a + 1 + kFlagCols), static_cast<uint16_t>(a + kFlagCols));
      }
    if (!b.fits(kFlagVerts)) break;
  }
  flagMesh_ = b.build(true);
  flagVerts_.assign(static_cast<size_t>(flagMesh_.vertexCount) * 3, 0.0f);
  flagNormals_.assign(static_cast<size_t>(flagMesh_.vertexCount) * 3, 0.0f);
}

Image paintBannerAtlas(const std::vector<BannerCell>& cells, const SceneFont& font) {
  const int cw = kBannerCellPixels, ch = kBannerCellHeightPixels;
  const int used = ch * static_cast<int>(cells.size());
  int h = ch;
  while (h < used) h *= 2;  // a power of two: WebGL 1 gives no mipmaps to other sizes
  Image img = GenImageColor(cw, h, BLANK);
  std::map<std::string, Image> pictures;  // decoded once per file
  for (size_t k = 0; k < cells.size(); ++k) {
    const CrowdBanner& bn = cells[k].banner;
    const float y = static_cast<float>(k * ch);
    Color fg{bn.color.r, bn.color.g, bn.color.b, 255};
    const Image* pic = nullptr;
    if (!bn.image.empty()) {
      auto it = pictures.find(bn.image);
      if (it == pictures.end()) it = pictures.emplace(bn.image, loadPicture(bn.image, 1024)).first;
      if (it->second.data) pic = &it->second;
    }
    // world size of one texel across / down this cloth
    float texelAspect = cells[k].height > 0.0f ? (cells[k].width / cw) / (cells[k].height / ch) : 1.0f;
    Sign sign{bn.text, bn.background, bn.color, false};
    bool hasText = !str::trim(bn.text).empty();
    if (pic && !hasText) {
      // the picture is the banner
      paintSign(img, {0.0f, y, static_cast<float>(cw), static_cast<float>(ch)}, sign, *pic, font, 50.0f, texelAspect);
      continue;
    }
    ImageDrawRectangle(&img, 0, static_cast<int>(y), cw, ch, Color{bn.background.r, bn.background.g, bn.background.b, 255});
    ImageDrawRectangle(&img, 0, static_cast<int>(y) + 2, cw, 3, fg);
    ImageDrawRectangle(&img, 0, static_cast<int>(y) + ch - 5, cw, 3, fg);
    if (pic)  // between the stripes: the picture as a logo, then the text
      paintSign(img, {0.0f, y + 7.0f, static_cast<float>(cw), ch - 14.0f}, sign, *pic, font, 50.0f, texelAspect);
    else
      font.drawFit(img, bn.text, {14.0f, y + 7.0f, cw - 28.0f, ch - 14.0f}, 50.0f, fg, 1.0f);
  }
  for (auto& [file, picture] : pictures)
    if (picture.data) UnloadImage(picture);
  if (used > 0 && used < h) {
    // the padding repeats the last row, so the last banner's edge does not
    // fade into transparent texels in the small mipmaps
    Image row = ImageFromImage(img, {0.0f, static_cast<float>(used - 1), static_cast<float>(cw), 1.0f});
    ImageDraw(&img, row, {0.0f, 0.0f, static_cast<float>(cw), 1.0f},
              {0.0f, static_cast<float>(used), static_cast<float>(cw), static_cast<float>(h - used)}, WHITE);
    UnloadImage(row);
  }
  return img;
}

void CrowdRenderer::buildBanners(const StadiumModel& stadium, const CrowdSetup& setup, const SceneFont& font) {
  const auto& slots = stadium.bannerSlots();
  if (slots.empty()) return;
  auto listFor = [&](const CrowdSide& side) {
    std::vector<CrowdBanner> out = side.banners;
    if (out.empty() && !side.name.empty()) {
      std::string up = utf8::upper(side.name);
      Rgb bg = side.colorA, fg = distinctFrom(side.colorA, side.colorB);
      out.push_back({up, bg, fg});
      out.push_back({"FORÇA " + up, fg, bg});
      out.push_back({up + " SEMPRE", bg, fg});
    }
    return out;
  };
  std::vector<CrowdBanner> home = listFor(setup.home), away = listFor(setup.away);
  // one texture cell per slot (at most 16)
  struct Placed {
    const BannerSlot* slot;
    CrowdBanner banner;
  };
  std::vector<Placed> placed;
  size_t hi = 0, ai = 0;
  // the ends first, so the limit never leaves the supporters' ends bare (and
  // the first banners of each list hang behind the goals)
  std::vector<const BannerSlot*> order;
  for (int pass = 0; pass < 2; ++pass)
    for (const BannerSlot& s : slots) {
      bool end = s.section == kLeft || s.section == kRight;
      if (end == (pass == 0)) order.push_back(&s);
    }
  for (const BannerSlot* sp : order) {
    const BannerSlot& s = *sp;
    if (placed.size() >= 16) break;
    const auto& list = s.zone == 1 ? away : home;
    if (list.empty()) continue;
    size_t& idx = s.zone == 1 ? ai : hi;
    placed.push_back({&s, list[idx % list.size()]});
    ++idx;
  }
  if (placed.empty()) return;
  std::vector<BannerCell> painted;
  painted.reserve(placed.size());
  for (const Placed& pl : placed) painted.push_back({pl.banner, pl.slot->width, pl.slot->height});
  Image img = paintBannerAtlas(painted, font);
  const float rows = static_cast<float>(img.height) / kBannerCellHeightPixels;  // cells the texture could hold
  bannerTex_ = gfx::textureFromImage(img, true, false, true);
  UnloadImage(img);
  gfx::MeshBuilder b;
  for (size_t k = 0; k < placed.size(); ++k) {
    const BannerSlot& s = *placed[k].slot;
    Vector3 c = Vector3Add(s.center, Vector3Scale(s.normal, 0.05f));
    Vector3 al = Vector3Scale(s.along, s.width * 0.5f), up{0.0f, s.height * 0.5f, 0.0f};
    float v0 = k / rows, v1 = (k + 1) / rows;
    // bottom-left, bottom-right, top-right, top-left as seen from the pitch
    Vector3 bl = Vector3Subtract(Vector3Subtract(c, al), up), br = Vector3Subtract(Vector3Add(c, al), up);
    Vector3 tr = Vector3Add(Vector3Add(c, al), up), tl = Vector3Add(Vector3Subtract(c, al), up);
    Vector3 n = s.normal;
    uint16_t i0 = b.vertex(bl, n, {0.0f, v1}, WHITE), i1 = b.vertex(br, n, {1.0f, v1}, WHITE);
    uint16_t i2 = b.vertex(tr, n, {1.0f, v0}, WHITE), i3 = b.vertex(tl, n, {0.0f, v0}, WHITE);
    Vector3 face = Vector3CrossProduct(Vector3Subtract(br, bl), Vector3Subtract(tl, bl));
    if (Vector3DotProduct(face, n) >= 0.0f) b.quadIdx(i0, i1, i2, i3);
    else b.quadIdx(i0, i3, i2, i1);
  }
  bannerMesh_ = b.build(false);
}

FlagCloth waveFlag(Vector3 hand, Vector3 forward, Vector3 right, float phase, float rate, float clock, float wind) {
  static_assert(kFlagVerts == std::tuple_size<decltype(FlagCloth::p)>::value);
  FlagCloth c;
  const float swing = std::sin(clock * rate + phase);
  const float sway = std::cos(clock * rate + phase);
  // the pole tip sweeps side to side over the fan's head; the cloth trails behind
  const Vector3 tip = Vector3Add(hand, Vector3Add(Vector3Scale(right, 0.55f * swing), Vector3Scale(forward, 0.15f)));
  const Vector3 trail = Vector3Normalize(Vector3Add(Vector3Scale(right, -sway), Vector3Scale(forward, -0.25f + 0.15f * wind)));
  // the cloth hangs in the plane of the trail and the vertical: lit as that
  // (from either side: the shader turns it to the camera)
  c.normal = Vector3Normalize(Vector3CrossProduct(trail, Vector3{0.0f, 1.0f, 0.0f}));
  size_t k = 0;
  for (int j = 0; j < kFlagRows; ++j)
    for (int i = 0; i < kFlagCols; ++i) {
      const float u = static_cast<float>(i) / (kFlagCols - 1);
      const float vv = static_cast<float>(j) / (kFlagRows - 1);
      const float ripple = std::sin(clock * 7.0f - u * 4.5f + phase) * 0.09f * u;
      Vector3 p = Vector3Add(tip, Vector3Scale(trail, u * kFlagLen));
      p = Vector3Add(p, Vector3Scale(forward, ripple));
      p.y -= vv * kFlagHeight + u * u * 0.12f;
      c.p[k++] = p;
    }
  return c;
}

void CrowdRenderer::update(float dt, float time, float wind, const CrowdMood& mood, const std::array<bool, kSectionCount>& visible) {
  (void)time;
  if (!flagMesh_.vaoId || flags_.empty()) return;
  float cheer[2] = {mood.cheer.x, mood.cheer.y};
  float excite[2] = {mood.excite.x, mood.excite.y};
  for (int s = 0; s < 2; ++s) flagClock_[s] += dt * (1.0f + 0.9f * excite[s] + 1.6f * cheer[s]);
  size_t v = 0;
  size_t maxFlags = std::min(flags_.size(), static_cast<size_t>(flagMesh_.vertexCount / kFlagVerts));
  for (size_t k = 0; k < maxFlags; ++k) {
    const Flag& f = flags_[k];
    bool show = visible[f.section];
    float clock = flagClock_[f.side & 1];
    const FlagCloth cloth = waveFlag(f.hand, f.forward, f.right, f.phase, f.rate, clock, wind);
    for (const Vector3& q : cloth.p) {
      const Vector3 p = show ? q : f.hand;
      flagNormals_[v] = cloth.normal.x;
      flagVerts_[v++] = p.x;
      flagNormals_[v] = cloth.normal.y;
      flagVerts_[v++] = p.y;
      flagNormals_[v] = cloth.normal.z;
      flagVerts_[v++] = p.z;
    }
  }
  UpdateMeshBuffer(flagMesh_, 0, flagVerts_.data(), static_cast<int>(v * sizeof(float)), 0);
  UpdateMeshBuffer(flagMesh_, 2, flagNormals_.data(), static_cast<int>(v * sizeof(float)), 0);
}

void CrowdRenderer::draw(const ShaderLib& lib, const CrowdMood& mood, const std::array<bool, kSectionCount>& visible,
                         const CrowdView& view) const {
  drawnTriangles_ = 0;
  drawnByLevel_ = {};
  rlDrawRenderBatchActive();
  if (instanced_ && !layout_.spectators.empty()) {
    // level of each block in view, from the size of a spectator in it on
    // screen (at its nearest seats)
    const Camera3D& cam = view.cam;
    float aspect = static_cast<float>(std::max(1, view.width)) / static_cast<float>(std::max(1, view.height));
    std::fill(blockNext_.begin(), blockNext_.end(), static_cast<int8_t>(-1));
    for (int s = 0; s < kSectionCount; ++s) {
      if (!visible[static_cast<size_t>(s)]) continue;
      for (int t = 0; t < 2; ++t) {
        const Range& g = layout_.groups[static_cast<size_t>(s)][static_cast<size_t>(t)];
        for (uint32_t bi = g.first; bi < g.first + g.count; ++bi) {
          const CrowdLayout::Block& blk = layout_.blocks[bi];
          if (!sphereInView(cam, aspect, blk.centre, blk.radius)) continue;
          float dist = Vector3Distance(blk.centre, cam.position);
          float px = projectedHeightPx(cam, 1.7f, std::max(0.5f, dist - blk.radius), view.height);
          blockNext_[bi] = static_cast<int8_t>(crowdLevel(blockLevel_[bi], px, lod_));
        }
      }
    }
    blockLevel_.swap(blockNext_);
    Matrix vp = MatrixMultiply(gfx::viewMatrix(), gfx::projectionMatrix());
    rlEnableShader(lib.crowd.id);
    gfx::setMatrix(lib.crowd, lib.crowdU.mvp, vp);
    gfx::setVec3(lib.crowd, lib.crowdU.excite, mood.excite);
    gfx::setVec3(lib.crowd, lib.crowdU.cheer, mood.cheer);
    gfx::setVec3(lib.crowd, lib.crowdU.dejected, mood.dejected);
    gfx::setVec3(lib.crowd, lib.crowdU.ball, view.ball);
    if (lib.crowdU.colA >= 0) SetShaderValueV(lib.crowd, lib.crowdU.colA, colA_.data(), SHADER_UNIFORM_VEC3, 3);
    if (lib.crowdU.colB >= 0) SetShaderValueV(lib.crowd, lib.crowdU.colB, colB_.data(), SHADER_UNIFORM_VEC3, 3);
    for (int lod = 0; lod < kCrowdLevels; ++lod) {
      const Mesh& mesh = meshes_[static_cast<size_t>(lod)];
      if (!mesh.vaoId) continue;
      bool bound = false;
      // neighbouring blocks at this level are one run of the instance buffer: one draw
      auto drawRun = [&](uint32_t first, uint32_t count) {
        if (count == 0) return;
        if (!bound) {
          rlEnableVertexArray(mesh.vaoId);
          rlEnableVertexBuffer(instVbo_);
          bound = true;
        }
        for (int k = 0; k < 4; ++k)
          rlSetVertexAttribute(static_cast<unsigned>(locs_[k]), 4, RL_FLOAT, false, sizeof(Instance),
                               static_cast<int>(first * sizeof(Instance)) + k * 16);
        rlDrawVertexArrayElementsInstanced(0, mesh.triangleCount * 3, nullptr, static_cast<int>(count));
        drawnTriangles_ += static_cast<size_t>(mesh.triangleCount) * count;
        drawnByLevel_[static_cast<size_t>(lod)] += count;
      };
      uint32_t runFirst = 0, runCount = 0;
      for (size_t bi = 0; bi < layout_.blocks.size(); ++bi) {
        const CrowdLayout::Block& blk = layout_.blocks[bi];
        if (blockLevel_[bi] == lod && runCount > 0 && runFirst + runCount == blk.first) {
          runCount += blk.count;
          continue;
        }
        drawRun(runFirst, runCount);
        runCount = 0;
        if (blockLevel_[bi] == lod) runFirst = blk.first, runCount = blk.count;
      }
      drawRun(runFirst, runCount);
      if (bound) {
        rlDisableVertexBuffer();
        rlDisableVertexArray();
      }
    }
    rlDisableShader();
  } else {
    Material m = material_;
    m.shader = lib.lit;
    m.maps[MATERIAL_MAP_DIFFUSE].texture = Texture2D{rlGetTextureIdDefault(), 1, 1, 1, 7};
    gfx::setFloat(lib.lit, lib.litU.twoSided, 1.0f);
    rlDisableBackfaceCulling();
    for (int s = 0; s < kSectionCount; ++s) {
      if (!visible[static_cast<size_t>(s)]) continue;
      for (const Mesh& mesh : fallback_[static_cast<size_t>(s)].meshes()) DrawMesh(mesh, m, MatrixIdentity());
      drawnTriangles_ += fallback_[static_cast<size_t>(s)].triangles();
    }
    rlEnableBackfaceCulling();
    gfx::setFloat(lib.lit, lib.litU.twoSided, 0.0f);
  }
  // flags and banners
  Material m = material_;
  m.shader = lib.lit;
  m.maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
  if (flagMesh_.vaoId) {
    m.maps[MATERIAL_MAP_DIFFUSE].texture = flagTex_;
    gfx::setFloat(lib.lit, lib.litU.twoSided, 1.0f);
    rlDisableBackfaceCulling();
    DrawMesh(flagMesh_, m, MatrixIdentity());
    rlEnableBackfaceCulling();
    gfx::setFloat(lib.lit, lib.litU.twoSided, 0.0f);
    drawnTriangles_ += static_cast<size_t>(flagMesh_.triangleCount);
  }
  if (bannerMesh_.vaoId) {
    m.maps[MATERIAL_MAP_DIFFUSE].texture = bannerTex_;
    DrawMesh(bannerMesh_, m, MatrixIdentity());
    drawnTriangles_ += static_cast<size_t>(bannerMesh_.triangleCount);
  }
}

}  // namespace rsf::render
