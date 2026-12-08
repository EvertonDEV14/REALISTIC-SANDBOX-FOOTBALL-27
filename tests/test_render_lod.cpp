#include <cmath>
#include <set>
#include <utility>

#include "TestFramework.hpp"
#include "players/Appearance.hpp"
#include "raylib.h"
#include "render/PlayerModel.hpp"
#include "render/Quality.hpp"

using namespace rsf;
using namespace rsf::render;

namespace {

size_t tris(const gfx::MeshBuilder& b) { return b.triangleCount(); }

// Every vertex of `b` carries the tag (group, style) in its color.
bool allTagged(const gfx::MeshBuilder& b, int group, int style) {
  for (size_t v = 0; v < b.vertexCount(); ++v) {
    Color c = b.vertexColor(v);
    if (c.r != group || (group != 0 && c.g != style)) return false;
  }
  return true;
}

// (bone, material slot) pairs used by a mesh: the body parts it has.
std::set<std::pair<int, int>> partsOf(const gfx::MeshBuilder& b) {
  std::set<std::pair<int, int>> out;
  for (size_t v = 0; v < b.vertexCount(); ++v) {
    Vector2 t = b.vertexUv2(v);
    out.insert({static_cast<int>(std::lround(t.x)), static_cast<int>(std::lround(t.y))});
  }
  return out;
}

}  // namespace

TEST_CASE("render: malha do jogador separada por variante, em dois níveis de detalhe") {
  for (int seg : {6, 8, 10, 12, 14}) {
    PlayerMeshBuilders full, light;
    buildPlayerMeshes(full, seg, false);
    buildPlayerMeshes(light, seg, true);
    for (const PlayerMeshBuilders* m : {&full, &light}) {
      REQUIRE(tris(m->base) > 0);
      CHECK(allTagged(m->base, 0, 0));
      // index 0 = bald / no beard / no prop: nothing to draw
      CHECK_EQ(tris(m->hair[0]), size_t{0});
      CHECK_EQ(tris(m->beard[0]), size_t{0});
      CHECK_EQ(tris(m->prop[0]), size_t{0});
      for (int s = 1; s < kHairStyleCount; ++s) {
        CHECK(tris(m->hair[static_cast<size_t>(s)]) > 0);
        CHECK(allTagged(m->hair[static_cast<size_t>(s)], 1, s));
      }
      for (int s = 1; s < kBeardStyleCount; ++s) {
        CHECK(tris(m->beard[static_cast<size_t>(s)]) > 0);
        CHECK(allTagged(m->beard[static_cast<size_t>(s)], 2, s));
      }
      for (int s = 1; s < kPropStyles; ++s) {
        CHECK(tris(m->prop[static_cast<size_t>(s)]) > 0);
        CHECK(allTagged(m->prop[static_cast<size_t>(s)], 3, s));
      }
    }
    // the light level keeps every body part (same bones and material slots)
    CHECK(partsOf(full.base) == partsOf(light.base));
    for (int s = 1; s < kHairStyleCount; ++s)
      CHECK(tris(light.hair[static_cast<size_t>(s)]) <= tris(full.hair[static_cast<size_t>(s)]));
    for (int s = 1; s < kBeardStyleCount; ++s)
      CHECK(tris(light.beard[static_cast<size_t>(s)]) <= tris(full.beard[static_cast<size_t>(s)]));

    // a typical figure: short hair, stubble
    size_t fullFigure = tris(full.base) + tris(full.hair[2]) + tris(full.beard[1]);
    size_t lightFigure = tris(light.base) + tris(light.hair[2]) + tris(light.beard[1]);
    CHECK(lightFigure < fullFigure);
    if (seg >= 10) CHECK(lightFigure * 2 < fullFigure);

    // before the split every figure sent all the variants to the GPU
    size_t everything = tris(full.base);
    for (const auto& h : full.hair) everything += tris(h);
    for (const auto& b : full.beard) everything += tris(b);
    for (const auto& p : full.prop) everything += tris(p);
    CHECK(fullFigure * 10 < everything * 6);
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

  CHECK_EQ(nextFigureLod(kLodFull, near, 110.0f), kLodFull);
  CHECK_EQ(nextFigureLod(kLodFull, far, 110.0f), kLodLight);
  CHECK_EQ(nextFigureLod(kLodLight, far, 110.0f), kLodLight);
  CHECK_EQ(nextFigureLod(kLodLight, near, 110.0f), kLodFull);
  // margin around the threshold: no switching back and forth
  CHECK_EQ(nextFigureLod(kLodFull, 105.0f, 110.0f), kLodFull);
  CHECK_EQ(nextFigureLod(kLodLight, 115.0f, 110.0f), kLodLight);
  CHECK_EQ(nextFigureLod(kLodFull, 100.0f, 110.0f), kLodLight);
  CHECK_EQ(nextFigureLod(kLodLight, 120.0f, 110.0f), kLodFull);

  // higher levels keep the full figure down to smaller sizes
  for (int q = 1; q < kQualityCount; ++q)
    CHECK(profileFor(static_cast<Quality>(q)).figureLightBelowPx < profileFor(static_cast<Quality>(q - 1)).figureLightBelowPx);
}
