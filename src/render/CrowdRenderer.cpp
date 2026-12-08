#include "render/CrowdRenderer.hpp"

#include <algorithm>
#include <cmath>

#include "core/Utf8.hpp"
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

// Box without the back (-Z) and bottom faces: spectators are only seen from the front and above.
void openBox(gfx::MeshBuilder& b, Vector3 lo, Vector3 hi) {
  Color w = WHITE;
  b.quad({lo.x, lo.y, hi.z}, {hi.x, lo.y, hi.z}, {hi.x, hi.y, hi.z}, {lo.x, hi.y, hi.z}, w);  // front +Z
  b.quad({lo.x, hi.y, hi.z}, {hi.x, hi.y, hi.z}, {hi.x, hi.y, lo.z}, {lo.x, hi.y, lo.z}, w);  // top
  b.quad({hi.x, lo.y, hi.z}, {hi.x, lo.y, lo.z}, {hi.x, hi.y, lo.z}, {hi.x, hi.y, hi.z}, w);  // +X
  b.quad({lo.x, lo.y, lo.z}, {lo.x, lo.y, hi.z}, {lo.x, hi.y, hi.z}, {lo.x, hi.y, lo.z}, w);  // -X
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

}  // namespace

bool CrowdRenderer::init(const StadiumModel& stadium, const CrowdSetup& setup, const SceneFont& font, const ShaderLib& lib,
                         std::string* warning) {
  shutdown();
  material_ = LoadMaterialDefault();
  instanced_ = !gfx::glslEs() && lib.crowd.id != 0 && lib.crowd.id != rlGetShaderIdDefault() && lib.crowdU.instA >= 0 &&
               lib.crowdU.instB >= 0 && lib.crowdU.instC >= 0;
  useDetailed_ = setup.detailed;
  locA_ = lib.crowdU.instA;
  locB_ = lib.crowdU.instB;
  locC_ = lib.crowdU.instC;

  // ---- spectators, grouped by section and tier ----
  Rng32 rng(setup.seed * 2654435761u + 17u);
  const auto& seats = stadium.seats();
  std::array<std::array<std::vector<Instance>, 2>, kSectionCount> groups;
  std::vector<std::pair<size_t, int>> flagCandidates;  // (seat index, side)
  for (size_t i = 0; i < seats.size(); ++i) {
    const Seat& s = seats[i];
    float occ = s.zone == 1 ? setup.awayFill : s.zone == 2 ? setup.fill * 0.92f : setup.fill;
    if (rng.uni() >= occ * setup.density) continue;
    const CrowdSide& side = s.zone == 1 ? setup.away : setup.home;
    bool clubFan = s.zone == 2 ? rng.uni() < 0.2f : rng.uni() < side.clubShare;
    Rgb shirt = shirtFor(side, clubFan, rng);
    Instance in{};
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
    in.scale = rng.uni() < 0.05f ? rng.range(0.74f, 0.84f) : rng.range(0.93f, 1.07f);
    in.standing = (s.standing || rng.uni() < 0.025f) ? 1.0f : 0.0f;
    bool holdsFlag = setup.flags && s.zone != 2 && rng.uni() < side.flags;
    if (holdsFlag) in.standing = 1.0f;
    int tierGroup = s.tier == 0 ? 0 : 1;
    auto& g = groups[std::min<size_t>(s.section, kSectionCount - 1)][static_cast<size_t>(tierGroup)];
    if (holdsFlag) flagCandidates.push_back({i, s.zone == 1 ? 1 : 0});
    g.push_back(in);
  }
  for (int s = 0; s < kSectionCount; ++s)
    for (int t = 0; t < 2; ++t) {
      auto& g = groups[static_cast<size_t>(s)][static_cast<size_t>(t)];
      ranges_[static_cast<size_t>(s)][static_cast<size_t>(t)] = {static_cast<uint32_t>(instances_.size()),
                                                                 static_cast<uint32_t>(g.size())};
      instances_.insert(instances_.end(), g.begin(), g.end());
    }

  if (instanced_) {
    buildMeshes();
    instVbo_ = rlLoadVertexBuffer(instances_.data(), static_cast<int>(instances_.size() * sizeof(Instance)), false);
    if (instVbo_ == 0) {
      instanced_ = false;
    } else {
      for (const Mesh* m : {&detailed_, &simple_}) {
        if (!m->vaoId) continue;
        rlEnableVertexArray(m->vaoId);
        rlEnableVertexBuffer(instVbo_);
        int locs[3] = {locA_, locB_, locC_};
        for (int k = 0; k < 3; ++k) {
          rlSetVertexAttribute(static_cast<unsigned>(locs[k]), 4, RL_FLOAT, false, sizeof(Instance), k * 16);
          rlEnableVertexAttribute(static_cast<unsigned>(locs[k]));
          rlSetVertexAttributeDivisor(static_cast<unsigned>(locs[k]), 1);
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
  gfx::unloadMesh(detailed_);
  gfx::unloadMesh(simple_);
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
  instances_.clear();
  flags_.clear();
  flagVerts_.clear();
  ranges_ = {};
  drawnTriangles_ = 0;
}

// Spectator meshes in local space: feet at y = 0, facing +Z. uv.x = part
// (0 legs, 1 torso, 2 head, 3 and 4 arms around the shoulder pivots at
// x = -/+0.21, y = 1.36), uv.y = 1 on hair.
void CrowdRenderer::buildMeshes() {
  {  // detailed figure
    gfx::MeshBuilder b;
    size_t f = b.vertexCount();
    for (int s = -1; s <= 1; s += 2) {
      b.cylinder({s * 0.09f, 0.86f, 0.0f}, {s * 0.1f, 0.07f, 0.03f}, 0.075f, 0.055f, 6, WHITE, false);
      b.box(Vector3{s * 0.1f, 0.04f, 0.06f}, Vector3{0.055f, 0.04f, 0.11f}, WHITE);
    }
    b.setUv(f, {0.0f, 0.0f});
    f = b.vertexCount();
    b.cylinder({0.0f, 0.84f, 0.0f}, {0.0f, 1.44f, 0.0f}, 0.17f, 0.2f, 8, WHITE, true);
    b.transform(f, MatrixScale(1.0f, 1.0f, 0.58f));
    b.setUv(f, {1.0f, 0.0f});
    f = b.vertexCount();
    b.cylinder({0.0f, 1.4f, 0.0f}, {0.0f, 1.52f, 0.0f}, 0.05f, 0.05f, 6, WHITE, false);
    b.ellipsoid({0.0f, 1.6f, 0.01f}, {0.085f, 0.108f, 0.095f}, 5, 8, WHITE, {0, 0}, -1.0f, 0.42f);
    b.setUv(f, {2.0f, 0.0f});
    f = b.vertexCount();
    b.ellipsoid({0.0f, 1.605f, 0.0f}, {0.09f, 0.112f, 0.1f}, 3, 8, WHITE, {0, 0}, 0.25f, 1.0f);
    b.setUv(f, {2.0f, 1.0f});
    for (int s = -1; s <= 1; s += 2) {
      f = b.vertexCount();
      b.cylinder({s * 0.21f, 1.38f, 0.0f}, {s * 0.22f, 1.06f, 0.01f}, 0.052f, 0.046f, 6, WHITE, false);
      b.cylinder({s * 0.22f, 1.04f, 0.01f}, {s * 0.23f, 0.8f, 0.03f}, 0.044f, 0.038f, 6, WHITE, true);
      b.setUv(f, {s < 0 ? 3.0f : 4.0f, 0.0f});
    }
    detailed_ = b.build(false);
  }
  {  // simple figure (open boxes)
    gfx::MeshBuilder b;
    size_t f = b.vertexCount();
    openBox(b, {-0.16f, 0.0f, -0.09f}, {0.16f, 0.86f, 0.1f});
    b.setUv(f, {0.0f, 0.0f});
    f = b.vertexCount();
    openBox(b, {-0.19f, 0.84f, -0.11f}, {0.19f, 1.43f, 0.11f});
    b.setUv(f, {1.0f, 0.0f});
    f = b.vertexCount();
    openBox(b, {-0.085f, 1.45f, -0.09f}, {0.085f, 1.68f, 0.1f});
    b.setUv(f, {2.0f, 0.0f});
    f = b.vertexCount();
    openBox(b, {-0.092f, 1.64f, -0.1f}, {0.092f, 1.74f, 0.06f});
    b.setUv(f, {2.0f, 1.0f});
    for (int s = -1; s <= 1; s += 2) {
      f = b.vertexCount();
      openBox(b, {s * 0.215f - 0.045f, 0.8f, -0.045f}, {s * 0.215f + 0.045f, 1.38f, 0.045f});
      b.setUv(f, {s < 0 ? 3.0f : 4.0f, 0.0f});
    }
    simple_ = b.build(false);
  }
}

// Static crowd for drivers without instancing: two coloured cards per spectator.
void CrowdRenderer::buildFallback(const ShaderLib&) {
  for (int s = 0; s < kSectionCount; ++s)
    for (int t = 0; t < 2; ++t) {
      const Range& r = ranges_[static_cast<size_t>(s)][static_cast<size_t>(t)];
      for (uint32_t k = 0; k < r.count; ++k) {
        const Instance& in = instances_[r.first + k];
        gfx::MeshBuilder& b = fallback_[static_cast<size_t>(s)].reserve(8);
        Vector3 fwd{std::sin(in.yaw), 0.0f, std::cos(in.yaw)};
        Vector3 right{fwd.z, 0.0f, -fwd.x};
        Vector3 base{in.px, in.py, in.pz};
        float sc = in.scale;
        float y0 = in.standing > 0.5f ? 0.0f : 0.4f;
        float top = (in.standing > 0.5f ? 1.43f : 1.03f) * sc;
        auto P = [&](float x, float y) { return Vector3Add(Vector3Add(base, Vector3Scale(right, x * sc)), {0.0f, y, 0.0f}); };
        Color shirt{static_cast<unsigned char>(in.r * 255), static_cast<unsigned char>(in.g * 255),
                    static_cast<unsigned char>(in.b * 255), 255};
        float sk = in.skin;
        Color skin{static_cast<unsigned char>(242 - 160 * sk), static_cast<unsigned char>(199 - 148 * sk),
                   static_cast<unsigned char>(163 - 130 * sk), 255};
        b.quad(P(-0.19f, y0 + 0.45f * sc), P(0.19f, y0 + 0.45f * sc), P(0.19f, top), P(-0.19f, top), shirt);
        float h0 = top + 0.03f * sc, h1 = h0 + 0.24f * sc;
        b.quad(P(-0.085f, h0), P(0.085f, h0), P(0.085f, h1), P(-0.085f, h1), skin);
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
  const int cw = 512, ch = 64;
  Image img = GenImageColor(cw, ch * static_cast<int>(placed.size()), BLANK);
  for (size_t k = 0; k < placed.size(); ++k) {
    const CrowdBanner& bn = placed[k].banner;
    int y = static_cast<int>(k) * ch;
    Color bg{bn.background.r, bn.background.g, bn.background.b, 255};
    Color fg{bn.color.r, bn.color.g, bn.color.b, 255};
    ImageDrawRectangle(&img, 0, y, cw, ch, bg);
    ImageDrawRectangle(&img, 0, y + 2, cw, 3, fg);
    ImageDrawRectangle(&img, 0, y + ch - 5, cw, 3, fg);
    font.drawFit(img, bn.text, {14.0f, y + 7.0f, cw - 28.0f, ch - 14.0f}, 50.0f, fg, 1.0f);
  }
  bannerTex_ = gfx::textureFromImage(img, true, false, true);
  UnloadImage(img);
  gfx::MeshBuilder b;
  float cells = static_cast<float>(placed.size());
  for (size_t k = 0; k < placed.size(); ++k) {
    const BannerSlot& s = *placed[k].slot;
    Vector3 c = Vector3Add(s.center, Vector3Scale(s.normal, 0.05f));
    Vector3 al = Vector3Scale(s.along, s.width * 0.5f), up{0.0f, s.height * 0.5f, 0.0f};
    float v0 = k / cells, v1 = (k + 1) / cells;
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
    float swing = std::sin(clock * f.rate + f.phase);
    float sway = std::cos(clock * f.rate + f.phase);
    // the pole tip sweeps side to side over the fan's head; the cloth trails behind
    Vector3 tip = Vector3Add(f.hand, Vector3Add(Vector3Scale(f.right, 0.55f * swing), Vector3Scale(f.forward, 0.15f)));
    Vector3 trail = Vector3Normalize(Vector3Add(Vector3Scale(f.right, -sway), Vector3Scale(f.forward, -0.25f + 0.15f * wind)));
    for (int j = 0; j < kFlagRows; ++j)
      for (int i = 0; i < kFlagCols; ++i) {
        float u = static_cast<float>(i) / (kFlagCols - 1);
        float vv = static_cast<float>(j) / (kFlagRows - 1);
        float ripple = std::sin(clock * 7.0f - u * 4.5f + f.phase) * 0.09f * u;
        Vector3 p = Vector3Add(tip, Vector3Scale(trail, u * kFlagLen));
        p = Vector3Add(p, Vector3Scale(f.forward, ripple));
        p.y -= vv * kFlagHeight + u * u * 0.12f;
        if (!show) p = f.hand;
        flagVerts_[v++] = p.x;
        flagVerts_[v++] = p.y;
        flagVerts_[v++] = p.z;
      }
  }
  UpdateMeshBuffer(flagMesh_, 0, flagVerts_.data(), static_cast<int>(v * sizeof(float)), 0);
}

void CrowdRenderer::draw(const ShaderLib& lib, const CrowdMood& mood, const std::array<bool, kSectionCount>& visible) const {
  drawnTriangles_ = 0;
  rlDrawRenderBatchActive();
  if (instanced_ && !instances_.empty()) {
    Matrix vp = MatrixMultiply(gfx::viewMatrix(), gfx::projectionMatrix());
    rlEnableShader(lib.crowd.id);
    gfx::setMatrix(lib.crowd, lib.crowdU.mvp, vp);
    gfx::setVec3(lib.crowd, lib.crowdU.excite, mood.excite);
    gfx::setVec3(lib.crowd, lib.crowdU.cheer, mood.cheer);
    gfx::setVec3(lib.crowd, lib.crowdU.dejected, mood.dejected);
    for (int lod = 0; lod < 2; ++lod) {
      const Mesh& mesh = lod == 0 ? detailed_ : simple_;
      if (!mesh.vaoId) continue;
      bool any = false;
      for (int s = 0; s < kSectionCount; ++s)
        for (int t = 0; t < 2; ++t) {
          if (!visible[static_cast<size_t>(s)]) continue;
          const Range& r = ranges_[static_cast<size_t>(s)][static_cast<size_t>(t)];
          if (r.count == 0) continue;
          int want = (useDetailed_ && t == 0) ? 0 : 1;
          if (want != lod) continue;
          if (!any) {
            rlEnableVertexArray(mesh.vaoId);
            rlEnableVertexBuffer(instVbo_);
            any = true;
          }
          int locs[3] = {locA_, locB_, locC_};
          for (int k = 0; k < 3; ++k)
            rlSetVertexAttribute(static_cast<unsigned>(locs[k]), 4, RL_FLOAT, false, sizeof(Instance),
                                 static_cast<int>(r.first * sizeof(Instance)) + k * 16);
          rlDrawVertexArrayElementsInstanced(0, mesh.triangleCount * 3, nullptr, static_cast<int>(r.count));
          drawnTriangles_ += static_cast<size_t>(mesh.triangleCount) * r.count;
        }
      if (any) {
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
