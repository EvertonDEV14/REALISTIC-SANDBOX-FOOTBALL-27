// The procedural footballer on the ground: sliding, falling, diving and
// getting up. No part of the body goes into the grass; a slide is done
// sitting on the grass (not floating over it) and the player gets up from it
// onto feet that stay where they are put down, without going back down. The
// poses keep themselves out of the grass (the ground constraint of the
// renderer has little to lift: a pose going through the ground, lifted out
// of it, would hop), and a diving keeper's hands are where the match reaches
// the ball with them. In a match the same goes for everybody on the pitch,
// whatever he does.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "TestFigure.hpp"
#include "TestFramework.hpp"
#include "controls/Bindings.hpp"
#include "leagues/Database.hpp"
#include "match/MatchPlayer.hpp"
#include "match/TeamSheetBuilder.hpp"
#include "matchday/MatchSession.hpp"
#include "raymath.h"
#include "render/PlayerModel.hpp"

using namespace rsf;
using namespace rsf::render;
using match::Act;

namespace {

constexpr float kDt = 1.0f / 60.0f;

// The people of these tests: a player, a goalkeeper.
FigureStyle someone(uint32_t seed, FigureRole role = FigureRole::Outfield) {
  rsftest::Who who;
  who.role = role;
  who.id = "gramado";
  FigureStyle st = rsftest::person(who);
  st.seed = seed;
  return st;
}

Vector3 solePoint(const Pose& p, int foot, float z) {
  float x = foot == 0 ? 0.10f : -0.10f;
  return Vector3Transform(Vector3Transform({x, 0.004f, z}, p.skin[foot == 0 ? kFootL : kFootR]), p.model);
}

// The body through an action on the ground and getting up, moved the way
// Match moves it (Match::movePlayer, Match::updateActions).
struct GroundRun {
  float lowest = 1.0f;          // lowest point of the body (below 0: in the grass)
  float pelvisOver = 0.0f;      // sliding: highest the seat (of the shorts) is over the grass
  float backStep = 0.0f;        // sliding and getting up: most the pelvis goes back in a frame (m)
  float slipMean = 0.0f, slipMax = 0.0f;  // getting up and after: soles on the grass (m/s)
  int groundFrames = 0;
  float headDrop = 0.0f;        // getting up: most the head goes down again (m)
  float maxLift = 0.0f;         // most the ground constraint lifted the figure (m)
  float handsFar = 0.0f;        // diving: farthest the drawn hands are from the match's (m)
  int handsFrames = 0;
};

GroundRun runGround(Act act, float speed, float side, float param = 0.0f) {
  const FigureStyle st = someone(5, act == Act::GkDive ? FigureRole::Keeper : FigureRole::Outfield);
  match::Body b;
  b.height = 1.8f;
  AnimState s;
  Pose pose;
  GroundRun r;
  const rsftest::BodyPoints pts(st);
  const float t0 = 1.0f;
  bool started = false, up = false;
  float lastPelvis = 0.0f, headBest = -1.0f, afterUp = -1.0f;
  Vector3 lastHe[2]{{0, 1, 0}, {0, 1, 0}}, lastTo[2]{{0, 1, 0}, {0, 1, 0}};
  double slipSum = 0;
  for (int f = 0; f < 300; ++f) {
    float t = f * kDt;
    if (!started && t >= t0) {
      started = true;
      b.act = act;
      b.actTime = 0.0f;
      if (act == Act::Slide) {
        b.actDur = match::slide::kDuration;
        // (the side the leading leg is on)
        b.actDir = Vector2Normalize({1.0f, -0.01f * side});
        b.vel = {speed, 0.0f};
      } else if (act == Act::Fall) {
        b.actDur = 0.9f;
        b.actDir = {1.0f, 0.0f};
      } else {
        b.actDur = match::dive::kDuration;
        b.actDir = side != 0.0f ? Vector2{0.0f, -side} : Vector2{1.0f, 0.0f};  // (0: forward, at a ball in front)
        b.actParam = param;
        b.actSpeed = speed;
      }
    }
    if (!started) b.vel = {act == Act::GkDive ? 0.0f : 5.0f, 0.0f};
    // movePlayer
    if (b.act == Act::Slide) {
      b.vel = Vector2Scale(b.vel, 1.0f - match::slide::kDrag * kDt);
    } else if (b.act == Act::GkDive) {
      if (b.actTime < match::dive::kPushOff) {
        Vector2 target = Vector2Scale(b.actDir, b.actSpeed), dv = Vector2Subtract(target, b.vel);
        float maxDv = std::max(20.0f, b.actSpeed / match::dive::kPushOff) * kDt;
        if (Vector2Length(dv) > maxDv) dv = Vector2Scale(Vector2Normalize(dv), maxDv);
        b.vel = Vector2Add(b.vel, dv);
      } else {
        float k = b.actTime < match::dive::kPushOff + match::dive::kFlight ? 1.0f - 1.2f * kDt : 1.0f - 6.0f * kDt;
        b.vel = Vector2Scale(b.vel, k);
      }
    } else if (started) {
      b.vel = Vector2Scale(b.vel, 1.0f - match::kLockedDrag * kDt);
    }
    b.pos = Vector2Add(b.pos, Vector2Scale(b.vel, kDt));
    // updateActions
    if (b.act != Act::None) {
      b.actTime += kDt;
      if (b.actTime >= b.actDur) {
        if (b.act == Act::GetUp) {
          b.act = Act::None;
          afterUp = t;
        } else {
          float getUp = b.act == Act::Slide ? match::slide::kGetUp : b.act == Act::Fall ? 0.6f : 0.5f;
          b.act = Act::GetUp;
          b.actTime = 0.0f;
          b.actDur = getUp;
          up = true;
        }
      }
    }
    PlayerModel::computePose(b, st, t, kDt, s, pose);
    if (!started) continue;
    r.lowest = std::min(r.lowest, pts.lowest(pose));
    r.maxLift = std::max(r.maxLift, pose.groundLift);
    // in the air (from when the body has left the push-off until it starts
    // to come down) the hands are where the match has them
    if (b.act == Act::GkDive && b.actTime >= 0.17f && b.actTime <= 0.42f) {
      Vector3 drawn = Vector3Scale(Vector3Add(pose.handL, pose.handR), 0.5f);
      r.handsFar = std::max(r.handsFar, Vector3Distance(drawn, match::dive::hands(b)));
      ++r.handsFrames;
    }
    Vector3 pelvis = Vector3Transform(Vector3Transform({0.0f, 0.97f, 0.0f}, pose.skin[kPelvis]), pose.model);
    if (act == Act::Slide) {
      if (b.act == Act::Slide && b.actTime >= 0.25f && b.actTime <= 0.6f)
        r.pelvisOver = std::max(r.pelvisOver, pts.lowestSeat(pose) - pts.lowest(pose));
      if (b.act == Act::Slide || b.act == Act::GetUp) r.backStep = std::min(r.backStep, pelvis.x - lastPelvis);
    }
    lastPelvis = pelvis.x;
    if (up) {
      if (b.act == Act::GetUp) {
        headBest = std::max(headBest, pose.head.y);
        r.headDrop = std::max(r.headDrop, headBest - pose.head.y);
      }
      bool window = b.act == Act::GetUp || (afterUp >= 0.0f && t <= afterUp + 0.5f);
      for (int k = 0; k < 2; ++k) {
        Vector3 he = solePoint(pose, k, -0.055f), to = solePoint(pose, k, 0.205f);
        float sl = -1.0f;
        if (he.y < 0.004f && lastHe[k].y < 0.004f) sl = std::hypot(he.x - lastHe[k].x, he.z - lastHe[k].z) / kDt;
        if (to.y < 0.004f && lastTo[k].y < 0.004f) sl = std::max(sl, std::hypot(to.x - lastTo[k].x, to.z - lastTo[k].z) / kDt);
        if (window && sl >= 0.0f) {
          slipSum += sl;
          ++r.groundFrames;
          r.slipMax = std::max(r.slipMax, sl);
        }
        lastHe[k] = he;
        lastTo[k] = to;
      }
    }
  }
  if (r.groundFrames > 0) r.slipMean = static_cast<float>(slipSum / r.groundFrames);
  return r;
}

}  // namespace

TEST_CASE("animação: carrinho — sentado no gramado, nada entra nele, e levanta sobre os pés sem deslizar nem voltar ao chão") {
  for (float speed : {6.5f, 10.0f}) {
    for (float side : {1.0f, -1.0f}) {
      GroundRun r = runGround(Act::Slide, speed, side);
      std::printf("    a %.1f m/s, perna %s à frente: corpo mais baixo %+.4f m (correção de chão até %.3f m); pelve sobre o gramado %.3f m; "
                  "pelve recua %.4f m/quadro; pés ao levantar: média %.3f m/s, máx %.3f m/s (%d quadros); cabeça desce %.3f m\n",
                  speed, side > 0 ? "esquerda" : "direita", r.lowest, r.maxLift, r.pelvisOver, -r.backStep, r.slipMean, r.slipMax,
                  r.groundFrames, r.headDrop);
      CHECK(r.lowest > -0.006f);
      CHECK(r.maxLift < 0.03f);
      CHECK(r.pelvisOver < 0.03f);     // sitting on the grass, not over it
      CHECK(r.backStep > -0.002f);     // the body never slides back
      CHECK(r.groundFrames > 40);
      CHECK(r.slipMean < 0.05f);
      CHECK(r.slipMax < 0.5f);         // less than 8 mm in any frame
      CHECK(r.headDrop < 0.03f);       // up, not down onto the grass and up again
    }
  }
}

TEST_CASE("animação: queda e mergulhos — nenhuma parte do corpo entra no gramado, até o jogador levantar") {
  // Falling forward from a run the knees come down onto the grass first: the
  // body is held up on them (a little) until it is down.
  GroundRun fall = runGround(Act::Fall, 0.0f, 1.0f);
  std::printf("    queda correndo: corpo mais baixo %+.4f m, correção de chão até %.3f m\n", fall.lowest, fall.maxLift);
  CHECK(fall.lowest > -0.006f);
  CHECK(fall.maxLift < 0.10f);
  match::Skills sk{};
  sk.gkDiving = 0.8f;
  sk.agility = 0.7f;
  const float speed = match::dive::topSpeed(sk);
  for (float up : {0.0f, 0.45f, 1.0f}) {
    for (float side : {1.0f, -1.0f}) {
      GroundRun r = runGround(Act::GkDive, speed, side, up);
      std::printf("    mergulho altura %.2f para a %s: corpo mais baixo %+.4f m, correção de chão até %.3f m; "
                  "mãos no ar a até %.3f m das do jogo (%d quadros)\n",
                  up, side > 0 ? "esquerda" : "direita", r.lowest, r.maxLift, r.handsFar, r.handsFrames);
      CHECK(r.lowest > -0.006f);
      CHECK(r.maxLift < 0.01f);  // the dive keeps itself out of the grass: pushing off, flying, landing, getting up
      CHECK(r.handsFrames > 10);
      CHECK(r.handsFar < 0.08f);
    }
  }
  // forward, at a ball in front: down onto the knees, then face down
  GroundRun smother = runGround(Act::GkDive, speed, 0.0f, 0.0f);
  std::printf("    mergulho à frente: corpo mais baixo %+.4f m, correção de chão até %.3f m; mãos no ar a até %.3f m das do jogo (%d quadros)\n",
              smother.lowest, smother.maxLift, smother.handsFar, smother.handsFrames);
  CHECK(smother.lowest > -0.006f);
  CHECK(smother.maxLift < 0.10f);
  CHECK(smother.handsFrames > 10);
  CHECK(smother.handsFar < 0.15f);
}

TEST_CASE("animação: lateral e reposição com as mãos — os pés ficam no gramado onde estão, sem afundar") {
  for (Act act : {Act::ThrowIn, Act::GkThrow}) {
    const FigureStyle st = someone(3, act == Act::GkThrow ? FigureRole::Keeper : FigureRole::Outfield);
    const rsftest::BodyPoints pts(st);
    match::Body b;
    b.height = 1.8f;
    AnimState s;
    Pose pose;
    Vector3 start[2][2]{};
    float moved = 0.0f, lowest = 1.0f, maxLift = 0.0f;
    for (int f = 0; f < 150; ++f) {
      float t = f * kDt;
      if (f == 60) {
        b.act = act;
        b.actTime = 0.0f;
        b.actDur = 0.6f;
      } else if (b.act != Act::None) {
        b.actTime += kDt;
        if (b.actTime >= 1.4f) b.act = Act::None;  // (on past the release: the follow-through)
      }
      PlayerModel::computePose(b, st, t, kDt, s, pose);
      if (f < 59) continue;
      for (int k = 0; k < 2; ++k) {
        Vector3 he = solePoint(pose, k, -0.055f), to = solePoint(pose, k, 0.205f);
        if (f == 59) {
          start[k][0] = he, start[k][1] = to;
          continue;
        }
        moved = std::max({moved, std::hypot(he.x - start[k][0].x, he.z - start[k][0].z), std::hypot(to.x - start[k][1].x, to.z - start[k][1].z)});
      }
      if (f > 59) {
        lowest = std::min(lowest, pts.lowest(pose));
        maxLift = std::max(maxLift, pose.groundLift);
      }
    }
    std::printf("    %s: pés andam %.4f m; corpo mais baixo %+.4f m; correção de chão até %.4f m\n", act == Act::ThrowIn ? "lateral" : "reposição",
                moved, lowest, maxLift);
    CHECK(moved < 0.01f);
    CHECK(lowest > -0.006f);
    CHECK(maxLift < 0.005f);
  }
}

TEST_CASE("animação: gestos das cerimônias — de joelhos, sentado e agachado sem entrar no gramado; mãos onde devem ir") {
  using match::Gesture;
  const FigureStyle st = someone(9);
  const rsftest::BodyPoints pts(st);
  struct Case {
    Gesture g;
    float dur, speed;
  };
  const Case cases[] = {{Gesture::KneeSlide, 2.6f, 7.0f}, {Gesture::KneelHead, 3.6f, 0.0f}, {Gesture::Sit, 2.4f, 0.0f},
                        {Gesture::Crouch, 2.2f, 0.0f},    {Gesture::Jump, 1.1f, 0.0f},     {Gesture::HandsOnHead, 2.2f, 0.0f},
                        {Gesture::HandsOnHips, 2.4f, 0.0f}, {Gesture::ArmsUp, 2.2f, 3.0f}, {Gesture::ArmsOpen, 3.0f, 6.0f},
                        {Gesture::Hug, 2.4f, 0.0f},       {Gesture::Point, 2.4f, 2.0f},    {Gesture::Protest, 2.2f, 0.0f},
                        {Gesture::Despair, 5.4f, 0.0f},   {Gesture::BadgeKiss, 2.8f, 0.0f}, {Gesture::CupEar, 2.5f, 0.0f},
                        {Gesture::Shush, 2.5f, 1.0f},     {Gesture::SkyPoint, 2.4f, 0.0f}, {Gesture::FaceOff, 2.4f, 0.0f},
                        {Gesture::Shove, 0.85f, 0.5f},    {Gesture::Grab, 2.4f, 0.4f},     {Gesture::HoldBack, 2.4f, 1.0f},
                        {Gesture::Part, 2.4f, 0.0f}};
  for (const Case& cs : cases) {
    match::Body b;
    b.height = 1.8f;
    AnimState s;
    Pose pose;
    float lowest = 1.0f, maxLift = 0.0f, kneeLow = 1.0f, seatLow = 1.0f, pelvisLow = 2.0f, handsHead = 1.0f, handsHips = 1.0f;
    float pelvisEnd = 0.0f, bellyLow = 1.0f;
    // the celebrations of the hands at the face: both hands at the head
    // (the crest pulled up to the lips), one hand at it (the ear, the lips),
    // both arms up over the crown (to the sky)
    float bothAtMouth = 1.0f, oneAtMouth = 1.0f, oneAtEar = 1.0f, handsOverCrown = -1.0f;
    const float start = 1.0f;
    for (int f = 0; f < static_cast<int>((start + cs.dur + 1.0f) / kDt); ++f) {
      float t = f * kDt;
      if (f == static_cast<int>(start / kDt)) {
        b.act = cs.g == Gesture::KneeSlide || cs.g == Gesture::Jump || cs.g == Gesture::ArmsUp || cs.g == Gesture::ArmsOpen ||
                        cs.g == Gesture::Hug || cs.g == Gesture::Point || cs.g == Gesture::BadgeKiss || cs.g == Gesture::CupEar ||
                        cs.g == Gesture::Shush || cs.g == Gesture::SkyPoint
                    ? Act::Celebrate
                    : Act::React;
        b.actParam = match::gestureParam(cs.g);
        b.actTime = 0.0f;
        b.actDur = cs.dur;
        b.actDir = {0.3f, 0.9f};
      } else if (b.act != Act::None) {
        b.actTime += kDt;
        if (b.actTime >= b.actDur) b.act = Act::None;
      }
      // moved as Match moves it: a knee slide glides on and slows down, the
      // others are where the gait has them (running gestures run)
      if (t < start) b.vel = {cs.speed, 0.0f};
      else if (b.act != Act::None && match::groundGesture(cs.g)) b.vel = Vector2Scale(b.vel, 1.0f - 1.7f * kDt);
      else if (b.act == Act::None && match::groundGesture(cs.g)) b.vel = {0.0f, 0.0f};
      b.pos = Vector2Add(b.pos, Vector2Scale(b.vel, kDt));
      PlayerModel::computePose(b, st, t, kDt, s, pose);
      if (t < start) continue;
      lowest = std::min(lowest, pts.lowest(pose));
      maxLift = std::max(maxLift, pose.groundLift);
      float mid = b.act != Act::None && b.actTime > 0.3f * b.actDur && b.actTime < 0.8f * b.actDur ? 1.0f : 0.0f;
      Vector3 pelvis = Vector3Transform(Vector3Transform({0.0f, 0.97f, 0.0f}, pose.skin[kPelvis]), pose.model);
      if (mid > 0.0f) {
        Vector3 kneeL = Vector3Transform(Vector3Transform({0.10f, 0.52f, 0.05f}, pose.skin[kShinL]), pose.model);
        Vector3 kneeR = Vector3Transform(Vector3Transform({-0.10f, 0.52f, 0.05f}, pose.skin[kShinR]), pose.model);
        kneeLow = std::min(kneeLow, std::max(kneeL.y, kneeR.y));
        seatLow = std::min(seatLow, pts.lowestSeat(pose));
        pelvisLow = std::min(pelvisLow, pelvis.y);
        bellyLow = std::min(bellyLow, std::max(pts.lowestShirt(pose, 0.90f, 1.08f), pts.lowestShirt(pose, 1.15f, 1.36f)));  // (belly and chest)
        Vector3 crown = Vector3Add(pose.head, Vector3{0.0f, 0.12f, 0.0f});
        handsHead = std::min(handsHead, std::max(Vector3Distance(pose.handL, crown), Vector3Distance(pose.handR, crown)));
        Vector3 hipL = Vector3Transform(Vector3Transform({0.17f, 1.0f, 0.0f}, pose.skin[kPelvis]), pose.model);
        Vector3 hipR = Vector3Transform(Vector3Transform({-0.17f, 1.0f, 0.0f}, pose.skin[kPelvis]), pose.model);
        handsHips = std::min(handsHips, std::max(Vector3Distance(pose.handL, hipL), Vector3Distance(pose.handR, hipR)));
        // (the face of the rest figure: the lips 1.59 m up and 11 cm in front, the ears 8.5 cm to the sides)
        auto onHead = [&](Vector3 p) { return Vector3Transform(Vector3Transform(p, pose.skin[kHead]), pose.model); };
        const Vector3 mouth = onHead({0.0f, 1.59f, 0.11f}), earL = onHead({0.085f, 1.65f, 0.0f}), earR = onHead({-0.085f, 1.65f, 0.0f});
        const float ml = Vector3Distance(pose.handL, mouth), mr = Vector3Distance(pose.handR, mouth);
        bothAtMouth = std::min(bothAtMouth, std::max(ml, mr));
        oneAtMouth = std::min(oneAtMouth, std::min(ml, mr));
        oneAtEar = std::min(oneAtEar, std::min(Vector3Distance(pose.handL, earL), Vector3Distance(pose.handR, earR)));
        handsOverCrown = std::max(handsOverCrown, std::min(pose.handL.y, pose.handR.y) - crown.y);
      }
      pelvisEnd = pelvis.y;
    }
    std::printf("    gesto %d: corpo mais baixo %+.4f m (correção %.3f m); joelhos a %.3f m; assento a %.3f m; pelve a %.2f m (%.2f m no fim); "
                "mãos a %.2f m do alto da cabeça, %.2f m dos quadris\n",
                static_cast<int>(cs.g), lowest, maxLift, kneeLow, seatLow, pelvisLow, pelvisEnd, handsHead, handsHips);
    CHECK(lowest > -0.006f);
    CHECK(maxLift < 0.08f);  // the poses keep themselves out of the grass (little to lift)
    CHECK(pelvisEnd > 0.85f);  // standing again at the end
    if (cs.g == Gesture::KneeSlide || cs.g == Gesture::KneelHead || cs.g == Gesture::Despair) CHECK(kneeLow < 0.13f);  // on the knees, not above them
    if (cs.g == Gesture::Despair) CHECK(bellyLow < 0.04f);  // face down on the grass for a while, lying on it (not over it)
    if (cs.g == Gesture::Sit) CHECK(seatLow < 0.08f);                                     // sitting on the grass
    if (cs.g == Gesture::Crouch) CHECK(pelvisLow < 0.72f);
    if (cs.g == Gesture::HandsOnHead || cs.g == Gesture::KneelHead || cs.g == Gesture::Crouch) CHECK(handsHead < 0.2f);
    if (cs.g == Gesture::HandsOnHips) CHECK(handsHips < 0.14f);
    if (cs.g == Gesture::BadgeKiss || cs.g == Gesture::CupEar || cs.g == Gesture::Shush || cs.g == Gesture::SkyPoint)
      std::printf("      as mãos: as duas a %.2f m da boca, uma a %.2f m; uma a %.2f m da orelha; as duas %+.2f m acima do alto da cabeça\n",
                  bothAtMouth, oneAtMouth, oneAtEar, handsOverCrown);
    if (cs.g == Gesture::BadgeKiss) CHECK(bothAtMouth < 0.2f);  // the crest pulled up to the lips
    // (the palm a finger under the lips; the finger itself: test_figure)
    if (cs.g == Gesture::Shush) CHECK(oneAtMouth < 0.14f);
    if (cs.g == Gesture::CupEar) CHECK(oneAtEar < 0.1f);
    if (cs.g == Gesture::SkyPoint) CHECK(handsOverCrown > 0.18f);  // both arms straight up to the sky (0.25 m at most)
  }
}

TEST_CASE("animação: na partida — andando, correndo, chutando ou caindo, nada do corpo de ninguém entra no gramado") {
  Database db;
  AppPaths p;
  p.root = rsftest::root(), p.saves = rsftest::tempDir("gramado-db");
  std::string err;
  db.loadAll(p, &err);
  const Club* home = db.club("bra-flamengo");
  const Club* away = db.club("bra-palmeiras");
  REQUIRE(home && away);
  controls::ControlMap map = controls::defaultControls();
  controls::AimInfo aim;
  match::MatchConfig cfg;
  cfg.teams[0] = match::makeTeamSheet(db, *home, "home", autoLineup(db.squad(home->id), formationById("4-3-3"), 9));
  cfg.teams[1] = match::makeTeamSheet(db, *away, "away", autoLineup(db.squad(away->id), formationById("4-4-2"), 9));
  cfg.humanTeam = -1, cfg.halfMinutes = 5.0f, cfg.seed = 41;
  matchday::MatchSession session(cfg);
  // (short and tall, thin and broad: each has his own reach)
  constexpr size_t kPeople = 25;
  std::array<FigureStyle, kPeople> st;
  std::vector<rsftest::BodyPoints> pts;
  for (size_t i = 0; i < kPeople; ++i) {
    rsftest::Who who;
    who.id = "gramado-" + std::to_string(i);
    who.heightCm = 160 + static_cast<int>(i % 9) * 5, who.build = 0.8f + 0.1f * static_cast<float>(i % 6);
    who.role = i == 0 || i == 11 ? FigureRole::Keeper : i < 22 ? FigureRole::Outfield : i == 22 ? FigureRole::Referee : FigureRole::Assistant;
    st[i] = rsftest::person(who), st[i].seed = static_cast<uint32_t>(100 + i);
    pts.emplace_back(st[i]);
  }
  const Vector3 elbows[2]{figure::asset()->bones[kForearmL].pivot, figure::asset()->bones[kForearmR].pivot};
  std::array<AnimState, kPeople> anim;
  std::array<Pose, kPeople> pose;
  render::SceneFrame frame;
  float t = 0.0f, lowest = 1.0f, arm = 0.0f;
  long seen = 0, down = 0;
  for (int n = 0; n < 60 * 150; ++n, t += kDt) {
    session.frame(kDt, true, map, aim, false);
    session.fillFrame(frame, t);
    for (size_t k = 0; k < kPeople; ++k) {
      if (k < 22 && !frame.active[k]) continue;
      const match::Body& b = k < 22 ? frame.players[k] : frame.officials[k - 22];
      PlayerModel::computePose(b, st[k], t, kDt, anim[k], pose[k]);
      const bool onGround = b.act == Act::Fall || b.act == Act::GetUp || b.act == Act::Slide || b.act == Act::GkDive;
      if ((static_cast<size_t>(n) + k) % (onGround ? 2 : 12) != 0) continue;
      ++seen, down += onGround;
      lowest = std::min(lowest, pts[k].lowest(pose[k]));
      // (armsOverGrass leaves out an arm by how far up its elbow is)
      const float scale = Vector3Length({pose[k].model.m0, pose[k].model.m1, pose[k].model.m2});
      for (size_t v = static_cast<size_t>(n) % 7; v < pts[k].size(); v += 7) {
        const int bone = pts[k].bone(v);
        const bool left = bone == kForearmL || bone == figure::kHandL || (bone >= figure::kThumb1L && bone <= figure::kFingers2L);
        const bool right = bone == kForearmR || bone == figure::kHandR || (bone >= figure::kThumb1R && bone <= figure::kFingers2R);
        if (!left && !right) continue;
        const Vector3 elbow = Vector3Transform(Vector3Transform(elbows[left ? 0 : 1], pose[k].mesh[left ? kForearmL : kForearmR]), pose[k].model);
        arm = std::max(arm, Vector3Distance(elbow, pts[k].at(pose[k], v)) / scale);
      }
    }
  }
  std::printf("    %ld poses vistas (%ld no chão): o ponto mais baixo a %+.4f m; do cotovelo à ponta dos dedos no máximo %.3f m\n", seen, down, lowest, arm);
  CHECK(seen > 10000);
  CHECK(down > 100);
  CHECK(lowest > -0.006f);
  CHECK(arm < 0.60f);
}
