// Goalkeeper AI (Etapa 2.5, item 8): position on the bisector of the angle
// between the ball and the posts at a depth that follows the play smoothly,
// coming off the line only when it makes sense, retreating for balls over him
// and saving with physical movements (reaction time, push-off, reach) that
// depend on his attributes, so not every shot is saved.
#include <cmath>

#include "TestFramework.hpp"
#include "leagues/Database.hpp"
#include "match/Match.hpp"
#include "match/TeamSheetBuilder.hpp"

using namespace rsf;
using namespace rsf::match;

namespace {

Database& keeperDb() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("keeper-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  return db;
}

Skills uniformSkills(float v) {
  Skills sk{};
  float* f = &sk.acceleration;
  for (size_t i = 0; i < sizeof(Skills) / sizeof(float); ++i) f[i] = v;
  return sk;
}

enum Outcome { None = 0, Goal = 1, Saved = 2, Wide = 3 };

// A match where the home keeper faces one visiting attacker (the human
// player, so the test decides where he goes and when he shoots) while every
// other player is parked far away, unless a test brings some back.
struct KeeperLab {
  Match m;
  int gk = -1;
  int att = 20;
  float ownEnd = 1.0f;
  Vector2 goal{0.0f, 0.0f};
  std::vector<int> keep;  // players the lab does not park
  std::vector<Vector2> keepAt;
  float maxStep = 0.0f;   // largest keeper move in one step (m)
  bool onTarget = false;  // the last shot was heading inside the frame

  static MatchConfig config(uint64_t seed) {
    Database& db = keeperDb();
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

  explicit KeeperLab(uint64_t seed) : m(config(seed)) {
    for (int k = 0; k < 60 * 12 && m.phase() != Phase::Play; ++k) {
      PlayerCommand c;
      if (m.phase() == Phase::Kickoff && m.restart.taker == m.controlled()) {
        c.kick = true;
        c.order = KickOrder{KickType::Pass, Vector2{0.0f, 5.0f}, 0.3f, -1, -1.0f};
      }
      m.setHumanCommand(c);
      m.step();
    }
    gk = m.keeperOf(0);
    ownEnd = static_cast<float>(-m.attackDir(0));
    goal = Vector2{ownEnd * kHalfLength, 0.0f};
    m.switchTo(att);
  }

  bool ready() const { return m.phase() == Phase::Play && gk >= 0; }

  // Point `front` metres in front of the home goal line, `lateral` across.
  Vector2 at(float front, float lateral) const { return Vector2{goal.x - ownEnd * front, lateral}; }
  float depth() const { return std::fabs(m.players[gk].body.pos.x - goal.x); }
  Vector2 keeperPos() const { return m.players[gk].body.pos; }

  void park() {
    for (int i = 0; i < static_cast<int>(m.players.size()); ++i) {
      if (i == gk || i == att) continue;
      bool kept = false;
      for (size_t k = 0; k < keep.size(); ++k)
        if (keep[k] == i) {
          m.players[i].body.pos = keepAt[k];
          kept = true;
        }
      if (!kept) m.players[i].body.pos = Vector2{-ownEnd * 40.0f, static_cast<float>(i % 11) * 3.0f - 15.0f};
      m.players[i].body.vel = Vector2{0.0f, 0.0f};
    }
  }

  void step(const PlayerCommand& c) {
    Vector2 before = keeperPos();
    m.setHumanCommand(c);
    m.step();
    maxStep = std::max(maxStep, dist(keeperPos(), before));
  }

  // The attacker keeps the ball at `spot` for `secs` seconds.
  void hold(Vector2 spot, float secs) {
    for (int k = 0; k < static_cast<int>(60.0f * secs); ++k) {
      PlayerCommand c;
      c.hasFace = true;
      c.face = goal;
      park();
      m.players[att].body.pos = Vector2{spot.x + ownEnd * 0.6f, spot.y};
      m.players[att].body.vel = Vector2{0.0f, 0.0f};
      m.ball.pos = Vector3{spot.x, kBallRadius, spot.y};
      m.ball.vel = Vector3{0.0f, 0.0f, 0.0f};
      m.ball.spin = Vector3{0.0f, 0.0f, 0.0f};
      m.owner = att;
      m.lastTouch = att;
      m.lastTeam = 1;
      step(c);
    }
  }

  // Strike and follow the ball until a goal, a save (any touch of the keeper)
  // or the ball going out. `minDepth` reports how close to his line the
  // keeper got while the ball travelled.
  Outcome shoot(const KickOrder& order, float* minDepth = nullptr) {
    PlayerCommand c;
    c.kick = true;
    c.order = order;
    bool kicked = false;
    onTarget = false;
    float dmin = depth();
    for (int k = 0; k < 60 * 6; ++k) {
      step(kicked ? PlayerCommand{} : c);
      if (kicked) dmin = std::min(dmin, depth());
      Outcome out = None;
      for (const auto& e : m.events) {
        if (e.type == EventType::Kick && e.player == att && !kicked) {
          kicked = true;
          Vector3 gl;
          float tg = m.physics.timeToPlaneX(m.ball, goal.x, 6.0f, &gl);
          onTarget = tg >= 0.0f && std::fabs(gl.z) < kGoalHalfWidth - 0.11f && gl.y < kGoalHeight - 0.11f;
        }
        if (out != None) continue;
        if (e.type == EventType::Goal) out = Goal;
        else if (e.type == EventType::Save) out = Saved;
        else if (kicked && e.player == gk &&
                 (e.type == EventType::Touch || e.type == EventType::Possession || e.type == EventType::Block))
          out = Saved;
        else if (e.type == EventType::Out) out = Wide;
      }
      if (out != None) {
        if (minDepth) *minDepth = dmin;
        return out;
      }
    }
    if (minDepth) *minDepth = dmin;
    return None;
  }
};

// Perpendicular distance from p to the line through a and b.
float lineDistance(Vector2 p, Vector2 a, Vector2 b) {
  Vector2 d = norm(Vector2{b.x - a.x, b.y - a.y});
  Vector2 r{p.x - a.x, p.y - a.y};
  return std::fabs(r.x * d.y - r.y * d.x);
}

}  // namespace

TEST_CASE("goleiro: com a bola no meio-campo ele guarda o gol, sem subir até a entrada da área") {
  for (uint64_t seed : {11u, 12u}) {
    KeeperLab lab(seed);
    REQUIRE(lab.ready());
    lab.hold(lab.at(52.0f, 0.0f), 4.0f);
    // before Etapa 2.5 he stood 12.8 m out (sweeper mode) and a shot from
    // the halfway line went over him
    CHECK(lab.depth() < 8.0f);
    CHECK(lab.depth() > 2.0f);
    CHECK(std::fabs(lab.keeperPos().y) < 1.0f);
  }
}

TEST_CASE("goleiro: no bissetor do ângulo entre a bola e as traves, em todas as posições") {
  KeeperLab lab(21);
  REQUIRE(lab.ready());
  Vector2 postL = lab.at(0.0f, -kGoalHalfWidth), postR = lab.at(0.0f, kGoalHalfWidth);
  struct Spot { float front, lateral; };
  Vector2 middle = lab.at(0.0f, 0.0f);
  for (Spot s : {Spot{20.0f, 0.0f}, Spot{22.0f, 10.0f}, Spot{16.0f, -14.0f}, Spot{9.0f, 8.0f}, Spot{30.0f, -18.0f},
                 Spot{4.0f, 12.0f}, Spot{3.0f, -11.0f}}) {
    Vector2 ball = lab.at(s.front, s.lateral);
    lab.hold(ball, 4.0f);
    Vector2 k = lab.keeperPos();
    float dL = lineDistance(k, ball, postL), dR = lineDistance(k, ball, postR);
    // as far from a shot at one post as from a shot at the other
    CHECK(std::fabs(dL - dR) < 0.4f);
    // and closer to both than a keeper standing in the middle of his line
    CHECK(std::max(dL, dR) < std::max(lineDistance(middle, ball, postL), lineDistance(middle, ball, postR)));
    // never outside the posts nor behind the line
    CHECK(std::fabs(k.y) <= kGoalHalfWidth + 0.35f);
    CHECK(lab.depth() > 0.2f);
  }
  // near the byline at a tight angle he stays close to his line, by the near post
  lab.hold(lab.at(2.0f, 15.0f), 4.0f);
  CHECK(lab.depth() < 1.2f);
  CHECK(lab.keeperPos().y > 1.0f);
}

TEST_CASE("goleiro: a profundidade acompanha a distância da bola sem saltos") {
  KeeperLab lab(31);
  REQUIRE(lab.ready());
  // a defender between the ball and the goal: no one against one here
  lab.keep.push_back(lab.m.first(0) + 4);
  lab.keepAt.push_back(Vector2{0.0f, 0.0f});
  float prev = -1.0f;
  float biggestJump = 0.0f;
  for (float front = 8.0f; front <= 56.0f; front += 4.0f) {
    lab.keepAt[0] = lab.at(front - 3.0f, 3.0f);
    lab.hold(lab.at(front, 4.0f), 3.0f);
    float d = lab.depth();
    if (prev >= 0.0f) {
      biggestJump = std::max(biggestJump, std::fabs(d - prev));
      CHECK(d >= prev - 0.3f);  // never closer to the line for a ball further away
    }
    prev = d;
  }
  // the old keeper jumped from 4 m to 9-14 m when the ball passed 40 m
  CHECK(biggestJump < 1.6f);
  CHECK(prev < 8.0f);
}

TEST_CASE("goleiro: inversão rápida para a ponta, ele volta para perto da trave a tempo") {
  for (uint64_t seed : {41u, 42u, 43u}) {
    KeeperLab lab(seed);
    REQUIRE(lab.ready());
    float side = seed % 2 ? 1.0f : -1.0f;
    lab.hold(lab.at(50.0f, -15.0f * side), 2.0f);
    lab.hold(lab.at(7.0f, 24.0f * side), 1.4f);
    CHECK(lab.depth() < 3.5f);
    CHECK(lab.keeperPos().y * side > 0.0f);  // on the side of the ball
    CHECK(std::fabs(lab.keeperPos().y) < kGoalHalfWidth + 0.35f);
  }
}

TEST_CASE("goleiro: bola por cobertura de longe, ele recua e não leva o gol") {
  int onTarget = 0, goals = 0;
  for (uint64_t seed = 51; seed < 59; ++seed) {
    KeeperLab lab(seed);
    REQUIRE(lab.ready());
    float front = seed % 2 ? 30.0f : 40.0f;
    lab.hold(lab.at(front, 0.0f), 2.0f);
    float before = lab.depth();
    float closest = before;
    Outcome o = lab.shoot(KickOrder{KickType::Lob, lab.goal, 0.8f, -1, 0.6f}, &closest);
    if (!lab.onTarget) continue;
    ++onTarget;
    if (o == Goal) ++goals;
    CHECK(closest < before - 1.0f);  // he went back towards his line
  }
  CHECK(onTarget >= 4);
  CHECK(goals <= 1);  // before Etapa 2.5 every chip on target went in
}

TEST_CASE("goleiro: cruzamento provável, com atacantes na área ele fecha mais o centro") {
  float zAlone = 0.0f, zCrowded = 0.0f;
  for (int crowded = 0; crowded < 2; ++crowded) {
    KeeperLab lab(61);
    REQUIRE(lab.ready());
    if (crowded) {
      // three visitors waiting in the box
      for (int k = 0; k < 3; ++k) {
        lab.keep.push_back(13 + k);
        lab.keepAt.push_back(lab.at(7.0f + 3.0f * static_cast<float>(k), -4.0f + 4.0f * static_cast<float>(k)));
      }
    }
    lab.hold(lab.at(6.0f, 26.0f), 3.0f);
    (crowded ? zCrowded : zAlone) = lab.keeperPos().y;
  }
  CHECK(zAlone > 1.5f);               // alone, he protects the near post
  CHECK(zCrowded < zAlone - 0.4f);    // with a cross coming, he steps to the middle
  CHECK(zCrowded > -0.5f);            // without abandoning his side
}

TEST_CASE("goleiro: no um contra um sai do gol só quando o atacante está livre") {
  float outFree = 0.0f, outCovered = 0.0f;
  for (int covered = 0; covered < 2; ++covered) {
    KeeperLab lab(71);
    REQUIRE(lab.ready());
    if (covered) {
      // a defender between the attacker and the goal
      lab.keep.push_back(lab.m.first(0) + 4);
      lab.keepAt.push_back(lab.at(8.0f, 0.5f));
    }
    lab.hold(lab.at(14.0f, 1.0f), 3.0f);
    (covered ? outCovered : outFree) = lab.depth();
  }
  CHECK(outFree > 3.0f);   // narrows the angle
  CHECK(outFree < 7.5f);   // without rushing into the attacker
  CHECK(outCovered < outFree - 1.0f);
  CHECK(outCovered < 2.6f);
}

TEST_CASE("goleiro: os atributos pesam e nem toda finalização é defendida") {
  auto run = [](float skill, int* onTarget, int* goals) {
    *onTarget = 0;
    *goals = 0;
    for (uint64_t seed = 81; seed < 121; ++seed) {
      KeeperLab lab(seed);
      if (!lab.ready()) continue;
      lab.m.players[lab.gk].sk = uniformSkills(skill);
      float side = seed % 2 ? 1.0f : -1.0f;
      lab.hold(lab.at(15.0f, 9.0f * side), 2.0f);
      float tz = ((seed / 2) % 2 ? 1.0f : -1.0f) * (kGoalHalfWidth - 1.0f);
      Outcome o = lab.shoot(KickOrder{KickType::Shot, Vector2{lab.goal.x, tz}, 0.8f, -1, (seed / 4) % 2 ? 0.7f : 0.15f});
      if (!lab.onTarget) continue;
      ++*onTarget;
      if (o == Goal) ++*goals;
    }
  };
  int onGood = 0, goalsGood = 0, onBad = 0, goalsBad = 0;
  run(0.9f, &onGood, &goalsGood);
  run(0.3f, &onBad, &goalsBad);
  REQUIRE(onGood >= 10);
  REQUIRE(onBad >= 10);
  std::printf("    chutes de 15 m em ângulo no alvo: goleiro bom %d gols em %d, goleiro fraco %d gols em %d\n", goalsGood,
              onGood, goalsBad, onBad);
  CHECK(goalsBad > goalsGood);
  CHECK(goalsBad * onGood >= 2 * goalsGood * onBad);  // at least twice the rate
  CHECK(goalsGood < onGood);                          // the good keeper is not a wall
  CHECK(goalsBad >= 2);
}

TEST_CASE("goleiro: deslocamentos e mergulhos físicos, sem teletransporte") {
  KeeperLab lab(91);
  REQUIRE(lab.ready());
  const MatchPlayer& k = lab.m.players[lab.gk];
  float run = k.maxSpeed() * kDt;
  // positioning, a switch of play and shots from several places
  lab.hold(lab.at(50.0f, -15.0f), 2.0f);
  lab.hold(lab.at(8.0f, 22.0f), 1.0f);
  lab.hold(lab.at(18.0f, -6.0f), 1.5f);
  lab.shoot(KickOrder{KickType::Shot, Vector2{lab.goal.x, kGoalHalfWidth - 0.5f}, 0.9f, -1, 0.2f});
  float diveTop = dive::topSpeed(k.sk) * kDt;
  CHECK(lab.maxStep <= std::max(run, diveTop) * 1.1f + 0.01f);

  // a dive builds its speed up while he pushes off the ground
  KeeperLab lab2(92);
  REQUIRE(lab2.ready());
  lab2.hold(lab2.at(30.0f, 0.0f), 2.0f);
  Body& b = lab2.m.players[lab2.gk].body;
  b.vel = Vector2{0.0f, 0.0f};
  b.act = Act::GkDive;
  b.actTime = 0.0f;
  b.actDur = dive::kDuration;
  b.actDir = Vector2{0.0f, 1.0f};
  b.actParam = 0.3f;
  b.actSpeed = dive::topSpeed(lab2.m.players[lab2.gk].sk);
  lab2.step(PlayerCommand{});
  CHECK(len(b.vel) < 0.2f * b.actSpeed);  // no instant full speed
  for (int i = 0; i < static_cast<int>(dive::kPushOff / kDt) + 1; ++i) lab2.step(PlayerCommand{});
  CHECK(len(b.vel) > 0.8f * b.actSpeed);
  CHECK(len(b.vel) <= b.actSpeed + 0.01f);
  // the reach of the shared model grows with time but stays human
  CHECK(dive::cover(5.0f, 0.2f, 0.3f) < dive::cover(5.0f, 0.4f, 0.3f));
  CHECK(dive::cover(5.0f, 0.4f, 0.3f) < 3.0f);  // nobody reaches 3 m in 0.4 s
}

TEST_CASE("goleiro: a defesa diz se ele agarrou ou espalmou, e o toque das mãos diz como foi") {
  // shots of every kind at him: the save says what the hands did
  int caught = 0, parried = 0, saveTouches = 0;
  for (uint64_t seed = 81; seed < 121; ++seed) {
    KeeperLab lab(seed);
    if (!lab.ready()) continue;
    float side = seed % 2 ? 1.0f : -1.0f;
    lab.hold(lab.at(12.0f + 2.0f * static_cast<float>(seed % 4), 5.0f * side), 1.5f);
    float tz = side * (kGoalHalfWidth - 1.2f - 0.8f * static_cast<float>((seed / 2) % 3));
    PlayerCommand c;
    c.kick = true;
    c.order = KickOrder{KickType::Shot, Vector2{lab.goal.x, tz}, 0.45f + 0.1f * static_cast<float>(seed % 6), -1,
                        (seed / 3) % 2 ? 0.6f : 0.15f};
    bool kicked = false, done = false;
    for (int k = 0; k < 60 * 4 && !done; ++k) {
      lab.step(kicked ? PlayerCommand{} : c);
      for (const MatchEvent& e : lab.m.events) {
        if (e.type == EventType::Kick && e.player == lab.att) kicked = true;
        if (e.type == EventType::Goal || e.type == EventType::Out) done = true;
        if (e.type != EventType::Save) continue;
        done = true;
        CHECK(e.player == lab.gk);
        CHECK((e.extra == 0) == lab.m.players[lab.gk].body.holdingBall);  // 0 caught, 1 parried
        (e.extra == 0 ? caught : parried)++;
        for (const MatchEvent& f : lab.m.events)
          if (f.type == EventType::Touch && f.player == lab.gk && f.extra == static_cast<int>(TouchKind::Save))
            ++saveTouches;
      }
    }
  }
  std::printf("    finalizações defendidas: %d agarradas, %d espalmadas\n", caught, parried);
  CHECK(caught > 0);
  CHECK(parried > 0);
  CHECK(saveTouches == caught + parried);

  // a high ball played to him that is not a shot (he takes the ones on the
  // ground with his feet): his hands catch it or push it away, no save
  int lofted = 0, caughtHigh = 0, pushed = 0, saves = 0;
  for (uint64_t seed = 81; seed < 91; ++seed) {
    KeeperLab lab(seed);
    if (!lab.ready()) continue;
    lab.hold(lab.at(16.0f, 0.0f), 1.5f);
    PlayerCommand c;
    c.kick = true;
    c.order = KickOrder{KickType::Lofted, lab.keeperPos(), 0.4f, -1, -1.0f};
    bool kicked = false, done = false;
    for (int k = 0; k < 60 * 5 && !done; ++k) {
      lab.step(kicked ? PlayerCommand{} : c);
      for (const MatchEvent& e : lab.m.events) {
        if (e.type == EventType::Kick && e.player == lab.att) kicked = true, ++lofted;
        if (e.type == EventType::Save) ++saves;
        if (e.type != EventType::Touch || e.player != lab.gk) continue;
        done = true;
        bool holds = lab.m.players[lab.gk].body.holdingBall;
        CHECK(e.extra != static_cast<int>(TouchKind::Save));
        if (e.extra == static_cast<int>(TouchKind::Catch)) {
          CHECK(holds);
          ++caughtHigh;
        } else if (e.extra == static_cast<int>(TouchKind::Parry)) {
          CHECK(!holds);
          ++pushed;
        }
      }
    }
  }
  std::printf("    bola alta até ele: %d passes, %d agarradas e %d espalmadas sem defesa contada\n", lofted, caughtHigh,
              pushed);
  CHECK(lofted >= 8);
  CHECK(caughtHigh + pushed >= lofted * 7 / 10);
  CHECK(caughtHigh >= 5);
  CHECK(saves == 0);
}
