// The HUD as drawn (needs a window): the substitution card shows the player
// coming on on top, with a green arrow pointing up, and the player going off
// below, with a red arrow pointing down.
#include <algorithm>
#include <cstdio>
#include <functional>
#include <string>

#include "TestFramework.hpp"
#include "TestWindow.hpp"
#include "graphics/Canvas.hpp"
#include "leagues/Database.hpp"
#include "match/Match.hpp"
#include "match/MatchAccess.hpp"
#include "match/TeamSheetBuilder.hpp"
#include "matchday/MatchHud.hpp"
#include "matchday/ViewOptions.hpp"
#include "raylib.h"
#include "rlgl.h"

using namespace rsf;
using namespace rsf::match;

namespace {

Database& drawDb() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("hud-draw-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  return db;
}

// The HUD of one frame, read back from a render texture the size of the window.
class HudShot {
 public:
  explicit HudShot(const std::function<void()>& draw) {
    w_ = GetRenderWidth();
    h_ = GetRenderHeight();
    RenderTexture2D rt = LoadRenderTexture(w_, h_);
    canvas::update();
    rlDisableBackfaceCulling();  // as App::frame leaves it for the interface
    BeginTextureMode(rt);
    ClearBackground(BLACK);
    canvas::begin();
    draw();
    canvas::end();
    EndTextureMode();
    img_ = LoadImageFromTexture(rt.texture);
    ImageFlipVertical(&img_);
    ImageFormat(&img_, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    UnloadRenderTexture(rt);
  }
  ~HudShot() {
    if (img_.data) UnloadImage(img_);
  }
  HudShot(const HudShot&) = delete;
  HudShot& operator=(const HudShot&) = delete;
  bool ok() const { return img_.data != nullptr && img_.width == w_ && img_.height == h_; }
  // pixel under a point of the virtual 1920x1080 canvas
  Color at(float vx, float vy) const {
    Vector2 s = canvas::toScreen({vx, vy});
    int x = std::clamp(static_cast<int>(s.x), 0, w_ - 1), y = std::clamp(static_cast<int>(s.y), 0, h_ - 1);
    return static_cast<const Color*>(img_.data)[static_cast<size_t>(y) * static_cast<size_t>(w_) + static_cast<size_t>(x)];
  }

 private:
  int w_ = 0, h_ = 0;
  Image img_{};
};

bool green(Color c) { return c.g > 120 && c.g > c.r + 60 && c.g > c.b + 30; }
bool red(Color c) { return c.r > 150 && c.r > c.g + 90 && c.r > c.b + 60; }

// Width (virtual px) of the pixels of one colour along a line across a box.
float runWidth(const HudShot& shot, Rectangle box, float frac, bool (*is)(Color)) {
  float y = box.y + box.height * frac, n = 0.0f;
  for (float x = box.x; x < box.x + box.width; x += 0.5f) n += is(shot.at(x, y)) ? 0.5f : 0.0f;
  return n;
}

}  // namespace

TEST_CASE("HUD desenhado: cartão de substituição com seta verde para cima (entra) em cima e seta vermelha para baixo (sai) embaixo") {
  if (!rsftest::uiWindow()) return;
  Database& db = drawDb();
  MatchConfig cfg;
  const Club* h = db.club("bra-flamengo");
  const Club* a = db.club("bra-palmeiras");
  REQUIRE(h && a);
  cfg.teams[0] = makeTeamSheet(db, *h, "home", autoLineup(db.squad(h->id), formationById("4-3-3"), 9));
  cfg.teams[1] = makeTeamSheet(db, *a, "away", autoLineup(db.squad(a->id), formationById("4-4-2"), 9));
  cfg.humanTeam = -1;
  cfg.cpuSubstitutions = false;
  cfg.halfMinutes = 5.0f;
  cfg.seed = 31;
  Match m(cfg);
  matchday::MatchBundle b;
  b.config = cfg;
  b.clubIds = {"bra-flamengo", "bra-palmeiras"};
  b.names = {"Flamengo", "Palmeiras"};
  b.shortNames = {"FLA", "PAL"};
  b.colors = {Rgb{200, 16, 46}, Rgb{0, 104, 56}};
  b.textColors = {Rgb{255, 255, 255}, Rgb{255, 255, 255}};
  b.competition = "Amistoso";
  matchday::MatchHud hud;
  hud.init(b, db);
  MatchAccess::endHalf(m);
  REQUIRE(m.requestSubstitution(0, 8, 0) == SubCheck::Ok);
  m.continueAfterBreak();
  hud.update(m, 1.0f / 60.0f);
  for (int k = 0; k < 90; ++k) hud.update(m, 1.0f / 60.0f);  // 1.5 s: fully open
  REQUIRE(hud.subCardActive());

  HudPrefs prefs;  // only the event area under the scoreboard
  prefs.scoreboard = prefs.radar = prefs.playerPanel = prefs.opponentPanel = prefs.powerBar = prefs.passIndicator = false;
  prefs.playerName = false;
  prefs.opacity = 1.0f;
  controls::HumanController hc;
  controls::ControlMap map;
  Camera3D cam{};
  cam.position = {0.0f, 30.0f, 40.0f};
  cam.up = {0.0f, 1.0f, 0.0f};
  cam.fovy = 30.0f;
  HudShot shot([&] { hud.draw(m, hc, map, cam, prefs, false); });
  REQUIRE(shot.ok());

  // the card's rows under its header (34 px), 38 px each, at scale 1
  Rectangle area = matchday::hudEventArea(prefs);
  const float s = prefs.scale, headH = 34 * s, rowH = 38 * s;
  Rectangle onRow{area.x, area.y + headH, area.width, rowH}, offRow{area.x, area.y + headH + rowH, area.width, rowH};
  int onGreen = 0, onRed = 0, offGreen = 0, offRed = 0;
  for (float y = onRow.y + 2; y < onRow.y + rowH - 2; y += 1.0f)
    for (float x = onRow.x; x < onRow.x + 60 * s; x += 1.0f) {
      Color c = shot.at(x, y);
      onGreen += green(c);
      onRed += red(c);
    }
  for (float y = offRow.y + 2; y < offRow.y + rowH - 2; y += 1.0f)
    for (float x = offRow.x; x < offRow.x + 60 * s; x += 1.0f) {
      Color c = shot.at(x, y);
      offGreen += green(c);
      offRed += red(c);
    }
  std::printf("    entra: %d px verdes, %d vermelhos; sai: %d verdes, %d vermelhos\n", onGreen, onRed, offGreen, offRed);
  CHECK(onGreen > 150);
  CHECK(onRed == 0);
  CHECK(offRed > 150);
  CHECK(offGreen == 0);

  // the arrows: narrow at the tip, wide at the base of the head
  Rectangle upBox{onRow.x + 16 * s, onRow.y + (rowH - 22 * s) * 0.5f, 24 * s, 22 * s};
  Rectangle downBox{offRow.x + 16 * s, offRow.y + (rowH - 22 * s) * 0.5f, 24 * s, 22 * s};
  float upTip = runWidth(shot, upBox, 0.12f, green), upBase = runWidth(shot, upBox, 0.5f, green);
  float upStem = runWidth(shot, upBox, 0.85f, green);
  float downTip = runWidth(shot, downBox, 0.88f, red), downBase = runWidth(shot, downBox, 0.5f, red);
  float downStem = runWidth(shot, downBox, 0.15f, red);
  std::printf("    seta verde: ponta %.1f, base %.1f, haste %.1f; seta vermelha: ponta %.1f, base %.1f, haste %.1f\n", upTip,
              upBase, upStem, downTip, downBase, downStem);
  CHECK(upTip < upBase * 0.6f);
  CHECK(upStem > 2.0f && upStem < upBase * 0.7f);
  CHECK(downTip < downBase * 0.6f);
  CHECK(downStem > 2.0f && downStem < downBase * 0.7f);

  // the header in the club's colour above the rows
  Color head = shot.at(area.x + area.width - 120 * s, area.y + 6 * s);
  CHECK(head.r > 150 && head.g < 60);
  // the names in white (coming on) over the dark rows
  int bright = 0;
  for (float x = onRow.x + 110 * s; x < onRow.x + area.width - 60 * s; x += 1.0f) {
    Color c = shot.at(x, onRow.y + rowH * 0.5f);
    bright += (c.r > 200 && c.g > 200 && c.b > 200);
  }
  CHECK(bright > 10);
}
