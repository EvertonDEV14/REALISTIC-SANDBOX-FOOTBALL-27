// Free kicks within shooting range (Etapa 3, P2): the taker prepares the kick
// as a broadcast shows it (the ball brought back to the spot, picked up and
// put down there, the walk back to an angled run-up, the aim, the run-up and
// the kick), the spin the kicker chooses (curl round the wall, dip over it,
// from where his foot meets the ball and with which part of his foot: see
// test_freekick_contact.cpp) shapes the way the ball goes to where it was
// aimed, and the aim preview is exactly the kick without its execution error.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "TestFramework.hpp"
#include "leagues/Database.hpp"
#include "match/Kick.hpp"
#include "match/Match.hpp"
#include "match/MatchAccess.hpp"
#include "match/TeamSheetBuilder.hpp"
#include "raymath.h"

using namespace rsf;
using namespace rsf::match;

namespace {

Database& fkDb() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("freekick-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  return db;
}

MatchConfig fkConfig(uint64_t seed, int humanTeam) {
  Database& db = fkDb();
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

// A match past its kick-off (the human's kick-off taken for him).
struct FreeKickLab {
  Match m;
  explicit FreeKickLab(uint64_t seed, int humanTeam = -1) : m(fkConfig(seed, humanTeam)) {
    for (int k = 0; k < 60 * 12 && m.phase() != Phase::Play; ++k) {
      PlayerCommand c;
      if (m.phase() == Phase::Kickoff && m.restart.taker >= 0 && m.restart.taker == m.controlled()) {
        c.kick = true;
        c.order = KickOrder{KickType::Pass, Vector2{0.0f, 5.0f}, 0.3f, -1, -1.0f};
      }
      m.setHumanCommand(c);
      m.step();
    }
    m.setHumanCommand(PlayerCommand{});
  }
  // A free kick for `team` `fromGoal` metres from the goal it attacks, `side` across.
  Vector2 spotFor(int team, float fromGoal, float side) const {
    return Vector2{static_cast<float>(m.attackDir(team)) * (kHalfLength - fromGoal), side};
  }
};

// Where a ball path crosses the plane x = goalX (interpolated), false if it never does.
bool crossing(const std::vector<Vector3>& path, float goalX, Vector3* hit) {
  for (size_t k = 1; k < path.size(); ++k) {
    float a = path[k - 1].x - goalX, b = path[k].x - goalX;
    if ((a <= 0.0f) != (b <= 0.0f)) {
      float t = a / (a - b);
      *hit = Vector3Lerp(path[k - 1], path[k], t);
      return true;
    }
  }
  return false;
}

// Largest sideways distance of a path from the straight line between its
// first point and `end` (on the ground plane), signed: + to the right of the
// kicker looking along that line.
float sideways(const std::vector<Vector3>& path, Vector3 end) {
  Vector2 a{path[0].x, path[0].z}, b{end.x, end.z};
  Vector2 d = norm(Vector2{b.x - a.x, b.y - a.y});
  Vector2 right{-d.y, d.x};
  float best = 0.0f;
  for (const Vector3& p : path) {
    if ((p.x - a.x) * (b.x - a.x) + (p.z - a.y) * (b.y - a.y) > (b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y)) break;
    float s = (p.x - a.x) * right.x + (p.z - a.y) * right.y;
    if (std::fabs(s) > std::fabs(best)) best = s;
  }
  return best;
}

Skills goodTaker() {
  Skills s{};
  s.finishing = 0.85f;
  s.shotPower = 0.8f;
  s.longShots = 0.85f;
  s.crossing = 0.85f;
  s.composure = 0.8f;
  s.control = 0.8f;
  return s;
}

KickInput shapedKick(const Skills& sk, Vector2 from, Vector2 target, float aimHeight, float curl, float dip, float power,
                     bool rightFooted = true) {
  KickInput in;
  in.order = KickOrder{KickType::Shot, target, power, -1, aimHeight};
  in.order.shaped = true;
  in.order.curl = curl;
  in.order.dip = dip;
  in.ballPos = Vector3{from.x, kBallRadius, from.y};
  in.playerPos = Vector2{from.x - 0.5f, from.y};
  in.playerFacing = angleOf(Vector2{target.x - from.x, target.y - from.y});
  in.attackDir = target.x > 0.0f ? 1 : -1;
  in.sk = &sk;
  in.exact = true;
  in.rightFooted = rightFooted;
  return in;
}

}  // namespace

TEST_CASE("falta: só as faltas diretas ao alcance do gol têm a preparação de cobrança") {
  Vector2 goal{kHalfLength, 0.0f};
  CHECK(shootingFreeKick(RestartKind::FreeKick, Vector2{kHalfLength - 22.0f, 4.0f}, goal));
  CHECK(shootingFreeKick(RestartKind::FreeKick, Vector2{kHalfLength - 30.0f, -14.0f}, goal));
  CHECK(!shootingFreeKick(RestartKind::FreeKick, Vector2{kHalfLength - 45.0f, 0.0f}, goal));   // too far
  CHECK(!shootingFreeKick(RestartKind::FreeKick, Vector2{kHalfLength - 3.0f, 28.0f}, goal));   // by the corner flag
  CHECK(!shootingFreeKick(RestartKind::IndirectFreeKick, Vector2{kHalfLength - 18.0f, 0.0f}, goal));
  // a free kick in midfield is still taken quickly (no preparation)
  FreeKickLab lab(5);
  MatchAccess::startRestart(lab.m, RestartKind::FreeKick, 0, lab.spotFor(0, 60.0f, 3.0f));
  CHECK(lab.m.restart.stage == PrepStage::None);
  MatchAccess::startRestart(lab.m, RestartKind::FreeKick, 0, lab.spotFor(0, 22.0f, 3.0f));
  CHECK(lab.m.restart.stage == PrepStage::Fetch);
}

TEST_CASE("falta: o cobrador pega a bola, ajeita no local da falta, recua, mira e corre para bater") {
  int done = 0;
  for (uint64_t seed : {3ull, 8ull, 13ull}) {
    FreeKickLab lab(seed);
    Match& m = lab.m;
    REQUIRE(m.phase() == Phase::Play);
    Vector2 spot = lab.spotFor(0, 21.0f + static_cast<float>(seed % 4), seed % 2 ? 5.0f : -3.0f);
    // the ball is somewhere else when the whistle goes (it ran on after the foul)
    m.ball.pos = Vector3{spot.x - 3.0f, kBallRadius, spot.y + 2.0f};
    m.ball.vel = Vector3{2.0f, 0.0f, 1.0f};
    MatchAccess::startRestart(m, RestartKind::FreeKick, 0, spot);
    const float whistle = m.simTime();
    int taker = m.restart.taker;
    REQUIRE(taker >= 0);
    std::vector<PrepStage> seen{m.restart.stage};
    float stageStart = whistle;
    std::vector<float> stageSecs;
    float maxTakerStep = 0.0f, maxBallStepPlaced = 0.0f;
    bool tookInHands = false, placedOnSpot = false, kickFromSpot = false;
    Vector2 prevTaker = m.players[taker].body.pos;
    Vector3 prevBall = m.ball.pos;
    float kickAt = -1.0f;
    for (int k = 0; k < 60 * 40 && m.phase() == Phase::Restart; ++k) {
      m.step();
      const Body& b = m.players[taker].body;
      maxTakerStep = std::max(maxTakerStep, dist(b.pos, prevTaker));
      prevTaker = b.pos;
      if (b.holdingBall) tookInHands = true;
      if (m.restart.placed && m.phase() == Phase::Restart) {
        if (dist(m.ballGround(), spot) < 0.02f) placedOnSpot = true;
        maxBallStepPlaced = std::max(maxBallStepPlaced, Vector3Distance(m.ball.pos, prevBall));
      }
      prevBall = m.ball.pos;
      if (seen.back() != m.restart.stage && m.phase() == Phase::Restart) {
        seen.push_back(m.restart.stage);
        stageSecs.push_back(m.simTime() - stageStart);
        stageStart = m.simTime();
      }
      if (m.phase() == Phase::Play) {
        kickAt = m.simTime();
        kickFromSpot = Vector2Distance(Vector2{m.prevBallPos.x, m.prevBallPos.z}, spot) < 0.05f;
      }
    }
    REQUIRE(m.phase() == Phase::Play);
    std::printf("    semente %llu: etapas", static_cast<unsigned long long>(seed));
    for (PrepStage s : seen) std::printf(" %d", static_cast<int>(s));
    std::printf(" | maior passo do cobrador %.3f m | chute %.1f s após o apito (", maxTakerStep, kickAt - whistle);
    for (float s : stageSecs) std::printf(" %.1f", s);
    std::printf(" )\n");
    const std::vector<PrepStage> expected{PrepStage::Fetch, PrepStage::Carry, PrepStage::Place, PrepStage::StepBack,
                                          PrepStage::Set, PrepStage::RunUp};
    CHECK(seen == expected);
    CHECK(tookInHands);
    CHECK(placedOnSpot);                  // put down exactly where the foul was
    CHECK(kickFromSpot);                  // and kicked from there
    CHECK(maxTakerStep < 0.2f);           // walking and running, never moved by the rules
    CHECK(maxBallStepPlaced < 0.05f);     // the placed ball stays put until the kick
    CHECK(m.lastKicker == taker);
    CHECK(kickAt > 0.0f);
    CHECK(kickAt - whistle < 20.0f);      // prepared, not dragged out
    ++done;
  }
  CHECK_EQ(done, 3);
}

TEST_CASE("falta: com efeito escolhido, o chute sem erro chega ao ponto mirado") {
  BallPhysics physics;
  Skills sk = goodTaker();
  float worstZ = 0.0f, worstY = 0.0f;
  for (float d : {20.0f, 25.0f, 30.0f}) {
    for (float curl : {-1.0f, -0.5f, 0.0f, 0.6f, 1.0f}) {
      for (float dip : {-0.5f, 0.0f, 0.6f}) {
        for (float z : {-2.6f, 2.8f}) {
          Vector2 from{kHalfLength - d, 3.0f};
          Vector2 target{kHalfLength, z};
          float aimHeight = 0.7f;
          std::vector<Vector3> path = kickPath(shapedKick(sk, from, target, aimHeight, curl, dip, 0.7f), physics, 1.0f / 60.0f, 3.0f);
          Vector3 hit;
          REQUIRE(crossing(path, kHalfLength, &hit));
          float wantY = 0.15f + aimHeight * (kGoalHeight - 0.35f);
          worstZ = std::max(worstZ, std::fabs(hit.z - z));
          worstY = std::max(worstY, std::fabs(hit.y - wantY));
          CHECK(std::fabs(hit.z - z) < 0.3f);
          CHECK(std::fabs(hit.y - wantY) < 0.25f);
        }
      }
    }
  }
  std::printf("    pior erro no alvo: lateral %.3f m, altura %.3f m\n", worstZ, worstY);
}

TEST_CASE("falta: o efeito lateral curva a bola para o lado escolhido, mais com mais efeito (parte interna do pé mais que a trivela)") {
  BallPhysics physics;
  Skills sk = goodTaker();
  Vector2 from{kHalfLength - 24.0f, -2.0f};
  Vector2 target{kHalfLength, 2.0f};
  for (bool rightFooted : {true, false}) {
    float prev = -1e9f;
    float bend[5] = {};
    int k = 0;
    for (float curl : {-1.0f, -0.5f, 0.0f, 0.5f, 1.0f}) {
      std::vector<Vector3> path =
          kickPath(shapedKick(sk, from, target, 0.6f, curl, 0.2f, 0.7f, rightFooted), physics, 1.0f / 60.0f, 3.0f);
      Vector3 hit;
      REQUIRE(crossing(path, kHalfLength, &hit));
      // the bend, measured against the straight line to where it went in: a
      // ball curled to the right goes out to the left of that line first
      float s = sideways(path, hit);
      bend[k++] = s;
      // the inside of the foot bends it across him (to the left for a
      // right-footed taker); the outside of it the other way
      bool inside = rightFooted ? curl < 0.0f : curl > 0.0f;
      std::printf("    %s, efeito %+.1f (%s): desvio máximo da reta %+.2f m\n", rightFooted ? "destro" : "canhoto", curl,
                  curl == 0.0f ? "sem curva" : (inside ? "parte interna" : "trivela"), s);
      float least = inside ? 0.5f : 0.25f;
      if (curl == 0.0f) CHECK(std::fabs(s) < 0.2f);
      if (curl > 0.0f) CHECK(s < -least * curl);
      if (curl < 0.0f) CHECK(s > least * -curl);
      // more curl, the ball starts further out the other way
      CHECK(-s >= prev - 0.05f);
      prev = -s;
    }
    // the same curl bends more off the inside of the foot than off the outside
    float insideBend = rightFooted ? bend[0] : -bend[4], outsideBend = rightFooted ? -bend[4] : bend[0];
    CHECK(insideBend > outsideBend + 0.1f);
  }
}

TEST_CASE("falta: tocada embaixo a trajetória é a mais alta; em cima sobe e cai mais rápido; no centro, a mais direta") {
  BallPhysics physics;
  Skills sk = goodTaker();
  Vector2 from{kHalfLength - 22.0f, 0.0f};
  Vector2 target{kHalfLength, 2.5f};
  auto apex = [&](float dip, float* fallSpeed) {
    std::vector<Vector3> path = kickPath(shapedKick(sk, from, target, 0.55f, 0.0f, dip, 0.7f), physics, 1.0f / 60.0f, 3.0f);
    float top = 0.0f;
    size_t topAt = 0;
    for (size_t k = 0; k < path.size(); ++k)
      if (path[k].y > top) top = path[k].y, topAt = k;
    Vector3 hit;
    crossing(path, kHalfLength, &hit);
    // how steeply it comes down over the last stretch before the line
    size_t k = path.size() - 1;
    while (k > 0 && path[k].x > kHalfLength) --k;
    *fallSpeed = k > 5 ? (path[k - 5].y - path[k].y) * 12.0f : 0.0f;
    (void)topAt;
    return top;
  };
  float fallDip, fallFlat, fallFloat;
  float topDip = apex(0.8f, &fallDip), topFlat = apex(0.0f, &fallFlat), topFloat = apex(-0.8f, &fallFloat);
  std::printf("    ápice: por cima %.2f m, no centro %.2f m, por baixo %.2f m | queda %.1f / %.1f / %.1f m/s\n", topDip,
              topFlat, topFloat, fallDip, fallFlat, fallFloat);
  CHECK(topDip > topFlat + 0.15f);    // over the wall
  CHECK(fallDip > fallFlat + 0.5f);   // and down under the bar
  CHECK(topFloat > topFlat + 0.25f);  // under the ball: the highest of the three
  CHECK(topFloat > topDip + 0.1f);
}

TEST_CASE("falta: a prévia da mira é o chute sem erro, e o chute real fica perto dela") {
  FreeKickLab lab(21, 0);
  Match& m = lab.m;
  Vector2 spot = lab.spotFor(0, 23.0f, 2.0f);
  MatchAccess::startRestart(m, RestartKind::FreeKick, 0, spot);
  // the human's taker: skip to his mark
  REQUIRE(m.restart.taker == m.controlled());
  for (int k = 0; k < 60 && !m.skipRestartPrep(); ++k) m.step();
  REQUIRE(m.restart.stage == PrepStage::Set);
  int taker = m.restart.taker;
  Vector2 g = m.oppGoal(0);
  KickOrder o{KickType::Shot, Vector2{g.x, -2.4f}, 0.72f, -1, 0.75f};
  o.shaped = true;
  o.curl = -0.7f;
  o.dip = 0.4f;
  std::vector<Vector3> preview = m.previewKick(taker, o);
  Vector3 want;
  REQUIRE(crossing(preview, g.x, &want));
  CHECK(std::fabs(want.z - (-2.4f)) < 0.3f);
  // the same order through kickPath directly: the same path
  KickInput in;
  in.order = o;
  in.ballPos = m.ball.pos;
  in.playerPos = m.players[taker].body.pos;
  in.playerFacing = m.players[taker].body.facing;
  in.attackDir = m.attackDir(0);
  in.sk = &m.players[taker].sk;
  in.rightFooted = m.players[taker].info.rightFooted();
  std::vector<Vector3> direct = kickPath(in, m.physics, 1.0f / 30.0f, 3.2f);
  REQUIRE(direct.size() == preview.size());
  for (size_t k = 0; k < direct.size(); ++k) CHECK(Vector3Distance(direct[k], preview[k]) < 1e-4f);
  // ordered at the mark: the run-up, then the kick from the spot
  bool ran = false;
  for (int k = 0; k < 60 * 8 && m.phase() == Phase::Restart; ++k) {
    PlayerCommand c;
    if (m.restart.ready && m.restart.stage == PrepStage::Set) {
      c.kick = true;
      c.order = o;
    }
    m.setHumanCommand(c);
    m.step();
    ran = ran || m.restart.stage == PrepStage::RunUp;
  }
  REQUIRE(m.phase() == Phase::Play);
  CHECK(ran);
  CHECK(m.lastKicker == taker);
  CHECK(m.lastKickType == KickType::Shot);
}

TEST_CASE("falta: pular a preparação deixa a bola no local e o cobrador na marca, sem chute nem eventos a mais") {
  FreeKickLab lab(17);
  Match& m = lab.m;
  Vector2 spot = lab.spotFor(0, 24.0f, -4.0f);
  MatchAccess::startRestart(m, RestartKind::FreeKick, 0, spot);
  for (int k = 0; k < 90; ++k) m.step();  // he is on his way to the ball
  REQUIRE(m.restart.stage == PrepStage::Fetch);
  int kicks = 0;
  CHECK(m.skipRestartPrep());
  for (const MatchEvent& e : m.events) kicks += e.type == EventType::Kick ? 1 : 0;
  CHECK(m.restart.stage == PrepStage::Set);
  CHECK(m.restart.placed);
  CHECK(dist(m.ballGround(), spot) < 0.01f);
  CHECK(dist(m.players[m.restart.taker].body.pos, m.restart.mark) < 0.01f);
  CHECK(!m.players[m.restart.taker].body.holdingBall);
  CHECK(!m.skipRestartPrep());  // nothing left to skip
  // the kick still comes, once
  for (int k = 0; k < 60 * 15 && m.phase() == Phase::Restart; ++k) {
    m.step();
    for (const MatchEvent& e : m.events) kicks += e.type == EventType::Kick ? 1 : 0;
  }
  CHECK(m.phase() == Phase::Play);
  CHECK_EQ(kicks, 1);
}

TEST_CASE("falta: cobranças da CPU às vezes entram, às vezes param na barreira ou no goleiro") {
  int goals = 0, onTarget = 0, blocked = 0, saves = 0, total = 0;
  for (uint64_t seed = 100; seed < 136; ++seed) {
    FreeKickLab lab(seed);
    Match& m = lab.m;
    if (m.phase() != Phase::Play) continue;
    Vector2 spot = lab.spotFor(0, 19.0f + static_cast<float>(seed % 9), static_cast<float>(static_cast<int>(seed % 13) - 6));
    MatchAccess::startRestart(m, RestartKind::FreeKick, 0, spot);
    for (int k = 0; k < 60 * 40 && m.phase() == Phase::Restart; ++k) m.step();
    if (m.phase() != Phase::Play || m.lastKickType != KickType::Shot) continue;  // played short
    ++total;
    int score0 = m.teams[0].score;
    bool block = false, save = false;
    for (int k = 0; k < 60 * 4; ++k) {
      m.step();
      for (const MatchEvent& e : m.events) {
        if (e.type == EventType::Block) block = true;
        if (e.type == EventType::Save) save = true;
      }
      if (m.phase() != Phase::Play) break;
    }
    bool goal = m.teams[0].score > score0;
    goals += goal ? 1 : 0;
    blocked += block ? 1 : 0;
    saves += save ? 1 : 0;
    onTarget += (goal || save) ? 1 : 0;
  }
  std::printf("    %d chutes de falta: %d gols, %d no alvo, %d na barreira, %d defesas\n", total, goals, onTarget, blocked, saves);
  CHECK(total >= 15);
  CHECK(goals >= 1);
  CHECK(goals * 100 <= total * 45);  // a chance, not a penalty
  CHECK(onTarget * 100 >= total * 20);
  CHECK(blocked + saves >= 1);
}
