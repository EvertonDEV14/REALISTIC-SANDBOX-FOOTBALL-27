// The stage of the title ceremony (official Etapa 3, item 5; the new award
// stage): what is written on it comes from the match (any competition, any
// colours) and is never stretched or cut, the shadows of whoever stands on
// it fall on its floor where they should, it fits in front of the stand of
// every stadium, and the medals are gold beside the pedestal.
// RSF_PODIUM_OUT=<folder> saves the pictures.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "TestFramework.hpp"
#include "TestWindow.hpp"
#include "core/Paths.hpp"
#include "core/Utf8.hpp"
#include "raylib.h"
#include "raymath.h"
#include "render/Ceremony.hpp"
#include "render/CeremonyRenderer.hpp"
#include "render/GroundShadows.hpp"
#include "render/PlayerModel.hpp"
#include "render/PodiumModel.hpp"
#include "render/PrintTools.hpp"
#include "render/SceneText.hpp"
#include "render/Shaders.hpp"
#include "render/StadiumModel.hpp"

using namespace rsf;
namespace pd = render::podium;

namespace {

// Where two pictures of the same size differ, inside rows y0..y1.
struct Box {
  int x0 = 1 << 30, x1 = -1, y0 = 1 << 30, y1 = -1;
  bool any() const { return x1 >= x0; }
  int w() const { return x1 - x0 + 1; }
  int h() const { return y1 - y0 + 1; }
};
Box differences(const Image& a, const Image& b, int y0, int y1) {
  Box r;
  const auto* pa = static_cast<const Color*>(a.data);
  const auto* pb = static_cast<const Color*>(b.data);
  for (int y = std::max(0, y0); y < std::min(a.height, y1); ++y)
    for (int x = 0; x < a.width; ++x) {
      const Color c = pa[y * a.width + x], d = pb[y * b.width + x];
      if (std::abs(c.r - d.r) + std::abs(c.g - d.g) + std::abs(c.b - d.b) < 60) continue;
      r.x0 = std::min(r.x0, x), r.x1 = std::max(r.x1, x);
      r.y0 = std::min(r.y0, y), r.y1 = std::max(r.y1, y);
    }
  return r;
}
// The ink of a line of text on its own clear picture.
Box ink(const Image& a) {
  Box r;
  const auto* p = static_cast<const Color*>(a.data);
  for (int y = 0; y < a.height; ++y)
    for (int x = 0; x < a.width; ++x)
      if (p[y * a.width + x].a > 110) r.x0 = std::min(r.x0, x), r.x1 = std::max(r.x1, x), r.y0 = std::min(r.y0, y), r.y1 = std::max(r.y1, y);
  return r;
}

const char* outFolder() {
  const char* out = std::getenv("RSF_PODIUM_OUT");
  if (out) std::filesystem::create_directories(out);
  return out;
}

float luminance(Color c) { return (0.3f * c.r + 0.59f * c.g + 0.11f * c.b) / 255.0f; }

}  // namespace

TEST_CASE("palco: o nome da competição e a fase vêm da partida, inteiros e sem deformar as letras") {
  if (!rsftest::glWindow()) return;
  render::SceneFont font;
  REQUIRE(font.load(pathToUtf8(rsftest::root() / "assets" / "fonts" / "BarlowCondensed-ExtraBold.ttf"), 160));
  const render::print::Lettering letters(font);
  const struct {
    const char *title, *stage;
    Color a, b;
    int trophy;
  } comps[] = {
      {"Champions League", "Final", {12, 26, 78, 255}, {200, 210, 235, 255}, 0},
      {"Copa Nacional (Brasil)", "Final", {176, 132, 36, 255}, {18, 54, 40, 255}, 1},
      {"Premier League", "2026/27", {61, 25, 91, 255}, {0, 255, 133, 255}, 0},
      {"Copa Internacional de Clubes RSF27", "Final", {18, 36, 92, 255}, {214, 222, 236, 255}, 2},
      {"Torneio Aberto de Inverno dos Clubes do Interior e do Litoral", "Final", {250, 250, 250, 255}, {240, 200, 40, 255}, 1},
      {"Série Ç", "", {0, 0, 0, 255}, {4, 4, 6, 255}, 2},
  };
  constexpr int W = 2048;
  constexpr float mid = 0.5f * (pd::kArchOuter + pd::kArchInner), length = 2.0f * pd::kArchCentre + PI * mid, k = W / length;
  constexpr float bandH = (pd::kArchOuter - pd::kArchInner) * k;
  for (const auto& c : comps) {
    render::CeremonySetup s;
    s.on = true;
    s.trophy = c.trophy;
    s.primary = c.a, s.secondary = c.b;
    s.title = c.title, s.stage = c.stage;
    const render::CeremonyPalette pal = render::ceremonyPalette(s.primary, s.secondary);
    render::CeremonySetup noName = s;
    noName.title.clear();
    render::CeremonySetup noStage = s;
    noStage.stage.clear();
    Image full = render::PodiumModel::archPrint(s, pal, font, W);
    Image bare = render::PodiumModel::archPrint(noName, pal, font, W);
    Image flat = render::PodiumModel::archPrint(noStage, pal, font, W);
    REQUIRE(full.width == W && full.height == W / 8);
    if (const char* out = outFolder()) ExportImage(full, (std::string(out) + "/arco-" + std::to_string(&c - comps) + ".png").c_str());
    // the name: in the crown, between the emblems, centred, inside the band
    const Box name = differences(full, bare, 0, static_cast<int>(bandH));
    REQUIRE(name.any());
    CHECK(std::abs((name.x0 + name.x1) / 2 - W / 2) <= 3);
    CHECK(name.x0 > W / 2 - static_cast<int>(45.0f * DEG2RAD * mid * k));
    CHECK(name.x1 < W / 2 + static_cast<int>(45.0f * DEG2RAD * mid * k));
    CHECK(static_cast<float>(name.y1) < bandH - 6.0f);
    // as wide for its height as the font draws it, once bent round the arch
    Image line = letters.line(utf8::upper(c.title), 60.0f, WHITE, 0.06f);
    const Box natural = ink(line);
    UnloadImage(line);
    const float r = pd::kArchOuter - 0.5f * static_cast<float>(name.y0 + name.y1) / k;
    const float drawn = static_cast<float>(name.w()) / static_cast<float>(name.h()) * (r / mid);
    const float font1 = static_cast<float>(natural.w()) / static_cast<float>(natural.h());
    CHECK(std::fabs(drawn / font1 - 1.0f) < 0.10f);  // (a pixel up or down in letters of 20)
    CHECK(static_cast<float>(name.h()) / k > (std::string(c.title).size() > 50 ? 0.08f : 0.16f));  // and large enough to be read
    // the plate under the band: what decided the title, or no plate
    const Box plate = differences(full, flat, 0, W / 8);
    CHECK(plate.any() == (c.stage[0] != '\0'));
    if (plate.any()) CHECK(static_cast<float>(plate.y0) >= bandH - 2.0f);
    UnloadImage(full);
    UnloadImage(bare);
    UnloadImage(flat);

    // the fronts of the steps: nothing cut where the picture begins again
    // (the middle and the ends of the stage)
    Image front = render::PodiumModel::frontPrint(s.title, pal, font);
    Image empty = render::PodiumModel::frontPrint(s.title, pal, render::SceneFont());
    REQUIRE(front.width == 2048 && front.height == 64);
    if (const char* out = outFolder()) ExportImage(front, (std::string(out) + "/frente-" + std::to_string(&c - comps) + ".png").c_str());
    const auto* pf = static_cast<const Color*>(front.data);
    const auto* pe = static_cast<const Color*>(empty.data);
    int atEnds = 0, inked = 0;
    for (int y = 0; y < 64; ++y)
      for (int x = 0; x < 2048; ++x) {
        const Color p = pf[y * 2048 + x], q = pe[y * 2048 + x];
        const bool on = std::abs(p.r - q.r) + std::abs(p.g - q.g) + std::abs(p.b - q.b) > 40;
        inked += on;
        if (on && (x < 12 || x >= 2036)) ++atEnds;
      }
    CHECK_EQ(atEnds, 0);
    CHECK(inked > 2000);
    UnloadImage(front);
    UnloadImage(empty);
    // the words read on their background, whatever the colours
    CHECK(render::contrastRatio(pal.base, pal.ink) >= 3.0f);
  }
  font.unload();
}

TEST_CASE("palco: a sombra de quem está nele cai no piso, no lugar certo, com o sol e com um refletor") {
  if (!rsftest::glWindow()) return;
  render::ShaderLib lib;
  lib.init(nullptr);
  if (lib.degraded()) {
    lib.shutdown();
    return;
  }
  render::SceneFont font;
  render::CeremonySetup s;
  s.on = true;
  s.title = "Copa de Teste";
  const render::CeremonyPalette pal = render::ceremonyPalette(s.primary, s.secondary);
  render::PodiumModel stage;
  stage.init(s, pal, font, 1024);
  REQUIRE(stage.ready());
  Mesh ball = GenMeshSphere(0.22f, 12, 12);
  const Vector3 at{2.2f, pd::kHeight + 1.1f, pd::kZ + 0.45f};  // somebody's chest
  const render::ShadowLight lights[2] = {{Vector3Normalize({0.45f, -1.0f, -0.12f}), true, 0.6f}, {{-30.0f, 34.0f, -18.0f}, false, 0.6f}};
  for (int l = 0; l < 2; ++l) {
    render::GroundShadows shadows;
    REQUIRE(shadows.init(2048));
    shadows.setLights({lights[l]});
    shadows.render([&](const Matrix& flat) {
      Material m = LoadMaterialDefault();
      m.shader = lib.flat;
      m.maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
      DrawMesh(ball, m, MatrixMultiply(MatrixTranslate(at.x, at.y, at.z), flat));
      RL_FREE(m.maps);
    });
    // where its shadow must be: on the line from the light through it, at the height of the floor
    const Vector3 d = lights[l].directional ? lights[l].pos : Vector3Normalize(Vector3Subtract(at, lights[l].pos));
    const float down = (at.y - pd::kHeight) / -d.y;
    const Vector3 spot = Vector3Add(at, Vector3Scale(d, down));
    REQUIRE(std::fabs(spot.x) < pd::kHalfLength - 0.3f);
    REQUIRE(spot.z < pd::kFront - 0.2f && spot.z > pd::kBack + pd::kRiserDepth + 0.2f);
    // and where it would be if the floor were the grass
    const Vector3 wrong = Vector3Add(at, Vector3Scale(d, at.y / -d.y));
    Camera3D cam{};
    cam.position = {spot.x, 9.0f, spot.z + 0.01f};
    cam.target = {spot.x, 0.0f, spot.z};
    cam.up = {0, 0, -1};
    cam.fovy = 26.0f;
    cam.projection = CAMERA_PERSPECTIVE;
    render::Environment env;
    env.viewPos = cam.position;
    lib.applyEnvironment(env);
    RenderTexture2D rt = LoadRenderTexture(480, 270);
    auto picture = [&](const render::GroundShadows* sh) {
      BeginTextureMode(rt);
      ClearBackground(BLACK);
      BeginMode3D(cam);
      stage.draw(lib, sh, 0.0f);
      EndMode3D();
      EndTextureMode();
      Image img = LoadImageFromTexture(rt.texture);
      ImageFlipVertical(&img);
      return img;
    };
    Image with = picture(&shadows), without = picture(nullptr);
    if (const char* out = outFolder()) ExportImage(with, (std::string(out) + "/sombra-" + std::to_string(l) + ".png").c_str());
    auto darker = [&](Vector3 p) {
      const Vector2 q = GetWorldToScreenEx(p, cam, 480, 270);
      const int x = std::clamp(static_cast<int>(q.x), 0, 479), y = std::clamp(static_cast<int>(q.y), 0, 269);
      const Color a = static_cast<const Color*>(with.data)[y * 480 + x], b = static_cast<const Color*>(without.data)[y * 480 + x];
      return luminance(a) / std::max(0.02f, luminance(b));
    };
    CHECK(darker({spot.x, pd::kHeight, spot.z}) < 0.6f);
    CHECK(darker({spot.x - 0.7f, pd::kHeight, spot.z}) > 0.95f);
    CHECK(darker({spot.x + 0.7f, pd::kHeight, spot.z}) > 0.95f);
    if (std::hypot(wrong.x - spot.x, wrong.z - spot.z) > 0.5f) CHECK(darker({wrong.x, pd::kHeight, wrong.z}) > 0.95f);
    UnloadImage(with);
    UnloadImage(without);
    UnloadRenderTexture(rt);
    shadows.shutdown();
  }
  UnloadMesh(ball);
  stage.shutdown();
  lib.shutdown();
}

TEST_CASE("palco: cabe entre o campo e a arquibancada de qualquer estádio, sem tocar em nada") {
  const BoundingBox stage{{-pd::kTowerX - 0.8f, 0.0f, pd::kStageBack}, {pd::kTowerX + 0.8f, 6.2f, pd::kFront + pd::kApron}};
  int stands = 0;
  for (int size = 0; size <= 3; ++size)
    for (float distance : {4.0f, 6.0f, 10.0f, 16.0f}) {
      render::StadiumSpec spec;
      spec.size = size;
      spec.distance = distance;
      const render::StandVolumes v = render::standVolumes(spec);
      for (int i = 0; i < render::kSectionCount; ++i) {
        if (!v.present[static_cast<size_t>(i)]) continue;
        CHECK(!CheckCollisionBoxes(stage, v.box[static_cast<size_t>(i)]));
        ++stands;
      }
    }
  CHECK(stands > 30);
  // on the grass, in front of the advertising boards (38.5 m from the middle)
  CHECK(stage.min.z > -34.0f);
  // its proportions: under the arch there is room for a trophy overhead, and
  // it is two to three people tall, not a wall
  CHECK(pd::kArchCentre + pd::kArchInner - pd::kHeight > 3.0f);
  CHECK(pd::kArchTop > 2.0f * 1.8f);
  CHECK(pd::kArchTop < 3.0f * 1.8f);
  CHECK(2.0f * pd::kArchOuter < 1.5f * pd::kHalfLength);
}

TEST_CASE("palco: as medalhas são douradas também quando o pedestal está em cena") {
  if (!rsftest::glWindow()) return;
  render::ShaderLib lib;
  lib.init(nullptr);
  render::SceneFont font;
  render::StadiumModel st;
  render::StadiumSpec spec;
  spec.size = 1;
  if (lib.degraded() || !st.init(spec, render::BoardContent{}, 0, font, nullptr)) {
    lib.shutdown();
    return;
  }
  render::CeremonySetup s;
  s.on = true;
  s.primary = {20, 60, 160, 255}, s.secondary = {240, 240, 240, 255};
  render::CeremonyRenderer r;
  r.init(s, font, st, render::Quality::Low, 5);
  REQUIRE(r.ready());
  render::Pose pose;
  pose.model = MatrixIdentity();
  pose.chest = {0.0f, 1.3f, 0.0f};
  pose.chestFwd = {0, 0, 1};
  const bool drawn = true;
  render::CeremonyFrame f;
  f.medal[0] = true;
  f.plinthAt = {3.0f, 0.0f, -2.0f};
  Camera3D cam{{0.0f, 1.3f, 0.5f}, {0.0f, 1.3f, 0.0f}, {0, 1, 0}, 24.0f, CAMERA_PERSPECTIVE};
  render::Environment env;
  env.viewPos = cam.position;
  lib.applyEnvironment(env);
  RenderTexture2D rt = LoadRenderTexture(320, 320);
  float gold[2] = {0, 0};
  for (int k = 0; k < 2; ++k) {
    f.plinth = k == 1;
    BeginTextureMode(rt);
    ClearBackground(BLACK);
    BeginMode3D(cam);
    r.drawOpaque(lib, f, &pose, &drawn, 1, nullptr, 0.0f);
    EndMode3D();
    EndTextureMode();
    Image img = LoadImageFromTexture(rt.texture);
    ImageFlipVertical(&img);
    if (const char* out = outFolder()) ExportImage(img, (std::string(out) + "/medalha-" + std::to_string(k) + ".png").c_str());
    // the disc: its middle 20 x 20 pixels
    int n = 0;
    for (int y = 150; y < 170; ++y)
      for (int x = 150; x < 170; ++x) {
        const Color c = static_cast<const Color*>(img.data)[y * 320 + x];
        n += c.r > 110 && c.r > c.b + 40 && c.g > c.b + 15;
      }
    gold[k] = static_cast<float>(n) / 400.0f;
    UnloadImage(img);
  }
  CHECK(gold[0] > 0.8f);
  CHECK(gold[1] > 0.8f);
  UnloadRenderTexture(rt);
  r.shutdown();
  st.shutdown();
  lib.shutdown();
}
