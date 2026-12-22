#include <algorithm>
#include <array>
#include <cmath>
#include <set>
#include <vector>

#include "TestFramework.hpp"
#include "raylib.h"
#include "raymath.h"
#include "render/CrowdRenderer.hpp"
#include "render/Quality.hpp"
#include "render/StadiumModel.hpp"

using namespace rsf;
using namespace rsf::render;

namespace {

int partOf(const gfx::MeshBuilder& b, size_t v) { return static_cast<int>(std::lround(b.vertexUv(v).x)); }
int styleOf(const gfx::MeshBuilder& b, size_t v) { return static_cast<int>(std::lround(b.vertexUv(v).y)); }
int matOf(const gfx::MeshBuilder& b, size_t v) { return b.vertexColor(v).r; }

// Four stands of 2 tiers x 20 rows x 60 seats: home, away, home (with a
// standing area in the first rows), neutral.
std::vector<Seat> testSeats() {
  std::vector<Seat> seats;
  for (int s = 0; s < 4; ++s)
    for (int t = 0; t < 2; ++t)
      for (int r = 0; r < 20; ++r)
        for (int c = 0; c < 60; ++c) {
          Seat seat{};
          seat.pos = {static_cast<float>(s) * 120.0f + static_cast<float>(c) * 0.55f, 1.0f + static_cast<float>(t * 20 + r) * 0.4f,
                      -40.0f - static_cast<float>(t * 20 + r) * 0.8f};
          seat.yaw = 0.0f;
          seat.section = static_cast<uint8_t>(s);
          seat.tier = static_cast<uint8_t>(t);
          seat.zone = static_cast<uint8_t>(s == 1 ? 1 : s == 3 ? 2 : 0);
          seat.standing = static_cast<uint8_t>(s == 2 && t == 0 && r < 4 ? 1 : 0);
          seats.push_back(seat);
        }
  return seats;
}

CrowdSetup testSetup() {
  CrowdSetup cs;
  cs.home.colorA = {200, 30, 40};
  cs.home.colorB = {20, 20, 20};
  cs.away.colorA = {30, 120, 60};
  cs.away.colorB = {255, 255, 255};
  cs.fill = 0.85f;
  cs.awayFill = 0.6f;
  cs.density = 1.0f;
  cs.seed = 3;
  return cs;
}

bool sameLook(const CrowdInstance& a, const CrowdInstance& b) {
  return a.r == b.r && a.g == b.g && a.b == b.b && a.skin == b.skin && a.hair == b.hair && a.hairTone == b.hairTone &&
         a.build == b.build && a.scale == b.scale && a.clothes == b.clothes;
}

}  // namespace

TEST_CASE("render: torcida em três níveis de malha, cada peça com material conhecido") {
  std::array<gfx::MeshBuilder, kCrowdLevels> lv;
  buildCrowdMeshes(lv);
  // fewer triangles at each level, within the budgets
  CHECK(lv[0].triangleCount() > lv[1].triangleCount());
  CHECK(lv[1].triangleCount() > lv[2].triangleCount() * 3);
  CHECK(lv[2].triangleCount() > 0);
  CHECK(lv[0].triangleCount() <= 1600);
  CHECK(lv[1].triangleCount() <= 520);
  CHECK(lv[2].triangleCount() <= 80);
  for (int level = 0; level < kCrowdLevels; ++level) {
    const gfx::MeshBuilder& b = lv[static_cast<size_t>(level)];
    std::set<int> parts, mats, hairStyles;
    bool known = true, inside = true, styleOk = true;
    const std::vector<float>& pos = b.positions();
    for (size_t v = 0; v < b.vertexCount(); ++v) {
      int part = partOf(b, v), mat = matOf(b, v), style = styleOf(b, v);
      if (part < 0 || part >= kCrowdPartCount || mat >= kCrowdMatCount) known = false;
      parts.insert(part);
      mats.insert(mat);
      if (part == kPartHair)
        hairStyles.insert(style);
      else if (style != 0)
        styleOk = false;
      float x = pos[v * 3], y = pos[v * 3 + 1], z = pos[v * 3 + 2];
      if (std::fabs(x) > 0.35f || y < -0.001f || y > 1.8f || std::fabs(z) > 0.3f) inside = false;
    }
    CHECK(known);
    CHECK(inside);   // a standing spectator about 1.75 m tall, feet at y = 0
    CHECK(styleOk);  // only hair pieces belong to a style
    for (int p : {kPartTorso, kPartHead, kPartUpperArmL, kPartUpperArmR, kPartForearmL, kPartForearmR, kPartThighL, kPartShinL,
                  kPartHair})
      CHECK(parts.count(p) == 1);
    if (level < 2) {
      // every piece of its own, the scarf, the shirt under an open jacket, and one
      // hair piece per style (the shaved head has none)
      for (int p = 0; p < kCrowdPartCount; ++p) CHECK(parts.count(p) == 1);
      CHECK(mats.count(kMatInner) == 1);
      CHECK(mats.count(kMatScarfA) == 1);
      CHECK(hairStyles == (std::set<int>{kCrowdHairShort, kCrowdHairMedium, kCrowdHairLong, kCrowdHairCap}));
    } else {
      CHECK(hairStyles == (std::set<int>{static_cast<int>(kCrowdAnyHair)}));
    }
    // a face (eyes, brows, lips) only where it can be seen
    bool face = mats.count(kMatFace) && mats.count(kMatBrow) && mats.count(kMatLips);
    CHECK_EQ(face, level == 0);
  }
}

TEST_CASE("render: torcida variada (físico, cabelo, roupas, pele) e agrupada em blocos") {
  std::vector<Seat> seats = testSeats();
  CrowdSetup cs = testSetup();
  CrowdLayout lay = layoutCrowd(seats, cs);
  const auto& sp = lay.spectators;
  // occupancy: 85 % of the home and (a little less) neutral seats, 60 % of the away block
  float expected = 2400.0f * (0.85f * 2.0f + 0.6f + 0.85f * 0.92f);
  CHECK(std::fabs(static_cast<float>(sp.size()) - expected) < expected * 0.05f);
  REQUIRE(sp.size() > 1000);

  std::array<int, kCrowdHairStyles> hair{};
  int sleeves = 0, jackets = 0, clappers = 0, neutralScarves = 0, scarves = 0;
  float buildLo = 9, buildHi = 0, scaleLo = 9, scaleHi = 0, skinLo = 9, skinHi = 0;
  std::set<int> sides;
  bool valid = true;
  for (const CrowdInstance& in : sp) {
    int h = static_cast<int>(in.hair);
    if (h < 0 || h >= kCrowdHairStyles || in.hairTone < 0.0f || in.hairTone >= 1.0f || in.skin < 0.0f || in.skin > 1.0f) valid = false;
    if (h >= 0 && h < kCrowdHairStyles) ++hair[static_cast<size_t>(h)];
    int c = static_cast<int>(in.clothes);
    sleeves += c & 1;
    if (c & 2) (in.side > 1.5f ? neutralScarves : scarves) += 1;
    jackets += (c >> 2) & 1;
    clappers += (c >> 3) & 1;
    buildLo = std::min(buildLo, in.build), buildHi = std::max(buildHi, in.build);
    scaleLo = std::min(scaleLo, in.scale), scaleHi = std::max(scaleHi, in.scale);
    skinLo = std::min(skinLo, in.skin), skinHi = std::max(skinHi, in.skin);
    sides.insert(static_cast<int>(in.side));
  }
  CHECK(valid);
  float n = static_cast<float>(sp.size());
  for (int k = 0; k < kCrowdHairStyles; ++k) CHECK(hair[static_cast<size_t>(k)] > n * 0.03f);  // every style is common
  CHECK(sleeves > n * 0.3f && sleeves < n * 0.5f);
  CHECK(jackets > n * 0.05f && jackets < n * 0.3f);
  CHECK(clappers > n * 0.4f && clappers < n * 0.6f);
  CHECK(scarves > n * 0.1f);
  CHECK_EQ(neutralScarves, 0);  // no club scarves among the neutrals
  CHECK(buildLo < 0.9f && buildHi > 1.15f);  // slim to heavy
  CHECK(scaleLo < 0.85f && scaleHi > 1.05f);  // children to tall adults
  CHECK(skinLo < 0.1f && skinHi > 0.9f);
  CHECK(sides == (std::set<int>{0, 1, 2}));
  // neighbours never look the same
  int twins = 0;
  for (size_t k = 1; k < sp.size(); ++k) twins += sameLook(sp[k], sp[k - 1]) ? 1 : 0;
  CHECK_EQ(twins, 0);

  // blocks: each spectator in exactly one, in order, small and compact
  REQUIRE(!lay.blocks.empty());
  uint32_t next = 0;
  bool ordered = true, compact = true, bounded = true;
  for (const CrowdLayout::Block& b : lay.blocks) {
    if (b.first != next || b.count == 0 || b.count > 192) ordered = false;
    next = b.first + b.count;
    if (b.radius > 12.0f) compact = false;
    for (uint32_t k = b.first; k < b.first + b.count && k < sp.size(); ++k) {
      Vector3 p{sp[k].px, sp[k].py, sp[k].pz};
      if (Vector3Distance(p, b.centre) > b.radius || Vector3Distance(Vector3Add(p, {0, 1.8f, 0}), b.centre) > b.radius) bounded = false;
    }
  }
  CHECK(ordered);
  CHECK_EQ(static_cast<size_t>(next), sp.size());
  CHECK(compact);
  CHECK(bounded);  // the frustum test of a block covers its spectators, head to feet
  // the groups (section x tier) share the blocks out, in order
  uint32_t firstBlock = 0;
  bool groupsOk = true;
  for (int s = 0; s < kSectionCount; ++s)
    for (int t = 0; t < 2; ++t) {
      const CrowdLayout::Range& g = lay.groups[static_cast<size_t>(s)][static_cast<size_t>(t)];
      if (g.count == 0) continue;
      if (g.first != firstBlock) groupsOk = false;
      firstBlock = g.first + g.count;
    }
  CHECK(groupsOk);
  CHECK_EQ(static_cast<size_t>(firstBlock), lay.blocks.size());

  // the standing area stands; flags only among club fans
  int standingSeats = 0, standing = 0;
  for (const Seat& s : seats) standingSeats += s.standing;
  for (const CrowdInstance& in : sp) standing += in.standing > 0.5f ? 1 : 0;
  CHECK(standing >= static_cast<int>(standingSeats * 0.85f * 0.9f));
  CHECK(!lay.flagSeats.empty());
  bool flagsOk = true;
  for (const auto& [seat, side] : lay.flagSeats)
    if (seat >= seats.size() || seats[seat].zone == 2 || side != (seats[seat].zone == 1 ? 1 : 0)) flagsOk = false;
  CHECK(flagsOk);

  // the same seed gives the same crowd; another seed, another crowd; the
  // density of a quality level thins it out
  CrowdLayout again = layoutCrowd(seats, cs);
  REQUIRE(again.spectators.size() == sp.size());
  bool same = true;
  for (size_t k = 0; k < sp.size(); ++k) same = same && sameLook(again.spectators[k], sp[k]) && again.spectators[k].px == sp[k].px;
  CHECK(same);
  CrowdSetup other = cs;
  other.seed = 4;
  CrowdLayout b = layoutCrowd(seats, other);
  int differ = 0;
  for (size_t k = 0; k < std::min(b.spectators.size(), sp.size()); ++k) differ += sameLook(b.spectators[k], sp[k]) ? 0 : 1;
  CHECK(differ > static_cast<int>(sp.size()) / 2);
  CrowdSetup thin = cs;
  thin.density = 0.5f;
  size_t half = layoutCrowd(seats, thin).spectators.size();
  CHECK(std::fabs(static_cast<float>(half) - n * 0.5f) < n * 0.05f);
}

TEST_CASE("render: nível de detalhe da torcida pelo tamanho na tela, com margem") {
  CrowdSetup s;
  s.detailed = true;
  s.nearPx = 80.0f;
  s.middlePx = 24.0f;
  CHECK_EQ(crowdLevel(-1, 100.0f, s), 0);
  CHECK_EQ(crowdLevel(-1, 50.0f, s), 1);
  CHECK_EQ(crowdLevel(-1, 10.0f, s), 2);
  // staying takes 8 % less than switching: no back and forth at a limit
  CHECK_EQ(crowdLevel(0, 76.0f, s), 0);
  CHECK_EQ(crowdLevel(1, 82.0f, s), 1);
  CHECK_EQ(crowdLevel(1, 87.0f, s), 0);
  CHECK_EQ(crowdLevel(0, 70.0f, s), 1);
  CHECK_EQ(crowdLevel(1, 23.0f, s), 1);
  CHECK_EQ(crowdLevel(1, 22.0f, s), 2);
  CHECK_EQ(crowdLevel(2, 25.0f, s), 2);
  CHECK_EQ(crowdLevel(2, 26.0f, s), 1);
  CHECK_EQ(crowdLevel(2, 200.0f, s), 0);
  CHECK_EQ(crowdLevel(0, 5.0f, s), 2);
  // without detail (low qualities) always boxes
  s.detailed = false;
  CHECK_EQ(crowdLevel(-1, 500.0f, s), 2);
  CHECK_EQ(crowdLevel(0, 500.0f, s), 2);
  // the quality levels: boxes only at Minimal and Low; from Medium up, the
  // finer meshes reach smaller (farther) spectators
  CHECK(!profileFor(Quality::Minimal).crowdDetailed);
  CHECK(!profileFor(Quality::Low).crowdDetailed);
  for (int q = static_cast<int>(Quality::Medium); q < kQualityCount; ++q) {
    QualityProfile p = profileFor(static_cast<Quality>(q));
    CHECK(p.crowdDetailed);
    CHECK(p.crowdNearPx > p.crowdMiddlePx * 2.0f);
    if (q > static_cast<int>(Quality::Medium)) {
      QualityProfile lower = profileFor(static_cast<Quality>(q - 1));
      CHECK(p.crowdNearPx < lower.crowdNearPx);
      CHECK(p.crowdMiddlePx < lower.crowdMiddlePx);
    }
  }
}

TEST_CASE("render: blocos da torcida fora da vista da câmera não são desenhados") {
  Camera3D cam{};
  cam.position = {0, 0, 0};
  cam.target = {0, 0, 10};
  cam.up = {0, 1, 0};
  cam.fovy = 60.0f;
  cam.projection = CAMERA_PERSPECTIVE;
  const float wide = 16.0f / 9.0f;
  CHECK(sphereInView(cam, wide, {0, 0, 10}, 1.0f));
  CHECK(!sphereInView(cam, wide, {0, 0, -10}, 1.0f));  // behind
  CHECK(sphereInView(cam, wide, {0, 0, -0.5f}, 1.0f));  // around the eye
  // above and below the picture (half height 5.77 m at 10 m)
  CHECK(!sphereInView(cam, wide, {0, 7.5f, 10}, 1.0f));
  CHECK(!sphereInView(cam, wide, {0, -7.5f, 10}, 1.0f));
  CHECK(sphereInView(cam, wide, {0, 6.5f, 10}, 1.0f));  // partly inside
  // to the sides (half width 10.3 m at 10 m on a 16:9 picture, 5.77 m on a square one)
  CHECK(!sphereInView(cam, wide, {12, 0, 10}, 1.0f));
  CHECK(!sphereInView(cam, wide, {-12, 0, 10}, 1.0f));
  CHECK(sphereInView(cam, wide, {11, 0, 10}, 1.0f));
  CHECK(!sphereInView(cam, 1.0f, {7.5f, 0, 10}, 1.0f));
  // a camera looking down at the pitch from a stand
  Camera3D tv = cam;
  tv.position = {0, 25, 45};
  tv.target = {0, 0, 0};
  CHECK(sphereInView(tv, wide, {0, 0, 0}, 1.0f));
  CHECK(!sphereInView(tv, wide, {0, 30, -50}, 2.0f));  // the top of the far stand, above the picture
  Camera3D ortho = cam;
  ortho.projection = CAMERA_ORTHOGRAPHIC;
  CHECK(sphereInView(ortho, wide, {0, 0, -10}, 1.0f));
}

TEST_CASE("render: a bandeira da torcida é iluminada como pano, não como teto (vista de baixo ela não fica preta)") {
  // a fan behind the goal on the left, facing the pitch (+x)
  const Vector3 hand{-58.0f, 6.0f, 3.0f}, forward{1.0f, 0.0f, 0.0f}, right{0.0f, 0.0f, -1.0f};
  int checked = 0;
  for (float clock = 0.0f; clock < 6.0f; clock += 0.37f) {
    const render::FlagCloth c = render::waveFlag(hand, forward, right, 0.4f, 1.3f, clock, 0.3f);
    CHECK(std::fabs(Vector3Length(c.normal) - 1.0f) < 1e-3f);
    // across the cloth: square to the vertical (the old normal pointed up) and
    // to the top edge (but for its ripple, at most 9 cm on 1.15 m)
    CHECK(std::fabs(c.normal.y) < 1e-3f);
    const Vector3 edge = Vector3Normalize(Vector3Subtract(c.p[4], c.p[0]));
    CHECK(std::fabs(Vector3DotProduct(c.normal, Vector3Normalize(Vector3{edge.x, 0.0f, edge.z}))) < 0.1f);
    // the cloth hangs below its top edge, at the pole
    CHECK(c.p[10].y < c.p[0].y - 0.5f);
    CHECK(Vector3Distance(c.p[0], hand) < 0.7f);
    ++checked;
  }
  CHECK(checked > 10);
}
