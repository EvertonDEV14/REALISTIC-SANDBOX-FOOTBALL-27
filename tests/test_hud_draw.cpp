// The HUD as drawn (needs a window): the substitution card shows the player
// coming on on top, with a green arrow pointing up, and the player going off
// below, with a red arrow pointing down; the free kick being aimed has the big
// square round the ball and the small one where the foot will meet it; the
// player's penalty has a slim bar at the bottom (the taker's style, what is
// happening, the keys) and no side panel; a replay has nothing of the match
// HUD over it, not even the scoreboard (a scene keeps the scoreboard).
#include <algorithm>
#include <cmath>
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

TEST_CASE("HUD desenhado: falta — quadrado grande em volta da bola e o quadrado pequeno onde o pé toca a bola") {
  if (!rsftest::uiWindow()) return;
  Database& db = drawDb();
  MatchConfig cfg;
  const Club* h = db.club("bra-flamengo");
  const Club* a = db.club("bra-palmeiras");
  REQUIRE(h && a);
  cfg.teams[0] = makeTeamSheet(db, *h, "home", autoLineup(db.squad(h->id), formationById("4-3-3"), 9));
  cfg.teams[1] = makeTeamSheet(db, *a, "away", autoLineup(db.squad(a->id), formationById("4-4-2"), 9));
  cfg.humanTeam = 0;
  cfg.halfMinutes = 5.0f;
  cfg.seed = 33;
  Match m(cfg);
  controls::HumanController hc;
  controls::ControlMap map = controls::defaultControls();
  controls::AimInfo aim;
  for (int k = 0; k < 60 * 12 && m.phase() != Phase::Play; ++k) {
    if (m.phase() == Phase::Kickoff && m.restart.taker >= 0 && m.restart.taker == m.controlled() && m.restart.ready)
      hc.orderKick(controls::Cmd::Pass, 0.3f);
    hc.frame(m, map, aim, kDt, true);
    m.setHumanCommand(hc.commandForStep(m));
    m.step();
  }
  REQUIRE(m.phase() == Phase::Play);
  Vector2 spot{static_cast<float>(m.attackDir(0)) * (kHalfLength - 23.0f), -3.0f};
  MatchAccess::startRestart(m, RestartKind::FreeKick, 0, spot);
  for (int k = 0; k < 3; ++k) {
    hc.frame(m, map, aim, kDt, true);
    m.setHumanCommand(hc.commandForStep(m));
    m.step();
  }
  REQUIRE(m.restart.taker == m.controlled());
  REQUIRE(m.skipRestartPrep());
  hc.frame(m, map, aim, kDt, true);
  REQUIRE(hc.freeKickAiming());
  const Vector2 contact{0.6f, -0.5f};  // bottom right: curls to the left, rises
  hc.setFreeKickContact(contact);
  hc.frame(m, map, aim, kDt, true);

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
  HudPrefs prefs;
  prefs.scoreboard = prefs.radar = prefs.playerPanel = prefs.opponentPanel = prefs.powerBar = prefs.passIndicator = false;
  prefs.playerName = false;
  prefs.opacity = 1.0f;
  // the camera behind the ball, looking at the goal
  Vector3 ball = m.ball.pos;
  float dir = static_cast<float>(m.attackDir(0));
  Camera3D cam{};
  cam.position = {ball.x - dir * 6.0f, 2.4f, ball.z};
  cam.target = {ball.x + dir * 10.0f, -2.0f, ball.z};  // (the ball a little below the middle, as the free-kick camera has it)
  cam.up = {0.0f, 1.0f, 0.0f};
  cam.fovy = 40.0f;
  cam.projection = CAMERA_PERSPECTIVE;
  HudShot shot([&] { hud.draw(m, hc, map, cam, prefs, false); });
  REQUIRE(shot.ok());

  Vector2 at = canvas::toVirtual(GetWorldToScreenEx(ball, cam, GetScreenWidth(), GetScreenHeight()));
  Rectangle frame = matchday::MatchHud::contactFrame(at, prefs.scale);
  Vector2 c{frame.x + frame.width * 0.5f, frame.y + frame.height * 0.5f};
  Vector2 k = matchday::MatchHud::contactMarker(frame, contact);
  auto lime = [](Color p) { return p.r > 170 && p.g > 190 && p.b < 150; };
  auto cyan = [](Color p) { return p.b > 170 && p.g > 150 && p.r < 120; };
  auto count = [&](Vector2 o, float half, auto is) {
    int n = 0;
    for (float y = o.y - half; y <= o.y + half; y += 1.0f)
      for (float x = o.x - half; x <= o.x + half; x += 1.0f) n += is(shot.at(x, y)) ? 1 : 0;
    return n;
  };
  int here = count(k, 15.0f, lime);
  int mirrored = count(Vector2{2.0f * c.x - k.x, 2.0f * c.y - k.y}, 15.0f, lime);  // top left: nothing there
  int corners = count(Vector2{frame.x + 6.0f, frame.y + 6.0f}, 6.0f, cyan) + count(Vector2{frame.x + frame.width - 6.0f, frame.y + frame.height - 6.0f}, 6.0f, cyan);
  std::printf("    bola na tela (%.0f, %.0f); quadrado pequeno em (%.0f, %.0f): %d px verde-limão; no lado oposto %d; cantos do quadrado grande %d px\n",
              at.x, at.y, k.x, k.y, here, mirrored, corners);
  CHECK(std::fabs(c.x - at.x) < 1.0f);  // round the ball
  CHECK(std::fabs(c.y - at.y) < 1.0f);
  CHECK(k.x > c.x && k.y > c.y);       // bottom right of it
  CHECK(here > 60);
  CHECK(mirrored < 5);
  CHECK(corners > 30);
}

TEST_CASE("HUD desenhado: pênalti do jogador — faixa embaixo com o estilo do cobrador, sem o painel lateral") {
  if (!rsftest::uiWindow()) return;
  Database& db = drawDb();
  MatchConfig cfg;
  const Club* h = db.club("bra-flamengo");
  const Club* a = db.club("bra-palmeiras");
  REQUIRE(h && a);
  cfg.teams[0] = makeTeamSheet(db, *h, "home", autoLineup(db.squad(h->id), formationById("4-3-3"), 9));
  cfg.teams[1] = makeTeamSheet(db, *a, "away", autoLineup(db.squad(a->id), formationById("4-4-2"), 9));
  cfg.humanTeam = 0;
  cfg.halfMinutes = 5.0f;
  cfg.seed = 35;
  Match m(cfg);
  controls::HumanController hc;
  controls::ControlMap map = controls::defaultControls();
  controls::AimInfo aim;
  auto frame = [&] {
    hc.frame(m, map, aim, kDt, true);
    m.setHumanCommand(hc.commandForStep(m));
    m.step();
  };
  for (int k = 0; k < 60 * 12 && m.phase() != Phase::Play; ++k) {
    if (m.phase() == Phase::Kickoff && m.restart.taker >= 0 && m.restart.taker == m.controlled() && m.restart.ready)
      hc.orderKick(controls::Cmd::Pass, 0.3f);
    frame();
  }
  REQUIRE(m.phase() == Phase::Play);
  for (int i = m.first(0); i < m.first(0) + kPlayersPerTeam; ++i)
    m.players[static_cast<size_t>(i)].info.penStyle = PenaltyStyle::Pause;
  Vector2 spot{static_cast<float>(m.attackDir(0)) * (kHalfLength - kPenaltySpot), 0.0f};
  MatchAccess::startRestart(m, RestartKind::Penalty, 0, spot);
  for (int k = 0; k < 60 * 12 && !hc.penaltyRingLive(); ++k) frame();
  REQUIRE(hc.penaltyRingLive());
  REQUIRE(hc.penaltyStyle() == PenaltyStyle::Pause);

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
  HudPrefs prefs;
  prefs.scoreboard = prefs.radar = prefs.playerPanel = prefs.opponentPanel = prefs.powerBar = prefs.passIndicator = false;
  prefs.playerName = false;
  prefs.opacity = 1.0f;
  Camera3D cam{};
  float dir = static_cast<float>(m.attackDir(0));
  cam.position = {spot.x - dir * 6.0f, 1.8f, 0.0f};
  cam.target = {spot.x + dir * 10.0f, 1.0f, 0.0f};
  cam.up = {0.0f, 1.0f, 0.0f};
  cam.fovy = 40.0f;
  cam.projection = CAMERA_PERSPECTIVE;
  HudShot shot([&] { hud.draw(m, hc, map, cam, prefs, true); });
  REQUIRE(shot.ok());

  auto lime = [](Color p) { return p.r > 170 && p.g > 190 && p.b < 150; };
  auto cyan = [](Color p) { return p.b > 170 && p.g > 150 && p.r < 120; };
  auto lit = [](Color p) { return p.r + p.g + p.b > 90; };
  auto count = [&](Rectangle r, auto is) {
    int n = 0;
    for (float y = r.y; y < r.y + r.height; y += 2.0f)
      for (float x = r.x; x < r.x + r.width; x += 2.0f) n += is(shot.at(x, y)) ? 1 : 0;
    return n;
  };
  const float s = prefs.scale;
  Rectangle bar = matchday::MatchHud::penaltyBarBox(s);
  // the bar: at the bottom, in the middle, clear of the player panels in the corners
  CHECK(bar.y + bar.height <= 1080.0f - 20.0f * s);
  CHECK(bar.y > 900.0f);
  CHECK(std::fabs(bar.x + bar.width * 0.5f - 960.0f) < 1.0f);
  CHECK(bar.width < 960.0f);
  // its cyan line on top, the style in lime on its first line (left half)
  int line = 0;
  for (float x = bar.x + 10.0f; x < bar.x + bar.width - 10.0f; x += 2.0f) line += cyan(shot.at(x, bar.y + 1.5f * s)) ? 1 : 0;
  int style = count(Rectangle{bar.x, bar.y + 6 * s, bar.width * 0.5f, 40 * s}, lime);
  // where the side panel was (right of the screen, 400 x 452): nothing now
  int side = count(Rectangle{1484.0f, 250.0f, 400.0f, 452.0f}, lit);
  std::printf("    faixa (%.0f, %.0f, %.0f x %.0f): linha ciano %d px, estilo em verde-limão %d px; lado direito %d px acesos\n", bar.x,
              bar.y, bar.width, bar.height, line, style, side);
  CHECK(line > static_cast<int>(bar.width * 0.4f));
  CHECK(style > 40);
  CHECK(side == 0);
}

TEST_CASE("HUD desenhado: no replay nada do HUD da partida, nem o placar nem o painel do gol; numa cena o placar fica") {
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
  cfg.seed = 37;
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
  // a goal (recorded as Match::onGoal does): its card open under the scoreboard
  GoalRecord g;
  g.team = 0;
  g.scorer = 9;
  g.minute = 12;
  const Player& scorer = m.players[9].info;
  g.scorerName = scorer.shortName.empty() ? scorer.name : scorer.shortName;
  m.teams[0].score++;
  m.stats.goals.push_back(g);
  for (int k = 0; k < 90; ++k) hud.update(m, 1.0f / 60.0f);  // 1.5 s: fully open
  REQUIRE(hud.goalCardActive());

  HudPrefs prefs;  // everything on
  prefs.opacity = 1.0f;
  controls::HumanController hc;
  controls::ControlMap map;
  Camera3D cam{};
  cam.position = {0.0f, 30.0f, 40.0f};
  cam.up = {0.0f, 1.0f, 0.0f};
  cam.fovy = 30.0f;
  HudShot live([&] { hud.draw(m, hc, map, cam, prefs, false); });
  HudShot scene([&] { hud.draw(m, hc, map, cam, prefs, false, matchday::HudMode::Scene); });
  HudShot replay([&] { hud.draw(m, hc, map, cam, prefs, false, matchday::HudMode::Replay); });
  REQUIRE(live.ok());
  REQUIRE(scene.ok());
  REQUIRE(replay.ok());

  auto lit = [](Color p) { return p.r + p.g + p.b > 90; };
  auto drawn = [](Color p) { return p.r != 0 || p.g != 0 || p.b != 0; };  // anything over the black background
  auto count = [](const HudShot& shot, Rectangle r, bool (*is)(Color)) {
    int n = 0;
    for (float y = r.y; y < r.y + r.height; y += 2.0f)
      for (float x = r.x; x < r.x + r.width; x += 2.0f) n += is(shot.at(x, y)) ? 1 : 0;
    return n;
  };
  const Rectangle board = matchday::hudScoreboardBox(prefs), card = matchday::hudEventArea(prefs);
  const Rectangle screen{0.0f, 0.0f, 1920.0f, 1080.0f};
  const int boardLive = count(live, board, lit), boardScene = count(scene, board, lit), boardReplay = count(replay, board, lit);
  const int cardScene = count(scene, card, lit), cardReplay = count(replay, card, lit);
  const int allLive = count(live, screen, drawn), allScene = count(scene, screen, drawn), allReplay = count(replay, screen, drawn);
  std::printf("    placar: %d px acesos ao vivo, %d na cena, %d no replay; painel do gol: %d na cena, %d no replay\n", boardLive,
              boardScene, boardReplay, cardScene, cardReplay);
  std::printf("    tela toda: %d px desenhados ao vivo, %d na cena, %d no replay\n", allLive, allScene, allReplay);
  // live play and a scene: the scoreboard (the clock, the teams, the score)
  // and the goal card under it
  CHECK(boardLive > 300);
  CHECK(boardScene > 300);
  CHECK(cardScene > 300);
  // a scene: only those (no panels or radar)
  CHECK(allScene < allLive);
  // a replay: nothing at all of the match HUD
  CHECK(boardReplay == 0);
  CHECK(cardReplay == 0);
  CHECK(allReplay == 0);
}
