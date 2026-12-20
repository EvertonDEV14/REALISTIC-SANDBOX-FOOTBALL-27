// The free kick as the player takes it (Etapa 3, P2 and 3.4): the camera
// behind the ball (the taker, the wall and the goal in the picture), the aim
// on the goal with the point of contact on the ball the keys move (the spin
// it gives), the preview of the trajectory, the kick kept until it can be
// taken, the run-up and the ball followed after the kick; skipping the
// preparation builds the wall at once.
#include <algorithm>
#include <cmath>
#include <vector>

#include "TestFramework.hpp"
#include "controls/HumanController.hpp"
#include "leagues/Database.hpp"
#include "match/Match.hpp"
#include "match/MatchAccess.hpp"
#include "match/TeamSheetBuilder.hpp"
#include "matchday/CameraDirector.hpp"
#include "raymath.h"
#include "render/MatchCamera.hpp"

using namespace rsf;
using namespace rsf::match;
using matchday::CameraShot;

namespace {

Database& uiDb() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("freekick-ui-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  return db;
}

MatchConfig uiConfig(uint64_t seed, int humanTeam) {
  Database& db = uiDb();
  const Club* h = db.club("bra-flamengo");
  const Club* a = db.club("bra-palmeiras");
  MatchConfig cfg;
  cfg.teams[0] = makeTeamSheet(db, *h, "home", autoLineup(db.squad(h->id), formationById("4-3-3"), 9));
  cfg.teams[1] = makeTeamSheet(db, *a, "away", autoLineup(db.squad(a->id), formationById("4-4-2"), 9));
  cfg.humanTeam = humanTeam;
  cfg.halfMinutes = 10.0f;
  cfg.seed = seed;
  return cfg;
}

// A match past its kick-off, run as the match screen runs it: the human's
// input read for the frame (no key held: the scripted input of the
// controller stands in for them), one simulation step, then the camera.
struct FreeKickScreen {
  Match m;
  controls::HumanController hc;
  controls::ControlMap map = controls::defaultControls();
  controls::AimInfo aim;
  render::MatchCamera cam;
  matchday::CameraDirector director;
  float aspect = 16.0f / 9.0f;

  FreeKickScreen(uint64_t seed, int humanTeam) : m(uiConfig(seed, humanTeam)) {
    for (int k = 0; k < 60 * 12 && m.phase() != Phase::Play; ++k) {
      if (m.phase() == Phase::Kickoff && m.restart.taker >= 0 && m.restart.taker == m.controlled() && m.restart.ready)
        hc.orderKick(controls::Cmd::Pass, 0.3f);
      frame();
    }
  }
  void frame() {
    hc.frame(m, map, aim, kDt, true);
    m.setHumanCommand(hc.commandForStep(m));
    m.step();
    matchday::CameraInputs in;
    in.ball = m.ball.pos;
    in.ballVel = m.ball.vel;
    in.hasFocus = m.controlled() >= 0;
    in.focus = in.hasFocus ? m.players[static_cast<size_t>(m.controlled())].body.pos : m.ballGround();
    in.taker = m.restart.taker >= 0 ? m.players[static_cast<size_t>(m.restart.taker)].body.pos : m.restart.spot;
    in.aspect = aspect;
    director.update(m, cam, in, kDt);
  }
  Vector3 screen(Vector3 p) const { return render::screenPoint(cam.camera(), p, aspect); }
  Vector2 spotFor(int team, float fromGoal, float side) const {
    return Vector2{static_cast<float>(m.attackDir(team)) * (kHalfLength - fromGoal), side};
  }
};

// Where a ball path crosses the plane x = goalX (interpolated), false if it never does.
bool crossingX(const std::vector<Vector3>& path, float goalX, Vector3* hit) {
  for (size_t k = 1; k < path.size(); ++k) {
    float a = path[k - 1].x - goalX, b = path[k].x - goalX;
    if ((a <= 0.0f) != (b <= 0.0f)) {
      *hit = Vector3Lerp(path[k - 1], path[k], a / (a - b));
      return true;
    }
  }
  return false;
}

// Largest sideways distance (either way) of a path from the straight line
// between its first point and `end`, on the ground.
float bend(const std::vector<Vector3>& path, Vector3 end) {
  Vector2 a{path[0].x, path[0].z};
  Vector2 d = norm(Vector2{end.x - a.x, end.z - a.y});
  float best = 0.0f;
  for (const Vector3& p : path) best = std::max(best, std::fabs((p.x - a.x) * -d.y + (p.z - a.y) * d.x));
  return best;
}

bool onScreen(Vector3 s, float margin) {
  return s.z > 0.5f && s.x > margin && s.x < 1.0f - margin && s.y > margin && s.y < 1.0f - margin;
}

}  // namespace

TEST_CASE("falta (jogador): mira no gol, ponto de contato pelas teclas, prévia exata e o chute guardado até a cobrança") {
  FreeKickScreen s(31, 0);
  Match& m = s.m;
  REQUIRE(m.phase() == Phase::Play);
  Vector2 spot = s.spotFor(0, 23.0f, -4.0f);
  MatchAccess::startRestart(m, RestartKind::FreeKick, 0, spot);
  s.frame();
  s.frame();
  REQUIRE(m.restart.taker == m.controlled());  // the human takes it
  int taker = m.restart.taker;
  CHECK(!s.hc.freeKickAiming());  // he is still on his way to the ball
  REQUIRE(m.skipRestartPrep());

  // the cursor on the far top corner
  Vector2 g = m.oppGoal(0);
  Vector3 corner{g.x, 2.0f, 2.6f};
  s.aim.goalValid = true;
  s.aim.goalPlane = corner;
  s.frame();
  REQUIRE(s.hc.freeKickAiming());
  CHECK(Vector3Distance(s.hc.freeKickTarget(), corner) < 1e-4f);
  CHECK(s.hc.freeKickCurl() == 0.0f);  // a new free kick: through the middle of the ball
  CHECK(s.hc.freeKickDip() == 0.0f);
  CHECK(s.hc.freeKickContact().x == 0.0f);
  CHECK(s.hc.freeKickContact().y == 0.0f);
  // the order: a shot shaped with the point of contact chosen, at the point aimed
  KickOrder o = s.hc.freeKickOrder(m, 0.7f, false, false);
  CHECK(o.shaped);
  CHECK(o.contactSet);
  CHECK(o.type == KickType::Shot);
  CHECK(std::fabs(o.target.x - g.x) < 1e-4f);
  CHECK(std::fabs(o.target.y - corner.z) < 1e-4f);
  CHECK(std::fabs(0.15f + o.aimHeight * (kGoalHeight - 0.35f) - corner.y) < 1e-3f);
  CHECK(s.hc.freeKickOrder(m, 0.7f, false, true).type == KickType::LowShot);
  CHECK(s.hc.freeKickOrder(m, 0.7f, true, false).type == KickType::Finesse);
  // the preview is that kick without its error, and it goes where it was aimed
  std::vector<Vector3> straight = s.hc.freeKickPath();
  std::vector<Vector3> exact = m.previewKick(taker, o);
  REQUIRE(!straight.empty());
  REQUIRE(straight.size() == exact.size());
  for (size_t k = 0; k < exact.size(); ++k) CHECK(Vector3Distance(straight[k], exact[k]) < 1e-4f);
  Vector3 hit;
  REQUIRE(crossingX(straight, g.x, &hit));
  CHECK(std::fabs(hit.z - corner.z) < 0.15f);
  CHECK(std::fabs(hit.y - corner.y) < 0.15f);

  // the point of contact from the keys (struck on the left of the ball, over
  // the middle: it curls to the right and dips); the preview follows, still
  // on target, and the taker goes to the start of the run-up that needs
  float before = dist(m.restart.mark, m.restart.spot);
  s.hc.setFreeKickSpin(0.6f, 0.5f);
  s.frame();
  CHECK(s.hc.freeKickCurl() == 0.6f);
  CHECK(s.hc.freeKickDip() == 0.5f);
  CHECK(s.hc.freeKickContact().x == -0.6f);
  CHECK(s.hc.freeKickContact().y == 0.5f);
  CHECK(m.restart.contactSet);
  CHECK(dist(m.restart.contact, s.hc.freeKickContact()) < 1e-6f);
  CHECK(std::fabs(dist(m.restart.mark, m.restart.spot) - before) > 0.05f);
  o = s.hc.freeKickOrder(m, 0.7f, false, false);
  CHECK(o.curl == 0.6f);
  CHECK(o.dip == 0.5f);
  CHECK(o.contactSet);
  CHECK(dist(o.contact, Vector2{-0.6f, 0.5f}) < 1e-6f);
  // the small square stays on the ball (the unit disk)
  s.hc.setFreeKickContact(Vector2{2.0f, 2.0f});
  CHECK(std::fabs(len(s.hc.freeKickContact()) - 1.0f) < 1e-5f);
  CHECK(std::fabs(s.hc.freeKickContact().x - s.hc.freeKickContact().y) < 1e-5f);
  s.hc.setFreeKickSpin(0.6f, 0.5f);
  s.frame();
  std::vector<Vector3> curled = s.hc.freeKickPath();
  REQUIRE(crossingX(curled, g.x, &hit));
  CHECK(std::fabs(hit.z - corner.z) < 0.15f);
  CHECK(std::fabs(hit.y - corner.y) < 0.15f);
  CHECK(bend(curled, hit) > bend(straight, hit) + 0.2f);

  // the shot is ordered before the wall is ready (here: at once): it is kept
  // and the run-up starts when it can; during it the aim is fixed, no preview
  s.hc.orderKick(controls::Cmd::Shoot, 0.72f);
  s.frame();  // the button released: the order goes with this frame's aim
  bool ran = false, fixed = true, noPath = true;
  for (int k = 0; k < 60 * 8 && m.phase() == Phase::Restart; ++k) {
    s.aim.goalPlane = Vector3{g.x, 0.4f, -2.0f};  // the cursor moves after the order: nothing changes
    bool running = m.restart.stage == PrepStage::RunUp;  // what the controller sees this frame
    s.frame();
    if (running) {
      ran = true;
      fixed = fixed && s.hc.freeKickAiming() && Vector3Distance(s.hc.freeKickTarget(), corner) < 1e-4f;
      noPath = noPath && s.hc.freeKickPath().empty();
    }
  }
  REQUIRE(m.phase() == Phase::Play);
  CHECK(ran);
  CHECK(fixed);
  CHECK(noPath);
  CHECK(m.lastKicker == taker);
  CHECK(m.lastKickType == KickType::Shot);
  CHECK(!m.restart.runQueued);
  CHECK(std::fabs(m.ball.spin.y) > 5.0f);  // struck with the curl chosen
  s.frame();
  CHECK(!s.hc.freeKickAiming());
}

TEST_CASE("falta: um chute pedido na volta à marca espera a barreira e sai uma vez só") {
  FreeKickScreen s(32, 0);
  Match& m = s.m;
  REQUIRE(m.phase() == Phase::Play);
  MatchAccess::startRestart(m, RestartKind::FreeKick, 0, s.spotFor(0, 25.0f, 3.0f));
  int taker = m.restart.taker;
  // the preparation as it goes, up to the walk back to the mark
  for (int k = 0; k < 60 * 25 && m.restart.stage != PrepStage::StepBack; ++k) s.frame();
  REQUIRE(m.restart.stage == PrepStage::StepBack);
  REQUIRE(taker == m.controlled());
  s.frame();
  REQUIRE(m.restart.stage == PrepStage::StepBack);
  REQUIRE(s.hc.freeKickAiming());
  s.hc.orderKick(controls::Cmd::Shoot, 0.7f);
  s.frame();
  CHECK(m.restart.runQueued);
  CHECK(m.restart.stage == PrepStage::StepBack);  // he gets to his mark first
  int kicks = 0;
  bool setFirst = false;
  for (int k = 0; k < 60 * 12 && m.phase() == Phase::Restart; ++k) {
    PrepStage before = m.restart.stage;
    s.frame();
    if (before == PrepStage::Set && m.restart.stage == PrepStage::RunUp) setFirst = true;
    for (const MatchEvent& e : m.events) kicks += e.type == EventType::Kick && e.player == taker ? 1 : 0;
  }
  REQUIRE(m.phase() == Phase::Play);
  CHECK(setFirst);
  CHECK(m.lastKicker == taker);
  CHECK(!m.restart.runQueued);
  // a moment more: the order was used up, he does not kick again by himself
  for (int k = 0; k < 30; ++k) {
    s.frame();
    for (const MatchEvent& e : m.events) kicks += e.type == EventType::Kick && e.player == taker ? 1 : 0;
  }
  CHECK_EQ(kicks, 1);
}

TEST_CASE("falta: pular a preparação monta a barreira e põe todos no lugar, de pé, sem ninguém a menos de 9,15 m") {
  for (uint64_t seed : {41u, 42u}) {
    FreeKickScreen s(seed, -1);
    Match& m = s.m;
    REQUIRE(m.phase() == Phase::Play);
    Vector2 spot = s.spotFor(1, 21.0f, seed == 41u ? -6.0f : 5.0f);
    MatchAccess::startRestart(m, RestartKind::FreeKick, 1, spot);
    for (int k = 0; k < 40; ++k) s.frame();  // the preparation has begun
    REQUIRE(m.restart.stage == PrepStage::Fetch);
    float clock = m.clockSeconds();
    int goals0 = m.teams[0].score + m.teams[1].score;
    REQUIRE(m.skipRestartPrep());
    // the wall: built at 9.15 m, shoulder to shoulder, between the ball and the goal
    const RestartState& r = m.restart;
    REQUIRE(r.wallCount >= 3);
    Vector2 goal = m.oppGoal(1);
    for (int w = 0; w < r.wallCount; ++w) {
      const Body& b = m.players[static_cast<size_t>(r.wall[w])].body;
      CHECK(std::fabs(dist(b.pos, spot) - kWallDistance) < 0.6f);
      CHECK(dist(b.pos, goal) < dist(spot, goal));
      CHECK(len(b.vel) < 1e-4f);
      CHECK(b.act == Act::None);
    }
    // nobody of the defending side but the wall within 9.15 m; nobody on the ground
    for (int k = 0; k < kPlayersPerTeam; ++k) {
      int j = m.first(0) + k;
      const MatchPlayer& p = m.players[static_cast<size_t>(j)];
      if (!p.active || p.keeper) continue;
      bool wall = false;
      for (int w = 0; w < r.wallCount; ++w) wall = wall || r.wall[w] == j;
      if (!wall) CHECK(dist(p.body.pos, spot) > kWallDistance - 0.05f);
    }
    // the clock and the score untouched; the kick still comes, once, from the spot
    CHECK(m.clockSeconds() == clock);
    CHECK(m.teams[0].score + m.teams[1].score == goals0);
    int kicks = 0;
    float readyAt = -1.0f;
    for (int k = 0; k < 60 * 12 && m.phase() == Phase::Restart; ++k) {
      s.frame();
      if (readyAt < 0.0f && m.restart.ready) readyAt = static_cast<float>(k) / 60.0f;
      for (const MatchEvent& e : m.events) kicks += e.type == EventType::Kick ? 1 : 0;
    }
    CHECK(readyAt >= 0.0f);
    CHECK(readyAt < 0.5f);  // nobody had to walk anywhere
    REQUIRE(m.phase() == Phase::Play);
    CHECK_EQ(kicks, 1);
  }
}

TEST_CASE("câmera de falta: atrás da bola com cobrador, barreira e gol na tela; bola acompanhada e volta ao jogo") {
  for (int team : {0, 1}) {
    // the player's free kick: it waits for him (the CPU would kick it at once)
    FreeKickScreen s(51 + static_cast<uint64_t>(team), team);
    Match& m = s.m;
    REQUIRE(m.phase() == Phase::Play);
    Vector2 spot = s.spotFor(team, 24.0f, team == 0 ? -7.0f : 4.0f);
    MatchAccess::startRestart(m, RestartKind::FreeKick, team, spot);
    REQUIRE(m.skipRestartPrep());
    std::vector<CameraShot> seq{s.director.shot()};
    int aimFrames = 0, outOfPicture = 0;
    for (int k = 0; k < 60 * 4; ++k) {
      s.frame();
      if (s.director.shot() != seq.back()) seq.push_back(s.director.shot());
      if (s.director.shot() != CameraShot::FreeKickAim || k < 90) continue;  // after the move into the framing
      ++aimFrames;
      // the ball, the taker at his mark (head and feet), the wall and the goal
      Vector2 tk = m.players[static_cast<size_t>(m.restart.taker)].body.pos;
      Vector2 goal = m.oppGoal(team);
      bool ok = onScreen(s.screen(m.ball.pos), 0.05f) && onScreen(s.screen({tk.x, 1.8f, tk.y}), 0.02f) &&
                onScreen(s.screen({tk.x, 0.0f, tk.y}), 0.02f) && onScreen(s.screen({goal.x, 2.44f, 3.66f}), 0.02f) &&
                onScreen(s.screen({goal.x, 2.44f, -3.66f}), 0.02f) && onScreen(s.screen({goal.x, 0.0f, 0.0f}), 0.02f);
      for (int w = 0; w < m.restart.wallCount; ++w) {
        Vector2 p = m.players[static_cast<size_t>(m.restart.wall[w])].body.pos;
        ok = ok && onScreen(s.screen({p.x, 1.0f, p.y}), 0.02f);
      }
      // the ball low in the picture, the goal above it, the taker's feet over the panel
      ok = ok && s.screen(m.ball.pos).y > 0.5f && s.screen({goal.x, 2.44f, 0.0f}).y < 0.45f &&
           s.screen({tk.x, 0.0f, tk.y}).y < 0.82f;
      if (!ok) ++outOfPicture;
    }
    CHECK(aimFrames > 60);
    CHECK_EQ(outOfPicture, 0);
    REQUIRE(s.hc.freeKickAiming());
    s.aim.goalValid = true;
    s.aim.goalPlane = Vector3{m.oppGoal(team).x, 1.6f, 2.0f};
    s.frame();
    s.hc.orderKick(controls::Cmd::Shoot, 0.7f);
    // the kick is followed, then the main camera comes back
    bool back = false;
    for (int k = 0; k < 60 * 10 && !back; ++k) {
      s.frame();
      if (s.director.shot() != seq.back()) seq.push_back(s.director.shot());
      back = s.director.shot() == CameraShot::Play;
    }
    CHECK(back);
    REQUIRE(seq.size() >= 4);
    CHECK(seq[0] == CameraShot::Play);
    CHECK(seq[1] == CameraShot::FreeKickAim);
    CHECK(seq[2] == CameraShot::FreeKickFlight);
    CHECK(seq[3] == CameraShot::Play);
  }
}
