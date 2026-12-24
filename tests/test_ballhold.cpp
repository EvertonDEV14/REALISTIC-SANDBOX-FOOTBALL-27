// Ball in the hands (Etapa 2.5, item 5): goalkeepers and throw-in takers hold
// the ball between both hands. While it is held the match moves it along
// match/BallHold instead of the free physics, the renderer puts both hands on
// the same point (any height and build) and, when it is let go, the physics
// takes over from the point where the hands released it.
//
// "Through the hands or the body" is measured on the real figure: the body
// made for that person, bent into the computed pose.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <vector>

#include "TestFigure.hpp"
#include "TestFramework.hpp"
#include "leagues/Database.hpp"
#include "match/BallHold.hpp"
#include "match/Match.hpp"
#include "match/MatchAccess.hpp"
#include "match/TeamSheetBuilder.hpp"
#include "raymath.h"
#include "render/PlayerModel.hpp"

using namespace rsf;
using namespace rsf::match;
using render::AnimState;
using render::FigureRole;
using render::FigureStyle;
using render::PlayerModel;
using render::Pose;

namespace {

Database& holdDb() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("ballhold-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  return db;
}

// Flamengo (home, CPU) against Palmeiras (away), past the kick-off.
Match makeMatch(uint64_t seed, int humanTeam) {
  Database& db = holdDb();
  const Club* h = db.club("bra-flamengo");
  const Club* a = db.club("bra-palmeiras");
  MatchConfig cfg;
  cfg.teams[0] = makeTeamSheet(db, *h, "home", autoLineup(db.squad(h->id), formationById("4-3-3"), 9));
  cfg.teams[1] = makeTeamSheet(db, *a, "away", autoLineup(db.squad(a->id), formationById("4-4-2"), 9));
  cfg.humanTeam = humanTeam;
  cfg.halfMinutes = 5.0f;
  cfg.seed = seed;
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
  return m;
}

FigureStyle figure(float heightM, float build, bool keeper) {
  rsftest::Who who;
  who.heightCm = static_cast<int>(std::lround(heightM * 100.0f));
  who.role = keeper ? FigureRole::Keeper : FigureRole::Outfield;
  who.id = "bola-nas-maos";
  who.build = build;
  return rsftest::person(who);
}

// How the drawn figure holds the ball at `ball` (world).
struct Grip {
  float handGap[2] = {0, 0};  // hand centre to the ball's surface (m), left / right
  float bodyDepth = 0.0f;     // deepest point of the body (not the hands) inside the ball (m, 0 = none)
  bool centreInside = false;  // the ball's centre inside the trunk or the head
};

Grip grip(const FigureStyle& st, const Pose& pose, Vector3 ball) {
  // (one body for each person of the tests)
  static std::map<const render::FigureMesh*, std::unique_ptr<rsftest::BodyPoints>> bodies;
  static std::vector<std::shared_ptr<render::FigureMesh>> kept;
  std::unique_ptr<rsftest::BodyPoints>& body = bodies[st.mesh.get()];
  if (!body) body = std::make_unique<rsftest::BodyPoints>(st), kept.push_back(st.mesh);
  Grip g;
  g.handGap[0] = Vector3Distance(pose.handL, ball) - kBallRadius;
  g.handGap[1] = Vector3Distance(pose.handR, ball) - kBallRadius;
  // (not the hands themselves)
  const float d = body->distance(pose, ball, [](int slot) { return slot != render::kSlotGloves && slot != render::kSlotSkin; });
  g.bodyDepth = std::max(0.0f, kBallRadius - d);
  g.centreInside = d < 0.0f;
  return g;
}

// Hands on the ball: each hand touching its surface (the palm is about 3 cm
// thick, so the centre of the hand sits 1-5 cm from the surface).
bool handsOn(const Grip& g, bool oneHand = false) {
  auto on = [](float gap) { return gap > 0.005f && gap < 0.055f; };
  return on(g.handGap[1]) && (oneHand || on(g.handGap[0]));
}

// Worst values over a sequence, printed by the tests.
struct Worst {
  float bodyDepth = 0.0f;
  float drawnVsSim = 0.0f;
  float handGap = 0.0f;
  int framesOn = 0, frames = 0;
  bool centreInside = false;
  void add(const Grip& g, float dv, bool checkHands, bool oneHand = false) {
    bodyDepth = std::max(bodyDepth, g.bodyDepth);
    drawnVsSim = std::max(drawnVsSim, dv);
    centreInside = centreInside || g.centreInside;
    if (checkHands) {
      ++frames;
      if (handsOn(g, oneHand)) ++framesOn;
      handGap = std::max(handGap, oneHand ? g.handGap[1] : std::max(g.handGap[0], g.handGap[1]));
    }
  }
};

// How far the joints go off the way they went, from one picture to the next
// (the second difference of where they are, m): the worst, and when.
struct Jolts {
  float elbows = 0.0f, hands = 0.0f, legs = 0.0f;
  int elbowsAt = 0, handsAt = 0, legsAt = 0;
  void add(const Pose& pose, int k, bool counts) {
    auto joint = [&](int bone) { return Vector3Transform(Vector3Transform(render::restJoint(bone), pose.skin[static_cast<size_t>(bone)]), pose.model); };
    const std::array<Vector3, 10> at{joint(render::kForearmL), joint(render::kForearmR), pose.handL,           pose.handR,           joint(render::kThighL),
                                     joint(render::kThighR),   joint(render::kShinL),    joint(render::kShinR), joint(render::kFootL), joint(render::kFootR)};
    ++seen_;
    for (size_t i = 0; i < at.size() && counts && seen_ > 2; ++i) {
      const float jolt = Vector3Length(Vector3Add(Vector3Subtract(at[i], Vector3Scale(was_[i], 2.0f)), before_[i]));
      float& worst = i < 2 ? elbows : i < 4 ? hands : legs;
      if (jolt > worst) worst = jolt, (i < 2 ? elbowsAt : i < 4 ? handsAt : legsAt) = k;
    }
    before_ = was_, was_ = at;
  }

 private:
  std::array<Vector3, 10> was_{}, before_{};
  int seen_ = 0;
};

}  // namespace

TEST_CASE("bola nas mãos: goleiro segura a bola entre as mãos, sem atravessar mãos e corpo, em qualquer altura e físico") {
  for (float h : {1.55f, 1.70f, 1.80f, 1.92f, 2.08f}) {
    for (float bw : {0.85f, 1.0f, 1.18f}) {
      FigureStyle st = figure(h, bw, true);
      Body b;
      b.height = h;
      b.pos = Vector2{-40.0f, 3.0f};
      b.facing = 0.7f;
      b.holdingBall = true;
      b.act = Act::GkHold;
      b.holdTime = 3.0f;
      AnimState anim;
      Pose pose;
      for (int k = 0; k < 20; ++k) PlayerModel::computePose(b, st, k / 60.0f, 1.0f / 60.0f, anim, pose);
      Vector3 sim = hold::ballPoint(b, true);
      REQUIRE(pose.holdsBall);
      CHECK(Vector3Distance(pose.ball, sim) < 0.005f);  // drawn where the match has it
      Grip g = grip(st, pose, pose.ball);
      CHECK(handsOn(g));
      CHECK(g.bodyDepth < 0.012f);
      CHECK(!g.centreInside);
      // in front of the chest, at chest height (not at the hip, not floating above)
      Vector3 local = hold::toLocal(b, sim, hold::bodyScale(h));
      CHECK(local.x > 0.2f);
      CHECK(local.y > 1.0f && local.y < 1.3f);
    }
  }
}

TEST_CASE("bola nas mãos: defesa rasteira — a bola rola para as mãos do goleiro, que a leva ao peito") {
  for (float h : {1.80f, 1.95f}) {
    float gy = (kBallRadius + 0.005f) / hold::bodyScale(h);
    for (Vector3 from : {Vector3{0.70f, gy, 0.0f}, Vector3{0.55f, gy, 0.35f}, Vector3{0.30f, 0.30f, -0.20f}}) {
      FigureStyle st = figure(h, 1.0f, true);
      Body b;
      b.height = h;
      b.pos = Vector2{-48.0f, 1.0f};
      b.facing = 0.2f;
      b.holdingBall = true;
      b.act = Act::GkHold;
      b.holdFrom = from;
      AnimState anim;
      Pose pose;
      Worst w;
      Vector3 prev = hold::ballPoint(b, true);
      float maxStep = 0.0f, minY = 1e9f;
      float gather = hold::gatherTime(b, true);
      for (int k = 0; k < 60; ++k) {
        b.holdTime = k / 60.0f;
        PlayerModel::computePose(b, st, k / 60.0f, 1.0f / 60.0f, anim, pose);
        Vector3 sim = hold::ballPoint(b, true);
        maxStep = std::max(maxStep, Vector3Distance(sim, prev));
        minY = std::min(minY, sim.y);
        prev = sim;
        hold::Point pt = hold::path(b, true, hold::bodyScale(h));
        w.add(grip(st, pose, pose.ball), Vector3Distance(pose.ball, sim), pt.reach >= 1.0f && anim.ikWeight[0] >= 1.0f);
      }
      Vector3 end = hold::toLocal(b, prev, hold::bodyScale(h));
      std::printf("    rasteira de (%.2f, %.2f, %.2f), %.2f m: mãos %d/%d, corpo %.3f m, maior passo %.3f m, no peito em %.2f s\n", from.x,
                  from.y, from.z, h, w.framesOn, w.frames, w.bodyDepth, maxStep, gather);
      CHECK(w.frames > 10);
      CHECK_EQ(w.framesOn, w.frames);
      CHECK(w.bodyDepth < 0.02f);
      CHECK(!w.centreInside);
      CHECK(w.drawnVsSim < 0.005f);
      CHECK(maxStep < 0.12f);
      CHECK(minY >= kBallRadius - 0.001f);             // never into the ground
      CHECK(Vector3Distance(end, hold::kChest) < 0.01f);  // and at the chest within a second
    }
  }
}

TEST_CASE("bola nas mãos: a bola sobe do gramado ao peito e volta ao gramado — o corpo se curva aos poucos, sem um tranco") {
  // The body bends as far as the hands need to reach the ball, and no
  // further: a ball just out of reach at the height of the waist does not
  // fold him in two for a moment. The hips go down over the feet, which stay
  // where he had them on the grass (or go somewhere else by a step, not
  // sliding over it).
  auto joint = [](const Pose& pose, int bone) {
    return Vector3Transform(render::restJoint(bone), MatrixMultiply(pose.skin[static_cast<size_t>(bone)], pose.model));
  };
  float worst = 0.0f, slid = 0.0f;
  auto play = [&](const char* what, bool keeper, float h, Body b, float seconds, auto at) {
    const FigureStyle st = figure(h, 1.0f, keeper);
    b.height = h;
    b.pos = Vector2{-46.0f, 4.0f};
    b.facing = 0.4f;
    b.holdingBall = true;
    AnimState anim;
    Pose pose;
    Vector3 last{}, before{};
    std::array<Vector3, 2> stood{};
    std::array<float, 2> grass{};
    float most = 0.0f, when = 0.0f, low = 9.0f;
    for (int k = 0; k < static_cast<int>(seconds * 60.0f); ++k) {
      const float t = k / 60.0f;
      at(b, t);
      PlayerModel::computePose(b, st, t, 1.0f / 60.0f, anim, pose);
      const Vector3 now = joint(pose, render::kHead);
      for (size_t i = 0; i < 2; ++i) {
        const Vector3 foot = joint(pose, i == 0 ? render::kFootL : render::kFootR);
        if (k == 0) grass[i] = foot.y;
        const bool up = foot.y > grass[i] + 0.002f;
        if (k > 0 && anim.bend > 0.01f && !up) slid = std::max(slid, Vector3Distance(foot, stood[i]));
        else stood[i] = foot;
      }
      if (k >= 2) {
        const float jolt = Vector3Length(Vector3Add(Vector3Subtract(now, Vector3Scale(last, 2.0f)), before));
        if (jolt > most) most = jolt, when = t;
      }
      low = std::min(low, now.y);
      before = last, last = now;
    }
    if (most > worst || most > 0.05f) std::printf("    %s, %.2f m: tranco %.3f m em %.2f s, pescoço até %.2f m\n", what, h, most, when, low);
    worst = std::max(worst, most);
  };
  for (float h : {1.62f, 1.80f, 1.96f}) {
    const float gy = (kBallRadius + 0.005f) / hold::bodyScale(h);
    for (Vector3 from : {Vector3{0.70f, gy, 0.0f}, Vector3{0.45f, gy, 0.25f}, Vector3{0.60f, 0.45f, -0.20f}, Vector3{0.60f, 0.75f, 0.10f}}) {
      Body b;
      b.holdFrom = from;
      for (bool keeper : {true, false}) {
        b.act = keeper ? Act::GkHold : Act::None;
        play(keeper ? "goleiro recolhe" : "lateral pega", keeper, h, b, 1.6f, [](Body& x, float t) { x.holdTime = t; });
      }
    }
    for (float x : {0.0f, 0.24f, 0.60f}) {
      Body b;
      b.act = Act::None;
      b.placeOnSpot = x > 0.0f;
      const Vector3 spot = hold::toWorld([&] { Body on = b; on.pos = Vector2{-46.0f, 4.0f}; on.facing = 0.4f; return on; }(), {x, 0.0f, 0.1f}, hold::bodyScale(h));
      b.placeSpot = Vector2{spot.x, spot.z};
      b.holdFrom = hold::kChest;
      play("põe a bola", true, h, b, 1.9f, [](Body& q, float t) {
        q.holdTime = 2.0f + t;
        q.act = t < 0.5f || t >= 0.5f + 1.05f ? Act::None : Act::PlaceBall;
        q.actDur = 1.05f;
        q.actTime = q.act == Act::PlaceBall ? t - 0.5f : 0.0f;
        q.holdingBall = t < 0.5f + 1.05f * hold::kPlaceRelease;
      });
    }
  }
  std::printf("    maior tranco do pescoço: %.3f m; pés, no máximo %.3f m fora do lugar\n", worst, slid);
  // (a keeper has 0.11 s to put his hands on a ball half a metre up in front
  // of him: that bend is the quickest)
  CHECK(worst < 0.10f);
  CHECK(slid < 0.02f);
}

TEST_CASE("bola nas mãos: agachado até a bola, os joelhos dobram sobre os pés — parado, virando ou andando, sem trocar de lado") {
  // Down on his haunches the knees are over the feet, not knocked together
  // nor thrown out, whatever way the feet point; and they stay there as he
  // turns over his feet or goes on walking (a folded leg could be put on its
  // foot with the knee to one side or to the other: it does not change from a
  // picture to the next). No leg folds up further than a real one.
  auto joint = [](const Pose& pose, int bone) {
    return Vector3Transform(render::restJoint(bone), MatrixMultiply(pose.skin[static_cast<size_t>(bone)], pose.model));
  };
  struct Seen {
    float jolt = 0.0f, aside = 0.0f, fold = 9.0f;
  };
  auto play = [&](const char* what, float h, bool keeper, float speed, float turn, bool places) {
    const FigureStyle st = figure(h, 1.0f, keeper);
    const float hs = hold::bodyScale(h);
    Body b;
    b.height = h;
    b.pos = Vector2{-30.0f, 4.0f};
    b.facing = 0.4f;
    AnimState anim;
    Pose pose;
    Seen seen;
    std::array<Vector3, 2> last{}, before{};
    // (he stands or walks up to it for a second)
    for (int k = -60; k < 110; ++k) {
      const float t = k / 60.0f;
      const float turns = turn * std::clamp((t + 0.2f) / 0.2f, 0.0f, 1.0f);
      b.turn = turns;
      b.facing += turns / 60.0f;
      b.vel = Vector2{speed * std::cos(b.facing), speed * std::sin(b.facing)};
      b.pos = Vector2{b.pos.x + b.vel.x / 60.0f, b.pos.y + b.vel.y / 60.0f};
      b.act = Act::None;
      if (places) {
        b.holdFrom = hold::kChest;
        b.holdTime = 3.0f + t;
        b.holdingBall = t < 1.05f * hold::kPlaceRelease;
        if (t >= 0.0f && t < 1.05f) b.act = Act::PlaceBall, b.actDur = 1.05f, b.actTime = t;
      } else {
        b.holdingBall = t >= 0.0f;
        b.holdFrom = {0.55f, (kBallRadius + 0.005f) / hs, 0.0f};
        b.holdTime = std::max(0.0f, t);
        if (b.holdingBall && keeper) b.act = Act::GkHold;
      }
      PlayerModel::computePose(b, st, 5.0f + t, 1.0f / 60.0f, anim, pose);
      for (size_t i = 0; i < 2; ++i) {
        const Vector3 hip = joint(pose, i == 0 ? render::kThighL : render::kThighR), knee = joint(pose, i == 0 ? render::kShinL : render::kShinR),
                      ankle = joint(pose, i == 0 ? render::kFootL : render::kFootR);
        if (anim.bend > 0.02f) {
          seen.jolt = std::max(seen.jolt, Vector3Length(Vector3Add(Vector3Subtract(knee, Vector3Scale(last[i], 2.0f)), before[i])) / hs);
          seen.fold = std::min(seen.fold, Vector3Distance(hip, ankle) / hs);
          // how far the knee is to the side of the line from the hip to the
          // ankle, seen the way the body faces, standing on both feet
          if (speed <= 0.0f && !anim.plan.stepping) {
            const Vector2 side{std::sin(b.facing), -std::cos(b.facing)};
            const float share = std::clamp((hip.y - knee.y) / std::max(0.05f, hip.y - ankle.y), 0.0f, 1.0f);
            const Vector3 line = Vector3Lerp(hip, ankle, share);
            seen.aside = std::max(seen.aside, std::fabs((knee.x - line.x) * side.x + (knee.z - line.z) * side.y) / hs);
          }
        }
        before[i] = last[i], last[i] = knee;
      }
    }
    std::printf("    %-26s %.2f m: joelho, maior tranco %.3f m, fora da linha %.3f m; quadril ao tornozelo, no mínimo %.3f m\n", what, h, seen.jolt,
                seen.aside, seen.fold);
    return seen;
  };
  for (float h : {1.65f, 1.80f, 1.95f}) {
    for (float turn : {0.0f, 1.0f, -1.0f, 2.5f, -2.5f}) {
      const bool on = std::fabs(turn) > 0.0f;
      const Seen put = play(on ? "põe a bola, virando" : "põe a bola", h, true, 0.0f, turn, true);
      const Seen picks = play(on ? "pega a bola, virando" : "pega a bola", h, false, 0.0f, turn, false);
      for (const Seen& s : {put, picks}) {
        CHECK(s.jolt < 0.12f);
        CHECK(s.aside < 0.09f);
        CHECK(s.fold > 0.35f);
      }
    }
    for (float turn : {0.0f, 1.5f, -1.5f}) {
      const Seen s = play("goleiro pega andando", h, true, 2.3f, turn, false);
      CHECK(s.jolt < 0.17f);
      CHECK(s.fold > 0.33f);
    }
  }
}

TEST_CASE("bola nas mãos: goleiro andando e virando com a bola, as mãos a acompanham") {
  FigureStyle st = figure(1.88f, 1.0f, true);
  Body b;
  b.height = 1.88f;
  b.pos = Vector2{-45.0f, 0.0f};
  b.holdingBall = true;
  b.act = Act::GkHold;
  b.holdTime = 2.0f;
  AnimState anim;
  Pose pose;
  Worst w;
  float maxStep = 0.0f;
  Vector3 prev = hold::ballPoint(b, true);
  for (int k = 0; k < 60 * 4; ++k) {
    float t = k / 60.0f;
    // walks forward while turning, at a walk (1.8 m/s)
    b.facing = 0.6f * std::sin(t * 1.3f);
    b.vel = Vector2{1.8f * std::cos(b.facing), 1.8f * std::sin(b.facing)};
    b.pos = Vector2{b.pos.x + b.vel.x / 60.0f, b.pos.y + b.vel.y / 60.0f};
    b.stride += 1.8f / 60.0f / 1.6f;
    b.holdTime += 1.0f / 60.0f;
    PlayerModel::computePose(b, st, t, 1.0f / 60.0f, anim, pose);
    Vector3 sim = hold::ballPoint(b, true);
    maxStep = std::max(maxStep, Vector3Distance(sim, prev));
    prev = sim;
    REQUIRE(pose.holdsBall);
    w.add(grip(st, pose, pose.ball), Vector3Distance(pose.ball, sim), k > 10);
  }
  std::printf("    andando: mãos na bola em %d de %d quadros, corpo dentro da bola %.3f m, desenho x simulação %.3f m\n", w.framesOn,
              w.frames, w.bodyDepth, w.drawnVsSim);
  CHECK_EQ(w.framesOn, w.frames);
  CHECK(w.bodyDepth < 0.012f);
  CHECK(!w.centreInside);
  CHECK(w.drawnVsSim < 0.005f);
  CHECK(maxStep < 0.06f);  // carried smoothly (1.8 m/s and the turn: about 3-4 cm per frame)
}

TEST_CASE("bola nas mãos: lateral — pega no chão, prepara atrás da cabeça e solta no ponto das mãos, para vários modelos") {
  for (float h : {1.60f, 1.80f, 2.02f}) {
    for (float bw : {0.85f, 1.18f}) {
      FigureStyle st = figure(h, bw, false);
      float scale = hold::bodyScale(h);
      Body b;
      b.height = h;
      b.pos = hold::throwInPlace(Vector2{10.0f, 34.0f}, scale);
      b.facing = hold::throwInFacing(Vector2{10.0f, 34.0f});
      b.holdingBall = true;
      b.act = Act::None;
      // ready: the ball on the line, in front of him (MatchRules)
      Vector3 onLine{10.0f, kBallRadius, 34.0f};
      b.holdFrom = hold::toLocal(b, onLine, scale);
      AnimState anim;
      Pose pose;
      Worst pick, thr;
      float gather = hold::gatherTime(b, false);
      CHECK(Vector3Distance(hold::ballPoint(b, false), onLine) < 0.01f);  // no jump when he takes it
      Vector3 prev = onLine;
      float maxStep = 0.0f;
      int k = 0;
      for (; k * (1.0f / 60.0f) < gather + 0.3f; ++k) {
        b.holdTime = k / 60.0f;
        PlayerModel::computePose(b, st, k / 60.0f, 1.0f / 60.0f, anim, pose);
        Vector3 sim = hold::ballPoint(b, false);
        hold::Point pt = hold::path(b, false, scale);
        maxStep = std::max(maxStep, Vector3Distance(sim, prev));
        prev = sim;
        // the hands are checked once they reached the ball (the ball waits on the line until then)
        pick.add(grip(st, pose, pose.ball), Vector3Distance(pose.ball, sim), pt.reach >= 1.0f && anim.ikWeight[0] >= 1.0f);
      }
      // the throw
      b.act = Act::ThrowIn;
      b.actDur = 0.6f;
      float held = b.holdTime;
      Vector3 lastHeld{};
      for (int j = 0; j <= 36; ++j) {
        b.actTime = j / 60.0f;
        b.holdTime = held + b.actTime;
        PlayerModel::computePose(b, st, (k + j) / 60.0f, 1.0f / 60.0f, anim, pose);
        Vector3 sim = hold::ballPoint(b, false);
        maxStep = std::max(maxStep, Vector3Distance(sim, prev));
        prev = sim;
        lastHeld = sim;
        Grip g = grip(st, pose, pose.ball);
        thr.add(g, Vector3Distance(pose.ball, sim), true);
      }
      // released where the hands are at the end of the throw
      CHECK(Vector3Distance(hold::releasePoint(b, false), lastHeld) < 0.001f);
      Vector3 rel = hold::toLocal(b, lastHeld, scale);
      CHECK(rel.y > 1.7f);  // over the head
      std::printf("    lateral %.2f m físico %.2f: pegar %d/%d quadros com as mãos, lançar %d/%d, corpo %.3f/%.3f m, maior passo %.3f m\n", h,
                  bw, pick.framesOn, pick.frames, thr.framesOn, thr.frames, pick.bodyDepth, thr.bodyDepth, maxStep);
      CHECK(pick.frames > 10);
      CHECK_EQ(pick.framesOn, pick.frames);
      CHECK_EQ(thr.framesOn, thr.frames);
      CHECK(pick.bodyDepth < 0.02f);
      CHECK(thr.bodyDepth < 0.012f);
      CHECK(!pick.centreInside);
      CHECK(!thr.centreInside);
      CHECK(pick.drawnVsSim < 0.005f);
      CHECK(thr.drawnVsSim < 0.005f);
      CHECK(maxStep < 0.15f);  // never teleported (the fastest part, the throw, is about 6-8 m/s)
    }
  }
}

TEST_CASE("bola nas mãos: lateral — do peito ao lançamento e de volta, os braços sem um tranco") {
  for (float h : {1.76f, 1.90f, 2.02f}) {
    const FigureStyle st = figure(h, 1.0f, false);
    Body b;
    b.height = h;
    b.holdingBall = true;
    b.holdFrom = hold::kChest;
    b.holdTime = 1.0f;
    AnimState anim;
    Pose pose;
    Jolts jolts;
    Worst w;
    const int from = 60, let = from + static_cast<int>(std::lround(hold::kThrowTime / kDt));
    for (int k = 0; k < let + 40; ++k) {
      if (k == from) b.act = Act::ThrowIn, b.actDur = hold::kThrowTime, b.actTime = 0.0f, b.actDir = Vector2{1.0f, 0.0f}, b.actParam = 0.5f;
      if (k > from && b.act != Act::None) b.actTime += kDt;
      if (k == let) b.holdingBall = false, b.actHit = b.actTime;
      if (k > let + static_cast<int>(hold::kFollow / kDt)) b.act = Act::None;
      b.holdTime += kDt;
      PlayerModel::computePose(b, st, static_cast<float>(k) * kDt, kDt, anim, pose);
      jolts.add(pose, k - from, k > from - 5);
      if (b.holdingBall && k > 30) w.add(grip(st, pose, pose.ball), Vector3Distance(pose.ball, hold::ballPoint(b, false)), true);
    }
    std::printf("    %.2f m: tranco dos cotovelos %.3f m (quadro %d), das mãos %.3f m (quadro %d); mãos na bola %d/%d, corpo %.3f m\n", h, jolts.elbows,
                jolts.elbowsAt, jolts.hands, jolts.handsAt, w.framesOn, w.frames, w.bodyDepth);
    CHECK(jolts.elbows < 0.09f);
    CHECK(jolts.hands < 0.09f);
    CHECK_EQ(w.framesOn, w.frames);
    CHECK(w.bodyDepth < 0.02f);
    CHECK(w.drawnVsSim < 0.005f);
  }
}

TEST_CASE("bola nas mãos: o goleiro lança com a mão ou chuta das mãos — vira para onde joga, leva a bola nas mãos e a chuteira a encontra, sem um tranco") {
  const Match base = makeMatch(31, 0);
  REQUIRE(base.phase() == Phase::Play);
  struct Case {
    const char* name;
    KickType type;
    float speed;  // walking with the ball until he is told to play it (m/s)
  };
  const Case cases[] = {{"parado lança", KickType::ThrowShort, 0.0f},
                        {"andando lança", KickType::ThrowLong, 1.8f},
                        {"parado chuta", KickType::Lofted, 0.0f},
                        {"andando chuta", KickType::Lofted, 1.8f}};
  for (const Case& c : cases)
    for (float h : {1.76f, 1.90f, 2.02f}) {
      Jolts jolts;
      Worst w;
      float off = 0.0f, gap = 0.0f, way = 0.0f, longest = 0.0f;
      for (float to : {0.0f, 1.2f, -1.2f, 2.6f}) {
        Match m = base;
        const int gk = m.keeperOf(0);
        REQUIRE(gk >= 0);
        const float up = static_cast<float>(m.attackDir(0));
        for (int i = 0; i < static_cast<int>(m.players.size()); ++i) {
          m.players[static_cast<size_t>(i)].body.vel = Vector2{0.0f, 0.0f};
          if (i != gk) m.players[static_cast<size_t>(i)].body.pos = Vector2{up * 30.0f, static_cast<float>(i % 11) * 3.0f - 15.0f};
        }
        MatchPlayer& p = m.players[static_cast<size_t>(gk)];
        Body& kb = p.body;
        kb.height = h;
        kb.pos = Vector2{-up * (kHalfLength - 7.0f), 0.0f};
        kb.facing = up > 0.0f ? 0.0f : PI;
        kb.turn = 0.0f;
        kb.act = Act::GkHold;
        kb.actTime = 0.0f, kb.actDur = 0.0f;
        kb.holdingBall = true;
        kb.holdTime = 1.0f;
        kb.holdFrom = hold::kChest;
        m.owner = gk;
        m.ball.pos = hold::ballPoint(kb, true);
        m.ball.vel = m.ball.spin = Vector3{0.0f, 0.0f, 0.0f};
        m.switchTo(gk);
        REQUIRE(m.controlled() == gk);

        const FigureStyle st = figure(h, 1.0f, true);
        const rsftest::BodyPoints pts(st);
        AnimState anim;
        Pose pose;
        const Vector2 dir = fromAngle(kb.facing + to);
        const Vector2 target{kb.pos.x + dir.x * 26.0f, kb.pos.y + dir.y * 26.0f};
        int let = -1;
        float before = 1e9f;
        for (int k = 0; k < 160 && (let < 0 || k < let + 40); ++k) {
          PlayerCommand cmd;
          cmd.move = Vector2{up * c.speed / (p.maxSpeed() * MatchPlayer::kJog), 0.0f};
          if (k >= 60) cmd.move = Vector2{0.0f, 0.0f};
          if (k == 60) cmd.kick = true, cmd.order = KickOrder{c.type, target, 0.6f, -1, -1.0f};
          m.setHumanCommand(cmd);
          const bool held = kb.holdingBall;
          m.step();
          if (held && !kb.holdingBall) {
            let = k;
            off = std::max(off, std::fabs(wrapAngle(angleOf(kb.actDir) - kb.facing)));
            way = std::max(way, std::fabs(wrapAngle(angleOf(Vector2{m.ball.vel.x, m.ball.vel.z}) - angleOf(kb.actDir))));
            longest = std::max(longest, kb.actTime);
          }
          PlayerModel::computePose(kb, st, static_cast<float>(k) * kDt, kDt, anim, pose);
          jolts.add(pose, k - 60, k > 40);
          if (kb.holdingBall && k > 30) {
            const hold::Point pt = hold::path(kb, true, st.heightScale);
            if (pt.inHands) w.add(grip(st, pose, pose.ball), Vector3Distance(pose.ball, m.ball.pos), true, pt.oneHand > 0.0f);
            else w.drawnVsSim = std::max(w.drawnVsSim, Vector3Distance(pose.ball, m.ball.pos));
          }
          // the boot from the ball: the strike is seen in the picture before
          // the step that has the ball go
          if (k == let && kb.act == Act::GkVolley) gap = std::fabs(before) > std::fabs(gap) ? before : gap;
          before = 1e9f;
          if (kb.holdingBall && kb.act == Act::GkVolley) {
            const int foot = anim.strike.plant == 0 ? render::kFootR : render::kFootL;
            for (size_t v = 0; v < pts.size(); ++v)
              if (pts.slot(v) == render::kSlotBoots && pts.bone(v) == foot) before = std::min(before, Vector3Distance(pts.at(pose, v), m.ball.pos) - kBallRadius);
          }
        }
        CHECK(let > 60);
      }
      std::printf("    %s, %.2f m: solta em até %.2f s, no máximo %.2f rad fora da direção; chuteira a %+.3f m da bola no toque; tranco dos cotovelos %.3f m (quadro %d), "
                  "das mãos %.3f m (%d), das pernas %.3f m (%d); mãos na bola %d/%d, corpo %.3f m, desenho x jogo %.3f m\n",
                  c.name, h, longest, off, gap, jolts.elbows, jolts.elbowsAt, jolts.hands, jolts.handsAt, jolts.legs, jolts.legsAt, w.framesOn, w.frames, w.bodyDepth, w.drawnVsSim);
      CHECK(off < 0.25f);
      CHECK(way < 0.35f);
      CHECK(longest < 0.95f);
      CHECK(std::fabs(gap) < 0.04f);
      CHECK(jolts.elbows < 0.09f);
      CHECK(jolts.hands < 0.10f);
      CHECK(jolts.legs < 0.13f);
      CHECK_EQ(w.framesOn, w.frames);
      CHECK(w.bodyDepth < 0.02f);
      CHECK(w.drawnVsSim < 0.005f);
    }
}

// A ball lying still (a goal kick, a corner, a penalty, a free kick, out of the
// net after a goal): he walks up to it, stops with it in front of his feet,
// bends down and lifts it, and only then goes on with it. It stays where it
// lies until his hands have it, and he never dives over it.
TEST_CASE("bola nas mãos: quem busca uma bola parada para diante dela, abaixa e a ergue antes de seguir — tiro de meta, escanteio, pênalti, falta e depois do gol") {
  const Match base = makeMatch(37, -1);
  REQUIRE(base.phase() == Phase::Play);
  enum class From { GoalKick, Spare, Corner, Penalty, FreeKick, Net };
  struct Case {
    const char* name;
    From from;
  };
  const Case cases[] = {{"tiro de meta", From::GoalKick}, {"tiro de meta, bola reserva", From::Spare}, {"escanteio", From::Corner},
                        {"pênalti", From::Penalty},       {"falta", From::FreeKick},                   {"depois do gol", From::Net}};
  for (const Case& c : cases) {
    Match m = base;
    const int gk = m.keeperOf(0);
    const float mine = -static_cast<float>(m.attackDir(0));  // the end team 0 defends
    m.owner = -1;
    int who = -1;
    // (team 1 attacking, spread over that half)
    for (int i = 11; i < 22; ++i)
      if (!m.players[static_cast<size_t>(i)].keeper) m.players[static_cast<size_t>(i)].body.pos = Vector2{mine * (20.0f + 3.0f * static_cast<float>(i % 5)), static_cast<float>(i % 11) * 5.0f - 27.0f};
    switch (c.from) {
      case From::GoalKick:
      case From::Spare: {
        // a shot of theirs wide of the goal: stops behind the line, or goes into the crowd
        const bool own = c.from == From::GoalKick;
        m.ball = BallState{};
        m.ball.pos = own ? Vector3{mine * (kHalfLength - 1.5f), kBallRadius, 7.0f} : Vector3{mine * (kHalfLength - 20.0f), 0.6f, 1.0f};
        m.ball.vel = own ? Vector3{mine * 4.5f, 0.0f, 0.3f} : Vector3{mine * 30.0f, 7.0f, 0.4f};
        m.lastTouch = m.lastKicker = 20, m.lastTeam = 1, m.lastKickType = KickType::Shot;
        for (int i = 0; i < 22; ++i)
          if (i != gk) m.players[static_cast<size_t>(i)].body.pos.x = -mine * std::fabs(m.players[static_cast<size_t>(i)].body.pos.x) * 0.5f;
        who = gk;
        break;
      }
      case From::Corner: MatchAccess::startRestart(m, RestartKind::Corner, 1, Vector2{mine * (kHalfLength - 0.35f), kHalfWidth - 0.35f}); break;
      case From::Penalty: MatchAccess::startRestart(m, RestartKind::Penalty, 1, Vector2{mine * (kHalfLength - 11.0f), 0.0f}); break;
      case From::FreeKick: MatchAccess::startRestart(m, RestartKind::FreeKick, 1, Vector2{mine * (kHalfLength - 24.0f), 6.0f}); break;
      case From::Net:
        MatchAccess::scoreGoal(m, 20);
        who = gk;
        break;
    }
    AnimState anim;
    Pose pose;
    FigureStyle st;
    Jolts jolts;
    Worst w;
    int taken = -1;
    float ahead = 0.0f, aside = 0.0f, speed = 0.0f, slid = 0.0f, walked = 0.0f, low = 9.0f, upAt = 0.0f;
    Vector2 lay{}, stood{};
    for (int k = 0; k < 60 * 30 && (taken < 0 || k < taken + 90); ++k) {
      m.setHumanCommand(PlayerCommand{});
      m.step();
      if (who < 0 && m.phase() == Phase::Restart) who = m.restart.taker;
      if (who < 0) continue;
      const Body& b = m.players[static_cast<size_t>(who)].body;
      if (!st.mesh) st = figure(b.height, 1.0f, m.players[static_cast<size_t>(who)].keeper);
      PlayerModel::computePose(b, st, static_cast<float>(k) * kDt, kDt, anim, pose);
      const float scale = st.heightScale;
      if (taken < 0 && b.holdingBall && b.act != Act::GkDive) {
        taken = k;
        const Vector3 l = hold::toLocal(b, m.ball.pos, scale);
        ahead = l.x, aside = std::fabs(l.z), speed = len(b.vel);
        lay = m.ballGround(), stood = b.pos;
      }
      jolts.add(pose, k - taken, taken >= 0);
      if (taken < 0) continue;
      if (!b.holdingBall || b.act == Act::PlaceBall) continue;
      const hold::Point pt = hold::path(b, st.role == FigureRole::Keeper, scale);
      // on the grass it does not move, and while it is down there neither does he
      if (m.ball.pos.y < 0.2f) slid = std::max(slid, dist(m.ballGround(), lay));
      if (m.ball.pos.y < 0.6f * scale) walked = std::max(walked, dist(b.pos, stood)), upAt = static_cast<float>(k - taken) * kDt;
      const Vector3 neck = Vector3Transform(Vector3Transform(render::restJoint(render::kHead), pose.skin[render::kHead]), pose.model);
      low = std::min(low, neck.y / scale);
      w.add(grip(st, pose, pose.ball), Vector3Distance(pose.ball, m.ball.pos), pt.reach >= 1.0f && anim.ikWeight[0] >= 1.0f && anim.ikWeight[1] >= 1.0f);
    }
    std::printf("    %s: bola %.2f m à frente e %.2f ao lado, a %.2f m/s; desliza %.3f m na grama, ele anda %.2f m até ela passar dos joelhos (%.2f s); pescoço no mínimo a %.2f m; "
                "tranco dos cotovelos %.3f m (quadro %d), das mãos %.3f m (%d), das pernas %.3f m (%d); mãos na bola %d/%d, corpo %.3f m, desenho x jogo %.4f m\n",
                c.name, ahead, aside, speed, slid, walked, upAt, low, jolts.elbows, jolts.elbowsAt, jolts.hands, jolts.handsAt, jolts.legs, jolts.legsAt, w.framesOn, w.frames,
                w.bodyDepth, w.drawnVsSim);
    CHECK(taken > 0);
    CHECK(ahead > 0.28f);
    CHECK(ahead < 0.62f);
    CHECK(aside < 0.16f);
    CHECK(speed < 0.6f);
    CHECK(slid < 0.01f);
    CHECK(walked < 0.12f);
    CHECK(low > 0.62f);
    CHECK(jolts.elbows < 0.09f);
    CHECK(jolts.hands < 0.10f);
    CHECK(jolts.legs < 0.13f);
    CHECK(w.frames > 20);
    CHECK_EQ(w.framesOn, w.frames);
    CHECK(w.bodyDepth < 0.02f);
    CHECK(w.drawnVsSim < 0.005f);
  }
}

TEST_CASE("bola nas mãos: no jogo o goleiro agarra, anda com a bola e a repõe; a física volta no ponto da soltura") {
  Match m = makeMatch(31, 1);
  REQUIRE(m.phase() == Phase::Play);
  int gk = m.keeperOf(0);
  REQUIRE(gk >= 0);
  float end = static_cast<float>(-m.attackDir(0));
  // everybody else far away; a slow ball rolls at the keeper inside his area
  for (int i = 0; i < static_cast<int>(m.players.size()); ++i) {
    if (i == gk) continue;
    m.players[i].body.pos = Vector2{-end * 30.0f, static_cast<float>(i % 11) * 3.0f - 15.0f};
    m.players[i].body.vel = Vector2{0.0f, 0.0f};
  }
  Vector2 at{end * (kHalfLength - 6.0f), 2.0f};
  m.players[gk].body.pos = at;
  m.players[gk].body.vel = Vector2{0.0f, 0.0f};
  m.owner = -1;
  m.lastTouch = 20;
  m.lastTeam = 1;
  // a shot at his waist from 4 m (arrives at about 1 m high, 10 m/s)
  m.ball.pos = Vector3{at.x - end * 4.0f, 1.0f, at.y};
  m.ball.vel = Vector3{end * 10.0f, 1.96f, 0.0f};
  m.ball.spin = Vector3{0.0f, 0.0f, 0.0f};
  m.ball.onGround = false;
  m.switchTo(20);

  const Body& kb = m.players[gk].body;
  FigureStyle st = figure(kb.height, 1.0f, true);
  AnimState anim;
  Pose pose;
  bool caught = false, released = false;
  Vector2 caughtAt{};
  float walked = 0.0f;
  Worst w;
  int heldFrames = 0;
  Vector3 prev = m.ball.pos;
  float maxHeldStep = 0.0f;
  Vector3 relPos{}, relVel{};
  int relStep = -1;
  for (int k = 0; k < 60 * 12 && !released; ++k) {
    bool before = kb.holdingBall;
    m.setHumanCommand(PlayerCommand{});
    m.step();
    PlayerModel::computePose(kb, st, k / 60.0f, 1.0f / 60.0f, anim, pose);
    if (kb.holdingBall) {
      if (!caught) {
        caught = true;
        caughtAt = kb.pos;
        CHECK(m.owner == gk);
        CHECK(Vector3Distance(m.ball.pos, prev) < 0.2f);  // taken where it was
      }
      ++heldFrames;
      // no free physics: the ball is where the hands carry it
      CHECK(Vector3Distance(m.ball.pos, hold::ballPoint(kb, true)) < 1e-4f);
      CHECK(m.owner == gk);
      if (before) maxHeldStep = std::max(maxHeldStep, Vector3Distance(m.ball.pos, prev));
      walked = std::max(walked, dist(kb.pos, caughtAt));
      bool settled = kb.holdTime > hold::gatherTime(kb, true) + 0.1f && (kb.act == Act::GkHold || kb.act == Act::None);
      if (settled) w.add(grip(st, pose, pose.ball), Vector3Distance(pose.ball, m.ball.pos), true);
    } else if (before) {
      released = true;
      relStep = k;
      relPos = m.ball.pos;
      relVel = m.ball.vel;
      // let go from the hands: no jump from the last held position
      CHECK(Vector3Distance(m.ball.pos, prev) < Vector3Length(m.ball.vel) / 60.0f + 0.05f);
      CHECK(m.owner != gk);
    }
    prev = m.ball.pos;
  }
  REQUIRE(caught);
  REQUIRE(released);
  std::printf("    goleiro: %d quadros com a bola, andou %.1f m, mãos na bola %d/%d, corpo %.3f m, desenho x jogo %.3f m, "
              "maior passo segurando %.3f m, soltura a %.1f m/s\n",
              heldFrames, walked, w.framesOn, w.frames, w.bodyDepth, w.drawnVsSim, maxHeldStep, Vector3Length(relVel));
  CHECK(walked > 1.0f);  // he moved with the ball
  CHECK(w.frames > 20);
  CHECK_EQ(w.framesOn, w.frames);
  CHECK(w.bodyDepth < 0.012f);
  CHECK(w.drawnVsSim < 0.01f);
  CHECK(maxHeldStep < 0.2f);
  CHECK(Vector3Length(relVel) > 4.0f);  // thrown or kicked
  // free physics again: the ball flies on its own, away from the keeper
  Vector3 p0 = relPos;
  for (int k = 0; k < 30; ++k) {
    m.setHumanCommand(PlayerCommand{});
    m.step();
  }
  CHECK(Vector3Distance(m.ball.pos, p0) > 1.5f);
  CHECK(!m.players[gk].body.holdingBall);
  (void)relStep;
}

TEST_CASE("bola nas mãos: lateral no jogo — pega na linha, segura na preparação e solta no lançamento") {
  Match m = makeMatch(47, 1);
  REQUIRE(m.phase() == Phase::Play);
  Vector2 spot{6.0f, kHalfWidth};
  MatchAccess::startRestart(m, RestartKind::ThrowIn, 0, spot);
  int tk = -1;
  bool ready = false, thrown = false;
  Vector3 prev = m.ball.pos;
  float maxStep = 0.0f;
  int heldFrames = 0;
  AnimState anim;
  Pose pose;
  Worst w;
  for (int k = 0; k < 60 * 25 && !thrown; ++k) {
    m.setHumanCommand(PlayerCommand{});
    bool wasReady = m.restart.ready;
    m.step();
    if (m.restart.taker >= 0) tk = m.restart.taker;
    if (tk < 0) continue;
    const Body& b = m.players[tk].body;
    FigureStyle st = figure(b.height, 1.0f, false);
    PlayerModel::computePose(b, st, k / 60.0f, 1.0f / 60.0f, anim, pose);
    if (b.holdingBall) {
      if (!ready) {
        ready = true;
        CHECK(Vector3Distance(m.ball.pos, at(spot, kBallRadius)) < 0.02f);  // picked up from the line, no jump
      }
      ++heldFrames;
      CHECK(Vector3Distance(m.ball.pos, hold::ballPoint(b, false)) < 1e-4f);
      if (wasReady) maxStep = std::max(maxStep, Vector3Distance(m.ball.pos, prev));
      hold::Point pt = hold::path(b, false, hold::bodyScale(b.height));
      bool reached = pt.reach >= 1.0f && anim.ikWeight[0] >= 1.0f && anim.ikWeight[1] >= 1.0f;
      w.add(grip(st, pose, pose.ball), Vector3Distance(pose.ball, m.ball.pos), reached);
    } else if (ready) {
      thrown = true;
      CHECK(m.phase() == Phase::Play);
      CHECK(Vector3Distance(m.ball.pos, prev) < Vector3Length(m.ball.vel) / 60.0f + 0.05f);  // from the hands
      CHECK(Vector3Length(m.ball.vel) > 5.0f);
    }
    prev = m.ball.pos;
  }
  REQUIRE(ready);
  REQUIRE(thrown);
  std::printf("    lateral no jogo: %d quadros com a bola, mãos %d/%d, corpo %.3f m, desenho x jogo %.3f m, maior passo %.3f m\n",
              heldFrames, w.framesOn, w.frames, w.bodyDepth, w.drawnVsSim, maxStep);
  CHECK(w.frames > 20);
  CHECK_EQ(w.framesOn, w.frames);
  CHECK(w.bodyDepth < 0.02f);
  CHECK(!w.centreInside);
  CHECK(w.drawnVsSim < 0.005f);
  CHECK(maxStep < 0.15f);
}

TEST_CASE("bola nas mãos: mergulho, levantar e queda com a bola — as duas mãos na bola, sem atravessar o chão") {
  FigureStyle st = figure(1.90f, 1.0f, true);
  for (float side : {1.0f, -1.0f}) {
    Body b;
    b.height = 1.90f;
    b.pos = Vector2{-50.0f, 0.0f};
    b.facing = 0.0f;
    b.act = Act::GkDive;
    b.actDur = 1.1f;
    b.actParam = 0.4f;
    b.actDir = Vector2{0.0f, -side};  // to his left (+1) or right (-1)
    AnimState anim;
    Pose pose;
    Worst w;
    float minY = 1e9f;
    bool caught = false;
    for (int k = 0; k < 60 * 2; ++k) {
      float t = k / 60.0f;
      if (t < 1.1f) {
        b.act = Act::GkDive;
        b.actTime = t;
        if (t >= 0.3f && !caught) {
          caught = true;
          b.holdingBall = true;
          b.holdTime = 0.0f;
          b.holdFrom = Vector3{0.3f, 0.9f, side * 1.1f};
        }
      } else if (t < 1.6f) {
        b.act = Act::GetUp;
        b.actTime = t - 1.1f;
        b.actDur = dive::getUp(b);
      } else {
        b.act = Act::GkHold;
        b.actTime = t - 1.6f;
      }
      if (b.holdingBall) b.holdTime += 1.0f / 60.0f;
      PlayerModel::computePose(b, st, t, 1.0f / 60.0f, anim, pose);
      if (!b.holdingBall) continue;
      REQUIRE(pose.holdsBall);
      minY = std::min(minY, pose.ball.y);
      // the hands close on the ball within a few frames of the catch
      w.add(grip(st, pose, pose.ball), 0.0f, b.holdTime > 0.26f);
    }
    std::printf("    mergulho (lado %+.0f): mãos na bola %d/%d, corpo %.3f m, bola no mínimo a %.3f m do chão\n", side, w.framesOn,
                w.frames, w.bodyDepth, minY);
    CHECK_EQ(w.framesOn, w.frames);
    CHECK(w.bodyDepth < 0.03f);
    CHECK(!w.centreInside);
    CHECK(minY >= kBallRadius - 0.001f);
  }
}

// The dive as the match moves it, to either side, low or high, the ball caught
// early, in full stretch, coming down, or not at all: the arms go out to it
// and bring it in, the legs come under him again, and no joint jumps on the
// way (the elbows used to turn over where the hands passed near the shoulder,
// or where the forearm came to the grass under the ball: up to 0.54 m from one
// picture to the next).
TEST_CASE("bola nas mãos: o goleiro mergulha, agarra ou não, e levanta — sem saltos dos braços nem das pernas") {
  Skills sk{};
  sk.gkDiving = 0.8f, sk.agility = 0.7f;
  for (const float h : {1.80f, 1.95f}) {
    const FigureStyle st = figure(h, 1.0f, true);
    const float scale = hold::bodyScale(h);
    for (const float side : {1.0f, -1.0f}) {
      for (const float up : {0.0f, 0.45f, 0.9f}) {
        for (const float caught : {-1.0f, 0.20f, 0.36f, 0.62f}) {
          Body b;
          b.height = h;
          b.pos = Vector2{-50.0f, 0.0f};
          AnimState anim;
          Pose pose;
          Jolts jolts;
          Worst w, caughtIt;
          for (int k = 0; k < 200; ++k) {
            const bool started = k >= 40;
            if (k == 40) {
              b.act = Act::GkDive, b.actTime = 0.0f, b.actDur = dive::kDuration;
              b.actDir = Vector2{0.0f, -side}, b.actParam = up, b.actSpeed = dive::topSpeed(sk);
            }
            // (Match::movePlayer, Match::updateActions)
            if (b.act == Act::GkDive && b.actTime < dive::kPushOff) {
              Vector2 dv = Vector2Subtract(Vector2Scale(b.actDir, b.actSpeed), b.vel);
              const float most = std::max(20.0f, b.actSpeed / dive::kPushOff) / 60.0f;
              if (Vector2Length(dv) > most) dv = Vector2Scale(Vector2Normalize(dv), most);
              b.vel = Vector2Add(b.vel, dv);
            } else if (started) {
              const float drag = b.act != Act::GkDive ? kLockedDrag : b.actTime < dive::kPushOff + dive::kFlight ? 1.2f : 6.0f;
              b.vel = Vector2Scale(b.vel, 1.0f - drag / 60.0f);
            }
            b.pos = Vector2Add(b.pos, Vector2Scale(b.vel, 1.0f / 60.0f));
            if (b.act == Act::GkDive || b.act == Act::GetUp) {
              b.actTime += 1.0f / 60.0f;
              if (b.actTime >= b.actDur) {
                const bool diving = b.act == Act::GkDive;
                b.act = diving ? Act::GetUp : b.holdingBall ? Act::GkHold : Act::None, b.actTime = 0.0f;
                b.actDur = diving ? dive::getUp(b) : 0.0f;
              }
            }
            if (b.holdingBall) b.holdTime += 1.0f / 60.0f;
            if (!b.holdingBall && caught >= 0.0f && b.act == Act::GkDive && b.actTime >= caught) {
              b.holdingBall = true, b.holdTime = 0.0f;
              b.holdFrom = hold::toLocal(b, dive::hands(b), scale);
            }
            PlayerModel::computePose(b, st, k / 60.0f, 1.0f / 60.0f, anim, pose);
            jolts.add(pose, k - 40, started);
            // (as it comes into the hands it may brush the forearm below it)
            if (b.holdingBall) (b.holdTime < 0.05f ? caughtIt : w).add(grip(st, pose, pose.ball), 0.0f, b.holdTime > 0.26f);
          }
          std::printf("    %.2f m, lado %+.0f, altura %.2f, %s: tranco dos cotovelos %.3f m (quadro %d), das mãos %.3f m (%d), das pernas %.3f m (%d)", h, side, up,
                      caught < 0.0f ? "sem agarrar" : TextFormat("agarra a %.2f s", caught), jolts.elbows, jolts.elbowsAt, jolts.hands, jolts.handsAt, jolts.legs, jolts.legsAt);
          if (caught >= 0.0f) std::printf("; mãos na bola %d/%d, corpo %.3f m ao agarrar, %.3f m depois", w.framesOn, w.frames, caughtIt.bodyDepth, w.bodyDepth);
          std::printf("\n");
          CHECK(jolts.elbows < 0.12f);
          CHECK(jolts.hands < 0.15f);
          CHECK(jolts.legs < 0.12f);
          if (caught >= 0.0f) {
            CHECK_EQ(w.framesOn, w.frames);
            CHECK(caughtIt.bodyDepth < 0.05f);
            CHECK(w.bodyDepth < 0.012f);
          }
        }
      }
    }
  }
}

// Etapa 3 (test_match, seeds 22 and 55): a ball taken at the waist beside the
// keeper used to be pulled across to between his knees in the instant his
// hands needed to reach a low ball (the reach time fell to nothing as the
// ball got near the waist, the point it went to did not), and a ball taken
// level with the hips was moved forward in one step. The path now starts
// exactly where the hands took the ball and moves on from there.
TEST_CASE("bola nas mãos: a bola parte de onde as mãos a tomaram, sem saltos (cintura, lado, quadril, mergulho tardio)") {
  float worstStart = 0.0f, worstStep = 0.0f, worstEdge = 0.0f;
  for (float h : {1.80f, 1.95f}) {
    float scale = hold::bodyScale(h);
    for (float x : {-0.05f, 0.03f, 0.20f, 0.40f}) {
      for (float z : {-0.65f, 0.0f, 0.53f}) {
        if (x < 0.15f && std::fabs(z) < 0.2f) continue;  // (inside the body: never taken there)
        float firstStep[2] = {0.0f, 0.0f};
        int edge = 0;
        for (float y : {0.11f, 0.50f, 0.70f, 0.74f, 0.76f, 1.00f, 1.50f}) {
          Body b;
          b.height = h;
          b.pos = Vector2{-48.0f, 2.0f};
          b.facing = 0.4f;
          b.holdingBall = true;
          b.act = Act::GkHold;
          b.holdFrom = Vector3{x, y, z};
          b.holdTime = 0.0f;
          Vector3 taken = hold::toWorld(b, b.holdFrom, scale);
          Vector3 prev = hold::ballPoint(b, true);
          worstStart = std::max(worstStart, Vector3Distance(prev, taken));
          CHECK(Vector3Distance(prev, taken) < 0.001f);  // where the hands took it
          for (int k = 1; k <= 72; ++k) {
            b.holdTime = k / 60.0f;
            Vector3 at = hold::ballPoint(b, true);
            float step = Vector3Distance(at, prev);
            worstStep = std::max(worstStep, step);
            CHECK(step < 0.13f);  // gathered, never thrown across (7.8 m/s at most)
            if (k == 1 && (y == 0.74f || y == 0.76f)) firstStep[edge++] = step;
            prev = at;
          }
          CHECK(Vector3Distance(hold::toLocal(b, prev, scale), hold::kChest) < 0.01f);  // and at the chest
        }
        // just below and just above the waist the hands do the same thing
        worstEdge = std::max(worstEdge, std::fabs(firstStep[0] - firstStep[1]));
        CHECK(std::fabs(firstStep[0] - firstStep[1]) < 0.03f);  // (it was 0.47 m)
      }
    }
  }
  // a ball caught late in a dive, as the keeper already comes down: it goes
  // down with him from where his hands took it, then up to the chest as he
  // gets up, with no drop at the catch and no jump into the get-up
  float worstDive = 0.0f;
  for (float caught : {0.10f, 0.45f, 0.65f, 0.90f, 1.10f}) {
    for (Vector3 from : {Vector3{0.05f, 1.00f, 0.90f}, Vector3{-0.10f, 0.40f, -1.05f}, Vector3{0.30f, 1.60f, 0.60f}}) {
      Body b;
      b.height = 1.88f;
      b.pos = Vector2{-50.0f, 0.0f};
      b.facing = 0.0f;
      b.act = Act::GkDive;
      b.actDur = dive::kDuration;
      b.actTime = caught;
      b.holdingBall = true;
      b.holdTime = 0.0f;
      b.holdFrom = from;
      float scale = hold::bodyScale(b.height);
      Vector3 prev = hold::ballPoint(b, true);
      CHECK(Vector3Distance(prev, hold::toWorld(b, from, scale)) < 0.001f);
      float step = 0.0f;
      for (int k = 0; k < 150; ++k) {
        b.actTime += 1.0f / 60.0f;
        b.holdTime += 1.0f / 60.0f;
        if (b.act == Act::GkDive && b.actTime >= b.actDur) {  // Match::updateActions
          b.act = Act::GetUp;
          b.actTime = 0.0f;
          b.actDur = dive::getUp(b);
        } else if (b.act == Act::GetUp && b.actTime >= b.actDur) {
          b.act = Act::GkHold;
        }
        Vector3 at = hold::ballPoint(b, true);
        step = std::max(step, Vector3Distance(at, prev));
        CHECK(at.y >= kBallRadius - 0.001f);
        prev = at;
      }
      worstDive = std::max(worstDive, step);
      CHECK(step < 0.09f);
    }
  }
  std::printf("    pegada: início %.4f m do ponto tomado, maior passo %.3f m, cintura (acima x abaixo) %.4f m; mergulho: maior passo %.3f m\n",
              worstStart, worstStep, worstEdge, worstDive);
}
