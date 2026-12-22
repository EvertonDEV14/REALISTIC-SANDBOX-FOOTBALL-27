#include "render/TrophyModel.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "raymath.h"
#include "render/Gfx.hpp"
#include "rlgl.h"

namespace rsf::render {

namespace {

using gfx::MeshBuilder;

// uv2 of the metal shader: (metalness, roughness)
struct Finish {
  float metal, rough;
};
constexpr Finish kPolished{1.0f, 0.07f};
constexpr Finish kSatin{1.0f, 0.26f};
constexpr Finish kStone{0.0f, 0.30f};
constexpr Finish kEnamel{0.0f, 0.16f};
constexpr Finish kFabric{0.0f, 0.62f};

constexpr Color kSilver{242, 240, 235, 255};
constexpr Color kGold{255, 198, 88, 255};
constexpr Color kStoneColor{30, 30, 35, 255};

constexpr float kTau = 6.28318530718f;

Vector2 uv2(Finish f) { return {f.metal, f.rough}; }

// A surface of revolution around the y axis from (radius, height) points.
// A profile going up faces outwards, one going down faces the axis (the
// inside of a cup). Smooth along the profile: a crease is a new call.
void lathe(MeshBuilder& mb, const std::vector<Vector2>& prof, int segs, Color col, Finish f) {
  const size_t n = prof.size();
  if (n < 2) return;
  std::vector<Vector2> nrm(n);
  for (size_t i = 0; i < n; ++i) {
    const Vector2 a = prof[i == 0 ? 0 : i - 1], b = prof[i + 1 < n ? i + 1 : n - 1];
    const Vector2 t{b.x - a.x, b.y - a.y};
    const float len = std::sqrt(t.x * t.x + t.y * t.y);
    nrm[i] = len < 1e-6f ? Vector2{1, 0} : Vector2{t.y / len, -t.x / len};
  }
  const uint16_t base = static_cast<uint16_t>(mb.vertexCount());
  for (size_t i = 0; i < n; ++i)
    for (int j = 0; j <= segs; ++j) {
      const float a = static_cast<float>(j) / static_cast<float>(segs) * kTau;
      const float c = std::cos(a), s = std::sin(a);
      mb.vertex({prof[i].x * c, prof[i].y, prof[i].x * s}, {nrm[i].x * c, nrm[i].y, nrm[i].x * s},
                {static_cast<float>(j) / static_cast<float>(segs), static_cast<float>(i) / static_cast<float>(n - 1)}, col, uv2(f));
    }
  const int row = segs + 1;
  for (size_t i = 0; i + 1 < n; ++i)
    for (int j = 0; j < segs; ++j) {
      const uint16_t a = static_cast<uint16_t>(base + i * row + j), b = static_cast<uint16_t>(base + (i + 1) * row + j);
      mb.triangle(a, b, static_cast<uint16_t>(b + 1));
      mb.triangle(a, static_cast<uint16_t>(b + 1), static_cast<uint16_t>(a + 1));
    }
}

Vector3 bezier(Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3, float t) {
  const float u = 1.0f - t;
  const float a = u * u * u, b = 3 * u * u * t, c = 3 * u * t * t, d = t * t * t;
  return {a * p0.x + b * p1.x + c * p2.x + d * p3.x, a * p0.y + b * p1.y + c * p2.y + d * p3.y, a * p0.z + b * p1.z + c * p2.z + d * p3.z};
}

std::vector<Vector3> bezierPath(Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3, int samples) {
  std::vector<Vector3> out;
  for (int i = 0; i <= samples; ++i) out.push_back(bezier(p0, p1, p2, p3, static_cast<float>(i) / static_cast<float>(samples)));
  return out;
}

std::vector<Vector3> tangents(const std::vector<Vector3>& path) {
  const size_t n = path.size();
  std::vector<Vector3> t(n);
  for (size_t i = 0; i < n; ++i) t[i] = Vector3Normalize(Vector3Subtract(path[std::min(i + 1, n - 1)], path[i == 0 ? 0 : i - 1]));
  return t;
}

// A round tube along a path (the handles), its frame carried along without twisting.
void tube(MeshBuilder& mb, const std::vector<Vector3>& path, float radius, int segs, Color col, Finish f) {
  const size_t n = path.size();
  if (n < 2) return;
  const std::vector<Vector3> t = tangents(path);
  Vector3 up = std::fabs(t[0].y) < 0.9f ? Vector3{0, 1, 0} : Vector3{1, 0, 0};
  Vector3 nrm = Vector3Normalize(Vector3Subtract(up, Vector3Scale(t[0], Vector3DotProduct(up, t[0]))));
  const uint16_t base = static_cast<uint16_t>(mb.vertexCount());
  for (size_t i = 0; i < n; ++i) {
    nrm = Vector3Normalize(Vector3Subtract(nrm, Vector3Scale(t[i], Vector3DotProduct(nrm, t[i]))));
    const Vector3 bin = Vector3CrossProduct(t[i], nrm);
    for (int j = 0; j <= segs; ++j) {
      const float a = static_cast<float>(j) / static_cast<float>(segs) * kTau;
      const Vector3 d = Vector3Add(Vector3Scale(nrm, std::cos(a)), Vector3Scale(bin, std::sin(a)));
      mb.vertex(Vector3Add(path[i], Vector3Scale(d, radius)), d, {static_cast<float>(j) / static_cast<float>(segs), 0}, col, uv2(f));
    }
  }
  const int row = segs + 1;
  for (size_t i = 0; i + 1 < n; ++i)
    for (int j = 0; j < segs; ++j) {
      const uint16_t a = static_cast<uint16_t>(base + i * row + j), b = static_cast<uint16_t>(base + (i + 1) * row + j);
      mb.triangle(a, static_cast<uint16_t>(b + 1), b);
      mb.triangle(a, static_cast<uint16_t>(a + 1), static_cast<uint16_t>(b + 1));
    }
}

// A ring (torus) around `axis` through `center`.
void torus(MeshBuilder& mb, Vector3 center, Vector3 axis, float ringR, float tubeR, int segU, int segV, Color col, Finish f) {
  axis = Vector3Normalize(axis);
  const Vector3 helper = std::fabs(axis.y) < 0.9f ? Vector3{0, 1, 0} : Vector3{1, 0, 0};
  const Vector3 e1 = Vector3Normalize(Vector3CrossProduct(axis, helper));
  const Vector3 e2 = Vector3CrossProduct(axis, e1);
  const uint16_t base = static_cast<uint16_t>(mb.vertexCount());
  for (int i = 0; i <= segU; ++i) {
    const float u = static_cast<float>(i) / static_cast<float>(segU) * kTau;
    const Vector3 d = Vector3Add(Vector3Scale(e1, std::cos(u)), Vector3Scale(e2, std::sin(u)));
    const Vector3 c = Vector3Add(center, Vector3Scale(d, ringR));
    for (int j = 0; j <= segV; ++j) {
      const float v = static_cast<float>(j) / static_cast<float>(segV) * kTau;
      const Vector3 nrm = Vector3Add(Vector3Scale(d, std::cos(v)), Vector3Scale(axis, std::sin(v)));
      mb.vertex(Vector3Add(c, Vector3Scale(nrm, tubeR)), nrm, {static_cast<float>(i) / static_cast<float>(segU), 0}, col, uv2(f));
    }
  }
  const int row = segV + 1;
  for (int i = 0; i < segU; ++i)
    for (int j = 0; j < segV; ++j) {
      const uint16_t a = static_cast<uint16_t>(base + i * row + j), b = static_cast<uint16_t>(base + (i + 1) * row + j);
      mb.triangle(a, b, static_cast<uint16_t>(b + 1));
      mb.triangle(a, static_cast<uint16_t>(b + 1), static_cast<uint16_t>(a + 1));
    }
}

// A flat strip along a path, `side` its width's direction (the ribbons).
void strip(MeshBuilder& mb, const std::vector<Vector3>& path, Vector3 side, float width, Color col, Finish f) {
  const size_t n = path.size();
  if (n < 2) return;
  const std::vector<Vector3> t = tangents(path);
  const uint16_t base = static_cast<uint16_t>(mb.vertexCount());
  for (size_t i = 0; i < n; ++i) {
    const Vector3 s = Vector3Normalize(Vector3Subtract(side, Vector3Scale(t[i], Vector3DotProduct(side, t[i]))));
    const Vector3 nrm = Vector3Normalize(Vector3CrossProduct(s, t[i]));
    // the end cut in a V
    const float tail = i + 1 == n ? width * 0.45f : 0.0f;
    mb.vertex(Vector3Add(path[i], Vector3Scale(s, -width * 0.5f)), nrm, {0, 0}, col, uv2(f));
    mb.vertex(Vector3Add(path[i], Vector3Scale(s, width * 0.5f)), nrm, {1, 0}, col, uv2(f));
    if (tail > 0) {
      // the middle of the last edge goes up: a swallow-tail
      const Vector3 mid = Vector3Subtract(path[i], Vector3Scale(t[i], tail));
      mb.vertex(mid, nrm, {0.5f, 0}, col, uv2(f));
    }
  }
  for (size_t i = 0; i + 1 < n; ++i) {
    const uint16_t a = static_cast<uint16_t>(base + i * 2);
    if (i + 2 == n) {
      // the last quad split around the notch
      const uint16_t l0 = a, r0 = static_cast<uint16_t>(a + 1), l1 = static_cast<uint16_t>(a + 2), r1 = static_cast<uint16_t>(a + 3),
                     m = static_cast<uint16_t>(a + 4);
      mb.triangle(l0, l1, m);
      mb.triangle(l0, m, r0);
      mb.triangle(r0, m, r1);
    } else {
      mb.triangle(a, static_cast<uint16_t>(a + 2), static_cast<uint16_t>(a + 3));
      mb.triangle(a, static_cast<uint16_t>(a + 3), static_cast<uint16_t>(a + 1));
    }
  }
}

// Two ribbons in the competition's colours tied at `tie`, hanging outwards
// (side +1 right, -1 left), and their knot.
void ribbons(MeshBuilder& mb, Vector3 tie, float side, float length, Color primary, Color secondary) {
  for (int k = 0; k < 2; ++k) {
    const float z = k == 0 ? 0.017f : -0.017f;
    std::vector<Vector3> path;
    const int samples = 14;
    for (int i = 0; i <= samples; ++i) {
      const float t = static_cast<float>(i) / static_cast<float>(samples);
      // hanging with a little flare and a gentle wave
      const float x = tie.x + side * (0.010f + 0.05f * t * t + (k == 0 ? 0.006f : -0.004f) * t);
      const float y = tie.y - length * t;
      const float zz = z * (1.0f + 0.8f * t) + 0.006f * std::sin(t * 7.0f + k * 1.7f);
      path.push_back({x, y, zz});
    }
    strip(mb, path, {0, 0, 1}, 0.030f, k == 0 ? primary : secondary, kFabric);
  }
  mb.ellipsoid(tie, {0.017f, 0.016f, 0.030f}, 8, 12, primary, uv2(kFabric));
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

void buildClassicCup(MeshBuilder& mb, Color primary, Color secondary) {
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
  const Vector3 p0{0.169f, 0.452f, 0}, p1{0.30f, 0.49f, 0}, p2{0.31f, 0.33f, 0}, p3{0.134f, 0.330f, 0};
  handles(mb, p0, p1, p2, p3, 0.012f, 0.017f, kSilver, kPolished);
  const Vector3 tie = bezier(p0, p1, p2, p3, 0.2f);
  ribbons(mb, {tie.x, tie.y, 0.0f}, 1.0f, 0.22f, primary, secondary);
  ribbons(mb, {-tie.x, tie.y, 0.0f}, -1.0f, 0.22f, primary, secondary);
}

void buildTallCup(MeshBuilder& mb, Color primary, Color secondary) {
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
  const Vector3 p0{0.064f, 0.540f, 0}, p1{0.20f, 0.60f, 0}, p2{0.215f, 0.36f, 0}, p3{0.106f, 0.330f, 0};
  handles(mb, p0, p1, p2, p3, 0.0085f, 0.013f, kGold, kPolished);
  const Vector3 tie = bezier(p0, p1, p2, p3, 0.28f);
  ribbons(mb, {tie.x, tie.y, 0.0f}, 1.0f, 0.26f, primary, secondary);
  ribbons(mb, {-tie.x, tie.y, 0.0f}, -1.0f, 0.26f, primary, secondary);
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

float TrophyModel::height() const {
  switch (model_) {
    case 1: return 0.70f;
    case 2: return 0.645f;
    default: return 0.49f;
  }
}

Vector2 TrophyModel::grip() const {
  // (the middle of each handle's curve; the stem under the globe's cradle)
  switch (model_) {
    case 1: return {0.177f, 0.47f};
    case 2: return {0.075f, 0.21f};
    default: return {0.267f, 0.405f};
  }
}

Vector2 TrophyModel::liftGrip() const {
  // (four fifths along each handle's curve, towards its foot on the body)
  switch (model_) {
    case 1: return {0.157f, 0.37f};
    case 2: return {0.075f, 0.21f};
    default: return {0.218f, 0.346f};
  }
}

void TrophyModel::set(int model, Color primary, Color secondary) {
  model = std::clamp(model, 0, kTrophyModels - 1);
  auto same = [](Color a, Color b) { return a.r == b.r && a.g == b.g && a.b == b.b; };
  if (ready() && model == model_ && same(primary, primary_) && same(secondary, secondary_)) return;
  if (mesh_.vaoId) UnloadMesh(mesh_);
  mesh_ = Mesh{};
  model_ = model;
  primary_ = primary;
  secondary_ = secondary;
  primary.a = secondary.a = 255;
  MeshBuilder mb;
  switch (model) {
    case 1: buildTallCup(mb, primary, secondary); break;
    case 2: buildArmillary(mb, primary, secondary); break;
    default: buildClassicCup(mb, primary, secondary); break;
  }
  triangles_ = static_cast<int>(mb.triangleCount());
  radius_ = 0.0f;
  const std::vector<float>& pos = mb.positions();
  for (size_t i = 0; i + 2 < pos.size(); i += 3) radius_ = std::max(radius_, std::sqrt(pos[i] * pos[i] + pos[i + 2] * pos[i + 2]));
  mesh_ = mb.build(false);
  if (!material_ok_) {
    material_ = LoadMaterialDefault();
    material_ok_ = true;
  }
}

void TrophyModel::shutdown() {
  if (mesh_.vaoId) UnloadMesh(mesh_);
  mesh_ = Mesh{};
  if (material_ok_) {
    // the default material's texture belongs to raylib: only the maps go
    MemFree(material_.maps);
    material_ = Material{};
    material_ok_ = false;
  }
  model_ = -1;
  triangles_ = 0;
}

void TrophyModel::draw(const ShaderLib& lib, Vector3 pos, float yawDeg, float scale) const {
  if (!ready() || !material_ok_) return;
  Material m = material_;
  m.shader = lib.metal;
  m.maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
  const Matrix xf = MatrixMultiply(MatrixMultiply(MatrixScale(scale, scale, scale), MatrixRotateY(yawDeg * DEG2RAD)),
                                   MatrixTranslate(pos.x, pos.y, pos.z));
  rlDisableBackfaceCulling();
  DrawMesh(mesh_, m, xf);
  rlEnableBackfaceCulling();
}

}  // namespace rsf::render
