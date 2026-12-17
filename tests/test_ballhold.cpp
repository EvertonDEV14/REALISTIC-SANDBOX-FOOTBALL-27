// Ball in the hands (Etapa 2.5, item 5): goalkeepers and throw-in takers hold
// the ball between both hands. While it is held the match moves it along
// match/BallHold instead of the free physics, the renderer puts both hands on
// the same point (any height and build) and, when it is let go, the physics
// takes over from the point where the hands released it.
//
// "Through the hands or the body" is measured on the real figure: the CPU
// mesh of the footballer skinned with the computed pose.
#include <algorithm>
#include <cmath>
#include <cstdio>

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
  FigureStyle st;
  st.heightScale = hold::bodyScale(heightM);
  st.build = build;
  st.role = keeper ? FigureRole::Keeper : FigureRole::Outfield;
  return st;
}

// The footballer's mesh at rest: position, skinning (one or two bones) and
// material slot of every vertex.
struct RestMesh {
  std::vector<Vector3> pos;
  std::vector<render::VertexSkin> skin;
  std::vector<int> slot;
};

const RestMesh& restMesh() {
  static RestMesh m;
  if (m.pos.empty()) {
    render::PlayerMeshBuilders b;
    render::buildPlayerMeshes(b, 12, false);
    const std::vector<float>& p = b.base.positions();
    for (size_t v = 0; v < b.base.vertexCount(); ++v) {
      Vector2 t = b.base.vertexUv2(v);
      m.pos.push_back(Vector3{p[v * 3], p[v * 3 + 1], p[v * 3 + 2]});
      m.skin.push_back(render::vertexSkin(b.base, v));
      m.slot.push_back(static_cast<int>(std::lround(t.y)));
    }
  }
  return m;
}

// How the drawn figure holds the ball at `ball` (world).
struct Grip {
  float handGap[2] = {0, 0};  // hand centre to the ball's surface (m), left / right
  float bodyDepth = 0.0f;     // deepest point of the body (not the hands) inside the ball (m, 0 = none)
  bool centreInside = false;  // the ball's centre inside the trunk or the head
};

Grip grip(const Pose& pose, Vector3 ball) {
  Grip g;
  g.handGap[0] = Vector3Distance(pose.handL, ball) - kBallRadius;
  g.handGap[1] = Vector3Distance(pose.handR, ball) - kBallRadius;
  const RestMesh& rm = restMesh();
  for (size_t v = 0; v < rm.pos.size(); ++v) {
    if (rm.slot[v] == render::kSlotGloves) continue;  // the hands themselves
    if (rm.slot[v] == render::kSlotProp || rm.slot[v] == render::kSlotPropCloth || rm.slot[v] == render::kSlotSpare) continue;
    Vector3 w = Vector3Transform(render::skinPoint(pose, rm.pos[v], rm.skin[v]), pose.model);
    g.bodyDepth = std::max(g.bodyDepth, kBallRadius - Vector3Distance(w, ball));
  }
  // the centre inside the trunk (shirt and shorts rings) or the head, in the
  // rest frame of each bone
  Matrix toFigure = MatrixInvert(pose.model);
  auto rest = [&](int bone) {
    return Vector3Transform(Vector3Transform(ball, toFigure), MatrixInvert(pose.skin[static_cast<size_t>(bone)]));
  };
  Vector3 s = rest(render::kSpine);
  if (s.y > 0.93f && s.y < 1.505f && (s.x * s.x) / (0.196f * 0.196f) + (s.z * s.z) / (0.121f * 0.121f) < 1.0f) g.centreInside = true;
  Vector3 p = rest(render::kPelvis);
  if (p.y > 0.80f && p.y < 1.0f && (p.x * p.x) / (0.172f * 0.172f) + (p.z * p.z) / (0.12f * 0.12f) < 1.0f) g.centreInside = true;
  Vector3 h = Vector3Subtract(rest(render::kHead), Vector3{0.0f, 1.66f, 0.012f});
  if ((h.x * h.x) / (0.093f * 0.093f) + (h.y * h.y) / (0.118f * 0.118f) + (h.z * h.z) / (0.104f * 0.104f) < 1.0f) g.centreInside = true;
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
      Grip g = grip(pose, pose.ball);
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
        w.add(grip(pose, pose.ball), Vector3Distance(pose.ball, sim), pt.reach >= 1.0f && anim.ikWeight[0] >= 1.0f);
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
    w.add(grip(pose, pose.ball), Vector3Distance(pose.ball, sim), k > 10);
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
      b.pos = Vector2{10.0f, 34.25f};
      b.facing = -PI / 2;
      b.holdingBall = true;
      b.act = Act::None;
      // ready: the ball on the line, 25 cm in front of him (MatchRules)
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
        pick.add(grip(pose, pose.ball), Vector3Distance(pose.ball, sim), pt.reach >= 1.0f && anim.ikWeight[0] >= 1.0f);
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
        Grip g = grip(pose, pose.ball);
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
      if (settled) w.add(grip(pose, pose.ball), Vector3Distance(pose.ball, m.ball.pos), true);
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
      w.add(grip(pose, pose.ball), Vector3Distance(pose.ball, m.ball.pos), reached);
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
        b.actDur = 0.5f;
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
      w.add(grip(pose, pose.ball), 0.0f, b.holdTime > 0.26f);
    }
    std::printf("    mergulho (lado %+.0f): mãos na bola %d/%d, corpo %.3f m, bola no mínimo a %.3f m do chão\n", side, w.framesOn,
                w.frames, w.bodyDepth, minY);
    CHECK_EQ(w.framesOn, w.frames);
    CHECK(w.bodyDepth < 0.03f);
    CHECK(!w.centreInside);
    CHECK(minY >= kBallRadius - 0.001f);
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
          b.actDur = 0.5f;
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
