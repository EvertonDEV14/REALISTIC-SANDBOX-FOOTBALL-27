// Restarts (Etapa 2.5, item 9): the opponents respect the distance or the
// area of each kind of restart (free kick, goal kick, penalty, throw-in,
// corner, kick-off), the wall forms in place without players crossing each
// other, nobody stands on the ball or on another player, the invisible zones
// hold the human player too and vanish as soon as the ball is in play, and a
// goalkeeper holding the ball is not challenged.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>

#include "TestFramework.hpp"
#include "leagues/Database.hpp"
#include "match/BallHold.hpp"
#include "match/Match.hpp"
#include "match/MatchAccess.hpp"
#include "match/TeamSheetBuilder.hpp"

using namespace rsf;
using namespace rsf::match;

namespace {

Database& restartDb() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("restart-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  return db;
}

// How far p is inside the penalty area at the end `end` (<= 0: outside).
float depthInArea(Vector2 p, int end) {
  float d = static_cast<float>(end) * p.x;
  float in = std::min({d - (kHalfLength - kPenaltyAreaDepth), kPenaltyAreaHalfWidth - std::fabs(p.y)});
  return in;
}

// Closest pair of active players (and who they are).
float closestPair(const std::array<Vector2, 22>& pos, const Match& m, int* a = nullptr, int* b = nullptr) {
  float best = 1e9f;
  for (int i = 0; i < 22; ++i) {
    if (!m.players[i].active) continue;
    for (int j = i + 1; j < 22; ++j) {
      if (!m.players[j].active) continue;
      float d = dist(pos[i], pos[j]);
      if (d < best) {
        best = d;
        if (a) *a = i;
        if (b) *b = j;
      }
    }
  }
  return best;
}

// A match between Flamengo (home, CPU) and Palmeiras (away, human), past the
// kick-off, where a test starts the restart it wants.
struct RestartLab {
  Match m;

  static MatchConfig config(uint64_t seed) {
    Database& db = restartDb();
    const Club* h = db.club("bra-flamengo");
    const Club* a = db.club("bra-palmeiras");
    MatchConfig cfg;
    cfg.teams[0] = makeTeamSheet(db, *h, "home", autoLineup(db.squad(h->id), formationById("4-3-3"), 9));
    cfg.teams[1] = makeTeamSheet(db, *a, "away", autoLineup(db.squad(a->id), formationById("4-4-2"), 9));
    cfg.humanTeam = 1;
    cfg.halfMinutes = 5.0f;
    cfg.seed = seed;
    return cfg;
  }

  explicit RestartLab(uint64_t seed) : m(config(seed)) {
    for (int k = 0; k < 60 * 12 && m.phase() != Phase::Play; ++k) {
      PlayerCommand c;
      if (m.phase() == Phase::Kickoff && m.restart.taker == m.controlled()) {
        c.kick = true;
        c.order = KickOrder{KickType::Pass, Vector2{0.0f, 5.0f}, 0.3f, -1, -1.0f};
      }
      m.setHumanCommand(c);
      m.step();
    }
  }

  void put(int i, Vector2 p) {
    m.players[i].body.pos = p;
    m.players[i].body.vel = Vector2{0.0f, 0.0f};
  }

  // The human's command: run at `target` (the ball, usually).
  PlayerCommand runAt(Vector2 target) const {
    PlayerCommand c;
    int me = m.controlled();
    if (me < 0) return c;
    Vector2 d{target.x - m.players[me].body.pos.x, target.y - m.players[me].body.pos.y};
    float l = len(d);
    if (l > 0.05f) c.move = Vector2{d.x / l, d.y / l};
    c.sprint = true;
    return c;
  }

  // The restart as it stood the step before the ball was played.
  struct Taken {
    bool taken = false;
    RestartState rs;
    std::array<Vector2, 22> pos{};
    float seconds = 0.0f;
    float minPair = 1e9f;           // closest two players while organising (after the first second)
    bool humanBackIn = false;       // the human got back into his zone after leaving it
  };

  // Starts the restart, lets `setup` place players, then plays until the
  // ball is in play. `human` (optional) is the human's command every step.
  Taken play(RestartKind kind, int team, Vector2 spot, const std::function<void()>& setup,
             const std::function<PlayerCommand()>& human = {}, float maxSecs = 25.0f) {
    MatchAccess::startRestart(m, kind, team, spot);
    if (setup) setup();
    Taken t;
    bool humanWasClear = false;
    for (int k = 0; k < static_cast<int>(maxSecs * 60.0f); ++k) {
      m.setHumanCommand(human ? human() : PlayerCommand{});
      bool dead = m.phase() == Phase::Restart || m.phase() == Phase::Kickoff;
      if (dead) {
        t.rs = m.restart;
        for (int i = 0; i < 22; ++i) t.pos[i] = m.players[i].body.pos;
        if (m.restart.timer > 1.0f) t.minPair = std::min(t.minPair, closestPair(t.pos, m));
      }
      m.step();
      if (m.phase() == Phase::Play) {
        t.taken = true;
        t.seconds = static_cast<float>(k + 1) / 60.0f;
        break;
      }
      int me = m.controlled();
      if (me >= 0 && human) {
        zones::Region r = zones::regionFor(m, me);
        if (!r.empty()) {
          float cl = zones::clearance(r, m.players[me].body.pos);
          if (cl >= 0.0f) humanWasClear = true;
          else if (humanWasClear && cl < -0.15f) t.humanBackIn = true;
        }
      }
    }
    return t;
  }
};

}  // namespace

TEST_CASE("reinícios: falta com adversários a 9,15 m e o humano fora da distância") {
  RestartLab lab(41);
  Match& m = lab.m;
  REQUIRE(m.phase() == Phase::Play);
  int dir = m.attackDir(0);
  Vector2 spot{static_cast<float>(dir) * (kHalfLength - 22.0f), 6.0f};
  const int human = 20;
  auto t = lab.play(
      RestartKind::FreeKick, 0, spot,
      [&] {
        // the human stands beside the ball (the reference image) and the
        // fouler on it
        lab.put(human, Vector2{spot.x + 0.8f, spot.y});
        lab.put(17, Vector2{spot.x - 0.4f * static_cast<float>(dir), spot.y + 0.6f});
        m.switchTo(human);
      },
      [&] { return lab.runAt(spot); });
  REQUIRE(t.taken);
  CHECK(t.rs.kind == RestartKind::FreeKick);
  for (int i = 11; i < 22; ++i) {
    if (!m.players[i].active) continue;
    CHECK(dist(t.pos[i], spot) > kWallDistance - 0.15f);
  }
  CHECK(!t.humanBackIn);
  // the taker's teammates keep off the ball
  for (int i = 0; i < 11; ++i)
    if (i != t.rs.taker && m.players[i].active) CHECK(dist(t.pos[i], spot) > zones::kTeammateRoom - 0.15f);
  // nobody overlaps anybody while the restart is organised
  CHECK(t.minPair > 0.6f);
}

TEST_CASE("reinícios: barreira estável, entre a bola e o gol, sem cruzamentos") {
  RestartLab lab(43);
  Match& m = lab.m;
  REQUIRE(m.phase() == Phase::Play);
  int dir = m.attackDir(0);
  Vector2 spot{static_cast<float>(dir) * (kHalfLength - 21.0f), -5.0f};
  Vector2 goal{static_cast<float>(dir) * kHalfLength, 0.0f};
  std::array<int, 6> firstWall{};
  int firstCount = -1;
  bool membersChanged = false;
  auto t = lab.play(
      RestartKind::FreeKick, 0, spot, [&] {},
      [&] {
        if (m.restart.wallCount > 0) {
          if (firstCount < 0) {
            firstCount = m.restart.wallCount;
            firstWall = m.restart.wall;
          } else if (m.restart.wallCount != firstCount || m.restart.wall != firstWall) {
            membersChanged = true;
          }
        }
        return PlayerCommand{};
      });
  REQUIRE(t.taken);
  REQUIRE(t.rs.wallCount >= 3);
  CHECK(!membersChanged);
  Vector2 toGoal = norm(Vector2{goal.x - spot.x, goal.y - spot.y});
  Vector2 side = perp(toGoal);
  Vector2 c{0.0f, 0.0f};
  float prevLat = -1e9f;
  bool ordered = true;
  for (int w = 0; w < t.rs.wallCount; ++w) {
    Vector2 p = t.pos[t.rs.wall[w]];
    float d = dist(p, spot);
    CHECK(d > kWallDistance - 0.15f);
    CHECK(d < kWallDistance + 1.2f);
    c = Vector2{c.x + p.x, c.y + p.y};
    float lat = dot(Vector2{p.x - spot.x, p.y - spot.y}, side);
    if (lat < prevLat) ordered = false;
    prevLat = lat;
  }
  CHECK(ordered);  // members stand in their slot order: nobody went through the others
  c = Vector2{c.x / static_cast<float>(t.rs.wallCount), c.y / static_cast<float>(t.rs.wallCount)};
  // the wall blocks the way to goal: its centre is close to the ball-goal line
  float off = std::fabs(dot(Vector2{c.x - spot.x, c.y - spot.y}, side));
  CHECK(off < 1.8f);
  CHECK(dot(Vector2{c.x - spot.x, c.y - spot.y}, toGoal) > kWallDistance - 0.3f);
  // shoulder to shoulder, without overlapping
  for (int w = 1; w < t.rs.wallCount; ++w) {
    float gap = dist(t.pos[t.rs.wall[w]], t.pos[t.rs.wall[w - 1]]);
    CHECK(gap > 0.6f);
    CHECK(gap < 1.2f);
  }
}

TEST_CASE("reinícios: tiro de meta só depois que os adversários saem da área") {
  RestartLab lab(47);
  Match& m = lab.m;
  REQUIRE(m.phase() == Phase::Play);
  int end = -m.attackDir(0);  // Flamengo's own end
  Vector2 spot{static_cast<float>(end) * (kHalfLength - 5.0f), 5.5f};
  const int human = 20;
  auto t = lab.play(
      RestartKind::GoalKick, 0, spot,
      [&] {
        // the human next to the ball and the keeper (the reference image),
        // two more opponents deep in the area
        lab.put(human, Vector2{spot.x - static_cast<float>(end) * 1.0f, spot.y + 1.0f});
        lab.put(19, Vector2{static_cast<float>(end) * (kHalfLength - 8.0f), -6.0f});
        lab.put(18, Vector2{static_cast<float>(end) * (kHalfLength - 2.0f), 19.0f});
        m.switchTo(human);
      },
      [&] { return lab.runAt(spot); });
  REQUIRE(t.taken);
  CHECK(t.rs.kind == RestartKind::GoalKick);
  for (int i = 11; i < 22; ++i) {
    if (!m.players[i].active) continue;
    CHECK(depthInArea(t.pos[i], end) < 0.15f);
  }
  CHECK(!t.humanBackIn);
  CHECK(t.minPair > 0.6f);
}

TEST_CASE("reinícios: pênalti com todos fora da área e da meia-lua, goleiro na linha") {
  RestartLab lab(53);
  Match& m = lab.m;
  REQUIRE(m.phase() == Phase::Play);
  int dir = m.attackDir(0);
  Vector2 spot{static_cast<float>(dir) * (kHalfLength - kPenaltySpot), 0.0f};
  auto t = lab.play(RestartKind::Penalty, 0, spot, [&] {
    // the foul happened in a crowded area
    for (int k = 0; k < 8; ++k) {
      int i = (k % 2 == 0 ? 1 : 12) + k / 2;
      lab.put(i, Vector2{static_cast<float>(dir) * (kHalfLength - 4.0f - static_cast<float>(k)), -6.0f + 1.7f * static_cast<float>(k)});
    }
  });
  REQUIRE(t.taken);
  CHECK(t.rs.kind == RestartKind::Penalty);
  float markX = static_cast<float>(dir) * (kHalfLength - kPenaltySpot);
  int gk = m.keeperOf(1);
  for (int i = 0; i < 22; ++i) {
    if (!m.players[i].active || i == t.rs.taker || i == gk) continue;
    CHECK(depthInArea(t.pos[i], dir) < 0.15f);
    CHECK(dist(t.pos[i], spot) > kWallDistance - 0.15f);
    CHECK(static_cast<float>(dir) * (t.pos[i].x - markX) < 0.15f);  // behind the penalty mark
  }
  REQUIRE(gk >= 0);
  CHECK(std::fabs(t.pos[gk].x - static_cast<float>(dir) * kHalfLength) < 0.9f);
  CHECK(std::fabs(t.pos[gk].y) < kGoalHalfWidth);
  CHECK(dist(t.pos[t.rs.taker], spot) < 1.0f);
  CHECK(t.minPair > 0.6f);
}

TEST_CASE("reinícios: lateral com adversários a 2 m, mesmo o humano") {
  RestartLab lab(59);
  Match& m = lab.m;
  REQUIRE(m.phase() == Phase::Play);
  Vector2 spot{8.0f, kHalfWidth};
  const int human = 16;
  auto t = lab.play(
      RestartKind::ThrowIn, 0, spot,
      [&] {
        lab.put(human, Vector2{spot.x + 0.4f, spot.y - 0.5f});
        m.switchTo(human);
      },
      [&] { return lab.runAt(spot); });
  REQUIRE(t.taken);
  for (int i = 11; i < 22; ++i)
    if (m.players[i].active) CHECK(dist(t.pos[i], spot) > zones::kThrowInDistance - 0.15f);
  CHECK(!t.humanBackIn);
}

namespace {

// What a player's own legs cannot do: how much his velocity changes in a step
// (m/s) and how far he is put from where it takes him (m), with nobody
// touching him.
struct Jerk {
  float dv = 0.0f, put = 0.0f, turn = 0.0f;
  void add(const Match& m, int i, const Body& was) {
    const Body& b = m.players[i].body;
    for (int j = 0; j < 22; ++j)
      if (j != i && m.players[j].active && dist(m.players[j].body.pos, b.pos) < 2.0f * kPlayerRadius + 0.06f) return;
    dv = std::max(dv, dist(b.vel, was.vel));
    put = std::max(put, dist(b.pos, Vector2{was.pos.x + b.vel.x * kDt, was.pos.y + b.vel.y * kDt}));
    turn = std::max(turn, std::fabs(wrapAngle(b.facing - was.facing)));
  }
};

}  // namespace

TEST_CASE("reinícios: quem chega correndo à zona freia e sai dela — não bate numa parede nem é posto no lugar") {
  struct Case {
    const char* name;
    RestartKind kind;
    Vector2 spot;   // (attacking end of the taking team: +x)
    Vector2 from;   // where he is when the ball goes dead, from the spot
    float speed;    // m/s towards it
    bool human;
  };
  const Case cases[] = {
      {"lateral, a 2,3 m", RestartKind::ThrowIn, {6.0f, kHalfWidth}, {2.3f, -0.6f}, 7.0f, false},
      {"lateral, a 2,1 m", RestartKind::ThrowIn, {-9.0f, -kHalfWidth}, {-1.2f, 1.8f}, 6.0f, false},
      {"falta, a 9,6 m", RestartKind::IndirectFreeKick, {-12.0f, 3.0f}, {9.6f, 1.0f}, 7.5f, false},
      {"falta, a 9,4 m, o jogador", RestartKind::IndirectFreeKick, {-12.0f, 3.0f}, {9.4f, -1.0f}, 7.0f, true},
      {"tiro de meta, a 0,5 m da área", RestartKind::GoalKick, {-kHalfLength + 5.5f, 5.0f}, {11.5f, -6.0f}, 7.5f, false},
      {"lateral, companheiro a 2,4 m", RestartKind::ThrowIn, {3.0f, kHalfWidth}, {1.7f, -1.7f}, 6.5f, false},
  };
  int n = 0;
  for (const Case& c : cases) {
    RestartLab lab(59 + static_cast<uint64_t>(n));
    Match& m = lab.m;
    REQUIRE(m.phase() == Phase::Play);
    const float dir = static_cast<float>(m.attackDir(0));
    const Vector2 spot{dir * c.spot.x, c.spot.y};
    const bool mate = std::string(c.name).find("companheiro") != std::string::npos;
    const int who = mate ? 6 : 20;
    if (c.human) m.switchTo(who);
    else m.switchTo(12);
    MatchAccess::startRestart(m, c.kind, 0, spot);
    if (mate && m.restart.taker == who) {
      // (somebody else takes it)
      lab.put(who, Vector2{0.0f, 0.0f});
      for (int i = 1; i < 11; ++i)
        if (i != who && m.players[i].active) lab.put(i, Vector2{spot.x - dir * 2.0f * static_cast<float>(i), spot.y * 0.8f});
      MatchAccess::startRestart(m, c.kind, 0, spot);
    }
    REQUIRE(m.restart.taker != who);
    const Vector2 from{spot.x + dir * c.from.x, spot.y + c.from.y};
    lab.put(who, from);
    const Vector2 way = norm(Vector2{spot.x - from.x, spot.y - from.y});
    m.players[who].body.vel = Vector2{way.x * c.speed, way.y * c.speed};
    m.players[who].body.facing = angleOf(way);
    Jerk j;
    float deepest = 0.0f, atKick = -9.0f, seconds = 0.0f;
    bool taken = false;
    std::array<Body, 22> was;
    for (int k = 0; k < 60 * 25 && !taken; ++k) {
      for (int i = 0; i < 22; ++i) was[i] = m.players[i].body;
      const zones::Region r = zones::regionFor(m, who);
      if (!r.empty()) atKick = zones::clearance(r, m.players[who].body.pos), deepest = std::min(deepest, atKick);
      m.setHumanCommand(c.human ? lab.runAt(spot) : PlayerCommand{});
      m.step();
      if (m.phase() == Phase::Play) taken = true;
      else j.add(m, who, was[who]);
      seconds = static_cast<float>(k + 1) / 60.0f;
    }
    std::printf("    %s: a velocidade muda no máximo %.2f m/s por passo, posto fora do caminho %.3f m; entrou %.2f m, na cobrança a %.2f m, batida em %.1f s\n", c.name,
                j.dv, j.put, -deepest, atKick, seconds);
    CHECK(taken);
    CHECK(j.dv < 0.30f);
    CHECK(j.put < 0.025f);
    CHECK(atKick > -0.16f);
    CHECK(seconds < 14.0f);
    ++n;
  }
}

TEST_CASE("reinícios: lateral — o cobrador vai até a linha, para, vira para o campo e só então pega a bola") {
  struct Case {
    const char* name;
    Vector2 from;   // from the spot: along the line, + into the pitch
    float speed;
    float facing;   // 0: facing the pitch
    bool human;
  };
  const Case cases[] = {
      {"do campo, correndo", {-1.0f, 6.0f}, 5.0f, PI, false}, {"pela linha, correndo", {-5.0f, 0.4f}, 6.0f, PI / 2, false},
      {"ao lado da bola, de costas", {0.9f, 0.2f}, 0.0f, PI, false}, {"de fora", {1.5f, -1.0f}, 0.0f, -PI / 2, false},
      {"de frente para a linha", {0.1f, 1.0f}, 2.0f, PI, false}, {"do campo, o jogador", {2.0f, 5.0f}, 5.0f, PI, true},
  };
  int n = 0;
  for (const Case& c : cases)
    for (float sideOf : {1.0f, -1.0f}) {
      RestartLab lab(83 + static_cast<uint64_t>(n));
      Match& m = lab.m;
      REQUIRE(m.phase() == Phase::Play);
      const Vector2 spot{4.0f, sideOf * kHalfWidth};
      const int team = c.human ? 1 : 0, who = m.first(team) + 4;
      const Vector2 from{spot.x + c.from.x, spot.y - sideOf * c.from.y};
      for (int i = 0; i < 22; ++i)
        if (m.players[i].active && i != who && dist(m.players[i].body.pos, spot) < 9.0f) lab.put(i, Vector2{m.players[i].body.pos.x, -sideOf * 5.0f + static_cast<float>(i) * 0.9f * -sideOf});
      lab.put(who, from);
      MatchAccess::startRestart(m, RestartKind::ThrowIn, team, spot);
      REQUIRE(m.restart.taker == who);
      Body& b = m.players[who].body;
      const float in = sideOf > 0.0f ? -PI / 2 : PI / 2;
      b.facing = wrapAngle(in + c.facing);
      const Vector2 way = fromAngle(b.facing);
      b.vel = Vector2{way.x * c.speed, way.y * c.speed};
      Jerk j;
      bool held = false, thrown = false;
      float speed = 9.0f, off = 9.0f, ahead = 9.0f, aside = 9.0f, took = 0.0f, seconds = 0.0f;
      for (int k = 0; k < 60 * 20 && !thrown; ++k) {
        const Body was = b;
        PlayerCommand order;
        if (c.human && m.restart.ready && b.holdTime > 1.2f) {
          order.kick = true;
          order.order = KickOrder{KickType::ThrowShort, Vector2{spot.x + 5.0f, spot.y - sideOf * 6.0f}, 0.4f, -1, -1.0f};
        }
        m.setHumanCommand(order);
        m.step();
        seconds = static_cast<float>(k + 1) / 60.0f;
        if (m.phase() == Phase::Play) {
          thrown = true;
          break;
        }
        j.add(m, who, was);
        if (b.holdingBall && !held) {
          held = true;
          took = seconds;
          speed = len(b.vel);
          off = std::fabs(wrapAngle(b.facing - in));
          ahead = b.holdFrom.x * hold::bodyScale(b.height), aside = std::fabs(b.holdFrom.z * hold::bodyScale(b.height));
        }
      }
      std::printf("    %s: pega a bola aos %.1f s a %.2f m/s, %.2f rad fora, bola %.2f m à frente e %.2f ao lado; muda %.2f m/s, posto %.3f m, vira %.3f rad por passo; lança aos %.1f s\n",
                  c.name, took, speed, off, ahead, aside, j.dv, j.put, j.turn, seconds);
      CHECK(held);
      CHECK(thrown);
      CHECK(j.dv < 0.30f);
      CHECK(j.put < 0.025f);
      CHECK(j.turn < 0.24f);
      CHECK(speed < 0.6f);
      CHECK(off < 0.35f);
      CHECK(ahead > 0.25f);
      CHECK(ahead < 0.58f);
      CHECK(aside < 0.22f);
      CHECK(took < 7.0f);
      CHECK(seconds < 12.0f);
      ++n;
    }
}

TEST_CASE("reinícios: escanteio organizado, sem sobreposição na pequena área") {
  RestartLab lab(61);
  Match& m = lab.m;
  REQUIRE(m.phase() == Phase::Play);
  int dir = m.attackDir(0);
  Vector2 spot{static_cast<float>(dir) * (kHalfLength - 0.35f), kHalfWidth - 0.35f};
  const int human = 13;
  auto t = lab.play(
      RestartKind::Corner, 0, spot,
      [&] {
        lab.put(human, Vector2{spot.x - static_cast<float>(dir) * 2.0f, spot.y - 2.0f});
        m.switchTo(human);
      },
      [&] { return lab.runAt(spot); });
  REQUIRE(t.taken);
  for (int i = 11; i < 22; ++i)
    if (m.players[i].active) CHECK(dist(t.pos[i], spot) > kWallDistance - 0.15f);
  int a = -1, b = -1;
  float closest = closestPair(t.pos, m, &a, &b);
  CHECK(closest > 0.6f);
  CHECK(t.minPair > 0.6f);
  // nobody stands on the keeper in the goal area
  int gk = m.keeperOf(1);
  REQUIRE(gk >= 0);
  for (int i = 0; i < 22; ++i)
    if (i != gk && m.players[i].active) CHECK(dist(t.pos[i], t.pos[gk]) > 0.9f);
  // the box is organised: attackers and markers in it, not piled up
  int inBox = 0;
  for (int i = 0; i < 22; ++i)
    if (m.players[i].active && i != gk && depthInArea(t.pos[i], dir) > 0.0f) inBox++;
  CHECK(inBox >= 8);
}

// The officials' places while the ball is dead: out of the way of the one who
// takes it, where they will see the next play from.
TEST_CASE("reinícios: escanteio — o bandeirinha recua para trás da bandeira, longe de quem cobra") {
  float nearest = 99.0f, off = 0.0f;
  int corners = 0;
  for (uint64_t seed = 71; seed <= 78; ++seed) {
    RestartLab lab(seed);
    Match& m = lab.m;
    REQUIRE(m.phase() == Phase::Play);
    // the corner of one of the two flags an assistant is at (the left one on
    // the far side, the right one on the near side), for the team attacking it
    const int a = seed % 2 == 0 ? 1 : 2;
    const float end = a == 1 ? -1.0f : 1.0f;
    const int team = m.attackDir(0) == static_cast<int>(end) ? 0 : 1;
    // (the game going on there: the ball just gone out)
    m.officials[static_cast<size_t>(a)].body.pos = Vector2{end * 49.0f, end * (kHalfWidth + 1.3f)};
    MatchAccess::startRestart(m, RestartKind::Corner, team, Vector2{end * (kHalfLength - 0.35f), end * (kHalfWidth - 0.35f)});
    for (int k = 0; k < 60 * 25 && m.phase() == Phase::Restart; ++k) {
      if (m.restart.taker >= 0 && m.restart.ready && m.controlled() == m.restart.taker) {
        PlayerCommand c;
        c.kick = true;
        c.order = KickOrder{KickType::Cross, Vector2{end * 42.0f, 0.0f}, 0.6f, -1, -1.0f};
        m.setHumanCommand(c);
      } else {
        m.setHumanCommand(PlayerCommand{});
      }
      m.step();
      if (m.restart.taker < 0 || m.phase() != Phase::Restart) continue;
      nearest = std::min(nearest, dist(m.officials[static_cast<size_t>(a)].body.pos, m.players[static_cast<size_t>(m.restart.taker)].body.pos));
      if (m.restart.stage != PrepStage::RunUp) continue;
      const Vector2 at = m.officials[static_cast<size_t>(a)].body.pos;
      off = std::max(off, std::fabs(at.x * end - kHalfLength));
      CHECK(at.y * end > kHalfWidth + 2.0f && at.y * end < kHalfWidth + kBoardsBehind - 0.4f);
    }
    corners += m.phase() == Phase::Play ? 1 : 0;
  }
  std::printf("  %d escanteios: o bandeirinha nunca a menos de %.2f m de quem cobra; na cobrança, a no máximo %.2f m da linha de fundo\n", corners, nearest, off);
  CHECK(corners == 8);
  CHECK(nearest > 1.5f);
  CHECK(off < 1.6f);
}

TEST_CASE("reinícios: tiro de meta — o árbitro vai para o meio esperar a bola, sem seguir o goleiro até a área") {
  float least = 99.0f, back = 0.0f;
  int kicks = 0;
  for (uint64_t seed = 81; seed <= 86; ++seed) {
    RestartLab lab(seed);
    Match& m = lab.m;
    REQUIRE(m.phase() == Phase::Play);
    const float end = seed % 2 == 0 ? -1.0f : 1.0f;
    const int team = m.attackDir(0) == static_cast<int>(end) ? 1 : 0;
    Body& ref = m.officials[0].body;
    ref.pos = Vector2{end * 36.0f, -9.0f};  // (behind the attack that ended there)
    ref.vel = Vector2{0.0f, 0.0f};
    const float from = kHalfLength - ref.pos.x * end;
    MatchAccess::startRestart(m, RestartKind::GoalKick, team, Vector2{end * (kHalfLength - 5.0f), 5.5f});
    for (int k = 0; k < 60 * 40 && m.phase() == Phase::Restart; ++k) {
      m.setHumanCommand(PlayerCommand{});
      if (m.restart.ready && m.controlled() == m.restart.taker) {
        PlayerCommand c;
        c.kick = true;
        c.order = KickOrder{KickType::GoalKick, Vector2{-end * 5.0f, 0.0f}, 0.8f, -1, -1.0f};
        m.setHumanCommand(c);
      }
      m.step();
      back = std::max(back, from - (kHalfLength - ref.pos.x * end));
    }
    if (m.phase() != Phase::Play) continue;
    ++kicks;
    least = std::min(least, kHalfLength - ref.pos.x * end);
  }
  std::printf("  %d tiros de meta: na cobrança o árbitro a pelo menos %.1f m da linha de fundo; andou no máximo %.1f m para perto dela\n", kicks, least, back);
  CHECK(kicks == 6);
  CHECK(least > 24.0f);
  CHECK(back < 0.5f);
}

TEST_CASE("reinícios: saída de bola com cada time no seu campo") {
  RestartLab lab(67);
  Match& m = lab.m;
  REQUIRE(m.phase() == Phase::Play);
  MatchAccess::scoreGoal(m, 9);  // Flamengo scores: Palmeiras (the human) kicks off
  // (after the celebration, which runs its full length here)
  for (int k = 0; k < 60 * 15 && m.phase() != Phase::Kickoff; ++k) {
    m.setHumanCommand(PlayerCommand{});
    m.step();
  }
  REQUIRE(m.phase() == Phase::Kickoff);
  std::array<Vector2, 22> pos{};
  int taker = -1;
  bool taken = false;
  for (int k = 0; k < 60 * 10; ++k) {
    PlayerCommand c;
    if (m.restart.ready && m.restart.taker == m.controlled()) {
      c.kick = true;
      c.order = KickOrder{KickType::Pass, Vector2{-5.0f * static_cast<float>(m.attackDir(1)), 5.0f}, 0.3f, -1, -1.0f};
    }
    for (int i = 0; i < 22; ++i) pos[i] = m.players[i].body.pos;
    taker = m.restart.taker;
    m.setHumanCommand(c);
    m.step();
    if (m.phase() == Phase::Play) {
      taken = true;
      break;
    }
  }
  REQUIRE(taken);
  for (int i = 0; i < 22; ++i) {
    if (!m.players[i].active || i == taker) continue;
    int t = m.teamOf(i);
    CHECK(pos[i].x * static_cast<float>(m.attackDir(t)) < 0.15f);
    if (t != m.teamOf(taker)) CHECK(len(pos[i]) > kCircleRadius - 0.15f);
  }
}

TEST_CASE("reinícios: as zonas não prendem e somem quando a bola entra em jogo") {
  RestartLab lab(71);
  Match& m = lab.m;
  REQUIRE(m.phase() == Phase::Play);
  int dir = m.attackDir(0);
  Vector2 spot{static_cast<float>(dir) * 5.0f, -10.0f};
  const int human = 20;
  const int deep = 15;  // a defender standing on the ball, whose place is behind it
  float deepOut = -1.0f;
  int frame = 0;
  float humanClosest = 1e9f;
  auto t = lab.play(
      RestartKind::FreeKick, 0, spot,
      [&] {
        lab.put(deep, Vector2{spot.x + 0.2f, spot.y});
        lab.put(human, Vector2{spot.x + static_cast<float>(dir) * 12.0f, spot.y});
        m.switchTo(human);
      },
      [&] {
        ++frame;
        if (deepOut < 0.0f && dist(m.players[deep].body.pos, spot) > kWallDistance - 0.15f)
          deepOut = static_cast<float>(frame) / 60.0f;
        humanClosest = std::min(humanClosest, dist(m.players[human].body.pos, spot));
        return lab.runAt(spot);  // the human pushes straight at the ball the whole time
      });
  REQUIRE(t.taken);
  // the defender on the ball walked out in a few seconds (not stuck, not teleported)
  CHECK(deepOut > 0.5f);
  CHECK(deepOut < 4.0f);
  // the human pressing straight into the zone stops at its edge
  CHECK(humanClosest > kWallDistance - 0.2f);
  CHECK(humanClosest < kWallDistance + 0.6f);
  // ball in play: no zone any more, the human runs where he wants
  CHECK(zones::regionFor(m, human).empty());
  Vector2 target = m.ballGround();
  Vector2 start = m.players[human].body.pos;
  for (int k = 0; k < 40; ++k) {
    m.setHumanCommand(lab.runAt(target));
    m.step();
    if (m.phase() != Phase::Play) break;
  }
  Vector2 moved{m.players[human].body.pos.x - start.x, m.players[human].body.pos.y - start.y};
  Vector2 want{target.x - start.x, target.y - start.y};
  CHECK(len(moved) > 1.0f);
  CHECK(dot(norm(moved), norm(want)) > 0.8f);
}

TEST_CASE("goleiro com a bola nas mãos: ninguém o pressiona e não há faltas nele") {
  RestartLab lab(73);
  Match& m = lab.m;
  REQUIRE(m.phase() == Phase::Play);
  int gk = m.keeperOf(0);
  REQUIRE(gk >= 0);
  int end = -m.attackDir(0);
  Vector2 at{static_cast<float>(end) * (kHalfLength - 4.0f), 1.0f};
  const int human = 20;
  lab.put(gk, at);
  m.players[gk].body.holdingBall = true;
  m.players[gk].body.act = Act::GkHold;
  m.owner = gk;
  m.lastTouch = gk;
  m.lastTeam = 0;
  m.ball.pos = Vector3{at.x, 1.05f, at.y};
  m.ball.vel = Vector3{0.0f, 0.0f, 0.0f};
  lab.put(human, Vector2{at.x - static_cast<float>(end) * 6.0f, at.y + 1.0f});
  lab.put(19, Vector2{at.x - static_cast<float>(end) * 3.5f, at.y - 2.0f});
  lab.put(18, Vector2{at.x - static_cast<float>(end) * 9.0f, at.y + 6.0f});
  m.switchTo(human);
  float closest = 1e9f;
  int fouls = 0;
  int frames = 0;
  bool released = false;
  for (int k = 0; k < 60 * 6; ++k) {
    m.setHumanCommand(lab.runAt(m.players[gk].body.pos));  // run at the keeper
    m.step();
    for (const auto& e : m.events)
      if (e.type == EventType::Foul && e.other == gk) fouls++;
    if (!(m.owner == gk && m.players[gk].body.holdingBall)) {
      released = true;
      break;
    }
    frames++;
    for (int i = 11; i < 22; ++i)
      if (m.players[i].active) closest = std::min(closest, dist(m.players[i].body.pos, m.players[gk].body.pos));
  }
  CHECK(frames > 30);
  CHECK(fouls == 0);
  CHECK(closest > zones::kKeeperHoldRoom - 0.25f);
  CHECK(released);  // he distributes the ball, then the contest is open again
  CHECK(zones::regionFor(m, human).empty());
}

TEST_CASE("reinícios: o time que cobra é o time com a bola para a formação") {
  RestartLab lab(79);
  Match& m = lab.m;
  REQUIRE(m.phase() == Phase::Play);
  m.lastTeam = 1;  // Palmeiras put it out...
  m.owner = -1;
  int end = -m.attackDir(0);
  MatchAccess::startRestart(m, RestartKind::GoalKick, 0, Vector2{static_cast<float>(end) * (kHalfLength - 5.0f), 5.5f});
  CHECK(m.possessionTeam() == 0);  // ...the goal kick is Flamengo's
  // Flamengo spreads out to build up; Palmeiras' forwards are not in the area
  int inArea = 0;
  for (int i = 11; i < 22; ++i) {
    if (!m.players[i].active || m.players[i].keeper) continue;
    if (depthInArea(m.shapePosition(i), end) > 0.0f) inArea++;
  }
  CHECK(inArea == 0);
}

TEST_CASE("zonas: ponto legal mais próximo, fora da região e dentro do campo") {
  RestartLab lab(83);
  Match& m = lab.m;
  REQUIRE(m.phase() == Phase::Play);
  int dir = m.attackDir(0);
  Vector2 spot{static_cast<float>(dir) * (kHalfLength - kPenaltySpot), 0.0f};
  MatchAccess::startRestart(m, RestartKind::Penalty, 0, spot);
  // (the defenders' protest at the referee over: nobody is held to the
  // distances while it goes on)
  if (m.ceremony().kind == CeremonyKind::Protest) m.skipCeremony();
  int i = 3;  // a Flamengo defender (not the taker)
  if (i == m.restart.taker) i = 4;
  zones::Region r = zones::regionFor(m, i);
  REQUIRE(r.n == 3);  // area, arc, beyond the mark
  const float margin = 0.5f;
  const Vector2 probes[] = {
      {static_cast<float>(dir) * 45.0f, 3.0f},   {static_cast<float>(dir) * 38.0f, 0.5f},
      {static_cast<float>(dir) * 37.0f, 15.0f},  {static_cast<float>(dir) * 48.0f, 25.0f},
      {static_cast<float>(dir) * 50.0f, -19.0f}, {static_cast<float>(dir) * 36.4f, 7.2f},
      {static_cast<float>(dir) * 52.0f, 0.0f},
  };
  for (Vector2 p : probes) {
    REQUIRE(zones::clearance(r, p) < 0.0f);
    Vector2 q = zones::legalPoint(r, p, margin);
    CHECK(zones::clearance(r, q) > margin - 0.01f);
    CHECK(std::fabs(q.x) <= kHalfLength && std::fabs(q.y) <= kHalfWidth);
    // no legal point is clearly nearer (brute force over a fine grid)
    float best = 1e9f;
    for (float x = -kHalfLength + zones::kPitchMargin; x <= kHalfLength - zones::kPitchMargin; x += 0.1f)
      for (float y = -kHalfWidth + zones::kPitchMargin; y <= kHalfWidth - zones::kPitchMargin; y += 0.1f) {
        Vector2 g{x, y};
        if (dist2(g, p) >= best * best) continue;
        if (zones::clearance(r, g) >= margin) best = dist(g, p);
      }
    CHECK(dist(q, p) < best + 0.1f);
  }
  // a legal point stays where it is
  Vector2 free{static_cast<float>(dir) * 20.0f, 10.0f};
  CHECK(dist(zones::legalPoint(r, free, margin), free) < 1e-4f);
}
