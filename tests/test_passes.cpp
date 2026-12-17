// Passes (Etapa 2.5, item 4): faster and firmer than before, but controlled
// by distance, power, attributes, pass type and pressure, with one model
// shared by the kick, the AI and the human assistant.
#include <cmath>
#include <vector>

#include "TestFramework.hpp"
#include "leagues/Database.hpp"
#include "match/Kick.hpp"
#include "match/Match.hpp"
#include "match/TeamSheetBuilder.hpp"

using namespace rsf;
using namespace rsf::match;

namespace {

Skills uniformSkills(float v) {
  Skills sk{};
  float* f = &sk.acceleration;
  for (size_t i = 0; i < sizeof(Skills) / sizeof(float); ++i) f[i] = v;
  return sk;
}

struct Flight {
  float launch = 0.0f;     // m/s
  float time = -1.0f;      // to cover the distance along the ground (s)
  float arrival = 0.0f;    // ground speed when it gets there (m/s)
  float elevation = 0.0f;  // radians
  float landing = -1.0f;   // first bounce (s), lofted balls
};

KickInput passInput(KickType type, float distance, float power, const Skills& sk) {
  KickInput in;
  in.order.type = type;
  in.order.target = Vector2{distance, 0.0f};
  in.order.power = power;
  in.order.receiver = 1;
  in.ballPos = Vector3{0.0f, kBallRadius, 0.0f};
  in.playerPos = Vector2{-0.5f, 0.0f};
  in.playerFacing = 0.0f;
  in.attackDir = 1;
  in.sk = &sk;
  return in;
}

Flight fly(const KickInput& in, const KickResult& r, float distance) {
  BallPhysics physics;
  Flight f;
  f.launch = Vector3Length(r.vel);
  f.elevation = std::asin(clampf(r.vel.y / std::max(0.01f, f.launch), -1.0f, 1.0f));
  BallState s;
  s.pos = in.ballPos;
  s.vel = r.vel;
  s.spin = r.spin;
  s.onGround = r.vel.y <= 0.05f;
  std::vector<BallContact> cs;
  float t = 0.0f;
  for (int i = 0; i < 60 * 10; ++i) {
    cs.clear();
    physics.step(s, kDt, &cs);
    t += kDt;
    for (const auto& c : cs)
      if (c.kind == ContactKind::Bounce && f.landing < 0.0f) f.landing = t;
    float d = std::hypot(s.pos.x - in.ballPos.x, s.pos.z - in.ballPos.z);
    if (d >= distance) {
      f.time = t;
      f.arrival = s.groundSpeed();
      break;
    }
  }
  return f;
}

Flight kick(KickType type, float distance, float power, const Skills& sk, uint64_t seed = 1) {
  BallPhysics physics;
  Rng rng(seed);
  KickInput in = passInput(type, distance, power, sk);
  return fly(in, solveKick(in, physics, rng), distance);
}

Database& passDb() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("passes-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  return db;
}

}  // namespace

TEST_CASE("passes: rasteiro curto e longo chegam no tempo que o modelo prevê") {
  BallPhysics physics;
  Skills sk = uniformSkills(0.7f);
  for (float d : {8.0f, 15.0f, 25.0f, 35.0f, 45.0f}) {
    for (float p : {0.12f, 0.5f, 1.0f}) {
      Flight f = kick(KickType::Pass, d, p, sk);
      float planned = groundPassTime(physics.env, KickType::Pass, d, p, 0.0f, sk);
      REQUIRE(f.time > 0.0f);
      // the time the AI and the human assistant use is the time the ball takes
      CHECK(std::fabs(f.time - planned) < 0.06f * planned + 0.03f);
      // it still has the planned pace when it gets there (small random spread)
      CHECK(std::fabs(f.arrival - groundPassArrival(KickType::Pass, d, p, 0.0f, sk)) < 1.2f);
    }
  }
  // the closed form of the rolling time matches the integrator (a ball
  // rolling from the start, as a ground pass is struck: one without the spin
  // of a rolling ball skids first, see test_ball_roll)
  for (float v0 : {8.0f, 12.0f, 18.0f}) {
    BallState b;
    b.vel = Vector3{v0, 0.0f, 0.0f};
    b.spin = Vector3{0.0f, 0.0f, -v0 / kBallRadius};
    float t = 0.0f;
    while (b.pos.x < 15.0f && t < 10.0f) {
      physics.step(b, kDt, nullptr);
      t += kDt;
    }
    CHECK(std::fabs(groundRollTime(physics.env, 15.0f, v0) - t) < 0.04f);
  }
  CHECK(groundRollTime(physics.env, 60.0f, 3.0f) < 0.0f);  // stops before
}

TEST_CASE("passes: mais fortes e rápidos que antes, sem exagero") {
  BallPhysics physics;
  Skills sk = uniformSkills(0.7f);
  // the previous model asked for an arrival of 5 + 4.5 * power m/s
  auto oldLaunch = [&](float d, float p) { return groundPassSpeed(physics.env, d, 5.0f + 4.5f * p); };
  for (float d : {8.0f, 15.0f, 25.0f, 35.0f}) {
    for (float p : {0.12f, 0.5f, 1.0f}) {
      float now = groundPassLaunch(physics.env, KickType::Pass, d, p, 0.0f, sk);
      float before = oldLaunch(d, p);
      CHECK(now > before * 1.08f);  // stronger...
      CHECK(now < before * 1.45f);  // ...but not exaggerated
    }
  }
  // reference values: a 15 m pass at half power and a 25 m pass at full power
  Flight a = kick(KickType::Pass, 15.0f, 0.5f, sk);
  CHECK(a.launch > 10.0f && a.launch < 12.5f);
  CHECK(a.time > 1.25f && a.time < 1.7f);
  // (Etapa 3: the ball rolls against the whole air drag, as in flight, so a
  // firm pass is struck a little harder to arrive with the same pace)
  Flight b = kick(KickType::Pass, 25.0f, 1.0f, sk);
  CHECK(b.launch > 13.5f && b.launch < 19.5f);
  // a ground pass is never struck like a full-blooded shot
  for (float d : {40.0f, 50.0f})
    CHECK(groundPassLaunch(physics.env, KickType::Pass, d, 1.0f, 1.0f, sk) <= 0.85f * maxStrikeSpeed(sk) + 1e-3f);
}

TEST_CASE("passes: força, distância, tipo e pressão mudam a velocidade de forma consistente") {
  BallPhysics physics;
  Skills sk = uniformSkills(0.7f);
  for (KickType t : {KickType::Pass, KickType::Through}) {
    float prev = 0.0f;
    for (float p : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) {  // more power, faster
      float v = groundPassLaunch(physics.env, t, 20.0f, p, 0.0f, sk);
      CHECK(v > prev);
      prev = v;
    }
    prev = 0.0f;
    for (float d : {5.0f, 15.0f, 25.0f, 35.0f}) {  // longer passes are struck harder
      float v = groundPassLaunch(physics.env, t, d, 0.5f, 0.0f, sk);
      CHECK(v > prev);
      prev = v;
    }
  }
  // a through ball is weighted softer than a pass to feet over the same distance
  CHECK(groundPassArrival(KickType::Through, 25.0f, 0.5f, 0.0f, sk) <
        groundPassArrival(KickType::Pass, 25.0f, 0.5f, 0.0f, sk));
  // pressure asks for a firmer pass; better passers play crisper balls
  CHECK(groundPassArrival(KickType::Pass, 15.0f, 0.5f, 1.0f, sk) > groundPassArrival(KickType::Pass, 15.0f, 0.5f, 0.0f, sk));
  CHECK(groundPassArrival(KickType::Pass, 15.0f, 0.5f, 0.0f, uniformSkills(0.9f)) >
        groundPassArrival(KickType::Pass, 15.0f, 0.5f, 0.0f, uniformSkills(0.4f)));
  // consistency: the same pass struck again only varies by a few percent
  float lo = 1e9f, hi = 0.0f;
  for (uint64_t seed = 1; seed <= 40; ++seed) {
    float v = kick(KickType::Pass, 20.0f, 0.5f, uniformSkills(0.8f), seed).launch;
    lo = std::min(lo, v);
    hi = std::max(hi, v);
  }
  CHECK((hi - lo) / lo < 0.10f);
}

TEST_CASE("passes: precisão de acordo com os atributos e com a força") {
  BallPhysics physics;
  auto spread = [&](const Skills& sk, float power) {
    double sum = 0.0;
    for (uint64_t seed = 1; seed <= 200; ++seed) {
      Rng rng(seed);
      KickInput in = passInput(KickType::Pass, 25.0f, power, sk);
      sum += solveKick(in, physics, rng).errorAngle;
    }
    return sum / 200.0;
  };
  double good = spread(uniformSkills(0.92f), 0.5f);
  double poor = spread(uniformSkills(0.40f), 0.5f);
  CHECK(good < poor * 0.7);
  // a pass struck flat out is a little harder to place
  CHECK(spread(uniformSkills(0.7f), 1.0f) > spread(uniformSkills(0.7f), 0.5f));
}

TEST_CASE("passes: lançamento longo, profundidade e cruzamento") {
  Skills sk = uniformSkills(0.7f);
  // long ball: soft = floated (higher, slower), firm = driven (flatter, faster)
  Flight soft = kick(KickType::Lofted, 35.0f, 0.12f, sk);
  Flight firm = kick(KickType::Lofted, 35.0f, 1.0f, sk);
  CHECK(soft.elevation > firm.elevation + 0.08f);
  CHECK(firm.time > 0.0f && soft.time > firm.time + 0.2f);
  CHECK(firm.time > 1.4f && firm.time < 2.4f);  // fast, not a missile
  // it still lands close to the target
  CHECK(firm.landing > 0.0f);
  // a weak kicker has to float a 50 m ball higher than a strong one
  Skills weak = uniformSkills(0.7f);
  weak.shotPower = 0.2f;
  weak.strength = 0.2f;
  Skills strong = uniformSkills(0.7f);
  strong.shotPower = 0.95f;
  strong.strength = 0.9f;
  CHECK(kick(KickType::Lofted, 50.0f, 1.0f, weak).elevation > kick(KickType::Lofted, 50.0f, 1.0f, strong).elevation + 0.02f);
  // through ball: rolls into the space and gets there quicker with more power
  Flight t1 = kick(KickType::Through, 25.0f, 0.3f, sk);
  Flight t2 = kick(KickType::Through, 25.0f, 0.9f, sk);
  CHECK(t1.time > 0.0f && t2.time > 0.0f && t2.time < t1.time);
  CHECK(std::fabs(t2.elevation) < 0.01f);  // along the ground
  // cross: whipped in faster and flatter with more power
  Flight c1 = kick(KickType::Cross, 25.0f, 0.2f, sk);
  Flight c2 = kick(KickType::Cross, 25.0f, 1.0f, sk);
  CHECK(c2.time < c1.time);
  CHECK(c2.elevation < c1.elevation);
}

TEST_CASE("passes: na partida a CPU completa a maioria e não manda a bola para fora") {
  Database& db = passDb();
  int passes = 0, reached = 0, intercepted = 0, outOfPlay = 0;
  for (uint64_t seed : {5ull, 6ull}) {
    const Club* h = db.club("bra-flamengo");
    const Club* a = db.club("bra-palmeiras");
    REQUIRE(h && a);
    MatchConfig cfg;
    cfg.teams[0] = makeTeamSheet(db, *h, "home", autoLineup(db.squad(h->id), formationById("4-3-3"), 9));
    cfg.teams[1] = makeTeamSheet(db, *a, "away", autoLineup(db.squad(a->id), formationById("4-4-2"), 9));
    cfg.humanTeam = -1;
    cfg.halfMinutes = 5.0f;
    cfg.seed = seed;
    Match m(cfg);
    int pendTeam = -1, kicker = -1;
    for (int k = 0; k < 60 * 60 * 14; ++k) {
      m.step();
      if (m.phase() == Phase::HalfTime && m.phaseTime() > 2.0f) m.continueAfterBreak();
      if (m.phase() == Phase::FullTime) break;
      for (const auto& e : m.events) {
        if (e.type == EventType::Kick) {
          bool ground = e.extra == static_cast<int>(KickType::Pass) || e.extra == static_cast<int>(KickType::Through);
          pendTeam = ground ? e.team : -1;
          kicker = e.player;
          if (ground) ++passes;
        } else if (e.type == EventType::Touch && pendTeam >= 0 && e.player != kicker) {
          (e.team == pendTeam ? reached : intercepted)++;
          pendTeam = -1;
        } else if ((e.type == EventType::Out || e.type == EventType::Whistle) && pendTeam >= 0) {
          ++outOfPlay;
          pendTeam = -1;
        }
      }
    }
  }
  std::printf("    passes rasteiros: %d | companheiro %d | adversário %d | fora/apito %d\n", passes, reached, intercepted,
              outOfPlay);
  REQUIRE(passes > 200);
  CHECK(reached * 100 >= passes * 78);   // passed into the receiver's path, not where he was
  CHECK(outOfPlay * 100 <= passes * 2);  // firmer passes do not run out of play
}
