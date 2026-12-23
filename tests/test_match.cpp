#include <cmath>
#include <map>

#include "TestFramework.hpp"
#include "leagues/Database.hpp"
#include "match/Kick.hpp"
#include "match/Match.hpp"
#include "match/TeamSheetBuilder.hpp"

using namespace rsf;
using namespace rsf::match;

namespace {

Database& testDb() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("match-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  return db;
}

MatchConfig makeConfig(const std::string& home, const std::string& away, uint64_t seed) {
  Database& db = testDb();
  MatchConfig cfg;
  const Club* h = db.club(home);
  const Club* a = db.club(away);
  Lineup lh = autoLineup(db.squad(h->id), formationById("4-3-3"), 9);
  Lineup la = autoLineup(db.squad(a->id), formationById("4-4-2"), 9);
  cfg.teams[0] = makeTeamSheet(db, *h, "home", lh);
  cfg.teams[1] = makeTeamSheet(db, *a, "away", la);
  cfg.humanTeam = -1;
  cfg.halfMinutes = 5.0f;
  cfg.seed = seed;
  return cfg;
}

struct Summary {
  int goals[2] = {0, 0};
  int events[32] = {};
  int restarts[16] = {};
  bool finite = true;
  bool inBounds = true;
  int steps = 0;
  int staleHolds = 0;        // steps where someone "holds" a ball that is not his
  float maxHeldStep = 0.0f;  // largest move of a ball in the hands in one step (m)
  int halfEnds = 0;          // half-time and full-time whistles
  int earlyEnds = 0;         // whistles before the time was up
  float overtime[2] = {-1.0f, -1.0f};  // play after the time was up, each half (s)
  int eventsAfterEnd = 0;    // anything happening after the final whistle
};

// The sound of the ball against something (Etapa 3, bug 2: after the final
// whistle the ball goes on as physics takes it, so it may still bounce or hit
// the boards; nothing else happens).
bool ballSound(EventType t) {
  return t == EventType::Bounce || t == EventType::Post || t == EventType::Crossbar || t == EventType::Net ||
         t == EventType::OuterNet || t == EventType::Boards;
}

Summary simulate(Match& m, int maxSteps = 60 * 60 * 14) {
  Summary s;
  std::vector<bool> held(m.players.size(), false);
  Vector3 prevBall = m.ball.pos;
  for (int k = 0; k < maxSteps; ++k) {
    m.step();
    ++s.steps;
    bool whistled = false;
    for (const auto& e : m.events) {
      s.events[static_cast<int>(e.type)]++;
      if (e.type == EventType::Whistle && e.extra < 16) s.restarts[e.extra]++;
      if (whistled && !ballSound(e.type)) ++s.eventsAfterEnd;  // the end whistle is the last thing in its step too
      if (e.type == EventType::Whistle && e.extra >= 200) whistled = true;
      if (e.type == EventType::HalfTime || e.type == EventType::FullTime) {
        ++s.halfEnds;
        if (!m.timeUp()) ++s.earlyEnds;
        s.overtime[e.type == EventType::HalfTime ? 0 : 1] = m.overtime();
      }
    }
    if (m.phase() == Phase::HalfTime && m.phaseTime() > 2.0f) m.continueAfterBreak();
    if (m.phase() == Phase::FullTime) {
      // nothing happens after the final whistle (the ball may still be heard)
      for (int j = 0; j < 60 * 3; ++j) {
        m.step();
        for (const auto& e : m.events) s.eventsAfterEnd += ballSound(e.type) ? 0 : 1;
      }
      break;
    }
    // a ball in the hands belongs to that player (or he is taking the restart
    // with it) and moves with his hands, never in jumps
    for (size_t i = 0; i < m.players.size(); ++i) {
      bool holds = m.players[i].body.holdingBall;
      bool taker = m.restart.kind != RestartKind::None && m.restart.taker == static_cast<int>(i);
      if (holds && m.owner != static_cast<int>(i) && !taker) ++s.staleHolds;
      if (holds && held[i]) s.maxHeldStep = std::max(s.maxHeldStep, Vector3Distance(m.ball.pos, prevBall));
      held[i] = holds;
    }
    prevBall = m.ball.pos;
    const Vector3& b = m.ball.pos;
    if (!std::isfinite(b.x) || !std::isfinite(b.y) || !std::isfinite(b.z)) s.finite = false;
    if (std::fabs(b.x) > 70.0f || std::fabs(b.z) > 55.0f || b.y < 0.0f || b.y > 60.0f) s.inBounds = false;
    for (const auto& p : m.players) {
      if (!std::isfinite(p.body.pos.x) || !std::isfinite(p.body.pos.y)) s.finite = false;
    }
  }
  s.goals[0] = m.teams[0].score;
  s.goals[1] = m.teams[1].score;
  return s;
}

}  // namespace

TEST_CASE("chute: passe rasteiro chega ao alvo com a velocidade pedida") {
  BallPhysics physics;
  for (float d : {8.0f, 15.0f, 25.0f, 35.0f}) {
    float v0 = groundPassSpeed(physics.env, d, 6.0f);
    BallState b;
    b.vel = Vector3{v0, 0.0f, 0.0f};
    // struck along the ground, it leaves the foot rolling (solveKick gives a
    // pass the topspin of a rolling ball; without it the ball would skid first)
    b.spin = Vector3{0.0f, 0.0f, -v0 / kBallRadius};
    float t = 0.0f;
    while (b.pos.x < d && t < 10.0f) {
      physics.step(b, kDt, nullptr);
      t += kDt;
    }
    CHECK(b.pos.x >= d - 0.05f);
    float vEnd = b.groundSpeed();
    CHECK(std::fabs(vEnd - 6.0f) < 0.8f);
  }
}

TEST_CASE("chute: passe alto aterrissa perto do alvo") {
  BallPhysics physics;
  for (float d : {20.0f, 35.0f, 50.0f}) {
    float v = loftedSpeed(physics, d, 0.6f, kBallRadius, 12.0f);
    BallState b;
    b.vel = Vector3{v * std::cos(0.6f), v * std::sin(0.6f), 0.0f};
    b.spin = backspinFor(0.0f, 12.0f);
    b.onGround = false;
    b.pos.y = kBallRadius + 0.01f;
    bool rose = false;
    float landX = -1.0f;
    std::vector<BallContact> cs;
    for (int i = 0; i < 600 && landX < 0.0f; ++i) {
      cs.clear();
      physics.step(b, kDt, &cs);
      if (b.pos.y > 0.3f) rose = true;
      for (auto& c : cs)
        if (rose && c.kind == ContactKind::Bounce) landX = c.point.x;
    }
    CHECK(std::fabs(landX - d) < 1.5f);
  }
}

TEST_CASE("chute: efeito curva para o lado pedido e backspin sustenta") {
  // positive bend towards +Z when travelling along +X
  float s = sideSpinTowards(0.0f, Vector2{0.0f, 1.0f}, 30.0f);
  BallPhysics physics;
  BallState b;
  b.pos = Vector3{0.0f, 0.5f, 0.0f};
  b.vel = Vector3{22.0f, 3.0f, 0.0f};
  b.spin = Vector3{0.0f, s, 0.0f};
  b.onGround = false;
  for (int i = 0; i < 50; ++i) physics.step(b, kDt, nullptr);
  CHECK(b.pos.z > 0.4f);
  // backspin flies further than topspin
  BallState a, c;
  a.pos = c.pos = Vector3{0.0f, kBallRadius + 0.01f, 0.0f};
  a.vel = c.vel = Vector3{18.0f, 9.0f, 0.0f};
  a.onGround = c.onGround = false;
  a.spin = backspinFor(0.0f, 15.0f);
  c.spin = topspinFor(0.0f, 15.0f);
  for (int i = 0; i < 60; ++i) {
    physics.step(a, kDt, nullptr);
    physics.step(c, kDt, nullptr);
  }
  CHECK(a.pos.y > c.pos.y);
}

TEST_CASE("chute: finalização cruza a linha do gol na altura pedida") {
  BallPhysics physics;
  Rng rng(7);
  Player pl;
  pl.attributes.set(Attr::Finishing, 99);
  pl.attributes.set(Attr::ShotPower, 90);
  pl.attributes.set(Attr::Composure, 99);
  Skills sk = skillsFrom(pl);
  int inside = 0;
  for (int k = 0; k < 40; ++k) {
    KickInput in;
    in.order.type = KickType::Shot;
    in.order.target = Vector2{kHalfLength, 2.0f};
    in.order.power = 0.6f;
    in.order.aimHeight = 0.3f;
    in.ballPos = Vector3{kHalfLength - 18.0f, kBallRadius, -3.0f};
    in.playerFacing = 0.0f;
    in.attackDir = 1;
    in.sk = &sk;
    KickResult r = solveKick(in, physics, rng);
    BallState b;
    b.pos = in.ballPos;
    b.vel = r.vel;
    b.spin = r.spin;
    b.onGround = false;
    Vector3 hit;
    if (physics.timeToPlaneX(b, kHalfLength, 3.0f, &hit) >= 0.0f && std::fabs(hit.z) < kGoalHalfWidth && hit.y < kGoalHeight)
      inside++;
  }
  CHECK(inside >= 34);  // a top finisher hits the target almost always
}

namespace {

// A match in play with the human team's controlled player alone at the
// centre spot (the others far away), facing +x.
Match loneKicker(uint64_t seed) {
  MatchConfig cfg = makeConfig("bra-flamengo", "bra-palmeiras", seed);
  cfg.humanTeam = 0;
  Match m(cfg);
  for (int k = 0; k < 60 * 12 && m.phase() != Phase::Play; ++k) {
    PlayerCommand c;
    if (m.phase() == Phase::Kickoff && m.restart.taker == m.controlled()) {
      c.kick = true;
      c.order = KickOrder{KickType::Pass, Vector2{0.0f, 5.0f}, 0.3f, -1, -1.0f};
    }
    m.setHumanCommand(c);
    m.step();
  }
  for (int k = 0; k < 30; ++k) {
    m.setHumanCommand(PlayerCommand{});
    m.step();
  }
  int i = m.controlled();
  Body& b = m.players[static_cast<size_t>(i)].body;
  b.pos = {0.0f, 0.0f};
  b.vel = {0.0f, 0.0f};
  b.facing = 0.0f;
  b.act = Act::None;
  for (size_t j = 0; j < m.players.size(); ++j)
    if (static_cast<int>(j) != i) m.players[j].body.pos = {(j % 2 ? -1.0f : 1.0f) * 40.0f, -30.0f + 2.5f * static_cast<float>(j)};
  return m;
}

struct StrikeForecast {
  bool struck = false;
  float waited = 0.0f;     // after the wind-up (s)
  float worstNear = 0.0f;  // worst error of the forecasts made in the last 0.15 s
  float lastStep = 1.0f;   // error of the one made the step before the strike
};

// Presses the kick at once and follows the forecasts of the strike
// (Body::actEta) until the ball is struck (or the buffer runs out).
StrikeForecast followKick(Match& m, KickType type, Vector2 move, bool sprint) {
  int i = m.controlled();
  const Body& b = m.players[static_cast<size_t>(i)].body;
  std::vector<std::pair<float, float>> made;  // (act time, forecast act time of the strike)
  StrikeForecast r;
  for (int k = 0; k < 120; ++k) {
    PlayerCommand c;
    c.move = move;
    c.sprint = sprint;
    if (k == 0) {
      c.kick = true;
      c.order = KickOrder{type, Vector2{b.pos.x + 20.0f, b.pos.y + 8.0f}, 0.6f, -1, -1.0f};
    }
    m.setHumanCommand(c);
    m.step();
    if (b.act != Act::Kick) break;
    if (b.actHit >= 0.0f) {
      r.struck = true;
      r.waited = b.actHit - b.actDur;
      for (const auto& q : made) {
        float e = std::fabs(q.second - b.actHit);
        if (b.actHit - q.first <= 0.15f + 1e-4f) r.worstNear = std::max(r.worstNear, e);
      }
      if (!made.empty()) r.lastStep = std::fabs(made.back().second - b.actHit);
      break;
    }
    if (b.actEta >= 0.0f) made.push_back({b.actTime, b.actTime + b.actEta});
  }
  return r;
}

}  // namespace

// The renderer times the swing of the leg with the match's forecast of the
// strike (Body::actEta): it must hold for a ball rolling in (a first-time
// kick), a ball at the feet and a ball that never comes.
TEST_CASE("chute: o motor prevê quando a bola será tocada (de primeira, conduzindo, bola que não chega)") {
  int cases = 0, waitedCases = 0;
  for (float speed : {6.0f, 10.0f, 15.0f})
    for (float run : {0.0f, 1.0f})
      for (float distance : {6.0f, 10.0f}) {
        Match m = loneKicker(7);
        m.owner = -1;
        m.ball.pos = {distance, kBallRadius, 0.0f};
        m.ball.vel = {-speed, 0.0f, 0.0f};
        m.ball.spin = {0.0f, 0.0f, 0.0f};
        StrikeForecast f = followKick(m, KickType::Pass, Vector2{run, 0.0f}, false);
        CHECK(f.struck);
        if (f.waited > 0.05f) ++waitedCases;
        ++cases;
        // a step out at most once the ball is near (the body is taken to go on
        // as it goes), none the step before
        CHECK(f.worstNear <= kDt + 1e-4f);
        CHECK(f.lastStep < 1e-4f);
      }
  CHECK(waitedCases >= cases / 2);  // (most of them do wait for the ball)

  // at the feet: struck as soon as the wind-up is over, as forecast
  for (bool sprint : {false, true})
    for (KickType type : {KickType::Pass, KickType::Shot}) {
      Match m = loneKicker(9);
      int i = m.controlled();
      m.ball.pos = {0.5f, kBallRadius, 0.0f};
      m.ball.vel = {0.0f, 0.0f, 0.0f};
      m.owner = i;
      for (int k = 0; k < 120; ++k) {
        PlayerCommand c;
        c.move = {1.0f, 0.0f};
        c.sprint = sprint;
        m.setHumanCommand(c);
        m.step();
      }
      REQUIRE(m.owner == i);
      StrikeForecast f = followKick(m, type, Vector2{1.0f, 0.0f}, sprint);
      CHECK(f.struck);
      // (sprinting he has the ball a stride ahead of him, and slowing down
      // into the kick he may come to it a step later than going on as he went)
      const float slack = sprint ? kDt : 0.0f;
      CHECK(f.waited < kDt + slack);
      CHECK(f.worstNear < 1e-4f + slack);
      CHECK(f.lastStep < 1e-4f);
    }

  // a ball that does not come: the swing goes through when the buffer runs
  // out, exactly when forecast
  {
    Match m = loneKicker(11);
    m.owner = -1;
    m.ball.pos = {12.0f, kBallRadius, 6.0f};
    m.ball.vel = {0.0f, 0.0f, 0.0f};
    StrikeForecast f = followKick(m, KickType::Pass, Vector2{0.0f, 0.0f}, false);
    CHECK(f.struck);
    CHECK(f.waited > 0.4f);
    CHECK(f.worstNear < 1e-4f);
    CHECK(f.lastStep < 1e-4f);
  }
}

// A ball brought under control on the chest (or the thigh) is the player's
// while it comes down to his feet: it does not go loose and get taken again
// every other step (the ball shaking in the air, a touch sound every other
// step, anyone else able to play it in between).
TEST_CASE("partida: bola dominada no peito fica com o jogador enquanto desce, com um só toque") {
  int controlled = 0;
  for (uint64_t seed : {3ull, 5ull, 8ull, 13ull}) {
    Match m = loneKicker(seed);
    int i = m.controlled();
    m.owner = -1;
    m.ball.pos = {1.5f, 1.5f, 0.0f};
    m.ball.vel = {-3.0f, 1.0f, 0.0f};
    m.ball.spin = {0.0f, 0.0f, 0.0f};
    int got = -1, lost = 0, touches = 0;
    float highest = 0.0f;
    for (int k = 0; k < 60; ++k) {
      m.setHumanCommand(PlayerCommand{});
      m.step();
      for (const auto& e : m.events)
        if (e.type == EventType::Touch && e.player == i) ++touches;
      if (got < 0 && m.owner == i) {
        got = k;
        highest = m.ball.pos.y;
      }
      if (got >= 0 && m.owner != i) ++lost;
    }
    if (got < 0) continue;  // (a heavy touch or a deflection: not this case)
    if (highest <= 1.2f) continue;  // (taken lower down)
    ++controlled;
    CHECK(lost == 0);
    CHECK(touches == 1);
    CHECK(m.ball.pos.y < 0.2f);  // down at the feet by then
  }
  CHECK(controlled >= 2);
}

TEST_CASE("partida: CPU x CPU completa sem erros e com estatísticas plausíveis") {
  int totalGoals = 0, totalShots = 0, totalPasses = 0, totalCompleted = 0, totalFouls = 0, totalCorners = 0;
  int matches = 0;
  // Eight matches: CPU teams score about 0.85 goals in a 10-minute match now
  // that a goalkeeper with the ball in his hands is not pressed and nobody is
  // in the area at a goal kick (those turnovers gave a third of the goals), so
  // four matches with fewer than two goals happen about once in seven runs;
  // in eight matches, less than once in a hundred.
  for (uint64_t seed : {11ull, 22ull, 33ull, 44ull, 55ull, 66ull, 77ull, 88ull}) {
    MatchConfig cfg = makeConfig(seed % 2 ? "bra-flamengo" : "eng-coventry-city", "esp-racing-santander", seed);
    Match m(cfg);
    Summary s = simulate(m);
    CHECK(s.finite);
    CHECK(s.inBounds);
    CHECK(m.phase() == Phase::FullTime);
    CHECK_EQ(m.half(), 2);
    const auto& st = m.stats;
    int shots = st.team[0].shots + st.team[1].shots;
    int passes = st.team[0].passes + st.team[1].passes;
    int completed = st.team[0].passesCompleted + st.team[1].passesCompleted;
    int fouls = st.team[0].fouls + st.team[1].fouls;
    std::printf("    seed %llu: %d x %d | chutes %d (%d+%d no alvo) | passes %d/%d | faltas %d | escanteios %d | "
                "laterais %d | tiros de meta %d | impedimentos %d | cartões %zu | posse %d%% | defesas %d | "
                "bola nas mãos: maior passo %.3f m | jogo após o tempo %.1f s / %.1f s\n",
                static_cast<unsigned long long>(seed), s.goals[0], s.goals[1], shots, st.team[0].shotsOnTarget,
                st.team[1].shotsOnTarget, completed, passes, fouls, st.team[0].corners + st.team[1].corners,
                s.restarts[static_cast<int>(RestartKind::ThrowIn)], s.restarts[static_cast<int>(RestartKind::GoalKick)],
                st.team[0].offsides + st.team[1].offsides, st.cards.size(), st.possessionPercent(0),
                st.team[0].saves + st.team[1].saves, s.maxHeldStep, s.overtime[0], s.overtime[1]);
    CHECK_EQ(s.staleHolds, 0);      // nobody keeps "holding" a ball that is gone
    CHECK(s.maxHeldStep < 0.3f);    // and a held ball never jumps
    // the end of each half: one whistle, once the time is up, after a play
    // the referee let finish but never an endless one, and nothing after it
    CHECK_EQ(s.halfEnds, 2);
    CHECK_EQ(s.earlyEnds, 0);
    for (float ot : s.overtime) {
      CHECK(ot >= 0.0f);
      CHECK(ot <= halfend::kOvertimeCap + 20.0f);  // a penalty may still be completed after the cap
    }
    CHECK_EQ(s.eventsAfterEnd, 0);
    CHECK(passes > 60);
    CHECK(shots >= 3);
    CHECK(static_cast<int>(st.goals.size()) == s.goals[0] + s.goals[1]);
    totalGoals += s.goals[0] + s.goals[1];
    totalShots += shots;
    totalPasses += passes;
    totalCompleted += completed;
    totalFouls += fouls;
    totalCorners += st.team[0].corners + st.team[1].corners;
    ++matches;
  }
  CHECK(totalGoals >= 2);                                  // goals do happen
  CHECK(totalGoals <= 9 * matches);                        // but not absurdly many
  CHECK(totalCompleted > totalPasses / 2);                 // most passes arrive
  CHECK(totalShots >= 10);
  CHECK(totalCorners >= 2);  // fingertip saves and blocks put the ball behind
  (void)totalFouls;
}

TEST_CASE("partida: mesma semente produz a mesma partida") {
  MatchConfig cfg = makeConfig("bra-flamengo", "esp-racing-santander", 99);
  Match a(cfg), b(cfg);
  for (int k = 0; k < 60 * 90; ++k) {
    a.step();
    b.step();
  }
  CHECK(a.ball.pos.x == b.ball.pos.x);
  CHECK(a.ball.pos.z == b.ball.pos.z);
  CHECK(a.stats.team[0].passes == b.stats.team[0].passes);
}
