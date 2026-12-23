#include "render/TrophyModel.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "raymath.h"
#include "render/Gfx.hpp"
#include "render/MetalParts.hpp"
#include "rlgl.h"

namespace rsf::render {

namespace {

using gfx::MeshBuilder;
using namespace metal;

// A satin ribbon of two colours tied at `tie` on a handle (side +1 right, -1
// left): the knot with its two loops and the two tails hanging outwards,
// turned to the front with a soft twist (the ribbon reads from the front and
// from the side).
void ribbons(MeshBuilder& mb, Vector3 tie, float side, float length, Color primary, Color secondary) {
  for (int k = 0; k < 2; ++k) {
    std::vector<Vector3> path, across;
    const int samples = 18;
    const float len = length * (k == 0 ? 1.0f : 0.84f), z0 = k == 0 ? 0.016f : 0.004f;
    for (int i = 0; i <= samples; ++i) {
      const float t = static_cast<float>(i) / static_cast<float>(samples);
      // hanging with a little flare and a gentle wave
      const float x = tie.x + side * ((k == 0 ? -0.004f : 0.012f) + (k == 0 ? 0.020f : 0.058f) * t + 0.022f * t * t);
      path.push_back({x, tie.y - len * t, z0 + 0.012f * t + 0.010f * std::sin(t * 6.5f + k * 1.9f)});
      // edge on out of the knot, open to the front below it
      const float a = side * (1.15f * (1.0f - t) * (1.0f - t) + 0.45f * std::sin(t * 5.2f + k * 1.3f));
      across.push_back({std::cos(a), 0.0f, std::sin(a)});
    }
    strip(mb, path, across, 0.040f, k == 0 ? primary : secondary, kFabric);
  }
  // the loops of the bow, one each way
  for (int k = 0; k < 2; ++k) {
    const float out = k == 0 ? -1.0f : 1.0f;
    std::vector<Vector3> path;
    const int samples = 12;
    for (int i = 0; i <= samples; ++i) {
      const float a = static_cast<float>(i) / static_cast<float>(samples) * kTau;
      path.push_back({tie.x + out * 0.024f * (1.0f - std::cos(a)), tie.y + 0.015f * std::sin(a) + 0.007f * (1.0f - std::cos(a)), tie.z + 0.018f});
    }
    const uint16_t base = static_cast<uint16_t>(mb.vertexCount());
    for (size_t i = 0; i < path.size(); ++i) {
      const float a = static_cast<float>(i) / static_cast<float>(samples) * kTau;
      const Vector3 n{-out * std::cos(a), std::sin(a), 0.35f};
      for (int e = -1; e <= 1; e += 2)
        mb.vertex(Vector3Add(path[i], Vector3{0, 0, e * 0.014f}), Vector3Normalize(n), {0, 0}, k == 0 ? primary : secondary, uv2(kFabric));
    }
    for (int i = 0; i < samples; ++i) {
      const uint16_t q = static_cast<uint16_t>(base + i * 2);
      mb.triangle(q, static_cast<uint16_t>(q + 1), static_cast<uint16_t>(q + 3));
      mb.triangle(q, static_cast<uint16_t>(q + 3), static_cast<uint16_t>(q + 2));
    }
  }
  mb.ellipsoid({tie.x, tie.y, tie.z + 0.006f}, {0.016f, 0.017f, 0.026f}, 8, 12, primary, uv2(kFabric));
}

// The handles: a curve on the right side and its mirror; bosses at the joints.
void handles(MeshBuilder& mb, Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3, float radius, float boss, Color col, Finish f) {
  for (int s = 0; s < 2; ++s) {
    const float k = s == 0 ? 1.0f : -1.0f;
    auto m = [&](Vector3 p) { return Vector3{p.x * k, p.y, p.z}; };
    tube(mb, bezierPath(m(p0), m(p1), m(p2), m(p3), 32), radius, 14, col, f);
    mb.ellipsoid(m(p0), {boss, boss, boss}, 8, 12, col, uv2(f));
    mb.ellipsoid(m(p3), {boss, boss, boss}, 8, 12, col, uv2(f));
  }
}

// The base: a block of dark stone, a band in the competition's colour and
// metal trims.
void plinth(MeshBuilder& mb, float r0, float r1, float h, Color band, Color trim) {
  mb.cylinder({0, 0, 0}, {0, h, 0}, r0, r1, 56, kStoneColor, true, uv2(kStone));
  auto at = [&](float y) { return r0 + (r1 - r0) * (y / h); };
  const float b0 = h * 0.32f, b1 = h * 0.68f;
  mb.cylinder({0, b0, 0}, {0, b1, 0}, at(b0) + 0.0018f, at(b1) + 0.0018f, 56, band, false, uv2(kEnamel));
  lathe(mb, {{r0 + 0.001f, 0.0f}, {r0 + 0.0045f, 0.0045f}, {at(0.009f) + 0.001f, 0.009f}}, 56, trim, kPolished);
  lathe(mb, {{at(h - 0.01f) + 0.001f, h - 0.01f}, {at(h - 0.005f) + 0.0045f, h - 0.005f}, {r1 + 0.001f, h}}, 56, trim, kPolished);
}

// The handles of the two cups (their curve on the right side), where a
// ribbon is tied on it and how long it hangs.
constexpr Vector3 kClassicHandle[4] = {{0.169f, 0.452f, 0}, {0.30f, 0.49f, 0}, {0.31f, 0.33f, 0}, {0.134f, 0.330f, 0}};
constexpr Vector3 kTallHandle[4] = {{0.064f, 0.540f, 0}, {0.20f, 0.60f, 0}, {0.215f, 0.36f, 0}, {0.106f, 0.330f, 0}};

void buildClassicCup(MeshBuilder& mb, Color primary) {
  plinth(mb, 0.165f, 0.155f, 0.10f, primary, kSilver);
  lathe(mb,
        {{0.118f, 0.100f}, {0.118f, 0.108f}, {0.105f, 0.118f}, {0.075f, 0.128f}, {0.045f, 0.142f}, {0.030f, 0.160f}, {0.028f, 0.180f},
         {0.042f, 0.196f}, {0.046f, 0.204f}, {0.040f, 0.212f}, {0.027f, 0.226f}, {0.025f, 0.246f}, {0.034f, 0.262f}, {0.060f, 0.276f},
         {0.095f, 0.292f}, {0.125f, 0.315f}, {0.147f, 0.345f}, {0.160f, 0.380f}, {0.166f, 0.415f}, {0.170f, 0.445f}, {0.176f, 0.468f},
         {0.184f, 0.480f}},
        64, kSilver, kPolished);
  lathe(mb, {{0.184f, 0.480f}, {0.185f, 0.485f}, {0.180f, 0.489f}, {0.173f, 0.487f}, {0.170f, 0.483f}}, 64, kSilver, kPolished);
  lathe(mb,
        {{0.170f, 0.483f}, {0.163f, 0.460f}, {0.158f, 0.420f}, {0.150f, 0.380f}, {0.135f, 0.345f}, {0.112f, 0.318f}, {0.080f, 0.300f},
         {0.040f, 0.291f}, {0.0f, 0.288f}},
        64, kSilver, kSatin);
  const Vector3* h = kClassicHandle;
  handles(mb, h[0], h[1], h[2], h[3], 0.012f, 0.017f, kSilver, kPolished);
}

void buildTallCup(MeshBuilder& mb, Color primary) {
  plinth(mb, 0.125f, 0.118f, 0.075f, primary, kGold);
  lathe(mb,
        {{0.090f, 0.075f}, {0.090f, 0.082f}, {0.080f, 0.090f}, {0.058f, 0.100f}, {0.034f, 0.116f}, {0.022f, 0.140f}, {0.021f, 0.165f},
         {0.030f, 0.178f}, {0.036f, 0.186f}, {0.030f, 0.194f}, {0.021f, 0.206f}, {0.024f, 0.222f}, {0.045f, 0.240f}, {0.072f, 0.262f},
         {0.093f, 0.292f}, {0.107f, 0.330f}, {0.112f, 0.370f}, {0.108f, 0.410f}, {0.096f, 0.445f}, {0.078f, 0.475f}, {0.064f, 0.500f},
         {0.060f, 0.525f}, {0.064f, 0.545f}, {0.078f, 0.560f}, {0.086f, 0.568f}, {0.084f, 0.576f}, {0.070f, 0.582f}},
        64, kGold, kPolished);
  // the lid
  lathe(mb,
        {{0.070f, 0.582f}, {0.073f, 0.590f}, {0.066f, 0.602f}, {0.050f, 0.614f}, {0.030f, 0.622f}, {0.014f, 0.628f}, {0.010f, 0.640f},
         {0.0f, 0.642f}},
        64, kGold, kPolished);
  mb.ellipsoid({0, 0.662f, 0}, {0.022f, 0.022f, 0.022f}, 14, 24, kGold, uv2(kPolished));
  mb.ellipsoid({0, 0.690f, 0}, {0.008f, 0.014f, 0.008f}, 8, 12, kGold, uv2(kPolished));
  const Vector3* h = kTallHandle;
  handles(mb, h[0], h[1], h[2], h[3], 0.0085f, 0.013f, kGold, kPolished);
}

void buildArmillary(MeshBuilder& mb, Color primary, Color secondary) {
  lathe(mb, {{0.140f, 0.0f}, {0.140f, 0.050f}, {0.128f, 0.064f}, {0.100f, 0.072f}, {0.0f, 0.074f}}, 64, kStoneColor, kStone);
  mb.cylinder({0, 0.014f, 0}, {0, 0.038f, 0}, 0.1418f, 0.1418f, 64, primary, false, uv2(kEnamel));
  lathe(mb, {{0.141f, 0.0f}, {0.1445f, 0.0045f}, {0.141f, 0.009f}}, 64, kGold, kPolished);
  lathe(mb, {{0.141f, 0.041f}, {0.1445f, 0.0455f}, {0.141f, 0.050f}}, 64, kGold, kPolished);
  // the stand and the cradle of the globe
  lathe(mb,
        {{0.060f, 0.072f}, {0.056f, 0.088f}, {0.038f, 0.108f}, {0.030f, 0.200f}, {0.024f, 0.300f}, {0.020f, 0.345f}, {0.030f, 0.360f},
         {0.048f, 0.372f}, {0.058f, 0.386f}, {0.060f, 0.393f}},
        48, kGold, kSatin);
  // a knot of the secondary colour on the stand
  mb.cylinder({0, 0.205f, 0}, {0, 0.222f, 0}, 0.0315f, 0.0305f, 48, secondary, false, uv2(kEnamel));
  // the globe and its rings
  const Vector3 c{0, 0.48f, 0};
  mb.ellipsoid(c, {0.085f, 0.085f, 0.085f}, 28, 44, kSilver, uv2(kPolished));
  torus(mb, c, {std::sin(23.5f * DEG2RAD), std::cos(23.5f * DEG2RAD), 0}, 0.118f, 0.0068f, 72, 10, kGold, kPolished);
  torus(mb, c, {1, 0, 0}, 0.118f, 0.0068f, 72, 10, kGold, kPolished);
  torus(mb, c, {std::sin(60.0f * DEG2RAD), 0, std::cos(60.0f * DEG2RAD)}, 0.118f, 0.0068f, 72, 10, kGold, kPolished);
  // the finial
  mb.ellipsoid({0, 0.606f, 0}, {0.011f, 0.011f, 0.011f}, 10, 16, kGold, uv2(kPolished));
  mb.cylinder({0, 0.612f, 0}, {0, 0.645f, 0}, 0.0055f, 0.0008f, 12, kGold, false, uv2(kPolished));
}

void buildBody(MeshBuilder& mb, int model, Color primary, Color secondary) {
  switch (model) {
    case 1: buildTallCup(mb, primary); break;
    case 2: buildArmillary(mb, primary, secondary); break;
    default: buildClassicCup(mb, primary); break;
  }
}

// The ribbons of both handles: colours of the -x one, then of the +x one
// (the globe has no handles and no ribbons).
void buildRibbons(MeshBuilder& mb, int model, const std::array<Color, 4>& c) {
  if (model == 2) return;
  const Vector3* h = model == 1 ? kTallHandle : kClassicHandle;
  const Vector3 tie = bezier(h[0], h[1], h[2], h[3], model == 1 ? 0.28f : 0.2f);
  const float length = model == 1 ? 0.29f : 0.25f;
  ribbons(mb, {-tie.x, tie.y, 0.0f}, -1.0f, length, c[0], c[1]);
  ribbons(mb, {tie.x, tie.y, 0.0f}, 1.0f, length, c[2], c[3]);
}

bool same(Color a, Color b) { return a.r == b.r && a.g == b.g && a.b == b.b; }
Color solid(Color c) { return Color{c.r, c.g, c.b, 255}; }

}  // namespace

const char* trophyModelName(int model) {
  switch (model) {
    case 1: return "Copa alta";
    case 2: return "Esfera armilar";
    default: return "Taça clássica";
  }
}

const char* trophyModelDescription(int model) {
  switch (model) {
    case 1: return "Vaso dourado com tampa e alças longas, fitas nas cores da competição.";
    case 2: return "Globo prateado entre três anéis dourados, sobre um pedestal.";
    default: return "Taça prateada larga com duas alças e fitas nas cores da competição.";
  }
}

float TrophyModel::height() const { return handling(model_).height; }

TrophyHandling TrophyModel::handling(int model) {
  // (the handles by the middle of their curve; the base with the palms, 2.9
  // cm from the middle of a hand, against its sides; the classic cup kissed
  // on its rim, the vase on its belly, the globe on its rings)
  switch (model) {
    case 1: return {0.70f, {0.177f, 0.47f}, {0.151f, 0.04f}, {0.112f, 0.37f}, 0.03f};
    case 2: return {0.645f, {0.062f, 0.21f}, {0.172f, 0.03f}, {0.125f, 0.48f}, 0.0f};
    default: return {0.49f, {0.267f, 0.405f}, {0.189f, 0.05f}, {0.184f, 0.478f}, 0.2f};
  }
}

void TrophyModel::set(int model, Color primary, Color secondary) {
  model = std::clamp(model, 0, kTrophyModels - 1);
  if (ready() && model == model_ && same(primary, primary_) && same(secondary, secondary_)) return;
  if (mesh_.vaoId) UnloadMesh(mesh_);
  mesh_ = Mesh{};
  model_ = model;
  primary_ = primary;
  secondary_ = secondary;
  MeshBuilder mb;
  buildBody(mb, model, solid(primary), solid(secondary));
  bodyTriangles_ = static_cast<int>(mb.triangleCount());
  auto reach = [](const MeshBuilder& b) {
    float r = 0.0f;
    const std::vector<float>& pos = b.positions();
    for (size_t i = 0; i + 2 < pos.size(); i += 3) r = std::max(r, std::sqrt(pos[i] * pos[i] + pos[i + 2] * pos[i + 2]));
    return r;
  };
  radius_ = reach(mb);
  mesh_ = mb.build(false);
  if (!material_ok_) {
    material_ = LoadMaterialDefault();
    material_ok_ = true;
  }
  // its ribbons in the competition's colours
  if (ribbonMesh_.vaoId) UnloadMesh(ribbonMesh_);
  ribbonMesh_ = Mesh{};
  MeshBuilder rb;
  buildRibbons(rb, model, {});
  radius_ = std::max(radius_, reach(rb));
  setRibbons({primary, secondary, primary, secondary});
}

void TrophyModel::setRibbons(const std::array<Color, 4>& c) {
  if (!ready()) return;
  bool kept = ribbonMesh_.vaoId != 0;
  for (size_t i = 0; i < c.size(); ++i) kept = kept && same(c[i], ribbon_[i]);
  if (kept) return;
  if (ribbonMesh_.vaoId) UnloadMesh(ribbonMesh_);
  ribbonMesh_ = Mesh{};
  ribbon_ = c;
  MeshBuilder rb;
  buildRibbons(rb, model_, {solid(c[0]), solid(c[1]), solid(c[2]), solid(c[3])});
  triangles_ = bodyTriangles_ + static_cast<int>(rb.triangleCount());
  if (!rb.empty()) ribbonMesh_ = rb.build(false);
}

void TrophyModel::shutdown() {
  for (Mesh* m : {&mesh_, &ribbonMesh_}) {
    if (m->vaoId) UnloadMesh(*m);
    *m = Mesh{};
  }
  if (material_ok_) {
    // the default material's texture belongs to raylib: only the maps go
    MemFree(material_.maps);
    material_ = Material{};
    material_ok_ = false;
  }
  model_ = -1;
  triangles_ = bodyTriangles_ = 0;
}

void TrophyModel::draw(const ShaderLib& lib, Vector3 pos, float yawDeg, float scale, float tilt) const {
  if (!ready() || !material_ok_) return;
  Material m = material_;
  m.shader = lib.metal;
  m.maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
  const Matrix xf = place(pos, yawDeg, scale, tilt);
  rlDisableBackfaceCulling();
  DrawMesh(mesh_, m, xf);
  if (ribbonMesh_.vaoId) DrawMesh(ribbonMesh_, m, xf);
  rlEnableBackfaceCulling();
}

void TrophyModel::drawShadow(const ShaderLib& lib, Vector3 pos, float yawDeg, const Matrix& flatten, float tilt) const {
  if (!ready() || !material_ok_) return;
  Material m = material_;
  m.shader = lib.flat;
  m.maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
  const Matrix xf = MatrixMultiply(place(pos, yawDeg, 1.0f, tilt), flatten);
  DrawMesh(mesh_, m, xf);
  if (ribbonMesh_.vaoId) DrawMesh(ribbonMesh_, m, xf);
}

Matrix TrophyModel::place(Vector3 pos, float yawDeg, float scale, float tilt) {
  return MatrixMultiply(MatrixMultiply(MatrixScale(scale, scale, scale), MatrixMultiply(MatrixRotateX(-tilt), MatrixRotateY(yawDeg * DEG2RAD))),
                        MatrixTranslate(pos.x, pos.y, pos.z));
}

Image TrophyModel::silhouette(int model, int size, bool fromTheSide) {
  // the model's own triangles seen from the front (its handles at the sides)
  // or from one side (without them), drawn twice as large and reduced: soft
  // edges
  const size_t across = fromTheSide ? 2 : 0;
  model = std::clamp(model, 0, kTrophyModels - 1);
  size = std::clamp(size, 16, 1024);
  const int n = size * 2;
  Image img = GenImageColor(n, n, Color{255, 255, 255, 0});
  auto* px = static_cast<Color*>(img.data);
  MeshBuilder mb;
  buildBody(mb, model, WHITE, WHITE);
  const std::vector<float>& pos = mb.positions();
  const std::vector<uint16_t>& idx = mb.indices();
  float top = 0.0f, wide = 0.0f;
  for (size_t i = 0; i + 2 < pos.size(); i += 3) {
    top = std::max(top, pos[i + 1]);
    wide = std::max(wide, std::fabs(pos[i + across]));
  }
  const float k = 0.96f * static_cast<float>(n) / std::max(top, 2.0f * wide);
  auto at = [&](uint16_t v) {
    return Vector2{0.5f * n + pos[v * 3u + across] * k, 0.5f * n + (0.5f * top - pos[v * 3u + 1]) * k};
  };
  for (size_t t = 0; t + 2 < idx.size(); t += 3) {
    const Vector2 a = at(idx[t]), b = at(idx[t + 1]), c = at(idx[t + 2]);
    const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    if (std::fabs(area) < 1e-6f) continue;
    const int x0 = std::max(0, static_cast<int>(std::floor(std::min({a.x, b.x, c.x})))), x1 = std::min(n - 1, static_cast<int>(std::ceil(std::max({a.x, b.x, c.x}))));
    const int y0 = std::max(0, static_cast<int>(std::floor(std::min({a.y, b.y, c.y})))), y1 = std::min(n - 1, static_cast<int>(std::ceil(std::max({a.y, b.y, c.y}))));
    for (int y = y0; y <= y1; ++y)
      for (int x = x0; x <= x1; ++x) {
        const Vector2 p{x + 0.5f, y + 0.5f};
        const float u = ((b.x - p.x) * (c.y - p.y) - (b.y - p.y) * (c.x - p.x)) / area;
        const float v = ((c.x - p.x) * (a.y - p.y) - (c.y - p.y) * (a.x - p.x)) / area;
        constexpr float kEdge = -0.02f;  // (no hairlines between neighbours)
        if (u >= kEdge && v >= kEdge && 1.0f - u - v >= kEdge) px[y * n + x].a = 255;
      }
  }
  ImageResize(&img, size, size);
  return img;
}

}  // namespace rsf::render
