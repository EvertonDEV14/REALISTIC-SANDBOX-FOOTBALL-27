#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>

#include "TestFigure.hpp"
#include "TestFramework.hpp"
#include "players/Appearance.hpp"
#include "raylib.h"
#include "render/PlayerModel.hpp"
#include "render/Quality.hpp"

using namespace rsf;
using namespace rsf::render;

namespace {

// Material slots used by a level: the parts of the figure it has.
std::set<int> partsOf(const figure::Geometry& g) {
  std::set<int> out;
  for (uint16_t v : g.idx) out.insert(g.slotOf(v));
  return out;
}

size_t trianglesOf(const figure::Geometry& g, int slot) {
  size_t n = 0;
  for (size_t t = 0; t < g.idx.size(); t += 3) n += g.slotOf(g.idx[t]) == slot ? 1 : 0;
  return n;
}

// Vertices whose position or normal is not a finite number, or held by no
// bone or by one that does not exist (a GPU draws no triangle that uses one:
// a hole in the figure).
size_t badVertices(const figure::Geometry& g) {
  size_t bad = 0;
  const std::vector<float>&p = g.pos, &n = g.nrm;
  for (size_t v = 0; v < g.vertexCount(); ++v) {
    bool ok = true;
    for (size_t k = 0; k < 3; ++k) ok = ok && std::isfinite(p[v * 3 + k]) && std::isfinite(n[v * 3 + k]);
    float len = ok ? std::sqrt(n[v * 3] * n[v * 3] + n[v * 3 + 1] * n[v * 3 + 1] + n[v * 3 + 2] * n[v * 3 + 2]) : 0.0f;
    std::array<int, 4> bone{};
    std::array<float, 4> weight{};
    const int held = g.bonesOf(v, bone, weight);
    float sum = 0.0f;
    for (size_t k = 0; k < static_cast<size_t>(held); ++k) ok = ok && bone[k] >= 0 && bone[k] < figure::kMeshBones, sum += weight[k];
    if (!ok || std::fabs(len - 1.0f) > 1e-3f || std::fabs(sum - 1.0f) > 1e-2f) ++bad;
  }
  for (uint16_t i : g.idx) bad += i >= g.vertexCount() ? 1 : 0;
  return bad;
}

// Height where a vertical line through (x, z) meets the highest triangle of
// the material `slot` (`hit` false when it meets none).
float topAt(const figure::Geometry& g, int slot, float x, float z, bool& hit) {
  const std::vector<float>& p = g.pos;
  float best = -1e9f;
  hit = false;
  for (size_t t = 0; t + 2 < g.idx.size(); t += 3) {
    if (g.slotOf(g.idx[t]) != slot) continue;
    const float* a = &p[g.idx[t] * 3u];
    const float* c1 = &p[g.idx[t + 1] * 3u];
    const float* c2 = &p[g.idx[t + 2] * 3u];
    float d = (c1[0] - a[0]) * (c2[2] - a[2]) - (c2[0] - a[0]) * (c1[2] - a[2]);
    if (!(std::fabs(d) > 1e-12f)) continue;  // edge-on (or not a number)
    float u = ((x - a[0]) * (c2[2] - a[2]) - (c2[0] - a[0]) * (z - a[2])) / d;
    float v = ((c1[0] - a[0]) * (z - a[2]) - (x - a[0]) * (c1[2] - a[2])) / d;
    if (!(u >= 0.0f && v >= 0.0f && u + v <= 1.0f)) continue;
    float y = a[1] + u * (c1[1] - a[1]) + v * (c2[1] - a[1]);
    if (y > best) best = y, hit = true;
  }
  return best;
}

}  // namespace

TEST_CASE("render: malha do jogador sem vértices inválidos e cabeça fechada no topo") {
  for (int style = 0; style < kHairStyleCount; ++style) {
    rsftest::Who who;
    who.id = "corte-" + std::to_string(style);
    who.hair = static_cast<HairStyle>(style);
    who.beard = static_cast<BeardStyle>(style % kBeardStyleCount);
    who.role = style % 4 == 3 ? FigureRole::Keeper : FigureRole::Outfield;
    const FigureStyle st = rsftest::person(who, figure::kLevels);
    REQUIRE(st.mesh != nullptr);
    for (int l = 0; l < figure::kLevels; ++l) {
      const figure::Geometry& g = st.mesh->mold.level[static_cast<size_t>(l)];
      REQUIRE(g.triangleCount() > 0);
      CHECK_EQ(badVertices(g), size_t{0});
      // the crown, seen from above: the head and every hair over it are
      // closed (a camera above the pitch sees the top of the heads)
      const Vector3 crown = st.mesh->mold.crown;
      for (float dx : {-0.006f, 0.0f, 0.004f})
        for (float dz : {-0.005f, 0.0f, 0.007f}) {
          bool headHit = false, hairHit = false;
          const float head = topAt(g, kSlotFace, crown.x + dx, crown.z + dz, headHit);
          CHECK(headHit);
          if (!headHit) continue;
          CHECK(head > 1.70f);  // the top of the skull, not the neck under a hole
          const float hair = topAt(g, kSlotHair, crown.x + dx, crown.z + dz, hairHit);
          // (cropped hair is on the skin, painted: far away it has no thickness)
          if (style == static_cast<int>(HairStyle::Bald)) CHECK(!hairHit);
          else if (style != static_cast<int>(HairStyle::Buzz)) CHECK(hairHit);
          if (hairHit) CHECK(hair > head + 0.001f);
        }
    }
  }
}

TEST_CASE("render: malha do jogador em três níveis de detalhe, cada um mais leve e com todas as partes") {
  for (FigureRole role : {FigureRole::Outfield, FigureRole::Keeper, FigureRole::Referee, FigureRole::Dignitary, FigureRole::Staff}) {
    rsftest::Who who;
    who.id = "níveis";
    who.role = role;
    who.hair = HairStyle::Short, who.beard = BeardStyle::Short;
    const FigureStyle st = rsftest::person(who, figure::kLevels);
    REQUIRE(st.mesh != nullptr);
    const auto& level = st.mesh->mold.level;
    std::printf("    %d: %zu / %zu / %zu triângulos, %zu / %zu / %zu vértices\n", static_cast<int>(role), level[0].triangleCount(),
                level[1].triangleCount(), level[2].triangleCount(), level[0].vertexCount(), level[1].vertexCount(), level[2].vertexCount());
    // the parts of each outfit
    std::set<int> parts{kSlotShirt, kSlotShorts, kSlotFace, kSlotEye, kSlotHair, kSlotBeard, kSlotBoots};
    parts.insert(role == FigureRole::Keeper ? kSlotGloves : kSlotSkin);
    if (role == FigureRole::Outfield || role == FigureRole::Referee) parts.insert(kSlotForearm);
    if (role != FigureRole::Dignitary && role != FigureRole::Staff) parts.insert(kSlotLeg), parts.insert(kSlotSocks);
    for (const figure::Geometry& g : level) CHECK(partsOf(g) == parts);
    // the detail is where one looks for it: the face and the hands
    CHECK(trianglesOf(level[0], kSlotFace) > 5000);
    CHECK(trianglesOf(level[0], role == FigureRole::Keeper ? kSlotGloves : kSlotSkin) > 2000);
    // and goes away with the distance
    CHECK(level[1].triangleCount() * 2 < level[0].triangleCount());
    CHECK(level[2].triangleCount() * 2 < level[1].triangleCount());
    CHECK(level[2].vertexCount() < level[1].vertexCount());
    CHECK(level[2].triangleCount() < 2200);
    // 16-bit indices
    for (const figure::Geometry& g : level) CHECK(g.vertexCount() < 65536);
  }
}

TEST_CASE("render: nível de detalhe pela altura do jogador na tela") {
  Camera3D cam{};
  cam.position = {0, 10, 20};
  cam.target = {0, 0, 0};
  cam.up = {0, 1, 0};
  cam.fovy = 45.0f;
  cam.projection = CAMERA_PERSPECTIVE;
  float tanHalf = std::tan(22.5f * DEG2RAD);
  float near = projectedHeightPx(cam, 1.8f, 10.0f, 1080);
  CHECK(std::fabs(near - 1.8f / (20.0f * tanHalf) * 1080.0f) < 0.01f);
  float far = projectedHeightPx(cam, 1.8f, 60.0f, 1080);
  CHECK(far < near / 5.0f);
  // half the render resolution: half the pixels
  CHECK(std::fabs(projectedHeightPx(cam, 1.8f, 10.0f, 540) - near * 0.5f) < 0.01f);
  CHECK_EQ(projectedHeightPx(cam, 1.8f, 10.0f, 0), 0.0f);

  Camera3D ortho = cam;
  ortho.projection = CAMERA_ORTHOGRAPHIC;
  ortho.fovy = 20.0f;  // view height in metres
  CHECK(std::fabs(projectedHeightPx(ortho, 1.8f, 999.0f, 1080) - 97.2f) < 0.01f);

  // full over 250 px, light under 60 (`near` is 235, `far` is 41)
  CHECK_EQ(nextFigureLod(kLodFull, 300.0f, 250.0f, 60.0f), kLodFull);
  CHECK_EQ(nextFigureLod(kLodFull, near, 260.0f, 60.0f), kLodMiddle);
  CHECK_EQ(nextFigureLod(kLodFull, far, 250.0f, 60.0f), kLodLight);
  CHECK_EQ(nextFigureLod(kLodLight, far, 250.0f, 60.0f), kLodLight);
  CHECK_EQ(nextFigureLod(kLodLight, near, 250.0f, 60.0f), kLodMiddle);
  CHECK_EQ(nextFigureLod(kLodLight, 300.0f, 250.0f, 60.0f), kLodFull);
  CHECK_EQ(nextFigureLod(kLodMiddle, 300.0f, 250.0f, 60.0f), kLodFull);
  CHECK_EQ(nextFigureLod(kLodMiddle, far, 250.0f, 60.0f), kLodLight);
  // margin around each threshold: no switching back and forth
  for (float px : {238.0f, 250.0f, 262.0f})
    for (int now : {kLodFull, kLodMiddle}) CHECK_EQ(nextFigureLod(now, px, 250.0f, 60.0f), now);
  for (float px : {57.0f, 60.0f, 63.0f})
    for (int now : {kLodMiddle, kLodLight}) CHECK_EQ(nextFigureLod(now, px, 250.0f, 60.0f), now);
  CHECK_EQ(nextFigureLod(kLodFull, 225.0f, 250.0f, 60.0f), kLodMiddle);
  CHECK_EQ(nextFigureLod(kLodMiddle, 275.0f, 250.0f, 60.0f), kLodFull);
  CHECK_EQ(nextFigureLod(kLodMiddle, 54.0f, 250.0f, 60.0f), kLodLight);
  CHECK_EQ(nextFigureLod(kLodLight, 66.0f, 250.0f, 60.0f), kLodMiddle);

  // higher levels keep the full figure down to smaller sizes
  for (int q = 1; q < kQualityCount; ++q) {
    const QualityProfile now = profileFor(static_cast<Quality>(q)), before = profileFor(static_cast<Quality>(q - 1));
    CHECK(now.figureLightBelowPx < before.figureLightBelowPx);
    CHECK(now.figureFullAbovePx < before.figureFullAbovePx);
    CHECK(now.figureLightBelowPx < now.figureFullAbovePx * 0.5f);
    CHECK(now.headTexture >= before.headTexture);
  }
}
