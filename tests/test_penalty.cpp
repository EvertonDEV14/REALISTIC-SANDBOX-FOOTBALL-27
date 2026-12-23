// The penalty (Etapa 3, P2): the taker waits at the start of an angled
// run-up; a circle round the ball grows and shrinks and the size it has when
// the shot is released decides how true the strike goes (green and small:
// true; red and large: wide); six ways of taking it (item 3.3: the
// traditional run-up, the stutter, the short run, the pause, the long run,
// the short steps), each player with his own, that run up differently and
// that the keeper reads differently; a keeper who goes early in a stutter is
// punished by a taker who keeps his nerve; the aim, shown or hidden, moved
// by the mouse or the keys; and the walk up to the spot can be skipped.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "TestFramework.hpp"
#include "controls/HumanController.hpp"
#include "leagues/Database.hpp"
#include "match/Kick.hpp"
#include "match/Match.hpp"
#include "match/MatchAccess.hpp"
#include "match/RestartZones.hpp"
#include "match/TeamSheetBuilder.hpp"
#include "matchday/MatchSession.hpp"
#include "render/MatchScene.hpp"

using namespace rsf;
using namespace rsf::match;
using controls::HumanController;

namespace {

Database& penDb() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("penalty-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  return db;
}

MatchConfig penConfig(uint64_t seed, int humanTeam) {
  Database& db = penDb();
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
// input for the frame (no key held: the scripted input of the controller
// and `aim` stand in for the mouse), then one simulation step.
struct PenaltyScreen {
  Match m;
  HumanController hc;
  controls::ControlMap map = controls::defaultControls();
  controls::AimInfo aim;

  PenaltyScreen(uint64_t seed, int humanTeam) : m(penConfig(seed, humanTeam)) {
    for (int k = 0; k < 60 * 12 && m.phase() != Phase::Play; ++k) {
      if (m.phase() == Phase::Kickoff && m.restart.taker >= 0 && m.restart.taker == m.controlled() && m.restart.ready)
        hc.orderKick(controls::Cmd::Pass, 0.3f);
      frame();
    }
  }
  // One frame; true when the penalty was struck in it.
  bool frame() {
    hc.frame(m, map, aim, kDt, true);
    m.setHumanCommand(hc.commandForStep(m));
    m.step();
    for (const MatchEvent& e : m.events)
      if (e.type == EventType::Kick && e.extra == static_cast<int>(KickType::Penalty)) return true;
    return false;
  }
  Vector2 spot(int team) const { return Vector2{static_cast<float>(m.attackDir(team)) * (kHalfLength - kPenaltySpot), 0.0f}; }
  void aimAt(int team, float z, float y) {
    aim.goalValid = true;
    aim.goalPlane = Vector3{goalLineX(m.attackDir(team)), y, z};
  }
};

// The spread of 400 penalties struck at the moment `timing` of the circle
// (-1: none), in the style given: the mean error angle and how many cross
// the line inside the goal (aimed 0.6 m inside the post, at mid height).
// The same random draws for every call, so that only the factors differ.
struct Spread {
  double meanError = 0.0;
  double meanSpeed = 0.0;  // m/s off the foot
  int inside = 0;
};
Spread penaltySpread(float timing, PenaltyStyle style) {
  BallPhysics physics;
  Rng rng(23);
  Player pl;
  pl.attributes.set(Attr::Finishing, 80);
  pl.attributes.set(Attr::ShotPower, 80);
  pl.attributes.set(Attr::Composure, 75);
  Skills sk = skillsFrom(pl);
  Spread out;
  for (int k = 0; k < 400; ++k) {
    KickInput in;
    in.order.type = KickType::Penalty;
    in.order.target = Vector2{kHalfLength, kGoalHalfWidth - 0.6f};
    in.order.power = 0.7f;
    in.order.aimHeight = 0.35f;
    in.order.timing = timing;
    in.order.penStyle = style;
    in.ballPos = Vector3{kHalfLength - kPenaltySpot, kBallRadius, 0.0f};
    in.playerFacing = 0.0f;
    in.attackDir = 1;
    in.sk = &sk;
    KickResult r = solveKick(in, physics, rng);
    out.meanError += r.errorAngle / 400.0;
    out.meanSpeed += std::sqrt(r.vel.x * r.vel.x + r.vel.y * r.vel.y + r.vel.z * r.vel.z) / 400.0;
    BallState b;
    b.pos = in.ballPos;
    b.vel = r.vel;
    b.spin = r.spin;
    b.onGround = false;
    Vector3 hit;
    if (physics.timeToPlaneX(b, kHalfLength, 3.0f, &hit) >= 0.0f && std::fabs(hit.z) < kGoalHalfWidth - kBallRadius &&
        hit.y < kGoalHeight - kBallRadius)
      ++out.inside;
  }
  return out;
}

// A CPU x CPU penalty for team 0: once the taker starts his run-up, his
// style (and the moment of the circle, and where he aims) are the ones
// given. What happened on the way to the kick.
struct RunUp {
  bool struck = false;
  float runTime = 0.0f;        // from the start of the run-up to the strike
  float slowest = 99.0f;       // the taker's lowest speed 1.2-2.2 m from the ball
  float slowestNear = 99.0f;   //   and in the last 2.2 m (up to the strike)
  float slowestAt = 99.0f;     //   how far from the ball that was
  float takerFromSpot = 99.0f; // at the strike
  float stutter = -1.0f;       // how long the stop had lasted at the strike
  bool atMarkWhenReady = false;
  bool keeperOnLineWhenReady = false;
  int keeperEarly = -1;
  bool keeperDivingAtKick = false;
  float keeperDiveSide = 0.0f;  // + towards +Z
  float keeperFromLine = 0.0f;  // at the strike
  float ballSide = 0.0f;        // + towards +Z, just after the strike
  float ballSpeed = 0.0f;       // just after the strike
  float markFromSpot = 0.0f;    // the start of his run-up, when he was ready
  float minStepScale = 1.0f;    // the shortest his steps got in the run-up (Body::stepScale)
  float maxStepScale = 0.0f;
};

RunUp runPenalty(PenaltyScreen& s, PenaltyStyle style, float targetZ, const std::function<void(Match&)>& eachStep = {}) {
  Match& m = s.m;
  RunUp r;
  MatchAccess::startRestart(m, RestartKind::Penalty, 0, s.spot(0));
  m.setPenaltyStyle(style);  // as the taker decided it: from that mark
  bool running = false, wasReady = false;
  int gk = m.keeperOf(1);
  float lineX = static_cast<float>(m.attackDir(0)) * (kHalfLength - 0.25f);
  for (int f = 0; f < 60 * 25; ++f) {
    if (eachStep) eachStep(m);
    bool struck = s.frame();
    const RestartState& rs = m.restart;
    if (!wasReady && rs.ready && rs.kind == RestartKind::Penalty) {
      wasReady = true;
      r.atMarkWhenReady = dist(m.players[static_cast<size_t>(rs.taker)].body.pos, rs.mark) < 0.5f;
      r.markFromSpot = dist(rs.mark, s.spot(0));
      r.keeperOnLineWhenReady = std::fabs(m.players[static_cast<size_t>(gk)].body.pos.x - lineX) < 0.8f;
    }
    if (!running && m.phase() == Phase::Restart && rs.stage == PrepStage::RunUp) {
      running = true;
      CHECK(rs.runOrder.penStyle == style);
      m.restart.runOrder.timing = 0.3f;
      m.restart.runOrder.target = Vector2{goalLineX(m.attackDir(0)), targetZ};
      m.restart.runOrder.aimHeight = 0.3f;
    }
    if (running && !struck) {
      r.runTime += kDt;
      const MatchPlayer& tk = m.players[static_cast<size_t>(rs.taker)];
      float d = dist(tk.body.pos, m.ballGround());
      if (d > 1.2f && d < 2.2f) r.slowest = std::min(r.slowest, len(tk.body.vel));
      if (d < 2.2f && len(tk.body.vel) < r.slowestNear) r.slowestNear = len(tk.body.vel), r.slowestAt = d;
      r.minStepScale = std::min(r.minStepScale, tk.body.stepScale);
      r.maxStepScale = std::max(r.maxStepScale, tk.body.stepScale);
      r.stutter = rs.stutter;
      r.keeperEarly = rs.keeperEarly;
    }
    if (struck) {
      r.struck = true;
      int tk = m.lastKicker;
      r.takerFromSpot = dist(m.players[static_cast<size_t>(tk)].body.pos, s.spot(0));
      const Body& k = m.players[static_cast<size_t>(gk)].body;
      r.keeperDivingAtKick = k.act == Act::GkDive;
      r.keeperDiveSide = k.act == Act::GkDive ? k.actDir.y : 0.0f;
      r.keeperFromLine = std::fabs(k.pos.x - lineX);
      r.ballSide = m.ball.vel.z;
      r.ballSpeed = std::sqrt(m.ball.vel.x * m.ball.vel.x + m.ball.vel.y * m.ball.vel.y + m.ball.vel.z * m.ball.vel.z);
      break;
    }
  }
  return r;
}

}  // namespace

TEST_CASE("pênalti: o momento do círculo decide a precisão — verde certeiro, vermelho espalhado") {
  Spread green = penaltySpread(0.0f, PenaltyStyle::Normal);
  Spread none = penaltySpread(-1.0f, PenaltyStyle::Normal);
  Spread mid = penaltySpread(0.5f, PenaltyStyle::Normal);
  Spread red = penaltySpread(1.0f, PenaltyStyle::Normal);
  std::printf("    erro médio (mrad): verde %.1f, sem círculo %.1f, meio %.1f, vermelho %.1f; no gol: %d / %d / %d / %d de 400\n",
              green.meanError * 1000.0, none.meanError * 1000.0, mid.meanError * 1000.0, red.meanError * 1000.0, green.inside,
              none.inside, mid.inside, red.inside);
  CHECK(green.meanError < none.meanError);
  CHECK(none.meanError < red.meanError);
  CHECK(mid.meanError < red.meanError);
  CHECK(red.meanError > 3.0 * green.meanError);
  // released in the green, aimed inside the post: on target almost always
  CHECK(green.inside >= 390);
  // in the red many go wide or over
  CHECK(red.inside < green.inside - 40);
  // the stutter and the quick one: a little less true than the normal at the
  // same moment of the circle, never a lottery
  Spread stutter = penaltySpread(0.5f, PenaltyStyle::Stutter);
  Spread quick = penaltySpread(0.5f, PenaltyStyle::Quick);
  CHECK(stutter.meanError > mid.meanError);
  CHECK(quick.meanError > mid.meanError);
  CHECK(stutter.meanError < 1.3 * mid.meanError);
  CHECK(quick.meanError < 1.3 * mid.meanError);
}

TEST_CASE("pênalti: corrida de cada estilo — da marca, a rápida mais curta, a paradinha com uma parada perto da bola") {
  RunUp runs[kPenaltyStyleCount];
  for (int k = 0; k < kPenaltyStyleCount; ++k) {
    PenaltyScreen s(61, -1);
    runs[k] = runPenalty(s, static_cast<PenaltyStyle>(k), 2.5f);
    const RunUp& r = runs[k];
    REQUIRE(r.struck);
    // he waited at the start of his run-up, the keeper on his line
    CHECK(r.atMarkWhenReady);
    CHECK(r.keeperOnLineWhenReady);
    // and struck it at the ball
    CHECK(r.takerFromSpot < 1.0f);
  }
  const RunUp& normal = runs[static_cast<int>(PenaltyStyle::Normal)];
  const RunUp& stutter = runs[static_cast<int>(PenaltyStyle::Stutter)];
  const RunUp& quick = runs[static_cast<int>(PenaltyStyle::Quick)];
  std::printf("    corrida: normal %.2f s, paradinha %.2f s, rápida %.2f s; menor velocidade perto da bola: %.2f / %.2f / %.2f m/s\n",
              normal.runTime, stutter.runTime, quick.runTime, normal.slowest, stutter.slowest, quick.slowest);
  CHECK(quick.runTime + 0.3f < normal.runTime);
  CHECK(normal.runTime + 0.3f < stutter.runTime);
  // the stutter: he all but stops a stride and a half out, and strikes it after the stop
  CHECK(stutter.slowest < 0.8f);
  CHECK(stutter.stutter >= kPenaltyStutter);
  CHECK(normal.slowest > 2.0f);
}

// The check begins where the taker's own pace and legs ask for it: a quick
// one does not run on into the ball, a slow one does not stop short of it.
TEST_CASE("pênalti: a paradinha e a pausa deixam o cobrador à mesma distância da bola, seja ele rápido ou lento") {
  for (const PenaltyStyle style : {PenaltyStyle::Stutter, PenaltyStyle::Pause}) {
    const PenaltyRun& run = penaltyRun(style);
    for (const float topSpeed : {7.0f, 8.2f, 9.6f}) {
      PenaltyScreen s(61, -1);
      float left = -1.0f;  // how far from the ball the check left him
      const RunUp r = runPenalty(s, style, 2.5f, [&](Match& m) {
        const RestartState& rs = m.restart;
        if (m.phase() != Phase::Restart || rs.taker < 0) return;
        MatchPlayer& tk = m.players[static_cast<size_t>(rs.taker)];
        tk.topSpeed = topSpeed;
        if (rs.stutter >= 0.0f && rs.stutter < run.holdTime) left = dist(tk.body.pos, m.ballGround());
      });
      REQUIRE(r.struck);
      std::printf("    %s, velocidade máxima %.1f m/s: menor velocidade %.2f m/s a %.2f m; a parada o deixa a %.2f m da bola\n",
                  penaltyStyleLabel(style), topSpeed, r.slowestNear, r.slowestAt, left);
      CHECK(std::fabs(left - run.holdTo) < 0.09f);
      if (style == PenaltyStyle::Stutter) CHECK(r.slowestNear < 0.4f);
      else CHECK(r.slowestNear > 0.5f);  // (he slows, he does not stop)
      CHECK(r.takerFromSpot < 1.0f);
    }
  }
}

TEST_CASE("pênalti: na paradinha o goleiro da CPU às vezes cai antes, e o cobrador frio bate no outro canto") {
  int early = 0, switched = 0, waited = 0, divedBefore = 0, offLine = 0, struck = 0;
  for (uint64_t seed = 1; seed <= 40; ++seed) {
    PenaltyScreen s(300 + seed, -1);
    RunUp r = runPenalty(s, PenaltyStyle::Stutter, 2.5f);
    if (!r.struck) continue;
    ++struck;
    if (r.keeperEarly == 1) {
      ++early;
      if (r.keeperDivingAtKick) ++divedBefore;
      if (r.keeperDiveSide * r.ballSide < 0.0f) ++switched;
    } else {
      ++waited;
      CHECK(!r.keeperDivingAtKick);  // a keeper who waits does not move before the kick
    }
    if (r.keeperFromLine > 1.0f) ++offLine;
  }
  std::printf("    paradinhas: %d cobradas, goleiro caiu antes em %d (o cobrador trocou de canto em %d), esperou em %d\n", struck, early,
              switched, waited);
  CHECK_EQ(struck, 40);
  // he bites sometimes, not always
  CHECK(early >= 3);
  CHECK(waited >= 10);
  // when he went, he was already diving at the strike, still on his line
  CHECK_EQ(divedBefore, early);
  CHECK_EQ(offLine, 0);
  // and the taker mostly put it the other way
  CHECK(switched * 10 >= early * 6);
}

TEST_CASE("pênalti: goleiro humano segurando um lado na paradinha cai antes; sem tecla, espera a batida") {
  for (int hold = 0; hold < 2; ++hold) {
    PenaltyScreen s(71, 1);  // the player defends; the CPU takes it
    RunUp r = runPenalty(s, PenaltyStyle::Stutter, 2.5f, [&](Match& m) {
      // the side key held while the taker runs up (as the controller does)
      if (hold && m.restart.stage == PrepStage::RunUp) m.setPenaltyDive(-1, 0.4f);
    });
    REQUIRE(r.struck);
    if (hold) {
      CHECK_EQ(r.keeperEarly, 1);
      CHECK(r.keeperDivingAtKick);
      // the dive to the side held: the left key, seen from the camera behind
      // the taker (looking along the attack, its right is +Z when it is +X)
      float expected = static_cast<float>(-s.m.attackDir(0));
      CHECK(r.keeperDiveSide * expected > 0.0f);
    } else {
      CHECK_EQ(r.keeperEarly, 0);
      CHECK(!r.keeperDivingAtKick);
    }
  }
}

TEST_CASE("pênalti (jogador): estilo e mira, o círculo travado ao soltar e a mira mudada na paradinha") {
  for (int st = 0; st < 2; ++st) {
    bool stutter = st == 1;
    PenaltyScreen s(81, 0);
    Match& m = s.m;
    MatchAccess::startRestart(m, RestartKind::Penalty, 0, s.spot(0));
    s.aimAt(0, 2.5f, 0.8f);
    // he prepares it by himself (after the defenders' protest: he picks the
    // ball up, puts it on the spot, squares up, walks back to his mark); the
    // circle pulses once he can take it, starting large
    int f = 0;
    for (; f < 60 * 30 && !s.hc.penaltyRingLive(); ++f) s.frame();
    REQUIRE(s.hc.penaltyRingLive());
    REQUIRE(s.hc.penaltyTaking());
    CHECK(s.hc.penaltyRing() > 0.9f);
    CHECK(dist(m.players[static_cast<size_t>(m.restart.taker)].body.pos, m.restart.mark) < 0.5f);
    s.hc.setPenaltyStyle(m, stutter ? PenaltyStyle::Stutter : PenaltyStyle::Normal);
    CHECK(m.restart.penStyle == (stutter ? PenaltyStyle::Stutter : PenaltyStyle::Normal));
    // (the stutter's run-up starts further back: he walks to it)
    for (int k = 0; k < 60 * 3 && dist(m.players[static_cast<size_t>(m.restart.taker)].body.pos, m.restart.mark) > 0.3f; ++k)
      s.frame();
    CHECK(dist(m.players[static_cast<size_t>(m.restart.taker)].body.pos, m.restart.mark) < 0.3f);
    // released in the green
    float smallest = 1.0f;
    for (int k = 0; k < 60 * 3 && s.hc.penaltyRing() > 0.15f; ++k) {
      s.frame();
      smallest = std::min(smallest, s.hc.penaltyRing());
    }
    REQUIRE(s.hc.penaltyRing() <= 0.15f);
    float released = s.hc.penaltyRing();
    s.hc.orderKick(controls::Cmd::Shoot, 0.75f);
    s.frame();
    // the order carries the moment of the circle and the style
    const RestartState& rs = m.restart;
    CHECK(rs.runQueued || rs.stage == PrepStage::RunUp);
    CHECK(std::fabs(rs.runOrder.timing - released) < 1e-4f);
    CHECK(rs.runOrder.penStyle == (stutter ? PenaltyStyle::Stutter : PenaltyStyle::Normal));
    CHECK(rs.runOrder.target.y > 2.0f);
    CHECK(std::fabs(s.hc.penaltyLockedRing() - released) < 1e-4f);
    CHECK(!s.hc.penaltyRingLive());
    // the cursor goes to the other post during the run-up
    bool struck = false, stopped = false;
    for (int k = 0; k < 60 * 4 && !struck; ++k) {
      if (rs.stutter >= 0.0f) {
        stopped = true;
        s.aimAt(0, -2.5f, 0.8f);
      } else if (!stutter && rs.stage == PrepStage::RunUp) {
        s.aimAt(0, -2.5f, 0.8f);
      }
      struck = s.frame();
    }
    REQUIRE(struck);
    if (stutter) {
      // in the stutter the aim could still change: it goes to the other post
      CHECK(stopped);
      CHECK(m.ball.vel.z < 0.0f);
    } else {
      // otherwise the kick went where it was aimed when ordered
      CHECK(m.ball.vel.z > 0.0f);
    }
  }
}

TEST_CASE("pênalti: pular a caminhada — cobrador na marca, goleiro na linha, todos fora da área, nada cobrado") {
  PenaltyScreen s(91, 0);
  Match& m = s.m;
  int score0 = m.teams[0].score, score1 = m.teams[1].score;
  MatchAccess::startRestart(m, RestartKind::Penalty, 0, s.spot(0));
  for (int k = 0; k < 12; ++k) s.frame();
  REQUIRE(!m.restart.ready);
  REQUIRE(m.skipRestartPrep());
  const RestartState& rs = m.restart;
  int tk = rs.taker, gk = m.keeperOf(1);
  CHECK(dist(m.players[static_cast<size_t>(tk)].body.pos, rs.mark) < 0.05f);
  CHECK(rs.placed);
  CHECK(dist(m.ballGround(), s.spot(0)) < 0.05f);
  float lineX = static_cast<float>(m.attackDir(0)) * (kHalfLength - 0.25f);
  CHECK(std::fabs(m.players[static_cast<size_t>(gk)].body.pos.x - lineX) < 0.05f);
  CHECK(std::fabs(m.players[static_cast<size_t>(gk)].body.pos.y) < 0.05f);
  // everyone else out of the area and 9.15 m from the spot, on his feet
  int inside = 0, down = 0;
  for (int i = 0; i < 22; ++i) {
    const MatchPlayer& p = m.players[static_cast<size_t>(i)];
    if (!p.active || i == tk || i == gk) continue;
    if (inPenaltyArea(p.body.pos, m.attackDir(0)) || dist(p.body.pos, s.spot(0)) < kWallDistance) ++inside;
    if (p.body.act != Act::None) ++down;
  }
  CHECK_EQ(inside, 0);
  CHECK_EQ(down, 0);
  CHECK(zones::allClear(m, 0.3f));
  // it can be taken at once; nothing was kicked
  bool ready = false, kicked = false;
  for (int k = 0; k < 20; ++k) {
    kicked = kicked || s.frame();
    ready = ready || m.restart.ready;
  }
  CHECK(ready);
  CHECK(!kicked);
  CHECK(!m.skipRestartPrep());  // nothing more to skip
  CHECK_EQ(m.teams[0].score, score0);
  CHECK_EQ(m.teams[1].score, score1);
}

TEST_CASE("pênalti: o círculo — começa grande, menor na metade do período, mais lento para o frio e mais rápido sob pressão") {
  float calm = HumanController::penaltyRingPeriod(0.9f, false);
  float nervous = HumanController::penaltyRingPeriod(0.2f, false);
  float late = HumanController::penaltyRingPeriod(0.9f, true);
  CHECK(calm > nervous);
  CHECK(late < calm);
  CHECK(HumanController::penaltyRingAt(0.0f, calm) > 0.999f);
  CHECK(HumanController::penaltyRingAt(calm * 0.5f, calm) < 0.001f);
  CHECK(HumanController::penaltyRingAt(calm, calm) > 0.999f);
  // the green lasts longer for the cool head
  auto greenTime = [](float period) {
    float t = 0.0f;
    for (int k = 0; k < 1000; ++k)
      if (HumanController::penaltyRingAt(period * static_cast<float>(k) / 1000.0f, period) < 0.25f) t += period / 1000.0f;
    return t;
  };
  CHECK(greenTime(calm) > greenTime(nervous) + 0.1f);
  // the bands: green, yellow, orange, red
  CHECK_EQ(HumanController::penaltyRingBand(0.1f), 0);
  CHECK_EQ(HumanController::penaltyRingBand(0.3f), 1);
  CHECK_EQ(HumanController::penaltyRingBand(0.6f), 2);
  CHECK_EQ(HumanController::penaltyRingBand(0.9f), 3);
  CHECK(HumanController::penaltyRingRadius(0.0f) < HumanController::penaltyRingRadius(1.0f));
  CHECK(std::string(penaltyStyleLabel(PenaltyStyle::Stutter)) == "PARADINHA");
}

TEST_CASE("pênalti: o cobrador bate do jeito dele — o estilo do jogador decide a marca e a corrida (CPU)") {
  for (int k = 0; k < kPenaltyStyleCount; ++k) {
    const PenaltyStyle st = static_cast<PenaltyStyle>(k);
    PenaltyScreen s(51, -1);
    Match& m = s.m;
    for (int i = m.first(0); i < m.first(0) + kPlayersPerTeam; ++i) m.players[static_cast<size_t>(i)].info.penStyle = st;
    MatchAccess::startRestart(m, RestartKind::Penalty, 0, s.spot(0));
    REQUIRE(m.restart.taker >= 0);
    CHECK(m.restart.penStyle == st);
    // the start of his run-up: as far back and out to the side as the style says
    const PenaltyRun& run = penaltyRun(st);
    float expected = std::sqrt(run.back * run.back + run.side * run.side);
    CHECK(std::fabs(dist(m.restart.mark, s.spot(0)) - expected) < 0.05f);
    // and he runs up in it
    bool ran = false;
    for (int f = 0; f < 60 * 20 && !ran; ++f) {
      s.frame();
      if (m.phase() == Phase::Restart && m.restart.stage == PrepStage::RunUp) {
        ran = true;
        CHECK(m.restart.runOrder.penStyle == st);
      }
    }
    CHECK(ran);
  }
  // nobody given a style (the database): the taker his own drawn one
  PenaltyScreen s(52, -1);
  MatchAccess::startRestart(s.m, RestartKind::Penalty, 0, s.spot(0));
  REQUIRE(s.m.restart.taker >= 0);
  const Player& who = s.m.players[static_cast<size_t>(s.m.restart.taker)].info;
  CHECK(!who.penStyle.has_value());
  CHECK(s.m.restart.penStyle == who.penaltyStyle());
}

TEST_CASE("pênalti (jogador): começa no estilo do cobrador; a tecla muda só esta cobrança, a próxima volta ao dele") {
  PenaltyScreen s(53, 0);
  Match& m = s.m;
  for (int i = m.first(0); i < m.first(0) + kPlayersPerTeam; ++i)
    m.players[static_cast<size_t>(i)].info.penStyle = PenaltyStyle::LongRun;
  MatchAccess::startRestart(m, RestartKind::Penalty, 0, s.spot(0));
  for (int k = 0; k < 30 && !s.hc.penaltyTaking(); ++k) s.frame();
  REQUIRE(s.hc.penaltyTaking());
  CHECK(s.hc.penaltyStyle() == PenaltyStyle::LongRun);
  CHECK(m.restart.penStyle == PenaltyStyle::LongRun);
  CHECK(dist(m.restart.mark, s.spot(0)) > 4.5f);
  // the key: another style for this kick, and he goes to its mark
  s.hc.setPenaltyStyle(m, PenaltyStyle::Quick);
  CHECK(m.restart.penStyle == PenaltyStyle::Quick);
  CHECK(dist(m.restart.mark, s.spot(0)) < 2.0f);
  const int taker = m.restart.taker;
  REQUIRE(taker >= 0);
  CHECK(m.players[static_cast<size_t>(taker)].info.penStyle == PenaltyStyle::LongRun);  // his own one is kept
  // another stoppage, then another penalty: his own style again
  MatchAccess::startRestart(m, RestartKind::ThrowIn, 0, Vector2{0.0f, kHalfWidth});
  for (int k = 0; k < 3; ++k) s.frame();
  CHECK(!s.hc.penaltyTaking());
  MatchAccess::startRestart(m, RestartKind::Penalty, 0, s.spot(0));
  for (int k = 0; k < 30 && !s.hc.penaltyTaking(); ++k) s.frame();
  REQUIRE(s.hc.penaltyTaking());
  CHECK(s.hc.penaltyStyle() == PenaltyStyle::LongRun);
  CHECK(m.restart.penStyle == PenaltyStyle::LongRun);
}

TEST_CASE("pênalti: pausa, corrida longa e passos curtos — cada um chega à bola do seu jeito") {
  auto take = [](PenaltyStyle st) {
    PenaltyScreen s(61, -1);
    return runPenalty(s, st, 2.5f);
  };
  RunUp normal = take(PenaltyStyle::Normal), stutter = take(PenaltyStyle::Stutter), pause = take(PenaltyStyle::Pause);
  RunUp longRun = take(PenaltyStyle::LongRun), steps = take(PenaltyStyle::ShortSteps);
  REQUIRE(normal.struck);
  REQUIRE(stutter.struck);
  REQUIRE(pause.struck);
  REQUIRE(longRun.struck);
  REQUIRE(steps.struck);
  std::printf("    corrida (s): tradicional %.2f, paradinha %.2f, pausa %.2f, longa %.2f, passos curtos %.2f\n", normal.runTime,
              stutter.runTime, pause.runTime, longRun.runTime, steps.runTime);
  std::printf("    menor velocidade perto da bola (m/s): %.2f / %.2f / %.2f / %.2f / %.2f; marca a %.1f / %.1f / %.1f / %.1f / %.1f m\n",
              normal.slowest, stutter.slowest, pause.slowest, longRun.slowest, steps.slowest, normal.markFromSpot,
              stutter.markFromSpot, pause.markFromSpot, longRun.markFromSpot, steps.markFromSpot);
  std::printf("    menor velocidade nos últimos 2,2 m: %.2f / %.2f / %.2f / %.2f / %.2f m/s\n", normal.slowestNear, stutter.slowestNear,
              pause.slowestNear, longRun.slowestNear, steps.slowestNear);
  std::printf("    passada (stepScale) na corrida: tradicional %.2f-%.2f, passos curtos %.2f-%.2f\n", normal.minStepScale,
              normal.maxStepScale, steps.minStepScale, steps.maxStepScale);
  // the pause: a check of the stride just before the ball (closer to it than
  // the stutter's stop), shorter and lighter than the stutter's; struck after it
  CHECK(pause.slowestNear < normal.slowestNear - 0.8f);
  CHECK(pause.slowestNear > stutter.slowestNear + 0.3f);
  CHECK(pause.stutter >= penaltyRun(PenaltyStyle::Pause).holdTime);
  CHECK(pause.runTime > normal.runTime);
  CHECK(pause.runTime < stutter.runTime);
  // the long run: from further back, faster at the ball
  CHECK(longRun.markFromSpot > normal.markFromSpot + 1.5f);
  CHECK(longRun.slowest > normal.slowest + 0.3f);
  CHECK(longRun.runTime > normal.runTime);
  // the short steps: shorter, quicker steps up to the ball; the others keep their stride
  CHECK(steps.minStepScale < 0.7f);
  CHECK(steps.slowest > 1.0f);  // a jog, no stop
  CHECK(normal.minStepScale > 0.99f);
  CHECK(longRun.minStepScale > 0.99f);
  CHECK(stutter.minStepScale > 0.99f);
  // all of them strike it at the ball
  for (const RunUp* r : {&normal, &stutter, &pause, &longRun, &steps}) CHECK(r->takerFromSpot < 1.0f);
  // once the ball is gone his stride is his usual one again
  PenaltyScreen s(61, -1);
  RunUp again = runPenalty(s, PenaltyStyle::ShortSteps, 2.5f);
  REQUIRE(again.struck);
  for (int k = 0; k < 90; ++k) s.frame();
  CHECK(s.m.players[static_cast<size_t>(s.m.lastKicker)].body.stepScale > 0.97f);
}

TEST_CASE("pênalti: pausa, corrida longa e passos curtos erram um pouco mais que o tradicional; a corrida longa sai mais forte") {
  Spread normal = penaltySpread(0.5f, PenaltyStyle::Normal);
  for (PenaltyStyle st : {PenaltyStyle::Pause, PenaltyStyle::LongRun, PenaltyStyle::ShortSteps}) {
    Spread sp = penaltySpread(0.5f, st);
    std::printf("    %-14s erro médio %.1f mrad (tradicional %.1f), %.1f m/s (tradicional %.1f), no gol %d de 400\n",
                penaltyStyleLabel(st), sp.meanError * 1000.0, normal.meanError * 1000.0, sp.meanSpeed, normal.meanSpeed, sp.inside);
    CHECK(sp.meanError > normal.meanError);
    CHECK(sp.meanError < 1.3 * normal.meanError);
    CHECK(sp.inside >= normal.inside - 40);  // never a lottery
  }
  Spread longRun = penaltySpread(0.5f, PenaltyStyle::LongRun), quick = penaltySpread(0.5f, PenaltyStyle::Quick);
  CHECK(longRun.meanSpeed > normal.meanSpeed * 1.03);
  CHECK(longRun.meanSpeed < normal.meanSpeed * 1.1);
  CHECK(std::fabs(quick.meanSpeed - normal.meanSpeed) < 0.01 * normal.meanSpeed);
}

TEST_CASE("pênalti: na pausa o goleiro da CPU cai antes menos que na paradinha, e o chute vai onde foi mirado") {
  int stutterEarly = 0, pauseEarly = 0, pauseOther = 0, struck = 0;
  for (uint64_t seed = 1; seed <= 30; ++seed) {
    {
      PenaltyScreen s(300 + seed, -1);
      RunUp r = runPenalty(s, PenaltyStyle::Stutter, 2.5f);
      stutterEarly += r.keeperEarly == 1 ? 1 : 0;
    }
    PenaltyScreen s(300 + seed, -1);
    RunUp r = runPenalty(s, PenaltyStyle::Pause, 2.5f);
    if (!r.struck) continue;
    ++struck;
    pauseEarly += r.keeperEarly == 1 ? 1 : 0;
    pauseOther += r.ballSide < 0.0f ? 1 : 0;
    if (r.keeperEarly != 1) CHECK(!r.keeperDivingAtKick);
  }
  std::printf("    30 de cada: goleiro caiu antes em %d paradinhas e %d pausas; na pausa o chute trocou de canto %d vezes\n",
              stutterEarly, pauseEarly, pauseOther);
  CHECK_EQ(struck, 30);
  CHECK(pauseEarly < stutterEarly);
  // the pause does not change the aim: the ball goes where it was aimed
  CHECK_EQ(pauseOther, 0);
}

TEST_CASE("pênalti (jogador): mira escondida pela opção — some da cena, mas segue o mouse e fica onde está com o mouse parado") {
  matchday::MatchSession session(penConfig(85, 0));
  Match& m = session.match();
  controls::ControlMap map = controls::defaultControls();
  controls::AimInfo aim;
  for (int k = 0; k < 60 * 12 && m.phase() != Phase::Play; ++k) {
    if (m.phase() == Phase::Kickoff && m.restart.taker >= 0 && m.restart.taker == m.controlled() && m.restart.ready)
      session.human().orderKick(controls::Cmd::Pass, 0.3f);
    session.frame(kDt, true, map, aim, true);
  }
  REQUIRE(m.phase() == Phase::Play);
  Vector2 spot{static_cast<float>(m.attackDir(0)) * (kHalfLength - kPenaltySpot), 0.0f};
  MatchAccess::startRestart(m, RestartKind::Penalty, 0, spot);
  aim.goalValid = true;
  aim.goalPlane = Vector3{goalLineX(m.attackDir(0)), 0.8f, 2.5f};
  aim.pointerMoved = true;
  for (int k = 0; k < 60 * 30 && !session.human().penaltyRingLive(); ++k) session.frame(kDt, true, map, aim, true);
  REQUIRE(session.human().penaltyRingLive());
  auto frame = std::make_unique<render::SceneFrame>();
  session.fillFrame(*frame, 0.0f);
  CHECK(frame->penaltyAim);
  CHECK(std::fabs(frame->penaltyAimPoint.z - 2.5f) < 0.01f);
  // hidden: not in the scene
  session.setPenaltyAimShown(false);
  aim.goalPlane.z = -2.5f;  // the mouse goes to the other post
  session.frame(kDt, true, map, aim, true);
  session.fillFrame(*frame, 0.0f);
  CHECK(!frame->penaltyAim);
  // but it is there: it followed the mouse
  CHECK(std::fabs(session.human().penaltyTarget().z + 2.5f) < 0.01f);
  // the mouse still (the keys move it from there): it is not pulled back to the pointer
  aim.pointerMoved = false;
  aim.goalPlane.z = 1.0f;
  for (int k = 0; k < 10; ++k) session.frame(kDt, true, map, aim, true);
  CHECK(std::fabs(session.human().penaltyTarget().z + 2.5f) < 0.01f);
  CHECK(session.human().penaltyRingLive());
  // shown again
  session.setPenaltyAimShown(true);
  session.fillFrame(*frame, 0.0f);
  CHECK(frame->penaltyAim);
  CHECK(std::fabs(frame->penaltyAimPoint.z + 2.5f) < 0.01f);
}
