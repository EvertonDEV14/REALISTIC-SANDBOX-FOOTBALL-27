// The ball on the grass (Etapa 3, bug 4): a ball that lands or is played into
// space must not slide on at a pace no real ball keeps. Causes found:
// - the air drag on a rolling ball was cut to a third of the drag in flight,
//   so a ball rolling fast hardly slowed down;
// - a ball that reached the grass without the spin of a rolling ball (landing
//   with backspin, poked or knocked loose) was given that spin for nothing:
//   it never skidded, so it kept all its speed;
// - touches that took the pace off the ball left it the spin it came with,
//   which then drove it on again once skidding was modelled.
// Shots, passes and long balls keep their power and reach: a pass is struck
// for the pace it must arrive with (test_passes).
#include <cmath>
#include <cstdio>
#include <vector>

#include "TestFramework.hpp"
#include "leagues/Database.hpp"
#include "match/Kick.hpp"
#include "match/Match.hpp"
#include "match/MatchAccess.hpp"
#include "match/TeamSheetBuilder.hpp"

using namespace rsf;
using namespace rsf::match;

namespace {

Skills evenSkills(float v) {
  Skills sk{};
  float* f = &sk.acceleration;
  for (size_t i = 0; i < sizeof(Skills) / sizeof(float); ++i) f[i] = v;
  return sk;
}

// Speed of the contact point over the grass (0 when the ball rolls).
float slip(const BallState& b) {
  return std::hypot(b.vel.x + b.spin.z * kBallRadius, b.vel.z - b.spin.x * kBallRadius);
}

// A ball on the grass in the middle of the pitch moving along +x at `v`.
BallState groundBall(float v, bool rolling) {
  BallState b;
  b.pos = Vector3{-40.0f, kBallRadius, 0.0f};
  b.vel = Vector3{v, 0.0f, 0.0f};
  if (rolling) b.spin = Vector3{0.0f, 0.0f, -v / kBallRadius};
  b.onGround = true;
  return b;
}

struct Roll {
  float distance = 0.0f;   // until it stops (m)
  float maxGain = 0.0f;    // largest step-to-step speed increase (m/s)
  float skidEnd = -1.0f;   // time it starts rolling (s)
  float skidSpeed = 0.0f;  // speed then (m/s)
};

Roll roll(const BallPhysics& physics, BallState b) {
  Roll r;
  float x0 = b.pos.x, t = 0.0f, prev = b.groundSpeed();
  for (int i = 0; i < 60 * 40 && b.groundSpeed() > 0.0f; ++i) {
    physics.step(b, kDt, nullptr);
    t += kDt;
    r.maxGain = std::max(r.maxGain, b.groundSpeed() - prev);
    prev = b.groundSpeed();
    if (r.skidEnd < 0.0f && slip(b) < 0.03f) {
      r.skidEnd = t;
      r.skidSpeed = b.groundSpeed();
    }
  }
  r.distance = b.pos.x - x0;
  return r;
}

Database& rollDb() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("ballroll-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  return db;
}

MatchConfig rollConfig(uint64_t seed, float halfMinutes) {
  Database& db = rollDb();
  const Club* h = db.club("bra-flamengo");
  const Club* a = db.club("bra-palmeiras");
  MatchConfig cfg;
  cfg.teams[0] = makeTeamSheet(db, *h, "home", autoLineup(db.squad(h->id), formationById("4-3-3"), 9));
  cfg.teams[1] = makeTeamSheet(db, *a, "away", autoLineup(db.squad(a->id), formationById("4-4-2"), 9));
  cfg.humanTeam = -1;
  cfg.halfMinutes = halfMinutes;
  cfg.seed = seed;
  return cfg;
}

}  // namespace

TEST_CASE("bola: rolando, perde velocidade pela resistência da grama e pelo ar") {
  BallPhysics physics;
  // 12 m/s along the grass: about 8.2 m/s left after 20 m (rolling resistance
  // plus the same air drag as in flight). The old model still had 9.9.
  BallState b = groundBall(12.0f, true);
  float x0 = b.pos.x, t = 0.0f;
  while (b.pos.x - x0 < 20.0f) {
    physics.step(b, kDt, nullptr);
    t += kDt;
  }
  CHECK(b.groundSpeed() > 7.6f);
  CHECK(b.groundSpeed() < 8.8f);
  // the closed form the passes are planned with is the same model
  CHECK(std::fabs(groundRollTime(physics.env, 20.0f, 12.0f) - t) < 0.04f);
  // a ball rolling at 10 m/s comes to rest within about 44 m (it went 61 m)
  Roll r10 = roll(physics, groundBall(10.0f, true));
  CHECK(r10.distance > 38.0f);
  CHECK(r10.distance < 48.0f);
  CHECK(r10.maxGain <= 0.0f);  // it only ever slows down
  // the resistance grows with the speed: the air matters for a fast ball
  auto decel = [&](float v) {
    BallState s = groundBall(v, true);
    physics.step(s, kDt, nullptr);
    return (v - s.groundSpeed()) / kDt;
  };
  CHECK(decel(15.0f) > 2.0f * decel(4.0f));
  // the ramp test for pitches (a ball rolled off a 1 m ramp, about 3.7 m/s):
  // a natural grass pitch stops it within 3 to 12 m
  Roll ramp = roll(physics, groundBall(3.74f, true));
  CHECK(ramp.distance > 3.0f);
  CHECK(ramp.distance < 12.0f);
}

TEST_CASE("bola: sem o efeito de rolagem, derrapa até rolar e perde velocidade") {
  BallPhysics physics;
  // A ball moving along the grass without spin slides on its contact point:
  // the sliding friction slows it and spins it up until it rolls, with 5/7 of
  // its speed (a solid ball) less what the grass and the air take meanwhile:
  // from 12 m/s it skids about 8 m and rolls on at about 7.5 m/s.
  Roll skid = roll(physics, groundBall(12.0f, false));
  REQUIRE(skid.skidEnd > 0.0f);
  CHECK(skid.skidEnd > 0.5f);
  CHECK(skid.skidEnd < 1.0f);
  CHECK(skid.skidSpeed > 6.9f);
  CHECK(skid.skidSpeed < 8.2f);
  CHECK(skid.maxGain <= 0.0f);
  Roll rolled = roll(physics, groundBall(12.0f, true));
  CHECK(skid.distance < rolled.distance - 8.0f);  // the skid costs it real distance
  // with backspin (a ball that lands from a lofted pass) the skid costs more
  BallState back = groundBall(12.0f, false);
  back.spin = Vector3{0.0f, 0.0f, 30.0f};
  Roll backRoll = roll(physics, back);
  CHECK(backRoll.skidSpeed < skid.skidSpeed - 0.5f);
  CHECK(backRoll.maxGain <= 0.0f);
  // a wet surface: the ball skids on further before it rolls
  BallPhysics wet;
  wet.env.rollingDecel = 0.47f;
  wet.env.skidFriction = 0.28f;
  Roll wetSkid = roll(wet, groundBall(12.0f, false));
  CHECK(wetSkid.skidEnd > skid.skidEnd);
}

TEST_CASE("bola: ao cair do ar, passa a rolar sem ganhar velocidade") {
  BallPhysics physics;
  Skills sk = evenSkills(0.7f);
  struct Case {
    KickType type;
    float distance, power;
  };
  for (Case c : {Case{KickType::Lofted, 35.0f, 0.5f}, Case{KickType::Lofted, 50.0f, 0.8f}, Case{KickType::Clear, 50.0f, 0.8f},
                 Case{KickType::Cross, 30.0f, 0.5f}}) {
    Rng rng(3);
    KickInput in;
    in.order.type = c.type;
    in.order.target = Vector2{-45.0f + c.distance, 0.0f};
    in.order.power = c.power;
    in.order.receiver = 1;
    in.ballPos = Vector3{-45.0f, kBallRadius, 0.0f};
    in.playerPos = Vector2{-45.5f, 0.0f};
    in.playerFacing = 0.0f;
    in.attackDir = 1;
    in.sk = &sk;
    KickResult k = solveKick(in, physics, rng);
    BallState b;
    b.pos = in.ballPos;
    b.vel = k.vel;
    b.spin = k.spin;
    b.onGround = false;
    std::vector<BallContact> contacts;
    bool landed = false, wasOnGrass = false;
    Vector3 landing{};
    float prev = 0.0f, gain = 0.0f, landingSpeed = 0.0f;
    for (int i = 0; i < 60 * 30 && !(landed && b.groundSpeed() <= 0.0f); ++i) {
      contacts.clear();
      physics.step(b, kDt, &contacts);
      for (const BallContact& ct : contacts)
        if (ct.kind == ContactKind::Bounce && !landed) {
          landed = true;
          landing = b.pos;
          landingSpeed = b.groundSpeed();
        }
      bool onGrass = b.pos.y <= kBallRadius + 1e-3f;
      // once it stays on the grass it only slows down
      if (onGrass && wasOnGrass && contacts.empty()) gain = std::max(gain, b.groundSpeed() - prev);
      wasOnGrass = onGrass;
      prev = b.groundSpeed();
    }
    REQUIRE(landed);
    CHECK(gain <= 0.0f);
    CHECK(slip(b) < 0.05f);  // it ends up rolling
    // it does not run away across the pitch after it lands
    float runOn = std::hypot(b.pos.x - landing.x, b.pos.z - landing.z);
    CHECK(runOn < 52.0f);
    CHECK(runOn < 5.0f * landingSpeed + 6.0f);
  }
}

TEST_CASE("bola: passe rasteiro sai rolando, sem derrapar") {
  BallPhysics physics;
  Skills sk = evenSkills(0.7f);
  for (KickType type : {KickType::Pass, KickType::Through}) {
    for (float d : {10.0f, 25.0f, 40.0f}) {
      Rng rng(5);
      KickInput in;
      in.order.type = type;
      in.order.target = Vector2{-45.0f + d, 0.0f};
      in.order.power = 0.6f;
      in.order.receiver = 1;
      in.ballPos = Vector3{-45.0f, kBallRadius, 0.0f};
      in.playerPos = Vector2{-45.5f, 0.0f};
      in.playerFacing = 0.0f;
      in.attackDir = 1;
      in.sk = &sk;
      KickResult k = solveKick(in, physics, rng);
      BallState b;
      b.pos = in.ballPos;
      b.vel = k.vel;
      b.spin = k.spin;
      // struck through the top half of the ball: it rolls from the start, so
      // it keeps the pace it was struck for (and arrives as planned)
      CHECK(slip(b) < 0.05f * b.groundSpeed() + 0.05f);
      physics.step(b, kDt, nullptr);
      CHECK(slip(b) < 0.1f);
    }
  }
}

TEST_CASE("bola: domínio pesado não deixa o giro antigo empurrar a bola") {
  Match m(rollConfig(31, 5.0f));
  for (int k = 0; k < 60 * 12 && m.phase() != Phase::Play; ++k) m.step();
  REQUIRE(m.phase() == Phase::Play);
  int i = 9;  // the home centre forward
  MatchPlayer& p = m.players[i];
  // on the grass: a fast ball (rolling at 14 m/s along +x) caught up by a
  // heavy touch that knocks it on at his pace plus a little: it kept the roll
  // of a 14 m/s ball, which drove it on to about 7.7 m/s once it skidded
  p.body.pos = Vector2{10.0f, 5.0f};
  p.body.vel = Vector2{3.0f, 0.0f};
  p.body.facing = 0.0f;
  m.owner = -1;
  m.ball = BallState{};
  m.ball.pos = Vector3{10.4f, kBallRadius, 5.0f};
  m.ball.vel = Vector3{14.0f, 0.0f, 0.0f};
  m.ball.spin = Vector3{0.0f, 0.0f, -14.0f / kBallRadius};
  MatchAccess::giveBall(m, i, false);
  REQUIRE(m.phase() == Phase::Play);
  REQUIRE(m.owner < 0);  // knocked on
  BallState b = m.ball;
  float v0 = b.groundSpeed(), maxSpeed = v0;
  CHECK(std::fabs(v0 - 5.2f) < 0.01f);
  for (int k = 0; k < 60; ++k) {
    m.physics.step(b, kDt, nullptr);
    maxSpeed = std::max(maxSpeed, b.groundSpeed());
  }
  CHECK(maxSpeed <= v0 + 1e-3f);
  // in the air: a ball taken on the chest and knocked on comes down without
  // the topspin it came with (it would kick on when it lands)
  m.owner = -1;
  m.ball = BallState{};
  m.ball.pos = Vector3{10.3f, 1.25f, 5.0f};
  m.ball.vel = Vector3{9.0f, -2.0f, 0.0f};
  m.ball.spin = Vector3{0.0f, 0.0f, -60.0f};
  m.ball.onGround = false;
  MatchAccess::giveBall(m, i, false);
  REQUIRE(m.phase() == Phase::Play);
  CHECK(Vector3Length(m.ball.spin) <= 0.2f * 60.0f + 1e-3f);
  b = m.ball;
  float prev = b.groundSpeed(), gain = 0.0f;
  bool wasOnGrass = false;
  for (int k = 0; k < 60 * 3; ++k) {
    std::vector<BallContact> contacts;
    m.physics.step(b, kDt, &contacts);
    bool onGrass = b.pos.y <= kBallRadius + 1e-3f;
    if (onGrass && wasOnGrass && contacts.empty()) gain = std::max(gain, b.groundSpeed() - prev);
    wasOnGrass = onGrass;
    prev = b.groundSpeed();
  }
  CHECK(gain <= 0.0f);
}

TEST_CASE("bola: na partida, a bola livre no chão nunca ganha velocidade sem um toque") {
  long freeSteps = 0, gains = 0;
  float worst = 0.0f;
  for (uint64_t seed : {7u, 19u}) {
    Match m(rollConfig(seed, 3.0f));
    BallState prev = m.ball;
    int prevOwner = m.owner;
    for (int k = 0; k < 60 * 60 * 8 && m.phase() != Phase::FullTime; ++k) {
      m.step();
      if (m.phase() == Phase::HalfTime && m.phaseTime() > 2.0f) m.continueAfterBreak();
      bool contact = false;
      for (const MatchEvent& e : m.events)
        if (e.type == EventType::Touch || e.type == EventType::Kick || e.type == EventType::Bounce ||
            e.type == EventType::Post || e.type == EventType::Crossbar || e.type == EventType::Net ||
            e.type == EventType::OuterNet || e.type == EventType::Boards || e.type == EventType::Save ||
            e.type == EventType::Block)
          contact = true;
      bool onGrass = m.ball.pos.y < kBallRadius + 0.01f && prev.pos.y < kBallRadius + 0.01f;
      if (m.phase() == Phase::Play && m.owner < 0 && prevOwner < 0 && onGrass && !contact) {
        ++freeSteps;
        float g = m.ball.groundSpeed() - prev.groundSpeed();
        if (g > 0.02f) ++gains;
        worst = std::max(worst, g);
      }
      prev = m.ball;
      prevOwner = m.owner;
    }
  }
  std::printf("    bola livre no chão: %ld passos, %ld com ganho de velocidade (maior %.3f m/s)\n", freeSteps, gains, worst);
  CHECK(freeSteps > 1000);
  CHECK(gains == 0);
}
