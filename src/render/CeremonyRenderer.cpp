#include "render/CeremonyRenderer.hpp"

#include <algorithm>
#include <cmath>

#include "core/Utf8.hpp"
#include "raymath.h"
#include "render/Gfx.hpp"
#include "render/MetalParts.hpp"
#include "render/PlayerModel.hpp"
#include "render/SceneText.hpp"
#include "render/StadiumModel.hpp"
#include "rlgl.h"

namespace rsf::render {

namespace podium {

float floorAt(Vector2 p) {
  const float ax = std::fabs(p.x);
  if (ax <= kHalfLength && p.y <= kFront && p.y >= kBack) {
    // (up on to the riser over the length of a foot)
    const float in = ax <= kRiserHalf ? std::clamp((kBack + kRiserDepth + 0.07f - p.y) / 0.14f, 0.0f, 1.0f) : 0.0f;
    return kHeight + kRiser * in;
  }
  if (ax <= kHalfLength && p.y > kFront && p.y <= kFront + kApron) return kApronHeight;
  // the steps at both ends, at the front (where the procession goes up and
  // comes down): a slope under the feet from one tread to the next
  if (ax > kHalfLength && ax < kHalfLength + kSteps && p.y <= kFront && p.y >= kFront - kStepWidth)
    return kHeight * (1.0f - (ax - kHalfLength) / kSteps);
  return 0.0f;
}

}  // namespace podium

namespace {

using gfx::MeshBuilder;

constexpr Vector3 kWind{0.35f, 0.0f, 0.12f};
constexpr float kHeldUp = 1.05f;  // a flare or a smoke pot held up, over the spot (the chest of a fan standing)
constexpr Color kGoldPaper{214, 176, 64, 255};
constexpr Color kSilverPaper{214, 218, 226, 255};

float rnd(uint32_t& s) {
  s = gfx::hash32(s + 0x9E3779B9u);
  return static_cast<float>(s & 0xFFFFFFu) / 16777216.0f;
}
float range(uint32_t& s, float a, float b) { return a + (b - a) * rnd(s); }

Color scaled(Color c, float k) {
  auto ch = [&](unsigned char v) { return static_cast<unsigned char>(std::clamp(v * k, 0.0f, 255.0f)); };
  return Color{ch(c.r), ch(c.g), ch(c.b), c.a};
}
Color mixc(Color a, Color b, float t) {
  auto ch = [&](unsigned char x, unsigned char y) { return static_cast<unsigned char>(x + (y - x) * std::clamp(t, 0.0f, 1.0f)); };
  return Color{ch(a.r, b.r), ch(a.g, b.g), ch(a.b, b.b), 255};
}

// Two unit vectors at right angles to `a` (and to each other).
void basis(Vector3 a, Vector3& p1, Vector3& p2) {
  Vector3 helper = std::fabs(a.y) < 0.9f ? Vector3{0, 1, 0} : Vector3{1, 0, 0};
  p1 = Vector3Normalize(Vector3CrossProduct(a, helper));
  p2 = Vector3CrossProduct(a, p1);
}

Image softDot(int size) {
  Image img = GenImageColor(size, size, BLANK);
  auto* px = static_cast<Color*>(img.data);
  const float c = size * 0.5f;
  for (int y = 0; y < size; ++y)
    for (int x = 0; x < size; ++x) {
      float d = std::sqrt((x + 0.5f - c) * (x + 0.5f - c) + (y + 0.5f - c) * (y + 0.5f - c)) / c;
      float a = std::clamp(1.0f - d, 0.0f, 1.0f);
      a = a * a * (0.6f + 0.4f * a);
      px[y * size + x] = Color{255, 255, 255, static_cast<unsigned char>(a * 255)};
    }
  return img;
}

// A glint on metal: a bright point with four thin rays.
Image starGlint(int size) {
  Image img = GenImageColor(size, size, BLANK);
  auto* px = static_cast<Color*>(img.data);
  const float c = size * 0.5f;
  for (int y = 0; y < size; ++y)
    for (int x = 0; x < size; ++x) {
      const float u = std::fabs(x + 0.5f - c) / c, v = std::fabs(y + 0.5f - c) / c, r = std::sqrt(u * u + v * v);
      auto ray = [](float along, float across) { return std::pow(std::max(0.0f, 1.0f - along), 2.2f) * std::exp(-across * across * 900.0f); };
      const float a = std::max(ray(u, v), ray(v, u)) + std::exp(-r * r * 60.0f);
      px[y * size + x] = Color{255, 255, 255, static_cast<unsigned char>(255.0f * std::clamp(a * std::clamp((1.0f - r) * 4.0f, 0.0f, 1.0f), 0.0f, 1.0f))};
    }
  return img;
}

// A puff of smoke: a round cloud with a ragged edge and some texture.
Image smokePuff(int size, uint32_t seed) {
  Image noise = gfx::noiseImage(size, seed, 4, 4);
  Image img = GenImageColor(size, size, BLANK);
  auto* px = static_cast<Color*>(img.data);
  const auto* nz = static_cast<const unsigned char*>(noise.data);
  const int bpp = noise.format == PIXELFORMAT_UNCOMPRESSED_GRAYSCALE ? 1 : 4;
  const float c = size * 0.5f;
  for (int y = 0; y < size; ++y)
    for (int x = 0; x < size; ++x) {
      float d = std::sqrt((x + 0.5f - c) * (x + 0.5f - c) + (y + 0.5f - c) * (y + 0.5f - c)) / c;
      float n = nz[(y * size + x) * bpp] / 255.0f;
      float a = std::clamp((1.0f - d) * 1.6f - 0.35f + 0.55f * (n - 0.5f), 0.0f, 1.0f);
      a = a * a;
      unsigned char g = static_cast<unsigned char>(205 + 50 * n);
      px[y * size + x] = Color{g, g, g, static_cast<unsigned char>(a * 255)};
    }
  UnloadImage(noise);
  return img;
}

// A square facing the camera.
void quadFacing(Vector3 c, float half, Vector3 right, Vector3 up, Color col) {
  const Vector3 r = Vector3Scale(right, half), u = Vector3Scale(up, half);
  rlColor4ub(col.r, col.g, col.b, col.a);
  rlTexCoord2f(0.0f, 0.0f);
  rlVertex3f(c.x - r.x + u.x, c.y - r.y + u.y, c.z - r.z + u.z);
  rlTexCoord2f(0.0f, 1.0f);
  rlVertex3f(c.x - r.x - u.x, c.y - r.y - u.y, c.z - r.z - u.z);
  rlTexCoord2f(1.0f, 1.0f);
  rlVertex3f(c.x + r.x - u.x, c.y + r.y - u.y, c.z + r.z - u.z);
  rlTexCoord2f(1.0f, 0.0f);
  rlVertex3f(c.x + r.x + u.x, c.y + r.y + u.y, c.z + r.z + u.z);
}

// A flat piece (confetti, paper): c +- a +- b.
void piece(Vector3 c, Vector3 a, Vector3 b, Color col) {
  rlColor4ub(col.r, col.g, col.b, col.a);
  rlVertex3f(c.x - a.x - b.x, c.y - a.y - b.y, c.z - a.z - b.z);
  rlVertex3f(c.x - a.x + b.x, c.y - a.y + b.y, c.z - a.z + b.z);
  rlVertex3f(c.x + a.x + b.x, c.y + a.y + b.y, c.z + a.z + b.z);
  rlVertex3f(c.x + a.x - b.x, c.y + a.y - b.y, c.z + a.z - b.z);
}

// Room in the batch for `quads` more (drawn in chunks).
constexpr int kChunk = 1500;

struct Puff {
  Vector3 at;
  float half;
  Color col;
  float dist;
};

}  // namespace

// ---------------------------------------------------------------------------
// Building
// ---------------------------------------------------------------------------

void CeremonyRenderer::init(const CeremonySetup& setup, const SceneFont& font, const StadiumModel& stadium, Quality q, uint32_t seed) {
  shutdown();
  if (!setup.on) return;
  setup_ = setup;
  material_ = LoadMaterialDefault();
  materialOk_ = true;
  trophy_.set(setup.trophy, setup.primary, setup.secondary);
  palette_ = ceremonyPalette(setup.primary, setup.secondary);
  buildPedestal(setup, font);
  podium_.init(setup, palette_, font, q >= Quality::High ? 4096 : 2048);
  buildMedal(setup);
  Image d = softDot(64);
  dotTex_ = gfx::textureFromImage(d, true, false, false);
  UnloadImage(d);
  Image st = starGlint(64);
  starTex_ = gfx::textureFromImage(st, true, false, false);
  UnloadImage(st);
  Image sm = smokePuff(128, seed ^ 0x5EEDu);
  smokeTex_ = gfx::textureFromImage(sm, true, false, false);
  UnloadImage(sm);
  // as much as the graphics level allows
  const int level = static_cast<int>(q);
  static const int kFlakes[kQualityCount] = {500, 1100, 2000, 3000, 4000};
  static const int kBursts[kQualityCount] = {8, 12, 16, 22, 28};
  static const int kScraps[kQualityCount] = {600, 1400, 2400, 3600, 4800};
  static const int kSpots[kQualityCount] = {6, 10, 14, 18, 24};
  static const int kPuffs[kQualityCount] = {6, 8, 10, 12, 14};
  makeFlakes(kFlakes[level], seed);
  makeBursts(kBursts[level], stadium, seed ^ 0xF17Eu);
  makeSpots(stadium, kSpots[level], seed ^ 0xF1A2u);
  makeScraps(kScraps[level], stadium, seed ^ 0x9A9Eu);
  smokePuffs_ = kPuffs[level];
  static const int kJetSparks[kQualityCount] = {18, 28, 42, 54, 66};
  jetSparks_ = kJetSparks[level];
  ready_ = true;
}

void CeremonyRenderer::shutdown() {
  for (Mesh* m : {&medal_, &pedestal_, &pedestalLight_, &pedestalPrint_, &dais_, &daisLight_, &gate_, &gateLight_})
    gfx::unloadMesh(*m);
  for (Texture2D* t : {&dotTex_, &smokeTex_, &starTex_, &printTex_, &contactTex_}) {
    if (t->id) UnloadTexture(*t);
    *t = Texture2D{};
  }
  if (materialOk_) {
    // (the default material's texture and shader are raylib's own)
    RL_FREE(material_.maps);
    material_ = Material{};
    materialOk_ = false;
  }
  podium_.shutdown();
  trophy_.shutdown();
  flakes_.clear();
  bursts_.clear();
  spots_.clear();
  scraps_.clear();
  pedestalTris_ = daisTris_ = gateTris_ = 0;
  ready_ = false;
}

// The pedestal of the trophy, the dais it stands on in the middle of the
// pitch and the contact shadows under them; the frame of the tunnel's mouth.
void CeremonyRenderer::buildPedestal(const CeremonySetup& s, const SceneFont& font) {
  MeshBuilder solid, light, print;
  stage::buildPedestal(solid, light, print, palette_);
  pedestalTris_ = solid.triangleCount() + light.triangleCount() + print.triangleCount();
  pedestal_ = solid.build(false);
  pedestalLight_ = light.build(false);
  pedestalPrint_ = print.build(false);
  Image img = stage::pedestalPrint(s.title, s.trophy, palette_, font);
  printTex_ = gfx::textureFromImage(img, true, false, true);
  UnloadImage(img);
  MeshBuilder dais, daisLight;
  stage::buildDais(dais, daisLight, palette_);
  daisTris_ = dais.triangleCount() + daisLight.triangleCount();
  dais_ = dais.build(false);
  daisLight_ = daisLight.build(false);
  MeshBuilder gate, gateLight;
  stage::buildGate(gate, gateLight, palette_);
  gateTris_ = gate.triangleCount() + gateLight.triangleCount();
  gate_ = gate.build(false);
  gateLight_ = gateLight.build(false);
  Image sh = stage::contactShadow(128, 0.72f);
  contactTex_ = gfx::textureFromImage(sh, true, false, false);
  UnloadImage(sh);
}

void CeremonyRenderer::buildMedal(const CeremonySetup& s) {
  // in its own frame: the disc in the XY plane facing +Z (out of the chest),
  // the ribbon lying on the shirt up to the sides of the neck and behind it
  MeshBuilder mb;
  const Vector2 gold = metal::uv2(metal::kPolished), satin = metal::uv2(metal::kSatin), cloth = metal::uv2(metal::kFabric);
  mb.cylinder({0, 0, 0.001f}, {0, 0, 0.0055f}, 0.034f, 0.034f, 32, metal::kGold, true, gold);
  metal::torus(mb, {0, 0, 0.0055f}, {0, 0, 1}, 0.0325f, 0.0018f, 32, 6, metal::kGold, metal::kPolished);
  mb.cylinder({0, 0, 0.0055f}, {0, 0, 0.0066f}, 0.0215f, 0.0205f, 32, scaled(metal::kGold, 0.93f), true, satin);
  mb.box(Vector3{0.0f, 0.036f, 0.0035f}, Vector3{0.010f, 0.004f, 0.0022f}, metal::kGold, gold);
  struct Knot {
    Vector3 at, out;  // for the ribbon on the figure's left; the way the cloth faces
  };
  // (the shirt's own surface from the chest up: render/PlayerModel, "Torso")
  static const Knot kRibbon[] = {{{0.004f, 0.036f, 0.0045f}, {0, 0, 1}},           {{0.021f, 0.080f, 0.0015f}, {0, 0.15f, 1}},
                                 {{0.036f, 0.125f, -0.0125f}, {0, 0.4f, 1}},        {{0.047f, 0.165f, -0.0290f}, {0.05f, 0.55f, 0.85f}},
                                 {{0.056f, 0.198f, -0.0500f}, {0.1f, 0.6f, 0.8f}},  {{0.064f, 0.224f, -0.0700f}, {0.2f, 0.9f, 0.6f}},
                                 {{0.074f, 0.236f, -0.0960f}, {0.35f, 1, 0.25f}},   {{0.073f, 0.237f, -0.1450f}, {0.4f, 1, -0.1f}},
                                 {{0.048f, 0.236f, -0.1920f}, {0.2f, 1, -0.6f}},    {{0.000f, 0.234f, -0.2030f}, {0, 0.8f, -0.8f}}};
  constexpr int kKnots = static_cast<int>(sizeof(kRibbon) / sizeof(kRibbon[0]));
  auto band = [&](float side, float half, float lift, Color col) {
    const uint16_t first = static_cast<uint16_t>(mb.vertexCount());
    for (int i = 0; i < kKnots; ++i) {
      auto mirror = [&](Vector3 v) { return Vector3{side * v.x, v.y, v.z}; };
      const Vector3 at = mirror(kRibbon[i].at), out = Vector3Normalize(mirror(kRibbon[i].out));
      const Vector3 along = Vector3Subtract(mirror(kRibbon[std::min(i + 1, kKnots - 1)].at), mirror(kRibbon[std::max(i - 1, 0)].at));
      const Vector3 across = Vector3Scale(Vector3Normalize(Vector3CrossProduct(along, out)), half);
      const Vector3 c = Vector3Add(at, Vector3Scale(out, lift));
      mb.vertex(Vector3Subtract(c, across), out, {0, 0}, col, cloth);
      mb.vertex(Vector3Add(c, across), out, {0, 0}, col, cloth);
    }
    for (int i = 0; i + 1 < kKnots; ++i) {
      const uint16_t a = static_cast<uint16_t>(first + i * 2);
      mb.quadIdx(a, static_cast<uint16_t>(a + 1), static_cast<uint16_t>(a + 3), static_cast<uint16_t>(a + 2));
    }
  };
  for (float side : {-1.0f, 1.0f}) {
    band(side, 0.0125f, 0.0f, s.primary);
    band(side, 0.0042f, 0.0009f, s.secondary);
  }
  medal_ = mb.build(false);
}

void CeremonyRenderer::makeFlakes(int n, uint32_t seed) {
  using namespace podium;
  const auto cannons = PodiumModel::cannons();
  constexpr int kCannons = static_cast<int>(cannons.size());
  flakes_.clear();
  flakes_.reserve(static_cast<size_t>(n));
  uint32_t s = seed * 2654435761u + 7u;
  for (int i = 0; i < n; ++i) {
    const PodiumModel::Mount& c = cannons[static_cast<size_t>(i % kCannons)];
    Flake f;
    f.o = Vector3Add(c.at, Vector3Scale(c.dir, 0.42f));  // out of its muzzle
    // a cone round the cannon's direction
    Vector3 p1, p2;
    basis(c.dir, p1, p2);
    const float ang = range(s, 0.0f, 2.0f * PI), spread = 0.42f * std::sqrt(rnd(s));
    Vector3 dir = Vector3Normalize(Vector3Add(c.dir, Vector3Add(Vector3Scale(p1, spread * std::cos(ang)), Vector3Scale(p2, spread * std::sin(ang)))));
    f.v0 = Vector3Scale(dir, range(s, 14.0f, 26.0f));
    f.tau = range(s, 0.26f, 0.46f);
    f.fall = range(s, 0.55f, 1.15f);
    f.delay = range(s, 0.0f, 0.3f) + ((i / kCannons) % 3 == 2 ? 0.8f : 0.0f);  // a second salvo
    f.swayA = range(s, 0.1f, 0.35f);
    f.swayW = range(s, 1.4f, 3.2f);
    f.swayPh = range(s, 0.0f, 6.28f);
    f.axis = Vector3Normalize({range(s, -1.0f, 1.0f), range(s, -0.4f, 0.4f), range(s, -1.0f, 1.0f)});
    basis(f.axis, f.p1, f.p2);
    f.spin = range(s, 4.0f, 10.0f) * (rnd(s) < 0.5f ? -1.0f : 1.0f);
    f.spinPh = range(s, 0.0f, 6.28f);
    f.restYaw = range(s, 0.0f, 3.14f);
    // (cut paper of a few centimetres: what a TV camera picks out as a cloud)
    f.w = range(s, 0.034f, 0.058f);
    f.h = range(s, 0.022f, 0.036f);
    const float r = rnd(s);
    f.color = static_cast<uint8_t>(r < 0.1f ? 3 : r < 0.16f ? 4 : (r < 0.55f ? 0 : r < 0.85f ? 1 : 2));
    flakes_.push_back(f);
    // where and when it comes to rest: after its highest point, the first
    // moment it is at the height of the floor under it (its sway included);
    // looked for closely from the height of the highest floor down, so that
    // it never slips past the edge of a step
    Flake& g = flakes_.back();
    const float apex = g.tau * std::log(std::max(1.0001f, (g.v0.y + g.fall) / g.fall));
    auto below = [&](float t) {
      const Vector3 p = flakePath(g, t);
      return p.y <= floorAt(Vector2{p.x, p.z}) + 0.004f;
    };
    constexpr float kTop = kHeight + kRiser + 0.01f;
    float lo = apex, hi = apex;
    while (hi < 60.0f && flakePath(g, hi).y > kTop) lo = hi, hi += 0.1f;
    hi = lo;
    while (hi < 60.0f && !below(hi)) lo = hi, hi += 0.02f;
    if (hi < 60.0f) {
      for (int it = 0; it < 12; ++it) {
        float mid = 0.5f * (lo + hi);
        (below(mid) ? hi : lo) = mid;
      }
      g.land = std::max(hi, apex);
      g.landAt = flakePath(g, g.land);
      g.landAt.y = floorAt(Vector2{g.landAt.x, g.landAt.z}) + 0.004f;
      g.rests = true;
    }
  }
}

Vector3 CeremonyRenderer::flakeAt(int i, float age, bool* landed) const {
  if (i < 0 || i >= static_cast<int>(flakes_.size())) return Vector3{};
  const Flake& f = flakes_[static_cast<size_t>(i)];
  float t = std::max(0.0f, age - f.delay);
  if (landed) *landed = f.rests && t >= f.land;
  if (f.rests && t >= f.land) return f.landAt;
  return flakePath(f, t);
}

// In flight, `t` seconds after it was fired: the launch slowed by the air
// towards a slow fall carried by the wind, fluttering from side to side.
Vector3 CeremonyRenderer::flakePath(const Flake& f, float t) {
  const Vector3 vT{kWind.x, -f.fall, kWind.z};
  const float k = f.tau * (1.0f - std::exp(-t / f.tau));
  Vector3 p{f.o.x + vT.x * t + (f.v0.x - vT.x) * k, f.o.y + vT.y * t + (f.v0.y - vT.y) * k, f.o.z + vT.z * t + (f.v0.z - vT.z) * k};
  // fluttering from side to side as it comes down
  const float sway = f.swayA * std::clamp(t - 0.4f, 0.0f, 1.0f);
  p.x += sway * std::sin(f.swayW * t + f.swayPh);
  p.z += 0.6f * sway * std::cos(0.7f * f.swayW * t + f.swayPh);
  return p;
}

void CeremonyRenderer::makeBursts(int n, const StadiumModel& stadium, uint32_t seed) {
  // above the roofs, all round the bowl
  const StandVolumes& vol = stadium.standVolumes();
  Vector3 lo{-80.0f, 0.0f, -60.0f}, hi{80.0f, 25.0f, 60.0f};
  bool any = false;
  for (int k = 0; k < kSectionCount; ++k) {
    if (!vol.present[static_cast<size_t>(k)]) continue;
    const BoundingBox& b = vol.box[static_cast<size_t>(k)];
    if (!any) lo = b.min, hi = b.max, any = true;
    lo = Vector3Min(lo, b.min);
    hi = Vector3Max(hi, b.max);
  }
  const float roof = std::max(18.0f, hi.y);
  const float rx = std::max(60.0f, 0.5f * (hi.x - lo.x)), rz = std::max(45.0f, 0.5f * (hi.z - lo.z));
  bursts_.clear();
  uint32_t s = seed * 747796405u + 11u;
  const float span = 14.0f;  // seconds the show lasts (the blimp's shot, then the lap)
  constexpr int kOpening = 5;  // the first ones in turn behind the podium, over the far stand
  for (int i = 0; i < n; ++i) {
    Burst b;
    const bool opening = i < kOpening;
    const float ang = opening ? -PI * 0.5f + (static_cast<float>(i) - 2.0f) * 0.3f : range(s, 0.0f, 2.0f * PI);
    b.from = {std::cos(ang) * rx * 0.92f, roof, std::sin(ang) * rz * 0.92f};
    b.at = {b.from.x * range(s, 0.8f, 1.0f), roof + range(s, 16.0f, 36.0f), b.from.z * range(s, 0.8f, 1.0f)};
    static const float kOpeningAt[kOpening] = {0.0f, 0.35f, 0.7f, 1.4f, 2.1f};
    b.t0 = opening ? kOpeningAt[i] : range(s, 1.0f, span);
    b.rise = range(s, 0.9f, 1.4f);
    b.sparks = static_cast<int>(range(s, 70.0f, 120.0f));
    b.speed = range(s, 13.0f, 20.0f);  // (a shell of 20 to 35 m)
    b.color = static_cast<uint8_t>(i % 5);
    b.seed = gfx::hash32(seed + static_cast<uint32_t>(i) * 977u);
    bursts_.push_back(b);
  }
}

void CeremonyRenderer::makeSpots(const StadiumModel& stadium, int perSide, uint32_t seed) {
  spots_.clear();
  const auto& seats = stadium.seats();
  for (int side = 0; side < 2; ++side) {
    std::vector<const Seat*> pick;
    for (const Seat& st : seats)
      if (st.zone == side && st.standing && st.tier == 0) pick.push_back(&st);
    if (pick.empty())
      for (const Seat& st : seats)
        if (st.zone == side && st.tier == 0) pick.push_back(&st);
    if (pick.empty()) continue;
    const int n = std::min(perSide, static_cast<int>(pick.size()));
    uint32_t s = seed + static_cast<uint32_t>(side) * 131u;
    for (int k = 0; k < n; ++k) {
      // spread along the block, a few rows up
      size_t idx = static_cast<size_t>((k + 0.5f + 0.4f * (rnd(s) - 0.5f)) / n * pick.size());
      idx = std::min(idx, pick.size() - 1);
      const Seat& st = *pick[idx];
      Spot sp;
      sp.at = Vector3Add(st.pos, Vector3{0.0f, 1.05f, 0.0f});
      sp.out = Vector3{std::sin(st.yaw), 0.0f, std::cos(st.yaw)};
      sp.side = side;
      sp.flare = k % 5 < 3;  // (three flares for two smoke pots)
      spots_.push_back(sp);
    }
  }
}

void CeremonyRenderer::makeScraps(int n, const StadiumModel& stadium, uint32_t seed) {
  scraps_.clear();
  const auto& seats = stadium.seats();
  // the lower tier, where the cameras of the walk-out see it, the organised
  // fans behind the goals throwing three times as much
  std::vector<const Seat*> low;
  for (const Seat& st : seats)
    if (st.tier == 0)
      for (int k = 0; k < (st.zone == 0 || st.zone == 1 ? 3 : 1); ++k) low.push_back(&st);
  if (low.empty()) return;
  uint32_t s = seed * 2891336453u + 5u;
  for (int i = 0; i < n; ++i) {
    const Seat& st = *low[static_cast<size_t>(rnd(s) * (low.size() - 1))];
    Scrap c;
    const Vector3 out{std::sin(st.yaw), 0.0f, std::cos(st.yaw)};
    // thrown up out of a raised hand, out over the rows in front
    c.o = Vector3Add(st.pos, Vector3{0.0f, 2.1f, 0.0f});
    c.v = Vector3Add(Vector3Scale(out, range(s, 3.5f, 7.0f)), Vector3{range(s, -0.8f, 0.8f), range(s, 3.5f, 6.5f), range(s, -0.8f, 0.8f)});
    c.period = range(s, 5.0f, 7.5f);
    c.phase = range(s, 0.0f, c.period);
    c.swayA = range(s, 0.08f, 0.25f);
    c.swayW = range(s, 1.5f, 3.0f);
    c.spin = range(s, 3.0f, 8.0f);
    c.axis = Vector3Normalize({range(s, -1.0f, 1.0f), range(s, -0.3f, 0.3f), range(s, -1.0f, 1.0f)});
    basis(c.axis, c.p1, c.p2);
    c.side = st.zone == 1 ? 1 : 0;
    const float r = rnd(s);
    c.color = static_cast<uint8_t>(r < 0.55f ? 4 : (r < 0.8f ? 0 : 1));
    scraps_.push_back(c);
  }
}

// ---------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------

void CeremonyRenderer::prepare(const CeremonyFrame& f) {
  if (!ready_) return;
  switch (f.ribbons) {
    case CeremonyFrame::Ribbons::Finalists: trophy_.setRibbons(f.fans); break;
    case CeremonyFrame::Ribbons::Champions: trophy_.setRibbons({f.colors[0], f.colors[1], f.colors[0], f.colors[1]}); break;
    default: trophy_.setRibbons({setup_.primary, setup_.secondary, setup_.primary, setup_.secondary}); break;
  }
}

bool CeremonyRenderer::trophyPlace(const CeremonyFrame& f, const Pose* poses, const bool* drawn, int count, TrophyPlace* at) {
  *at = TrophyPlace{};
  const Vector3 onPlinth{f.plinthAt.x, f.plinthAt.y + podium::kPlinthHeight, f.plinthAt.z};
  const bool held = f.holder >= 0 && f.holder < count && drawn[f.holder] && (f.grab > 0.0f || !f.plinth);
  if (!held) {
    at->foot = onPlinth;
    return f.plinth;
  }
  // between his hands, turned the way he is, leaning about the line between
  // them
  const Pose& p = poses[f.holder];
  const float yaw = std::atan2(p.model.m8, p.model.m10);
  const Vector3 fwd{std::sin(yaw), 0.0f, std::cos(yaw)};
  const Vector3 mid = Vector3Scale(Vector3Add(p.handL, p.handR), 0.5f);
  const float up = f.gripHeight * std::cos(f.tilt), back = f.gripHeight * std::sin(f.tilt);
  at->foot = {mid.x + fwd.x * back, mid.y - up, mid.z + fwd.z * back};
  at->yawDeg = yaw * RAD2DEG;
  at->tilt = f.tilt;
  if (f.grab < 1.0f && f.plinth) {
    // off the pedestal (his hands have it where it stands: next to nothing
    // to make up)
    const float k = std::clamp(f.grab, 0.0f, 1.0f), e = k * k * (3.0f - 2.0f * k);
    at->foot = Vector3Lerp(onPlinth, at->foot, e);
    at->yawDeg *= e;
    at->tilt *= e;
  }
  return true;
}

void CeremonyRenderer::drawPedestal(const ShaderLib& lib, const CeremonyFrame& f) const {
  // soft contact shadows: of the dais on the grass, of the pedestal on what
  // it stands on, of the trophy on the pedestal
  auto contact = [&](Vector3 c, float r, unsigned char alpha) {
    rlSetTexture(contactTex_.id);
    rlBegin(RL_QUADS);
    rlColor4ub(0, 0, 0, alpha);
    rlTexCoord2f(0.0f, 0.0f);
    rlVertex3f(c.x - r, c.y, c.z - r);
    rlTexCoord2f(0.0f, 1.0f);
    rlVertex3f(c.x - r, c.y, c.z + r);
    rlTexCoord2f(1.0f, 1.0f);
    rlVertex3f(c.x + r, c.y, c.z + r);
    rlTexCoord2f(1.0f, 0.0f);
    rlVertex3f(c.x + r, c.y, c.z - r);
    rlEnd();
    rlSetTexture(0);
  };
  const Vector3 foot = f.plinthAt;
  Material m = material_;
  const Texture2D white{rlGetTextureIdDefault(), 1, 1, 1, 7};
  m.maps[MATERIAL_MAP_DIFFUSE].texture = white;
  m.maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
  const Matrix at = MatrixTranslate(foot.x, foot.y, foot.z);
  if (f.dais) {
    const Matrix ground = MatrixTranslate(foot.x, foot.y - podium::kDaisHeight, foot.z);
    rlDisableDepthMask();
    contact(Vector3{foot.x, foot.y - podium::kDaisHeight + 0.012f, foot.z}, podium::kDaisRadius * 1.32f, 120);
    rlDrawRenderBatchActive();
    rlEnableDepthMask();
    m.shader = lib.metal;
    DrawMesh(dais_, m, ground);
    m.shader = lib.lit;
    DrawMesh(daisLight_, m, ground);
  }
  m.shader = lib.metal;
  DrawMesh(pedestal_, m, at);
  m.shader = lib.lit;
  DrawMesh(pedestalLight_, m, at);
  m.maps[MATERIAL_MAP_DIFFUSE].texture = printTex_;
  gfx::setFloat(lib.lit, lib.litU.spec, 0.35f);
  DrawMesh(pedestalPrint_, m, at);
  gfx::setFloat(lib.lit, lib.litU.spec, 0.0f);
  rlDisableDepthMask();
  contact(Vector3{foot.x, foot.y + 0.004f, foot.z}, podium::kPlinthRadius * 1.4f, 110);
  if (f.holder < 0 || f.grab <= 0.0f) contact(Vector3{foot.x, foot.y + podium::kPlinthHeight + 0.002f, foot.z}, 0.24f, 120);
  rlDrawRenderBatchActive();
  rlEnableDepthMask();
}

void CeremonyRenderer::drawOpaque(const ShaderLib& lib, const CeremonyFrame& f, const Pose* poses, const bool* drawn, int count,
                                  const GroundShadows* shadows, float lamps) const {
  if (!ready_ || !materialOk_) return;
  Material m = material_;
  m.shader = lib.lit;
  const Texture2D white{rlGetTextureIdDefault(), 1, 1, 1, 7};
  m.maps[MATERIAL_MAP_DIFFUSE].texture = white;
  m.maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
  gfx::setFloat(lib.lit, lib.litU.emitBoost, 1.15f);
  if (f.podium) podium_.draw(lib, shadows, lamps);
  if (f.podium || f.plinth) {
    DrawMesh(gateLight_, m, MatrixIdentity());
    m.shader = lib.metal;
    DrawMesh(gate_, m, MatrixIdentity());
    m.shader = lib.lit;
  }
  // the lights on the trophy in its own shot: brighter reflections, going
  // slowly round it (back as they were for whatever is drawn next)
  const float shine = std::clamp(f.shine, 0.0f, 1.0f), lit = 1.0f + 0.35f * shine;
  gfx::setVec3(lib.metal, lib.metalU.envTint, Vector3{lit, lit, lit});
  gfx::setFloat(lib.metal, lib.metalU.envSpin, f.shineTurn);
  if (f.plinth) drawPedestal(lib, f);
  TrophyPlace at;
  if (trophyPlace(f, poses, drawn, count, &at)) trophy_.draw(lib, at.foot, at.yawDeg, 1.0f, at.tilt);
  gfx::setVec3(lib.metal, lib.metalU.envTint, Vector3{1.0f, 1.0f, 1.0f});
  gfx::setFloat(lib.metal, lib.metalU.envSpin, 0.0f);
  // the medals, the gold catching the light (the maps of the copies of a
  // material are the same ones: the pedestal's print is still in them)
  m.shader = lib.metal;
  m.maps[MATERIAL_MAP_DIFFUSE].texture = white;
  for (int i = 0; i < count && i < kCeremonyCast; ++i) {
    if (!f.medal[static_cast<size_t>(i)] || !drawn[i]) continue;
    const Pose& p = poses[i];
    Vector3 fwd = p.chestFwd;
    Vector3 right = Vector3CrossProduct(Vector3{0, 1, 0}, fwd);
    if (Vector3Length(right) < 1e-3f) continue;
    right = Vector3Normalize(right);
    const Vector3 up = Vector3CrossProduct(fwd, right);
    const Vector3 c = Vector3Add(p.chest, Vector3Scale(fwd, 0.006f));
    Matrix xf{right.x, up.x, fwd.x, c.x, right.y, up.y, fwd.y, c.y, right.z, up.z, fwd.z, c.z, 0, 0, 0, 1};
    DrawMesh(medal_, m, xf);
  }
  gfx::setFloat(lib.lit, lib.litU.emitBoost, 1.0f);
}

void CeremonyRenderer::drawShadows(const ShaderLib& lib, const CeremonyFrame& f, const Pose* poses, const bool* drawn, int count,
                                   const Matrix& flatten) const {
  if (!ready_ || !materialOk_) return;
  if (f.podium) podium_.drawShadow(lib, flatten);
  if (f.plinth) {
    Material m = material_;
    m.shader = lib.flat;
    m.maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
    DrawMesh(pedestal_, m, MatrixMultiply(MatrixTranslate(f.plinthAt.x, f.plinthAt.y, f.plinthAt.z), flatten));
  }
  TrophyPlace at;
  if (trophyPlace(f, poses, drawn, count, &at)) trophy_.drawShadow(lib, at.foot, at.yawDeg, flatten, at.tilt);
}

size_t CeremonyRenderer::triangles(const CeremonyFrame& f) const {
  if (!ready_) return 0;
  size_t t = 0;
  if (f.podium) t += podium_.triangles();
  if (f.podium || f.plinth) t += gateTris_;
  if (f.plinth) t += pedestalTris_;
  if (f.plinth && f.dais) t += daisTris_;
  if (f.plinth || f.holder >= 0) t += static_cast<size_t>(trophy_.triangles());
  return t;
}

void CeremonyRenderer::drawFlakes(const Camera3D& cam, const CeremonyFrame& f) const {
  if (f.confettiAge < 0.0f || flakes_.empty()) return;
  const Color gold = kGoldPaper, silver = kSilverPaper;
  int drawnHere = 0;
  rlSetTexture(rlGetTextureIdDefault());
  for (size_t start = 0; start < flakes_.size(); start += kChunk) {
    rlCheckRenderBatchLimit(kChunk * 4);
    rlBegin(RL_QUADS);
    const size_t end = std::min(flakes_.size(), start + kChunk);
    for (size_t i = start; i < end; ++i) {
      const Flake& fl = flakes_[i];
      const float t = f.confettiAge - fl.delay;
      if (t < 0.0f) continue;
      Color base = fl.color < 3 ? f.colors[fl.color] : (fl.color == 3 ? gold : silver);
      bool rest = false;
      const Vector3 c = flakeAt(static_cast<int>(i), f.confettiAge, &rest);
      Vector3 a, b;
      float shade;
      Vector3 n;
      if (rest) {
        a = {std::cos(fl.restYaw) * fl.w, 0.0f, std::sin(fl.restYaw) * fl.w};
        b = {-std::sin(fl.restYaw) * fl.h, 0.0f, std::cos(fl.restYaw) * fl.h};
        n = {0, 1, 0};
        shade = 0.78f;
      } else {
        const float th = fl.spin * t + fl.spinPh;
        const Vector3 e1 = Vector3Add(Vector3Scale(fl.p1, std::cos(th)), Vector3Scale(fl.p2, std::sin(th)));
        a = Vector3Scale(fl.axis, fl.w);
        b = Vector3Scale(e1, fl.h);
        n = Vector3CrossProduct(fl.axis, e1);
        shade = 0.6f + 0.4f * std::fabs(n.y);
      }
      if (fl.color >= 3) {
        // metallic: a glint where it faces the camera
        const Vector3 v = Vector3Normalize(Vector3Subtract(cam.position, c));
        const float d = std::fabs(Vector3DotProduct(n, v));
        shade += 0.9f * std::pow(d, 10.0f);
      }
      piece(c, a, b, scaled(base, shade));
      ++drawnHere;
    }
    rlEnd();
  }
  rlSetTexture(0);
  particlesDrawn_ += drawnHere;
}

void CeremonyRenderer::drawScraps(const Camera3D& cam, const CeremonyFrame& f) const {
  if (f.paperAge < 0.0f || scraps_.empty()) return;
  (void)cam;
  constexpr float kRain = 14.0f;  // seconds the stands throw paper for
  const Color white{246, 246, 242, 255};
  int drawnHere = 0;
  rlSetTexture(rlGetTextureIdDefault());
  for (size_t start = 0; start < scraps_.size(); start += kChunk) {
    rlCheckRenderBatchLimit(kChunk * 4);
    rlBegin(RL_QUADS);
    const size_t end = std::min(scraps_.size(), start + kChunk);
    for (size_t i = start; i < end; ++i) {
      const Scrap& sc = scraps_[i];
      if (!f.bothEnds && sc.side != f.fansSide) continue;
      const float lt = std::fmod(f.paperAge + sc.phase, sc.period);
      if (f.paperAge - lt > kRain || f.paperAge < lt) continue;  // thrown after the rain, or before it began
      const float tau = 0.35f, fall = 0.55f;  // (paper flutters down slowly, over the heads for seconds)
      const float k = tau * (1.0f - std::exp(-lt / tau));
      Vector3 p{sc.o.x + sc.v.x * k, sc.o.y + sc.v.y * k - fall * lt, sc.o.z + sc.v.z * k};
      p.x += sc.swayA * std::sin(sc.swayW * lt + sc.phase);
      p.z += sc.swayA * 0.6f * std::cos(0.8f * sc.swayW * lt + sc.phase);
      if (p.y < 0.02f) continue;
      const float th = sc.spin * lt + sc.phase;
      const Vector3 e1 = Vector3Add(Vector3Scale(sc.p1, std::cos(th)), Vector3Scale(sc.p2, std::sin(th)));
      const Vector3 n = Vector3CrossProduct(sc.axis, e1);
      const Color base = sc.color == 4 ? white : f.bothEnds ? f.fans[static_cast<size_t>(2 * sc.side + sc.color)] : f.colors[sc.color];
      piece(p, Vector3Scale(sc.axis, 0.065f), Vector3Scale(e1, 0.045f), scaled(base, 0.62f + 0.38f * std::fabs(n.y)));
      ++drawnHere;
    }
    rlEnd();
  }
  rlSetTexture(0);
  particlesDrawn_ += drawnHere;
}

void CeremonyRenderer::drawSmoke(const Camera3D& cam, const CeremonyFrame& f, float time) const {
  if (f.flaresAge < 0.0f || spots_.empty()) return;
  const Vector3 fwd = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
  const Vector3 right = Vector3Normalize(Vector3CrossProduct(fwd, Vector3{0, 1, 0}));
  const Vector3 up = Vector3CrossProduct(right, fwd);
  constexpr float kLife = 6.5f, kEvery = 0.5f, kBurn = 32.0f;  // a puff's life, between puffs, how long they burn
  std::vector<Puff> puffs;
  puffs.reserve(spots_.size() * static_cast<size_t>(smokePuffs_));
  const float a = f.flaresAge;
  for (size_t k = 0; k < spots_.size(); ++k) {
    const Spot& sp = spots_[k];
    if (!f.bothEnds && sp.side != f.fansSide) continue;
    // a flare's thick smoke lit pink by it; a smoke pot in the club's colours
    const Color tint = sp.flare ? Color{248, 196, 196, 255} : f.bothEnds ? f.fans[static_cast<size_t>(2 * sp.side + (k / 5) % 2)] : f.colors[(k / 5) % 2];
    const int newest = static_cast<int>(std::floor(a / kEvery));
    for (int j = 0; j < smokePuffs_; ++j) {
      const int idx = newest - j;
      if (idx < 0) break;
      const float born = idx * kEvery;
      if (born > kBurn) continue;
      const float pa = (a - born) * (kLife / (smokePuffs_ * kEvery));  // (fewer puffs: each goes further)
      if (pa > kLife) continue;
      uint32_t s = gfx::hash32(static_cast<uint32_t>(k) * 7919u + static_cast<uint32_t>(idx) * 104729u);
      // from the hand that holds it up over the heads, rising and spreading
      Vector3 p = Vector3Add(sp.at, Vector3{0.0f, kHeldUp, 0.0f});
      p = Vector3Add(p, Vector3Scale(sp.out, 0.6f * pa));
      p = Vector3Add(p, Vector3{(rnd(s) - 0.5f) * 0.8f + kWind.x * 1.4f * pa, 0.2f + 0.85f * pa, (rnd(s) - 0.5f) * 0.8f + kWind.z * pa});
      const float half = 0.55f + 0.8f * pa;
      const float alpha = 0.85f * std::pow(1.0f - pa / kLife, 1.2f) * std::min(1.0f, pa * 2.5f);
      Color c = tint;
      c.a = static_cast<unsigned char>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f);
      puffs.push_back({p, half, c, Vector3Distance(p, cam.position)});
    }
  }
  std::sort(puffs.begin(), puffs.end(), [](const Puff& x, const Puff& y) { return x.dist > y.dist; });
  rlDrawRenderBatchActive();
  rlDisableDepthMask();
  rlSetTexture(smokeTex_.id);
  rlCheckRenderBatchLimit(static_cast<int>(puffs.size()) * 4 + 4);
  rlBegin(RL_QUADS);
  for (const Puff& p : puffs) quadFacing(p.at, p.half, right, up, p.col);
  rlEnd();
  rlSetTexture(0);
  rlDrawRenderBatchActive();
  // the flares: a hard red light with a glow round it, flickering
  rlSetBlendMode(RL_BLEND_ADDITIVE);
  rlSetTexture(dotTex_.id);
  rlBegin(RL_QUADS);
  int flares = 0;
  for (size_t k = 0; k < spots_.size(); ++k) {
    const Spot& sp = spots_[k];
    if (!sp.flare || (!f.bothEnds && sp.side != f.fansSide) || a > kBurn + 4.0f) continue;
    const float flick = 0.75f + 0.25f * std::sin(time * 23.0f + k * 1.7f) * std::sin(time * 9.0f + k);
    const float fade = std::min(1.0f, a * 3.0f) * std::clamp((kBurn + 4.0f - a) / 4.0f, 0.0f, 1.0f);
    // held up over the heads: the red light it throws on the fans round it,
    // its glow and the burning tip
    const Vector3 c = Vector3Add(sp.at, Vector3{0.0f, kHeldUp, 0.0f});
    quadFacing(c, 3.6f * flick, right, up, Color{255, 40, 25, static_cast<unsigned char>(75 * fade)});
    quadFacing(c, 1.4f * flick, right, up, Color{255, 55, 35, static_cast<unsigned char>(185 * fade)});
    quadFacing(c, 0.34f, right, up, Color{255, 236, 220, static_cast<unsigned char>(255 * fade * flick)});
    ++flares;
  }
  rlEnd();
  rlSetTexture(0);
  rlSetBlendMode(RL_BLEND_ALPHA);
  rlDrawRenderBatchActive();
  rlEnableDepthMask();
  particlesDrawn_ += static_cast<int>(puffs.size()) + flares;
}

void CeremonyRenderer::drawSparks(const Camera3D& cam, const CeremonyFrame& f, float time) const {
  const bool fireworks = f.fireworksAge >= 0.0f && !bursts_.empty();
  if (!fireworks && f.flash <= 0.0f) return;
  const Vector3 fwd = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
  const Vector3 right = Vector3Normalize(Vector3CrossProduct(fwd, Vector3{0, 1, 0}));
  const Vector3 up = Vector3CrossProduct(right, fwd);
  const Color palette[5] = {f.colors[0], f.colors[1], f.colors[2], Color{255, 214, 120, 255}, Color{255, 255, 255, 255}};
  rlDrawRenderBatchActive();
  rlDisableDepthMask();
  rlSetBlendMode(RL_BLEND_ADDITIVE);
  rlSetTexture(dotTex_.id);
  int drawnHere = 0;
  if (fireworks) {
    const float a = f.fireworksAge;
    for (const Burst& b : bursts_) {
      const float t = a - b.t0;
      if (t < 0.0f) continue;
      const Color col = mixc(palette[b.color], Color{255, 255, 255, 255}, 0.25f);
      rlCheckRenderBatchLimit((b.sparks * 3 + 8) * 4);
      rlBegin(RL_QUADS);
      if (t < b.rise) {
        // the rocket going up, a spark trailing a tail
        const float u = t / b.rise, e = 1.0f - (1.0f - u) * (1.0f - u);
        for (int k = 0; k < 4; ++k) {
          const float uk = std::max(0.0f, e - 0.05f * k);
          const Vector3 p = Vector3Lerp(b.from, b.at, uk);
          const float d = Vector3Distance(p, cam.position);
          quadFacing(p, std::max(0.25f, d * 0.004f) * (1.0f - 0.2f * k), right, up, Color{255, 220, 170, static_cast<unsigned char>(220 - 50 * k)});
        }
        ++drawnHere;
      } else {
        const float tb = t - b.rise;
        constexpr float kLife = 2.4f, kTau = 0.85f, kGrav = 3.2f;
        if (tb < kLife) {
          // the flash of the burst
          if (tb < 0.35f) {
            const float d = Vector3Distance(b.at, cam.position);
            Color fl = col;
            fl.a = static_cast<unsigned char>(200 * (1.0f - tb / 0.35f));
            quadFacing(b.at, std::max(5.0f, d * 0.05f), right, up, fl);
          }
          uint32_t s = b.seed;
          const float golden = PI * (3.0f - std::sqrt(5.0f));
          for (int j = 0; j < b.sparks; ++j) {
            // spread over a sphere (Fibonacci), a little ragged
            const float yy = 1.0f - 2.0f * (j + 0.5f) / b.sparks;
            const float rr = std::sqrt(std::max(0.0f, 1.0f - yy * yy));
            const float th = golden * j + range(s, -0.15f, 0.15f);
            const Vector3 dir{rr * std::cos(th), yy, rr * std::sin(th)};
            const float sp = b.speed * range(s, 0.85f, 1.1f);
            const float life = kLife * range(s, 0.7f, 1.0f);
            if (tb > life) continue;
            for (int k = 0; k < 3; ++k) {
              const float tk = std::max(0.0f, tb - 0.07f * k);
              const float reach = sp * kTau * (1.0f - std::exp(-tk / kTau));
              const Vector3 p{b.at.x + dir.x * reach, b.at.y + dir.y * reach - 0.5f * kGrav * tk * tk, b.at.z + dir.z * reach};
              const float fade = std::pow(1.0f - tb / life, 1.4f) * (1.0f - 0.3f * k);
              const float twinkle = 0.75f + 0.25f * std::sin(time * 31.0f + j * 2.3f);
              Color c = col;
              c.a = static_cast<unsigned char>(std::clamp(255.0f * fade * twinkle, 0.0f, 255.0f));
              const float d = Vector3Distance(p, cam.position);
              quadFacing(p, std::max(0.3f, d * 0.0042f) * (1.0f - 0.25f * k), right, up, c);
            }
            ++drawnHere;
          }
        }
      }
      rlEnd();
    }
  }
  if (f.flash > 0.0f) {
    // the photographers in front of the podium
    rlBegin(RL_QUADS);
    for (int k = 0; k < 10; ++k) {
      const uint32_t h = gfx::hash32(static_cast<uint32_t>(k) * 977u + static_cast<uint32_t>(time * 9.0f) * 131u);
      if ((h & 0xFF) < 180) continue;
      const Vector3 p{-5.4f + 1.2f * k, 1.45f + 0.3f * (k % 3), podium::kFront + 6.0f + 0.7f * (k % 2)};
      quadFacing(p, 0.5f, right, up, Color{255, 255, 255, static_cast<unsigned char>(255 * std::clamp(f.flash, 0.0f, 1.0f))});
      ++drawnHere;
    }
    rlEnd();
  }
  rlSetTexture(0);
  rlSetBlendMode(RL_BLEND_ALPHA);
  rlDrawRenderBatchActive();
  rlEnableDepthMask();
  particlesDrawn_ += drawnHere;
}

// The jets behind the arch as the trophy goes up: a fan of columns of fire
// and sparks, one in the competition's colour, the next one golden,
// white-hot where they leave the nozzle, going off from the middle outwards;
// and with each a column of smoke in the champions' colours, which hangs on
// after the sparks are out.
void CeremonyRenderer::drawJets(const Camera3D& cam, const CeremonyFrame& f) const {
  constexpr float kBurn = 3.6f, kSmokeLife = 3.4f, kStagger = 0.06f;
  const float age = f.jetsAge;
  if (age < 0.0f || age > kBurn + kSmokeLife + 0.4f) return;
  const Vector3 fwd = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
  const Vector3 right = Vector3Normalize(Vector3CrossProduct(fwd, Vector3{0, 1, 0}));
  const Vector3 up = Vector3CrossProduct(right, fwd);
  auto vivid = [](Color c) {
    const float top = static_cast<float>(std::max({c.r, c.g, c.b, static_cast<unsigned char>(1)}));
    return mixc(scaled(c, 255.0f / top), WHITE, 0.22f);  // (light: a dark colour burns as bright as any)
  };
  const Color burn[2] = {vivid(setup_.primary), Color{255, 206, 112, 255}};
  struct Jet {
    Vector3 from{}, dir{};
    float start = 0.0f;
  };
  std::array<Jet, podium::kJets> jets;
  for (int j = 0; j < podium::kJets; ++j) {
    const float u = 2.0f * static_cast<float>(j) / static_cast<float>(podium::kJets - 1) - 1.0f, lean = 0.52f * u;
    jets[static_cast<size_t>(j)] = {{podium::kJetsHalf * u, 0.18f, podium::kJetZ},
                                    Vector3Normalize({std::sin(lean), std::cos(lean), -0.06f}),
                                    kStagger * std::fabs(static_cast<float>(j - podium::kJets / 2))};
  }
  // the smoke, the farther puffs first
  std::vector<Puff> puffs;
  constexpr float kEvery = 0.26f;
  for (int j = 0; j < podium::kJets; ++j) {
    const Jet& jet = jets[static_cast<size_t>(j)];
    const Color tint = mixc(f.colors[static_cast<size_t>(j % 2)], Color{236, 238, 242, 255}, 0.35f);
    const int newest = static_cast<int>(std::floor((age - jet.start) / kEvery));
    for (int idx = std::max(0, newest - static_cast<int>(kSmokeLife / kEvery)); idx <= newest; ++idx) {
      const float born = jet.start + static_cast<float>(idx) * kEvery, a = age - born;
      if (born > kBurn || a < 0.0f || a > kSmokeLife) continue;
      uint32_t s = gfx::hash32(static_cast<uint32_t>(j) * 7919u + static_cast<uint32_t>(idx) * 15485863u + 11u);
      const float speed = range(s, 5.0f, 7.5f);
      Vector3 p = Vector3Add(jet.from, Vector3Scale(jet.dir, speed * 0.75f * (1.0f - std::exp(-a / 0.75f))));
      p = Vector3Add(p, Vector3{(rnd(s) - 0.5f) * (0.2f + 0.7f * a) + kWind.x * a, 0.45f * a, (rnd(s) - 0.5f) * (0.2f + 0.5f * a) - 0.25f * a});
      const float life = 1.0f - a / kSmokeLife;
      Color c = tint;
      c.a = static_cast<unsigned char>(255.0f * std::clamp(0.44f * std::pow(life, 1.3f) * std::min(1.0f, a * 5.0f), 0.0f, 1.0f));
      puffs.push_back({p, 0.32f + 0.85f * a, c, Vector3Distance(p, cam.position)});
    }
  }
  std::sort(puffs.begin(), puffs.end(), [](const Puff& x, const Puff& y) { return x.dist > y.dist; });
  rlDrawRenderBatchActive();
  rlDisableDepthMask();
  rlSetTexture(smokeTex_.id);
  rlCheckRenderBatchLimit(static_cast<int>(puffs.size()) * 4 + 4);
  rlBegin(RL_QUADS);
  for (const Puff& p : puffs) quadFacing(p.at, p.half, right, up, p.col);
  rlEnd();
  rlSetTexture(0);
  rlDrawRenderBatchActive();
  // the sparks: each one a streak as long as it goes in a twentieth of a
  // second, its place taken by another when it is out
  rlSetBlendMode(RL_BLEND_ADDITIVE);
  rlSetTexture(dotTex_.id);
  int drawnHere = static_cast<int>(puffs.size());
  auto streak = [&](Vector3 tail, Vector3 head, float half, Color col) {
    const Vector3 along = Vector3Subtract(head, tail);
    const float len = Vector3Length(along);
    if (len < 1e-4f) return;
    const Vector3 t = Vector3Scale(along, 1.0f / len);
    Vector3 side = Vector3CrossProduct(Vector3Subtract(head, cam.position), t);  // (its face to the camera)
    const float sl = Vector3Length(side);
    if (sl < 1e-5f) return;
    side = Vector3Scale(side, half / sl);
    const Vector3 a = Vector3Subtract(tail, Vector3Scale(t, half)), b = Vector3Add(head, Vector3Scale(t, half));
    rlColor4ub(col.r, col.g, col.b, col.a);
    rlTexCoord2f(0.0f, 0.0f);
    rlVertex3f(a.x - side.x, a.y - side.y, a.z - side.z);
    rlTexCoord2f(0.0f, 1.0f);
    rlVertex3f(a.x + side.x, a.y + side.y, a.z + side.z);
    rlTexCoord2f(1.0f, 1.0f);
    rlVertex3f(b.x + side.x, b.y + side.y, b.z + side.z);
    rlTexCoord2f(1.0f, 0.0f);
    rlVertex3f(b.x - side.x, b.y - side.y, b.z - side.z);
  };
  constexpr float kTau = 0.42f, kDrop = 4.2f;
  for (int j = 0; j < podium::kJets; ++j) {
    const Jet& jet = jets[static_cast<size_t>(j)];
    const Color col = burn[j % 2];
    Vector3 p1, p2;
    basis(jet.dir, p1, p2);
    rlCheckRenderBatchLimit((jetSparks_ + 2) * 4);
    rlBegin(RL_QUADS);
    // the fire: a glow at the nozzle and the column the sparks go up in
    const float on = std::clamp((age - jet.start) / 0.12f, 0.0f, 1.0f) * std::clamp((kBurn + 0.25f - age) / 0.5f, 0.0f, 1.0f);
    if (on > 0.0f && age >= jet.start) {
      const float flick = 0.85f + 0.15f * std::sin(age * 47.0f + 1.9f * static_cast<float>(j));
      auto lit = [&](Color c, float a) { return Color{c.r, c.g, c.b, static_cast<unsigned char>(a * on * flick)}; };
      quadFacing(Vector3Add(jet.from, Vector3Scale(jet.dir, 0.7f)), 1.5f, right, up, lit(col, 110.0f));
      auto along = [&](float t) { return Vector3Add(jet.from, Vector3Scale(jet.dir, t)); };
      const float tall = (0.55f + 0.45f * on) * (0.94f + 0.06f * std::sin(age * 23.0f + 2.7f * static_cast<float>(j)));
      streak(along(-0.8f), along(6.6f * tall), 0.62f, lit(col, 105.0f));
      streak(along(-0.8f), along(5.0f * tall), 0.26f, lit(mixc(col, Color{255, 248, 230, 255}, 0.6f), 190.0f));
    }
    for (int k = 0; k < jetSparks_; ++k) {
      uint32_t s = gfx::hash32(static_cast<uint32_t>(j) * 104729u + static_cast<uint32_t>(k) * 7919u + 3u);
      const float life = range(s, 0.65f, 1.15f), lag = rnd(s) * life;
      const float run = age - jet.start - lag;
      if (run < 0.0f) continue;
      const float turn = std::floor(run / life), a = run - turn * life;
      if (age - a > kBurn) continue;  // the jet was out when it would have left
      s = gfx::hash32(s + static_cast<uint32_t>(turn) * 2654435761u);
      const float cone = 0.17f * std::sqrt(rnd(s)), th = range(s, 0.0f, 2.0f * PI), speed = range(s, 14.0f, 22.0f);
      const Vector3 d = Vector3Normalize(Vector3Add(jet.dir, Vector3Add(Vector3Scale(p1, cone * std::cos(th)), Vector3Scale(p2, cone * std::sin(th)))));
      auto at = [&](float t) {
        const float reach = speed * kTau * (1.0f - std::exp(-t / kTau));
        return Vector3{jet.from.x + d.x * reach, std::max(0.05f, jet.from.y + d.y * reach - kDrop * t * t), jet.from.z + d.z * reach};
      };
      const Vector3 head = at(a), tail = at(std::max(0.0f, a - 0.055f));
      const float u = a / life;
      Color c = mixc(Color{255, 250, 236, 255}, col, std::clamp(u * 2.0f, 0.0f, 0.85f));
      c.a = static_cast<unsigned char>(255.0f * std::pow(1.0f - u, 0.8f));
      streak(tail, head, std::max(0.035f, 0.0052f * Vector3Distance(head, cam.position)), c);
      ++drawnHere;
    }
    rlEnd();
  }
  rlSetTexture(0);
  rlSetBlendMode(RL_BLEND_ALPHA);
  rlDrawRenderBatchActive();
  rlEnableDepthMask();
  particlesDrawn_ += drawnHere;
}

// The trophy in its own shot: a glint runs over the metal now and then,
// where the lights catch its rim, its bowl and its handles.
void CeremonyRenderer::drawGlints(const Camera3D& cam, const CeremonyFrame& f) const {
  if (f.shine <= 0.02f || !f.plinth || (f.holder >= 0 && f.grab > 0.0f)) return;
  const Vector3 foot{f.plinthAt.x, f.plinthAt.y + podium::kPlinthHeight, f.plinthAt.z};
  const float h = trophy_.height(), r = std::min(trophy_.radius(), 0.45f * h);
  // (share of its height, of its reach; what it shows most of the light on)
  static const float kAt[5][2] = {{0.94f, -0.30f}, {0.72f, -0.46f}, {0.86f, 0.62f}, {0.50f, 0.30f}, {0.20f, -0.22f}};
  const Vector3 fwd = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
  const Vector3 right = Vector3Normalize(Vector3CrossProduct(fwd, Vector3{0, 1, 0}));
  const Vector3 up = Vector3CrossProduct(right, fwd);
  rlDrawRenderBatchActive();
  rlDisableDepthMask();
  rlDisableDepthTest();
  rlSetBlendMode(RL_BLEND_ADDITIVE);
  rlSetTexture(starTex_.id);
  rlBegin(RL_QUADS);
  int n = 0;
  for (int k = 0; k < 5; ++k) {
    // each one for a third of a second, one after the other
    const float t = std::fmod(f.shineTurn * 3.1f + 0.2f * k, 1.0f);
    if (t > 0.3f) continue;
    const float a = std::sin(PI * t / 0.3f) * f.shine;
    const Vector3 c{foot.x + right.x * kAt[k][1] * r, foot.y + kAt[k][0] * h, foot.z + right.z * kAt[k][1] * r};
    quadFacing(c, (0.05f + 0.05f * a) * (h / 0.6f), right, up, Color{255, 246, 224, static_cast<unsigned char>(230.0f * a)});
    ++n;
  }
  rlEnd();
  rlSetTexture(0);
  rlSetBlendMode(RL_BLEND_ALPHA);
  rlDrawRenderBatchActive();
  rlEnableDepthTest();
  rlEnableDepthMask();
  particlesDrawn_ += n;
}

void CeremonyRenderer::drawEffects(const Camera3D& cam, const CeremonyFrame& f, float time, float lamps) const {
  particlesDrawn_ = 0;
  if (!ready_) return;
  if (f.podium) podium_.drawBeams(cam, lamps);
  rlDisableBackfaceCulling();
  drawFlakes(cam, f);
  drawScraps(cam, f);
  rlDrawRenderBatchActive();
  rlEnableBackfaceCulling();
  drawSmoke(cam, f, time);
  drawJets(cam, f);
  drawSparks(cam, f, time);
  drawGlints(cam, f);
}

}  // namespace rsf::render
