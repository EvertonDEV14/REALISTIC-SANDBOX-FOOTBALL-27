// Depth of field of the cinematic shots (Etapa 3, items 2.4 and 3.2): it
// follows the graphics level (Ultra full, Alta optimised, Média reduced,
// Baixa and Mínima off); what is in focus stays sharp, what is far behind
// goes soft.
#include <cmath>
#include <cstdio>

#include "TestFramework.hpp"
#include "TestWindow.hpp"
#include "raylib.h"
#include "render/DepthOfField.hpp"
#include "render/Gfx.hpp"
#include "render/MatchScene.hpp"
#include "render/Quality.hpp"

using namespace rsf;
using namespace rsf::render;

namespace {

// A red box 6 m in front of the camera and a fine checker of small tiles 60 m away.
void drawTestScene() {
  Camera3D cam{{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f}, 30.0f, CAMERA_PERSPECTIVE};
  gfx::begin3D(cam, kSceneNear, kSceneFar);
  for (int y = -16; y < 16; ++y)
    for (int x = -32; x < 32; ++x) {
      Color c = ((x + y) & 1) ? WHITE : Color{20, 40, 160, 255};
      DrawCube(Vector3{x * 0.5f + 0.25f, y * 0.5f + 0.25f, -60.0f}, 0.5f, 0.5f, 0.1f, c);
    }
  DrawCube(Vector3{0.0f, 0.0f, -6.0f}, 1.0f, 1.0f, 1.0f, RED);
  gfx::end3D();
}

// How much neighbouring pixels differ in a region (detail left in it).
float detail(const Image& img, int x0, int y0, int w, int h) {
  Color* px = LoadImageColors(img);
  double sum = 0.0;
  int n = 0;
  for (int y = y0; y < y0 + h; ++y)
    for (int x = x0; x < x0 + w - 1; ++x) {
      Color a = px[y * img.width + x], b = px[y * img.width + x + 1];
      sum += std::abs(a.r - b.r) + std::abs(a.g - b.g) + std::abs(a.b - b.b);
      ++n;
    }
  UnloadImageColors(px);
  return n ? static_cast<float>(sum / n) : 0.0f;
}

Color pixel(const Image& img, int x, int y) {
  Color* px = LoadImageColors(img);
  Color c = px[y * img.width + x];
  UnloadImageColors(px);
  return c;
}

}  // namespace

TEST_CASE("profundidade de campo: Ultra completa, Alta otimizada, Média reduzida, Baixa e Mínima desligadas") {
  CHECK_EQ(profileFor(Quality::Ultra).dof, 3);
  CHECK_EQ(profileFor(Quality::High).dof, 2);
  CHECK_EQ(profileFor(Quality::Medium).dof, 1);
  CHECK_EQ(profileFor(Quality::Low).dof, 0);
  CHECK_EQ(profileFor(Quality::Minimal).dof, 0);
  // more samples and a wider blur at each level up
  CHECK_EQ(dofLevel(0).taps, 0);
  CHECK(dofLevel(1).taps > 0);
  CHECK(dofLevel(2).taps > dofLevel(1).taps);
  CHECK(dofLevel(3).taps > dofLevel(2).taps);
  CHECK(dofLevel(3).maxBlurPx > dofLevel(2).maxBlurPx);
  CHECK(dofLevel(2).maxBlurPx > dofLevel(1).maxBlurPx);
  CHECK(std::string(dofLabel(3)) == "Completa");
  CHECK(std::string(dofLabel(0)) == "Desligada");
  // the loop of the shader has a constant bound (GLSL ES 1.00)
  CHECK(dofFragmentBody(14).find("#define TAPS 14") == 0);
  // off: nothing is created and nothing is drawn through it
  DepthOfField off;
  CHECK(!off.init(0));
  CHECK(!off.available());
  CHECK(!off.begin(320, 180));
}

TEST_CASE("profundidade de campo: o que está em foco fica nítido, o fundo distante fica desfocado") {
  if (!rsftest::glWindow()) return;
  const int W = 960, H = 540;
  RenderTexture2D sharpRt = LoadRenderTexture(W, H);
  RenderTexture2D softRt = LoadRenderTexture(W, H);
  float lastSoft = 1e9f;
  for (int level : {1, 2, 3}) {
    DepthOfField dof;
    REQUIRE(dof.init(level));  // OpenGL 3.3 (Xvfb / Mesa): depth textures are there
    CHECK(dof.available());
    // the same picture without and with the blur, focused on the box
    BeginTextureMode(sharpRt);
    ClearBackground(BLACK);
    drawTestScene();
    EndTextureMode();
    REQUIRE(dof.begin(W, H));
    ClearBackground(BLACK);
    drawTestScene();
    dof.end();
    DofParams p;
    p.on = true;
    p.focus = 6.0f;
    p.range = 1.0f;
    p.ramp = 6.0f;
    p.strength = 1.0f;
    BeginTextureMode(softRt);
    ClearBackground(BLACK);
    dof.present(p, kSceneNear, kSceneFar, Rectangle{0.0f, 0.0f, static_cast<float>(W), static_cast<float>(H)});
    EndTextureMode();
    Image sharp = LoadImageFromTexture(sharpRt.texture);
    Image soft = LoadImageFromTexture(softRt.texture);
    // a corner of the checker (far behind) and the middle of the box (in focus)
    float dSharp = detail(sharp, 220, 145, 160, 30), dSoft = detail(soft, 220, 145, 160, 30);
    Color cSharp = pixel(sharp, W / 2, H / 2), cSoft = pixel(soft, W / 2, H / 2);
    std::printf("    nível %d (%s): detalhe do fundo %.1f -> %.1f; centro (%d,%d,%d) -> (%d,%d,%d)\n", level,
                dofLabel(level), dSharp, dSoft, cSharp.r, cSharp.g, cSharp.b, cSoft.r, cSoft.g, cSoft.b);
    CHECK(dSharp > 20.0f);           // the checker is detailed when sharp
    // softened behind the subject: a little when reduced, clearly when full
    const float most = level == 1 ? 0.9f : level == 2 ? 0.75f : 0.5f;
    CHECK(dSoft < dSharp * most);
    CHECK(dSoft < lastSoft);  // each level up blurs more
    lastSoft = dSoft;
    CHECK(std::abs(cSharp.r - cSoft.r) <= 6 && std::abs(cSharp.g - cSoft.g) <= 6 && std::abs(cSharp.b - cSoft.b) <= 6);
    // focused far away instead: the checker stays as sharp as it was
    p.focus = 60.0f;
    p.range = 3.0f;
    BeginTextureMode(softRt);
    ClearBackground(BLACK);
    dof.present(p, kSceneNear, kSceneFar, Rectangle{0.0f, 0.0f, static_cast<float>(W), static_cast<float>(H)});
    EndTextureMode();
    Image farFocus = LoadImageFromTexture(softRt.texture);
    float dFar = detail(farFocus, 220, 145, 160, 30);
    CHECK(dFar > dSharp * 0.9f);
    UnloadImage(farFocus);
    UnloadImage(sharp);
    UnloadImage(soft);
    dof.shutdown();
    CHECK(!dof.available());
  }
  UnloadRenderTexture(sharpRt);
  UnloadRenderTexture(softRt);
}
