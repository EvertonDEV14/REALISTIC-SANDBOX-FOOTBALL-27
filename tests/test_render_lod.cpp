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

// Vertices whose position or normal is not a finite number (a GPU draws no
// triangle that uses one: a hole in the figure).
size_t badVertices(const gfx::MeshBuilder& b) {
  size_t bad = 0;
  const std::vector<float>& p = b.positions();
  const std::vector<float>& n = b.normals();
  for (size_t v = 0; v < b.vertexCount(); ++v) {
    bool ok = true;
    for (size_t k = 0; k < 3; ++k) ok = ok && std::isfinite(p[v * 3 + k]) && std::isfinite(n[v * 3 + k]);
    float len = ok ? std::sqrt(n[v * 3] * n[v * 3] + n[v * 3 + 1] * n[v * 3 + 1] + n[v * 3 + 2] * n[v * 3 + 2]) : 0.0f;
    if (!ok || std::fabs(len - 1.0f) > 1e-3f) ++bad;
  }
  return bad;
}

// Height where a vertical line through (x, z) meets the highest triangle of
// `b` (`hit` false when it meets none).
float topAt(const gfx::MeshBuilder& b, float x, float z, bool& hit) {
  const std::vector<float>& p = b.positions();
  const std::vector<uint16_t>& idx = b.indices();
  float best = -1e9f;
  hit = false;
  for (size_t t = 0; t + 2 < idx.size(); t += 3) {
    const float* a = &p[idx[t] * 3u];
    const float* c1 = &p[idx[t + 1] * 3u];
    const float* c2 = &p[idx[t + 2] * 3u];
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
  for (int seg : {6, 10, 12, 14}) {
    for (bool lightLevel : {false, true}) {
      PlayerMeshBuilders m;
      buildPlayerMeshes(m, seg, lightLevel);
      CHECK_EQ(badVertices(m.base), size_t{0});
      for (const auto& h : m.hair) CHECK_EQ(badVertices(h), size_t{0});
      for (const auto& b : m.beard) CHECK_EQ(badVertices(b), size_t{0});
      for (const auto& p : m.prop) CHECK_EQ(badVertices(p), size_t{0});
      // the crown, seen from above: the head and every hair cap over it are
      // closed (a camera above the pitch sees the top of the heads)
      float x0 = 1e9f, x1 = -1e9f, z0 = 1e9f, z1 = -1e9f;
      const std::vector<float>& p = m.base.positions();
      for (size_t v = 0; v < m.base.vertexCount(); ++v)
        if (std::lround(m.base.vertexUv2(v).y) == kSlotFace && std::isfinite(p[v * 3]) && std::isfinite(p[v * 3 + 2])) {
          x0 = std::min(x0, p[v * 3]), x1 = std::max(x1, p[v * 3]);
          z0 = std::min(z0, p[v * 3 + 2]), z1 = std::max(z1, p[v * 3 + 2]);
        }
      REQUIRE(x1 > x0);
      float cx = 0.5f * (x0 + x1), cz = 0.5f * (z0 + z1);
      for (float dx : {-0.006f, 0.0f, 0.004f})
        for (float dz : {-0.005f, 0.0f, 0.007f}) {
          bool headHit = false;
          float head = topAt(m.base, cx + dx, cz + dz, headHit);
          CHECK(headHit);
          if (!headHit) continue;
          CHECK(head > 1.74f);  // the top of the skull, not the neck under a hole
          for (int s = 1; s < kHairStyleCount; ++s) {
            bool hairHit = false;
            float hair = topAt(m.hair[static_cast<size_t>(s)], cx + dx, cz + dz, hairHit);
            CHECK(hairHit);
            if (hairHit) CHECK(hair > head + 0.001f);
          }
        }
    }
  }
}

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
