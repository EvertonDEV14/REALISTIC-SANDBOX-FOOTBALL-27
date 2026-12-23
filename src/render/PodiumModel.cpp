#include "render/PodiumModel.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "core/Utf8.hpp"
#include "raymath.h"
#include "render/Gfx.hpp"
#include "render/GroundShadows.hpp"
#include "render/MetalParts.hpp"
#include "render/PrintTools.hpp"
#include "render/SceneText.hpp"
#include "rlgl.h"

namespace rsf::render {

namespace {

using namespace podium;
using gfx::MeshBuilder;
using print::mixed;
using print::smooth;

constexpr Color kAluminium{205, 208, 214, 255};
constexpr float kRiserZ = kBack + kRiserDepth;  // the front of the riser

struct Parts {
  MeshBuilder floor, solid, light, arch, fronts, crest, cast;
};

// ---------------------------------------------------------------------------
// The arch: a band as a path from the foot of its left leg over the crown to
// the foot of the right one, `s` metres along its middle.
// ---------------------------------------------------------------------------
constexpr float kArchMid = 0.5f * (kArchOuter + kArchInner), kBand = kArchOuter - kArchInner;
constexpr float kArchLength = 2.0f * kArchCentre + PI * kArchMid;
constexpr float kArchFront = kArchZ + kArchHalfDepth, kArchRear = kArchZ - kArchHalfDepth;

struct ArchPoint {
  Vector2 at, out;  // on the middle of the band; outwards across it
};
ArchPoint archAt(float s) {
  if (s <= kArchCentre) return {{-kArchMid, s}, {-1.0f, 0.0f}};
  if (s >= kArchLength - kArchCentre) return {{kArchMid, kArchLength - s}, {1.0f, 0.0f}};
  const float a = (s - kArchCentre) / kArchMid;  // from the left (0) over the top (pi / 2) to the right (pi)
  const Vector2 n{-std::cos(a), std::sin(a)};
  return {{n.x * kArchMid, kArchCentre + n.y * kArchMid}, n};
}
// The stations of its surfaces, from the height `foot` up and down again:
// the crown every 3 degrees.
std::vector<float> archStations(float foot) {
  constexpr int kCrown = 60;
  std::vector<float> s{foot, 0.5f * (foot + kArchCentre)};
  for (int i = 0; i <= kCrown; ++i) s.push_back(kArchCentre + PI * kArchMid * i / kCrown);
  s.push_back(kArchLength - 0.5f * (foot + kArchCentre));
  s.push_back(kArchLength - foot);
  return s;
}

// The plate at the foot of the crown (what decided the title) and the
// emblem on top of it.
constexpr float kPlateHalf = 0.66f, kPlateHigh = 0.135f, kPlateY = kArchCentre + kArchInner - 0.055f;
constexpr float kCrestR = 0.56f, kCrestY = kArchTop + 0.36f;
// The picture on it: kArchLength metres wide; the band at its top, then a
// gap and the plate.
constexpr float kPrintTall = kArchLength / 8.0f, kPlateGap = 0.02f;

// ---------------------------------------------------------------------------
// The platform
// ---------------------------------------------------------------------------

// The fronts of the steps: 2048 x 64 pixels are 6 metres of them, so that
// their length holds the words a whole number of times.
constexpr float kFrontLong = 6.0f, kFrontTall = kFrontLong / 32.0f;
constexpr float kNose = 0.022f, kStrip = 0.012f, kKick = 0.02f;  // the gold edge, the light under it, the foot

// The floor's picture: all of it from above.
constexpr float kFloorHalf = kHalfLength + kSteps, kFloorDeep = kFront + kApron - kBack;
Vector2 floorUv(float x, float z) { return {(x + kFloorHalf) / (2.0f * kFloorHalf), (z - kBack) / kFloorDeep}; }

void floorRect(MeshBuilder& mb, float x0, float x1, float z0, float z1, float y) {
  mb.quad({x0, y, z1}, {x1, y, z1}, {x1, y, z0}, {x0, y, z0}, WHITE, floorUv(x0, z1), floorUv(x1, z0));
}

// The front of a step at `z`, y0 to y1 high: a stone foot, what is printed
// on it, a strip of light and a gold edge.
void stepFront(Parts& p, float x0, float x1, float y0, float y1, float z, Color glow, Color enamel, bool printed) {
  const float cx = 0.5f * (x0 + x1), hx = 0.5f * (x1 - x0);
  p.solid.quad({x0, y0, z}, {x1, y0, z}, {x1, y0 + kKick, z}, {x0, y0 + kKick, z}, metal::kStoneColor, {0, 0}, {1, 1}, metal::uv2(metal::kStone));
  const float lo = y0 + kKick, hi = y1 - kNose - kStrip;
  if (printed) {
    const float v = 0.5f * (hi - lo) / kFrontTall;  // (never stretched: the middle of the picture)
    p.fronts.quad({x0, lo, z}, {x1, lo, z}, {x1, hi, z}, {x0, hi, z}, WHITE, {x0 / kFrontLong, 0.5f + v}, {x1 / kFrontLong, 0.5f - v}, {0.34f, 0.0f});
  } else {
    p.solid.quad({x0, lo, z}, {x1, lo, z}, {x1, hi, z}, {x0, hi, z}, enamel, {0, 0}, {1, 1}, metal::uv2(metal::kEnamel));
  }
  p.light.quad({x0, hi, z}, {x1, hi, z}, {x1, hi + kStrip, z}, {x0, hi + kStrip, z}, glow, {0, 0}, {1, 1}, {1.0f, 0.0f});
  p.solid.box(Vector3{cx, y1 - 0.5f * kNose - 0.0005f, z}, Vector3{hx, 0.5f * kNose, 0.008f}, metal::kGold, metal::uv2(metal::kPolished));
}

void buildPlatform(Parts& p, Color enamel, Color glow) {
  const Vector2 paint = metal::uv2(metal::kEnamel), gold = metal::uv2(metal::kPolished);
  // what one stands on: the step along the front, the floor round the riser, the riser
  floorRect(p.floor, -kHalfLength, kHalfLength, kFront, kFront + kApron, kApronHeight);
  floorRect(p.floor, -kHalfLength, kHalfLength, kRiserZ, kFront, kHeight);
  floorRect(p.floor, -kHalfLength, -kRiserHalf, kBack, kRiserZ, kHeight);
  floorRect(p.floor, kRiserHalf, kHalfLength, kBack, kRiserZ, kHeight);
  floorRect(p.floor, -kRiserHalf, kRiserHalf, kBack, kRiserZ, kHeight + kRiser);
  stepFront(p, -kHalfLength, kHalfLength, 0.0f, kApronHeight, kFront + kApron, glow, enamel, true);
  stepFront(p, -kHalfLength, kHalfLength, kApronHeight, kHeight, kFront, glow, enamel, true);
  stepFront(p, -kRiserHalf, kRiserHalf, kHeight, kHeight + kRiser, kRiserZ, glow, enamel, false);
  for (int side = -1; side <= 1; side += 2) {
    // its ends, with a gold edge
    const float e = 0.006f, x = side * (kHalfLength - e), sf = static_cast<float>(side);
    p.solid.box(Vector3{x, 0.5f * kHeight - 0.001f, kZ}, Vector3{e, 0.5f * kHeight - 0.001f, kHalfDepth}, enamel, paint);
    p.solid.box(Vector3{x, 0.5f * kApronHeight - 0.001f, kFront + 0.5f * kApron}, Vector3{e, 0.5f * kApronHeight - 0.001f, 0.5f * kApron}, enamel, paint);
    p.solid.box(Vector3{sf * kHalfLength, kHeight - 0.5f * kNose - 0.0005f, kZ}, Vector3{0.008f, 0.5f * kNose, kHalfDepth}, metal::kGold, gold);
    p.solid.box(Vector3{sf * kHalfLength, kApronHeight - 0.5f * kNose - 0.0005f, kFront + 0.5f * kApron}, Vector3{0.008f, 0.5f * kNose, 0.5f * kApron}, metal::kGold, gold);
    p.solid.box(Vector3{sf * (kRiserHalf - e), kHeight + 0.5f * kRiser - 0.001f, 0.5f * (kBack + kRiserZ)}, Vector3{e, 0.5f * kRiser - 0.001f, 0.5f * kRiserDepth}, enamel, paint);
    p.solid.box(Vector3{sf * kRiserHalf, kHeight + kRiser - 0.5f * kNose - 0.0005f, 0.5f * (kBack + kRiserZ)}, Vector3{0.008f, 0.5f * kNose, 0.5f * kRiserDepth}, metal::kGold, gold);
    // the steps up at its end: two treads, then the floor
    const float z0 = kFront - kStepWidth, z1 = kFront, zc = 0.5f * (z0 + z1), hz = 0.5f * kStepWidth;
    for (int k = 0; k < 2; ++k) {
      const float h = kHeight * (k + 1) / 3.0f, below = kHeight * k / 3.0f;
      const float outer = kHalfLength + kSteps * (1.0f - 0.5f * k), inner = outer - 0.5f * kSteps;
      const float a = side < 0 ? -outer : inner, b = side < 0 ? -inner : outer, cx = 0.5f * (a + b), hx = 0.5f * (b - a);
      floorRect(p.floor, a, b, z0, z1, h);
      p.solid.box(Vector3{sf * (outer - e), 0.5f * (h + below) - 0.001f, zc}, Vector3{e, 0.5f * (h - below) - 0.001f, hz}, enamel, paint);
      p.solid.box(Vector3{sf * outer, h - 0.5f * kNose - 0.0005f, zc}, Vector3{0.008f, 0.5f * kNose, hz}, metal::kGold, gold);
      const float lx = sf * (outer + 0.001f), ly = h - kNose - kStrip;
      const float za = side < 0 ? z0 : z1, zb = side < 0 ? z1 : z0;
      p.light.quad({lx, ly, za}, {lx, ly, zb}, {lx, ly + kStrip, zb}, {lx, ly + kStrip, za}, glow, {0, 0}, {1, 1}, {1.0f, 0.0f});
      for (float z : {z0 + e, z1 - e}) {
        p.solid.box(Vector3{cx, 0.5f * h - 0.001f, z}, Vector3{hx, 0.5f * h - 0.001f, e}, enamel, paint);
        p.solid.box(Vector3{cx, h - 0.5f * kNose - 0.0005f, z + (z < zc ? -e : e)}, Vector3{hx, 0.5f * kNose, 0.008f}, metal::kGold, gold);
      }
    }
  }
  // its back
  p.solid.box(Vector3{0.0f, 0.5f * kHeight - 0.001f, kBack + 0.006f}, Vector3{kHalfLength, 0.5f * kHeight - 0.001f, 0.006f}, enamel, paint);
  p.solid.box(Vector3{0.0f, kHeight + 0.5f * kRiser - 0.001f, kBack + 0.006f}, Vector3{kRiserHalf, 0.5f * kRiser - 0.001f, 0.006f}, enamel, paint);
}

// ---------------------------------------------------------------------------
// The arch, the wings, the towers
// ---------------------------------------------------------------------------

// A wall of the arch at `r` from the middle of its band, z0 to z1, facing
// outwards or inwards.
void archWall(MeshBuilder& mb, const std::vector<float>& st, float r, float z0, float z1, bool outwards, Color c, Vector2 uv2) {
  const uint16_t first = static_cast<uint16_t>(mb.vertexCount());
  const float k = outwards ? 1.0f : -1.0f;
  for (float s : st) {
    const ArchPoint q = archAt(s);
    for (float z : {z0, z1}) mb.vertex({q.at.x + q.out.x * r, q.at.y + q.out.y * r, z}, {k * q.out.x, k * q.out.y, 0.0f}, {0, 0}, c, uv2);
  }
  for (size_t i = 0; i + 1 < st.size(); ++i) {
    const uint16_t a = static_cast<uint16_t>(first + i * 2);
    const uint16_t b = static_cast<uint16_t>(a + 1), e = static_cast<uint16_t>(a + 2), f = static_cast<uint16_t>(a + 3);
    if (outwards) mb.quadIdx(a, b, f, e);
    else mb.quadIdx(a, e, f, b);
  }
}

// A flat ring of the arch between two distances from the middle of its band,
// facing +z or -z; `uv`: from (s, share across it).
template <class Uv>
void archFace(MeshBuilder& mb, const std::vector<float>& st, float rOut, float rIn, float z, bool front, Color c, Vector2 uv2, Uv&& uv) {
  const uint16_t first = static_cast<uint16_t>(mb.vertexCount());
  for (float s : st) {
    const ArchPoint q = archAt(s);
    for (int e = 0; e < 2; ++e) {
      const float r = e == 0 ? rOut : rIn;
      mb.vertex({q.at.x + q.out.x * r, q.at.y + q.out.y * r, z}, {0, 0, front ? 1.0f : -1.0f}, uv(s, static_cast<float>(e)), c, uv2);
    }
  }
  for (size_t i = 0; i + 1 < st.size(); ++i) {
    const uint16_t a = static_cast<uint16_t>(first + i * 2);
    const uint16_t b = static_cast<uint16_t>(a + 1), e = static_cast<uint16_t>(a + 2), f = static_cast<uint16_t>(a + 3);
    if (front) mb.quadIdx(a, b, f, e);
    else mb.quadIdx(a, e, f, b);
  }
}

void buildArch(Parts& p, Color enamel, Color glow, bool plate) {
  const Vector2 paint = metal::uv2(metal::kEnamel);
  const std::vector<float> st = archStations(0.0f);
  auto none = [](float, float) { return Vector2{0, 0}; };
  // the printed front, the thickness, the back
  archFace(p.arch, st, 0.5f * kBand, -0.5f * kBand, kArchFront, true, WHITE, {0.42f, 0.0f},
           [](float s, float e) { return Vector2{s / kArchLength, e * kBand / kPrintTall}; });
  archWall(p.solid, st, 0.5f * kBand, kArchRear, kArchFront, true, enamel, paint);
  archWall(p.solid, st, -0.5f * kBand, kArchRear, kArchFront, false, enamel, paint);
  archFace(p.solid, st, 0.5f * kBand, -0.5f * kBand, kArchRear, false, enamel, paint, none);
  // gold round both edges, a thread of light beside each and one inside it
  for (float r : {0.5f * kBand - 0.012f, -0.5f * kBand + 0.012f}) {
    std::vector<Vector3> edge;
    for (float s : st) {
      const ArchPoint q = archAt(s);
      edge.push_back({q.at.x + q.out.x * r, q.at.y + q.out.y * r, kArchFront});
    }
    metal::tube(p.solid, edge, 0.026f, 8, metal::kGold, metal::kPolished);
  }
  for (float r : {0.5f * kBand - 0.055f, -0.5f * kBand + 0.055f}) archFace(p.light, st, r + 0.007f, r - 0.007f, kArchFront + 0.003f, true, glow, {1.0f, 0.0f}, none);
  archWall(p.light, st, -0.5f * kBand - 0.003f, kArchZ - 0.03f, kArchZ + 0.03f, false, glow, {1.0f, 0.0f});
  // its feet
  for (int side = -1; side <= 1; side += 2)
    p.solid.box(Vector3{side * kArchMid, 0.03f, kArchZ}, Vector3{0.5f * kBand + 0.12f, 0.03f, kArchHalfDepth + 0.1f}, metal::kStoneColor, metal::uv2(metal::kStone));
  // the emblem on top: a thick disc with a gold rim on a short neck
  p.solid.box(Vector3{0.0f, kArchTop + 0.02f, kArchZ}, Vector3{0.2f, 0.12f, 0.11f}, enamel, paint);
  p.solid.cylinder({0.0f, kCrestY, kArchZ - 0.09f}, {0.0f, kCrestY, kArchFront + 0.012f}, kCrestR, kCrestR, 64, enamel, true, paint);
  metal::torus(p.solid, {0.0f, kCrestY, kArchFront + 0.012f}, {0, 0, 1}, kCrestR, 0.03f, 64, 10, metal::kGold, metal::kPolished);
  constexpr int kSeg = 64;
  const Vector2 lit{0.5f, 0.0f};
  const uint16_t c0 = p.crest.vertex({0.0f, kCrestY, kArchFront + 0.018f}, {0, 0, 1}, {0.5f, 0.5f}, WHITE, lit);
  for (int i = 0; i <= kSeg; ++i) {
    const float a = metal::kTau * i / kSeg, cs = std::cos(a), sn = std::sin(a);
    p.crest.vertex({kCrestR * cs, kCrestY + kCrestR * sn, kArchFront + 0.018f}, {0, 0, 1}, {0.5f + 0.5f * cs, 0.5f - 0.5f * sn}, WHITE, lit);
    if (i > 0) p.crest.triangle(c0, static_cast<uint16_t>(c0 + i), static_cast<uint16_t>(c0 + i + 1));
  }
  // the plate, a gold frame round it
  if (plate) {
    const float z = kArchFront + 0.055f, u = 2.0f * kPlateHalf / kArchLength, v0 = (kBand + kPlateGap) / kPrintTall, v1 = v0 + 2.0f * kPlateHigh / kPrintTall;
    p.solid.box(Vector3{0.0f, kPlateY, kArchFront + 0.026f}, Vector3{kPlateHalf + 0.03f, kPlateHigh + 0.03f, 0.026f}, metal::kGold, metal::uv2(metal::kPolished));
    p.arch.quad({-kPlateHalf, kPlateY - kPlateHigh, z}, {kPlateHalf, kPlateY - kPlateHigh, z}, {kPlateHalf, kPlateY + kPlateHigh, z}, {-kPlateHalf, kPlateY + kPlateHigh, z}, WHITE,
                {0.0f, v1}, {u, v0}, {0.35f, 0.0f});
  }
  // its shadow (what is over the floor: see Shaders, "stage")
  const std::vector<float> up = archStations(kHeight);
  archWall(p.cast, up, 0.5f * kBand, kArchRear, kArchFront, true, WHITE, {0, 0});
  archWall(p.cast, up, -0.5f * kBand, kArchRear, kArchFront, false, WHITE, {0, 0});
  archFace(p.cast, up, 0.5f * kBand, -0.5f * kBand, kArchRear, false, WHITE, {0, 0}, none);
  p.cast.cylinder({0.0f, kCrestY, kArchZ - 0.09f}, {0.0f, kCrestY, kArchFront}, kCrestR, kCrestR, 24, WHITE, true, {0, 0});
}

// A low panel on each side of the arch, sweeping down to the end of the
// stage, with two slanted stripes of the second colour.
void buildWings(Parts& p, const CeremonyPalette& pal, Color enamel) {
  constexpr int kSeg = 14;
  constexpr float x0 = kArchOuter - 0.05f, x1 = kHalfLength - 0.1f, h0 = 2.05f, h1 = 1.0f, zf = kArchZ + 0.05f, zb = kArchZ - 0.05f;
  const Vector2 paint = metal::uv2(metal::kEnamel);
  const Color lo = mixed(pal.base, BLACK, 0.35f), hi = mixed(pal.base, WHITE, 0.10f);
  auto top = [&](float x) { return h1 + (h0 - h1) * std::pow(std::max(0.0f, 1.0f - (x - x0) / (x1 - x0)), 1.8f); };
  for (int side = -1; side <= 1; side += 2) {
    const float sf = static_cast<float>(side);
    std::vector<Vector3> edge;
    for (int i = 0; i <= kSeg; ++i) {
      const float x = x0 + (x1 - x0) * i / kSeg;
      edge.push_back({sf * x, top(x), zf});
    }
    for (int face = 0; face < 3; ++face) {  // its front, its back, its shadow
      MeshBuilder& mb = face == 2 ? p.cast : p.solid;
      const uint16_t first = static_cast<uint16_t>(mb.vertexCount());
      const float z = face == 0 ? zf : face == 1 ? zb : kArchZ, n = face == 1 ? -1.0f : 1.0f, foot = face == 2 ? kHeight : 0.0f;
      for (const Vector3& q : edge) {
        mb.vertex({q.x, foot, z}, {0, 0, n}, {0, 0}, lo, paint);
        mb.vertex({q.x, q.y, z}, {0, 0, n}, {0, 0}, hi, paint);
      }
      for (int i = 0; i < kSeg; ++i) {
        const uint16_t a = static_cast<uint16_t>(first + i * 2);
        const uint16_t b = static_cast<uint16_t>(a + 1), c = static_cast<uint16_t>(a + 2), d = static_cast<uint16_t>(a + 3);
        if ((side > 0) == (n > 0.0f)) mb.quadIdx(a, c, d, b);
        else mb.quadIdx(a, b, d, c);
      }
    }
    p.solid.box(Vector3{sf * x1, 0.5f * h1, kArchZ}, Vector3{0.012f, 0.5f * h1, 0.05f}, enamel, paint);
    metal::tube(p.solid, edge, 0.022f, 8, metal::kGold, metal::kPolished);
    for (int k = 0; k < 2; ++k) {
      const float a = x0 + 0.52f + 0.34f * k, w = k == 0 ? 0.16f : 0.07f, lean = 0.42f, z = zf + 0.004f;
      const Vector3 q0{sf * a, 0.02f, z}, q1{sf * (a + w), 0.02f, z}, q2{sf * (a + w + lean), top(a + w + lean) - 0.02f, z}, q3{sf * (a + lean), top(a + lean) - 0.02f, z};
      const Color c = mixed(pal.accent, pal.base, 0.12f);
      if (side > 0) p.light.quad(q0, q1, q2, q3, c, {0, 0}, {1, 1}, {0.35f, 0.0f});
      else p.light.quad(q1, q0, q3, q2, c, {0, 0}, {1, 1}, {0.35f, 0.0f});
    }
  }
}

// A lighting tower: four chords, a zigzag of braces on each side, a bar with
// three lamps on top.
void buildTower(Parts& p, float x) {
  const Vector2 fin = metal::uv2(metal::kSatin);
  constexpr float kHalf = 0.16f, kBay = 0.36f;
  p.solid.box(Vector3{x, 0.02f, kTowerZ}, Vector3{0.36f, 0.02f, 0.3f}, metal::kStoneColor, metal::uv2(metal::kStone));
  const Vector2 corner[4] = {{-kHalf, kHalf}, {kHalf, kHalf}, {kHalf, -kHalf}, {-kHalf, -kHalf}};
  for (const Vector2& c : corner) {
    p.solid.cylinder({x + c.x, 0.04f, kTowerZ + c.y}, {x + c.x, kTowerHeight, kTowerZ + c.y}, 0.024f, 0.024f, 8, kAluminium, true, fin);
    p.cast.cylinder({x + c.x, kHeight, kTowerZ + c.y}, {x + c.x, kTowerHeight, kTowerZ + c.y}, 0.03f, 0.03f, 4, WHITE, false, {0, 0});
  }
  const int bays = static_cast<int>((kTowerHeight - 0.1f) / kBay);
  for (int b = 0; b < bays; ++b) {
    const float y0 = 0.08f + b * kBay, y1 = y0 + kBay;
    for (int side = 0; side < 4; ++side) {
      const Vector2 q = corner[side], r = corner[(side + 1) % 4];
      const Vector2 lo = b % 2 == 0 ? q : r, hi = b % 2 == 0 ? r : q;
      p.solid.cylinder({x + lo.x, y0, kTowerZ + lo.y}, {x + hi.x, y1, kTowerZ + hi.y}, 0.011f, 0.011f, 5, kAluminium, false, fin);
    }
  }
  const float yb = kTowerHeight + 0.03f, zb = kTowerZ + 0.05f;
  p.solid.cylinder({x - 0.62f, yb, zb}, {x + 0.62f, yb, zb}, 0.028f, 0.028f, 8, kAluminium, true, fin);
  p.cast.box(Vector3{x, yb - 0.1f, zb}, Vector3{0.6f, 0.13f, 0.1f}, WHITE);
}

}  // namespace

std::array<PodiumModel::Mount, 6> PodiumModel::lamps() {
  std::array<Mount, 6> l{};
  for (int side = 0; side < 2; ++side)
    for (int k = 0; k < 3; ++k) {
      const float sx = side == 0 ? -1.0f : 1.0f;
      Mount& a = l[static_cast<size_t>(side * 3 + k)];
      a.at = {sx * (kTowerX + 0.46f * (k - 1)), kTowerHeight - 0.12f, kTowerZ + 0.12f};
      // each one on its own part of the floor: the far end, the middle, its own end
      const Vector3 to{sx * (-1.9f + 2.6f * k), kHeight, kZ + 0.35f};
      a.dir = Vector3Normalize(Vector3Subtract(to, a.at));
    }
  return l;
}

std::array<PodiumModel::Mount, 6> PodiumModel::cannons() {
  // on the grass at the corners of the platform and on top of the towers
  constexpr float x = kHalfLength + 0.4f, y = kTowerHeight + 0.1f;
  return {{{{-x, 0.0f, kFront + 0.5f}, Vector3Normalize({0.25f, 1.0f, 0.12f})},
           {{x, 0.0f, kFront + 0.5f}, Vector3Normalize({-0.25f, 1.0f, 0.12f})},
           {{-x, 0.0f, kBack - 0.3f}, Vector3Normalize({0.3f, 1.0f, 0.25f})},
           {{x, 0.0f, kBack - 0.3f}, Vector3Normalize({-0.3f, 1.0f, 0.25f})},
           {{-kTowerX, y, kTowerZ}, Vector3Normalize({0.32f, 1.0f, 0.45f})},
           {{kTowerX, y, kTowerZ}, Vector3Normalize({-0.32f, 1.0f, 0.45f})}}};
}

// ---------------------------------------------------------------------------
// What is printed on it
// ---------------------------------------------------------------------------

Image PodiumModel::archPrint(const CeremonySetup& s, const CeremonyPalette& pal, const SceneFont& font, int width) {
  const int W = width, H = width / 8;
  const float k = W / kArchLength;  // pixels in a metre
  const float band = kBand * k, half = 0.5f * W;
  Image img = GenImageColor(W, H, pal.base);
  auto* px = static_cast<Color*>(img.data);
  const Color deep = mixed(pal.base, BLACK, 0.34f), light = mixed(pal.base, WHITE, 0.13f), line = mixed(pal.accent, WHITE, 0.35f);
  // along the crown from its top, in metres of the band's middle: the lines
  // that close the words' part and the emblems' fields
  auto arc = [](float degrees) { return degrees * DEG2RAD * kArchMid; };
  const float cut0 = arc(45.0f), cut1 = arc(69.0f), emblemAt = arc(57.0f);
  for (int y = 0; y < H && y < static_cast<int>(band) + 1; ++y)
    for (int x = 0; x < W; ++x) {
      const float across = (y + 0.5f) / band, along = std::fabs(x + 0.5f - half) / k;  // 0 outside .. 1 inside; metres from the top
      // lighter in the middle of the crown, darker to the feet and the edges
      const float mid = 1.0f - std::fabs(across - 0.45f) * 1.7f;
      Color c = mixed(deep, light, 0.25f + 0.65f * mid - 0.7f * along / kArchLength);
      if (along > cut1) {
        // the legs: slanted stripes of the second colour fading downwards
        const float t = (along - cut1) / (0.5f * kArchLength - cut1);
        const float lean = std::fmod(along + 0.55f * across * kBand, 0.46f) / 0.46f, edge = 0.02f / 0.46f;
        const float on = smooth((0.34f - lean) / edge) * smooth(lean / edge);
        c = mixed(c, pal.accent, 0.55f * on * (1.0f - 0.75f * t));
      }
      for (float at : {cut0, cut1}) c = mixed(c, line, (0.026f - std::fabs(along - at)) * k + 0.5f);
      px[y * W + x] = c;
    }
  // the emblem of the competition on both sides, upright on the arch: the
  // print goes round with the band, so it is turned back by its angle there
  {
    const int size = std::max(24, static_cast<int>(0.74f * k));
    Image em = stage::emblem(s.trophy, pal, size);
    const auto* ep = static_cast<const Color*>(em.data);
    for (int side = 0; side < 2; ++side) {
      const float cx = half + (side == 0 ? -1.0f : 1.0f) * emblemAt * k, cy = 0.5f * band;
      const float turn = (side == 0 ? -1.0f : 1.0f) * emblemAt / kArchMid, cs = std::cos(turn), sn = std::sin(turn);
      const int r = size / 2 + 2;
      for (int j = -r; j <= r; ++j)
        for (int i = -r; i <= r; ++i) {
          const int X = static_cast<int>(cx) + i, Y = static_cast<int>(cy) + j;
          if (X < 0 || Y < 0 || X >= W || Y >= H) continue;
          const float u = cs * i - sn * j + 0.5f * size - 0.5f, v = sn * i + cs * j + 0.5f * size - 0.5f;
          if (u < 0.0f || v < 0.0f || u >= size - 1.0f || v >= size - 1.0f) continue;
          const int ui = static_cast<int>(u), vi = static_cast<int>(v);
          const float fu = u - ui, fv = v - vi;
          float a = 0.0f, rr = 0.0f, gg = 0.0f, bb = 0.0f;  // (bilinear, by its coverage)
          for (int q = 0; q < 4; ++q) {
            const Color c = ep[(vi + q / 2) * size + ui + q % 2];
            const float w = (q % 2 ? fu : 1.0f - fu) * (q / 2 ? fv : 1.0f - fv) * c.a / 255.0f;
            a += w, rr += w * c.r, gg += w * c.g, bb += w * c.b;
          }
          if (a <= 0.003f) continue;
          const Color c{static_cast<unsigned char>(rr / a), static_cast<unsigned char>(gg / a), static_cast<unsigned char>(bb / a), 255};
          px[Y * W + X] = mixed(px[Y * W + X], c, a);
        }
    }
    UnloadImage(em);
  }
  const print::Lettering letters(font);
  // the words, centred: `cap` and `base` (from the outer edge) in metres, as
  // wide as they will look at their own height on the arch
  auto words = [&](const std::string& text, float cap, float base, float degrees, Color ink, float tracking) {
    if (!letters.ok() || text.empty()) return;
    const float r = kArchOuter - (base - 0.5f * cap);  // the radius through the middle of the letters
    // too long for its part of the crown: smaller, never squeezed
    const float room = 2.0f * degrees * DEG2RAD * r * k, wide = letters.width(text, cap * k, tracking), fit = std::min(1.0f, room / std::max(1.0f, wide));
    Image t = letters.line(text, cap * k * fit, ink, tracking);
    ImageResize(&t, std::max(2, static_cast<int>(std::lround(t.width * kArchMid / r))), t.height);
    // (a smaller line stays centred on its height)
    print::lay(img, t, half - 0.5f * t.width, (base - 0.5f * cap * (1.0f - fit)) * k - print::Lettering::kBaseline * cap * k * fit);
    UnloadImage(t);
  };
  const Color second = contrastRatio(pal.base, pal.accent) >= 4.0f ? pal.accent : pal.ink;
  constexpr float kCap = 0.43f, kBase = 0.640f, kTracking = 0.13f;
  const std::string crowned = "CAMPEÕES", name = utf8::upper(s.title);
  words(crowned, kCap, kBase + 0.016f, 41.0f, mixed(pal.base, BLACK, 0.7f), kTracking);
  words(crowned, kCap, kBase, 41.0f, pal.ink, kTracking);
  // (a short name in larger letters: the crown is as full with any of them)
  if (letters.ok() && !name.empty()) {
    const float room = 2.0f * 34.0f * DEG2RAD * (kArchInner + 0.4f) * k;
    const float cap = std::clamp(0.215f * room / std::max(1.0f, letters.width(name, 0.215f * k, 0.06f)), 0.215f, 0.255f);
    words(name, cap, 0.850f + 0.5f * cap, 41.5f, second, 0.06f);
  }
  // a gold line on both sides of CAMPEÕES, a diamond at its near end
  if (letters.ok()) {
    const float r = kArchOuter - (kBase - 0.5f * kCap), y = (kBase - 0.5f * kCap) * k;
    const float from = 0.5f * letters.width(crowned, kCap * k, kTracking) * kArchMid / r + 0.17f * k, to = cut0 * k - 0.16f * k;
    for (int side = -1; side <= 1; side += 2) {
      for (int x = static_cast<int>(from); x < static_cast<int>(to); ++x)
        for (int j = -static_cast<int>(0.02f * k) - 1; j <= static_cast<int>(0.02f * k) + 1; ++j) {
          const int X = static_cast<int>(half) + side * x, Y = static_cast<int>(y) + j;
          const float on = (0.011f * k - std::fabs(Y + 0.5f - y)) + 0.5f, end = 1.0f - smooth((x - from) / (to - from));
          Color& c = px[Y * W + X];
          c = mixed(c, pal.ornament, std::clamp(on, 0.0f, 1.0f) * (0.25f + 0.75f * end));
        }
      print::diamond(img, half + side * from, y, 0.055f * k, pal.ornament);
    }
  }
  // the plate
  if (!s.stage.empty()) {
    const int top = static_cast<int>(std::lround((kBand + kPlateGap) * k)), high = static_cast<int>(std::ceil(2.0f * kPlateHigh * k)) + 1;
    const int wide = static_cast<int>(std::ceil(2.0f * kPlateHalf * k)) + 1;
    for (int y = -1; y < high; ++y)
      for (int x = 0; x < wide; ++x) {
        if (top + y >= H) continue;
        const float v = static_cast<float>(y) / high, u = static_cast<float>(x) / wide;
        const float sheen = 0.5f + 0.5f * std::sin(u * 7.0f + v * 1.4f + 0.7f);
        px[(top + y) * W + x] = mixed(mixed(Color{188, 136, 44, 255}, Color{255, 226, 146, 255}, sheen), Color{140, 94, 26, 255}, 0.35f * v);
      }
    if (letters.ok()) {
      const std::string text = utf8::upper(s.stage);
      const float room = (2.0f * kPlateHalf - 0.1f) * k;
      float cap = 0.155f * k;
      cap *= std::min(1.0f, room / std::max(1.0f, letters.width(text, cap, 0.12f)));
      Image t = letters.line(text, cap, Color{34, 24, 8, 255}, 0.12f);
      print::lay(img, t, (kPlateHalf * k) - 0.5f * t.width, top + kPlateHigh * k + 0.5f * cap - print::Lettering::kBaseline * cap);
      UnloadImage(t);
    }
  }
  return img;
}

Image PodiumModel::frontPrint(const std::string& name, const CeremonyPalette& pal, const SceneFont& font) {
  constexpr int W = 2048, H = 64;
  Image img = GenImageColor(W, H, pal.base);
  auto* px = static_cast<Color*>(img.data);
  for (int y = 0; y < H; ++y) {
    const Color c = mixed(mixed(pal.base, WHITE, 0.08f), mixed(pal.base, BLACK, 0.28f), static_cast<float>(y) / H);
    for (int x = 0; x < W; ++x) px[y * W + x] = c;
  }
  const print::Lettering letters(font);
  if (!letters.ok()) return img;
  // CAMPEÕES, a diamond, the competition's name: as many times as it fits
  const std::string first = "CAMPEÕES", second = utf8::upper(name);
  const Color ink2 = contrastRatio(pal.base, pal.accent) >= 4.0f ? pal.accent : pal.ink;
  constexpr float kCap = 32.0f, kGap = 44.0f, kApart = 110.0f;  // the capitals, beside the diamond, between two times
  const float a = letters.width(first, kCap, 0.06f), b = letters.width(second, kCap, 0.05f);
  const int n = std::max(1, static_cast<int>(W / (a + b + 2.0f * kGap + kApart)));
  const float cell = static_cast<float>(W) / n;
  // (too long even once: the name smaller)
  const float fit = b > 0.0f ? std::clamp((cell - a - 2.0f * kGap - kApart) / b, 0.25f, 1.0f) : 1.0f;
  Image ta = letters.line(first, kCap, pal.ink, 0.06f), tb = letters.line(second, kCap * fit, ink2, 0.05f);
  const float unit = b > 0.0f ? a + b * fit + 2.0f * kGap : a;
  for (int i = 0; i < n; ++i) {
    const float x = (i + 0.5f) * cell - 0.5f * unit;
    print::lay(img, ta, x, 0.5f * H + 0.5f * kCap - print::Lettering::kBaseline * kCap);
    if (b <= 0.0f) continue;
    print::diamond(img, x + a + kGap, 0.5f * H, 9.0f, pal.ornament);
    print::lay(img, tb, x + a + 2.0f * kGap, 0.5f * H + 0.5f * kCap * fit - print::Lettering::kBaseline * kCap * fit);
  }
  UnloadImage(ta);
  UnloadImage(tb);
  return img;
}

Image PodiumModel::floorPrint(const CeremonyPalette& pal) {
  constexpr int W = 2048, H = 512;
  const Color pearl{170, 174, 184, 255}, joint{118, 122, 132, 255}, line = mixed(pal.base, BLACK, 0.10f);
  Image img = GenImageColor(W, H, pearl);
  auto* px = static_cast<Color*>(img.data);
  const float mx = 2.0f * kFloorHalf / W, mz = kFloorDeep / H;  // metres in a pixel
  // soft-edged: 1 inside a line `w` wide at distance d from its middle
  auto stroke = [&](float d, float w) { return std::clamp((0.5f * w - std::fabs(d)) / std::max(mx, mz) + 0.5f, 0.0f, 1.0f); };
  const std::array<Mount, 6> lamp = lamps();
  for (int j = 0; j < H; ++j)
    for (int i = 0; i < W; ++i) {
      const float x = (i + 0.5f) * mx - kFloorHalf, z = kBack + (j + 0.5f) * mz, ax = std::fabs(x);
      Color c = pearl;
      float shade = 1.0f;  // less light in the corners
      auto corner = [&](float d, float dark, float reach) { shade *= 1.0f - dark * std::exp(-std::max(0.0f, d) / reach); };
      if (ax > kHalfLength) {
        // the treads of the steps at the ends: the riser of the next one
        const float in = ax - kHalfLength;
        corner(in < 0.5f * kSteps ? in : in - 0.5f * kSteps, 0.42f, 0.09f);
      } else if (z > kFront) {
        // the step along the front
        corner(z - kFront, 0.42f, 0.09f);
        c = mixed(c, line, stroke(z - (kFront + kApron - 0.11f), 0.03f));
      } else {
        const bool riser = ax <= kRiserHalf && z < kRiserZ;
        // panels of 1.5 m with thin joints
        const float gx = std::fabs(std::fmod(ax, 1.5f) - 0.75f);
        c = mixed(c, joint, 0.8f * stroke(0.75f - gx, 0.010f));
        if (!riser) c = mixed(c, joint, 0.8f * stroke(z - (kRiserZ + 0.5f * (kFront - kRiserZ)), 0.010f));
        // a frame in the competition's colour with a thin line inside it
        // (it opens round the place of the pedestal: two rings)
        const float edge = riser ? std::min(kRiserHalf - ax, kRiserZ - z) : std::min(kHalfLength - ax, kFront - z);
        const float d = std::hypot(x - kPlinth.x, z - kPlinth.y);
        if (riser || d > 0.58f) {
          c = mixed(c, line, stroke(edge - 0.17f, 0.07f));
          c = mixed(c, metal::kGold, stroke(edge - 0.235f, 0.016f));
        }
        if (!riser) {
          c = mixed(c, line, stroke(d - 0.56f, 0.05f));
          c = mixed(c, metal::kGold, stroke(d - 0.505f, 0.014f));
        }
        if (riser) corner(z - kBack, 0.30f, 0.16f);
        else if (ax <= kRiserHalf) corner(z - kRiserZ, 0.42f, 0.10f);
        else corner(std::hypot(std::max(0.0f, ax - kRiserHalf), std::max(0.0f, z - kRiserZ)), 0.42f, 0.10f), corner(z - kBack, 0.25f, 0.2f);
      }
      // the pools of light of the lamps
      float pool = 0.0f;
      for (const Mount& l : lamp) {
        const Vector3 v = Vector3Subtract(Vector3{x, kHeight, z}, l.at);
        const float along = Vector3DotProduct(Vector3Normalize(v), l.dir);
        pool += 0.38f * smooth((along - std::cos(13.0f * DEG2RAD)) / (std::cos(4.0f * DEG2RAD) - std::cos(13.0f * DEG2RAD)));
      }
      const float lit = shade < 1.0f ? shade * (1.0f + pool) : 1.0f + pool;
      c.a = static_cast<unsigned char>(std::clamp(lit * 127.5f, 0.0f, 255.0f));
      px[j * W + i] = c;
    }
  return img;
}

// ---------------------------------------------------------------------------
// Building and drawing
// ---------------------------------------------------------------------------

namespace {

// The soft shade of the stage on the grass round it.
constexpr float kShadeX = 8.6f, kShadeZ0 = kStageBack - 1.0f, kShadeZ1 = kFront + kApron + 1.0f;
Image groundShade() {
  constexpr int W = 512, H = 256;
  Image img = GenImageColor(W, H, BLANK);
  auto* px = static_cast<Color*>(img.data);
  struct Block {
    float x, z, hx, hz;  // its middle and half sizes (mirrored in x)
  };
  constexpr Block kBlocks[] = {{0.0f, 0.5f * (kBack + kFront + kApron), kHalfLength, 0.5f * kFloorDeep},
                               {kHalfLength + 0.5f * kSteps, kFront - 0.5f * kStepWidth, 0.5f * kSteps, 0.5f * kStepWidth},
                               {kArchMid, kArchZ, 0.5f * kBand + 0.1f, kArchHalfDepth + 0.1f},
                               {0.5f * (kArchOuter + kHalfLength), kArchZ, 0.5f * (kHalfLength - kArchOuter), 0.05f},
                               {kTowerX, kTowerZ, 0.3f, 0.25f}};
  for (int j = 0; j < H; ++j)
    for (int i = 0; i < W; ++i) {
      const float x = std::fabs(((i + 0.5f) / W * 2.0f - 1.0f) * kShadeX), z = kShadeZ0 + (kShadeZ1 - kShadeZ0) * (j + 0.5f) / H;
      float d = 1e9f;
      for (const Block& b : kBlocks) d = std::min(d, std::hypot(std::max(0.0f, std::fabs(x - b.x) - b.hx), std::max(0.0f, std::fabs(z - b.z) - b.hz)));
      const float a = 0.62f * std::exp(-d / 0.26f) * smooth((0.95f - d) / 0.4f);
      px[j * W + i] = Color{255, 255, 255, static_cast<unsigned char>(255.0f * a)};
    }
  return img;
}

// A beam seen from the side: soft across it (u), fading along it (v).
Image beamPicture() {
  constexpr int W = 64, H = 64;
  Image img = GenImageColor(W, H, BLANK);
  auto* px = static_cast<Color*>(img.data);
  for (int j = 0; j < H; ++j)
    for (int i = 0; i < W; ++i) {
      const float u = std::fabs((i + 0.5f) / W * 2.0f - 1.0f), v = (j + 0.5f) / H;
      const float a = std::exp(-u * u * 5.0f) * smooth((1.0f - u) / 0.35f) * std::pow(1.0f - v, 1.6f);
      px[j * W + i] = Color{255, 255, 255, static_cast<unsigned char>(255.0f * a)};
    }
  return img;
}

}  // namespace

void PodiumModel::init(const CeremonySetup& s, const CeremonyPalette& pal, const SceneFont& font, int printWidth) {
  shutdown();
  const Color enamel = mixed(pal.base, BLACK, 0.10f), glow = mixed(pal.accent, WHITE, 0.45f);
  Parts p;
  buildPlatform(p, enamel, glow);
  buildArch(p, enamel, glow, !s.stage.empty());
  buildWings(p, pal, enamel);
  buildTower(p, -kTowerX);
  buildTower(p, kTowerX);
  for (const Mount& l : lamps()) {
    const Vector3 back = Vector3Subtract(l.at, Vector3Scale(l.dir, 0.13f)), face = Vector3Add(l.at, Vector3Scale(l.dir, 0.08f));
    p.solid.cylinder(back, face, 0.085f, 0.105f, 14, Color{34, 35, 40, 255}, true, metal::uv2(metal::kStone));
    p.solid.cylinder(l.at, {l.at.x, kTowerHeight + 0.03f, kTowerZ + 0.05f}, 0.014f, 0.014f, 6, kAluminium, false, metal::uv2(metal::kSatin));
    p.light.cylinder(Vector3Add(face, Vector3Scale(l.dir, 0.001f)), Vector3Add(face, Vector3Scale(l.dir, 0.006f)), 0.085f, 0.083f, 14, mixed(pal.accent, WHITE, 0.8f), true,
                     {1.0f, 0.0f});
  }
  for (const Mount& c : cannons()) {
    p.solid.cylinder(Vector3Add(c.at, {0, 0.02f, 0}), Vector3Add(c.at, Vector3Add({0, 0.02f, 0}, Vector3Scale(c.dir, 0.42f))), 0.06f, 0.06f, 12, Color{40, 41, 46, 255}, true,
                     metal::uv2(metal::kSatin));
    p.solid.box(Vector3Add(c.at, {0, 0.02f, 0}), Vector3{0.13f, 0.02f, 0.13f}, metal::kStoneColor, metal::uv2(metal::kStone));
  }
  triangles_ = p.floor.triangleCount() + p.solid.triangleCount() + p.light.triangleCount() + p.arch.triangleCount() + p.fronts.triangleCount() + p.crest.triangleCount();
  floor_ = p.floor.build(false);
  solid_ = p.solid.build(false);
  light_ = p.light.build(false);
  arch_ = p.arch.build(false);
  fronts_ = p.fronts.build(false);
  crest_ = p.crest.build(false);
  cast_ = p.cast.build(false);
  auto upload = [](Image img, bool repeat, bool anisotropic) {
    const Texture2D t = gfx::textureFromImage(img, true, repeat, anisotropic);
    UnloadImage(img);
    return t;
  };
  floorTex_ = upload(floorPrint(pal), false, true);
  archTex_ = upload(archPrint(s, pal, font, printWidth), false, true);
  frontTex_ = upload(frontPrint(s.title, pal, font), true, true);
  crestTex_ = upload(stage::emblem(s.trophy, pal, 512), false, true);
  shadeTex_ = upload(groundShade(), false, false);
  beamTex_ = upload(beamPicture(), false, false);
  beam_ = mixed(pal.accent, WHITE, 0.75f);
  material_ = LoadMaterialDefault();
  materialOk_ = true;
}

void PodiumModel::shutdown() {
  for (Mesh* m : {&floor_, &solid_, &light_, &arch_, &fronts_, &crest_, &cast_}) gfx::unloadMesh(*m);
  for (Texture2D* t : {&floorTex_, &archTex_, &frontTex_, &crestTex_, &shadeTex_, &beamTex_}) {
    if (t->id) UnloadTexture(*t);
    *t = Texture2D{};
  }
  if (materialOk_) {
    // (the default material's texture and shader are raylib's own)
    RL_FREE(material_.maps);
    material_ = Material{};
    materialOk_ = false;
  }
  triangles_ = 0;
}

void PodiumModel::draw(const ShaderLib& lib, const GroundShadows* shadows, float lamps) const {
  if (!ready()) return;
  // the shade round it on the grass
  rlDisableDepthMask();
  rlSetTexture(shadeTex_.id);
  rlBegin(RL_QUADS);
  rlColor4ub(0, 0, 0, 255);
  rlTexCoord2f(0.0f, 0.0f);
  rlVertex3f(-kShadeX, 0.012f, kShadeZ0);
  rlTexCoord2f(0.0f, 1.0f);
  rlVertex3f(-kShadeX, 0.012f, kShadeZ1);
  rlTexCoord2f(1.0f, 1.0f);
  rlVertex3f(kShadeX, 0.012f, kShadeZ1);
  rlTexCoord2f(1.0f, 0.0f);
  rlVertex3f(kShadeX, 0.012f, kShadeZ0);
  rlEnd();
  rlSetTexture(0);
  rlDrawRenderBatchActive();
  rlEnableDepthMask();

  Material m = material_;
  const Texture2D white{rlGetTextureIdDefault(), 1, 1, 1, 7};
  const Matrix here = MatrixIdentity();
  m.maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
  // the floor
  const Shader& sh = lib.stage;
  m.shader = sh;
  m.maps[MATERIAL_MAP_DIFFUSE].texture = floorTex_;
  m.maps[MATERIAL_MAP_SPECULAR].texture = shadows ? shadows->texture() : white;
  gfx::setFloat(sh, lib.stageU.shadowOn, shadows ? 1.0f : 0.0f);
  gfx::setFloat(sh, lib.stageU.lamps, lamps);
  if (shadows) {
    gfx::setMatrix(sh, lib.stageU.shadowVP, shadows->viewProj());
    gfx::setVec4(sh, lib.stageU.shadowWeights, shadows->weights());
    for (int i = 0; i < 4; ++i) gfx::setVec4(sh, lib.stageU.light[i], shadows->light(i));
  }
  DrawMesh(floor_, m, here);
  m.maps[MATERIAL_MAP_SPECULAR].texture = Texture2D{};
  // the solid parts
  m.shader = lib.metal;
  m.maps[MATERIAL_MAP_DIFFUSE].texture = white;
  DrawMesh(solid_, m, here);
  // the lit ones and what is printed
  m.shader = lib.lit;
  DrawMesh(light_, m, here);
  gfx::setFloat(lib.lit, lib.litU.spec, 0.25f);
  m.maps[MATERIAL_MAP_DIFFUSE].texture = archTex_;
  DrawMesh(arch_, m, here);
  m.maps[MATERIAL_MAP_DIFFUSE].texture = frontTex_;
  DrawMesh(fronts_, m, here);
  m.maps[MATERIAL_MAP_DIFFUSE].texture = crestTex_;
  DrawMesh(crest_, m, here);
  gfx::setFloat(lib.lit, lib.litU.spec, 0.0f);
}

void PodiumModel::drawShadow(const ShaderLib& lib, const Matrix& flatten) const {
  if (!ready()) return;
  Material m = material_;
  m.shader = lib.flat;
  m.maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
  DrawMesh(cast_, m, flatten);
}

void PodiumModel::drawBeams(const Camera3D& cam, float lamps) const {
  if (!ready() || lamps <= 0.01f) return;
  constexpr float kLong = 5.6f, kNear = 0.10f, kFar = 0.95f;
  constexpr int kPieces = 6;  // (a trapezoid's texture bends: short ones hide it)
  rlDrawRenderBatchActive();
  rlDisableDepthMask();
  rlDisableBackfaceCulling();
  rlSetBlendMode(RL_BLEND_ADDITIVE);
  rlSetTexture(beamTex_.id);
  rlBegin(RL_QUADS);
  rlColor4ub(beam_.r, beam_.g, beam_.b, static_cast<unsigned char>(52.0f * std::clamp(lamps, 0.0f, 1.0f)));
  for (const Mount& l : PodiumModel::lamps()) {
    const Vector3 at = Vector3Add(l.at, Vector3Scale(l.dir, 0.09f));
    // across the beam as the camera sees it
    const Vector3 side = Vector3Normalize(Vector3CrossProduct(l.dir, Vector3Subtract(cam.position, at)));
    auto corner = [&](float t, float s, float u) {
      const float w = kNear + (kFar - kNear) * t;
      const Vector3 q = Vector3Add(Vector3Add(at, Vector3Scale(l.dir, kLong * t)), Vector3Scale(side, s * w));
      rlTexCoord2f(u, t);
      rlVertex3f(q.x, q.y, q.z);
    };
    for (int i = 0; i < kPieces; ++i) {
      const float a = static_cast<float>(i) / kPieces, b = static_cast<float>(i + 1) / kPieces;
      corner(a, -1.0f, 0.0f);
      corner(b, -1.0f, 0.0f);
      corner(b, 1.0f, 1.0f);
      corner(a, 1.0f, 1.0f);
    }
  }
  rlEnd();
  rlSetTexture(0);
  rlSetBlendMode(RL_BLEND_ALPHA);
  rlDrawRenderBatchActive();
  rlEnableBackfaceCulling();
  rlEnableDepthMask();
}

}  // namespace rsf::render
