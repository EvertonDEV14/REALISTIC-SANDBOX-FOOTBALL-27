// Movement off the ball (Etapa 3, bug 1): players, keepers and officials
// watch the ball by turning the head and shoulders; the body turns towards it
// only as far as the speed allows, so nobody runs sideways or backwards at
// speed, and the legs stride the way the body goes instead of opening wide.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "TestFramework.hpp"
#include "leagues/Database.hpp"
#include "match/Match.hpp"
#include "match/TeamSheetBuilder.hpp"
#include "raymath.h"
#include "render/Gait.hpp"
#include "render/PlayerModel.hpp"

using namespace rsf;

namespace {

Database& locoDb() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("locomotion-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  return db;
}

match::MatchConfig locoConfig(uint64_t seed) {
  Database& db = locoDb();
  const Club* h = db.club("bra-flamengo");
  const Club* a = db.club("bra-palmeiras");
  match::MatchConfig cfg;
  cfg.teams[0] = match::makeTeamSheet(db, *h, "home", autoLineup(db.squad(h->id), formationById("4-3-3"), 9));
  cfg.teams[1] = match::makeTeamSheet(db, *a, "away", autoLineup(db.squad(a->id), formationById("4-4-2"), 9));
  cfg.humanTeam = -1;
  cfg.halfMinutes = 3.0f;
  cfg.seed = seed;
  return cfg;
}

// What one kind of body did while moving on its own (no action under way).
struct Tally {
  double moving = 0;    // steps faster than 0.5 m/s
  double sideways = 0;  // ... of them going sideways faster than 2.6 m/s
  double backwards = 0; // ... going backwards faster than 3 m/s
  double turnedFast = 0;// ... faster than 4 m/s with the body turned more than 57 degrees from the way
  float maxSideways = 0;
  double watching = 0, headRight = 0;  // turned away from the ball: head turned towards it
  double sum(double x) const { return 100.0 * x / std::max(1.0, moving); }
};

void count(Tally& t, const match::Body& b, Vector2 ball, bool ballLive) {
  if (b.act != match::Act::None) return;
  float v = std::hypot(b.vel.x, b.vel.y);
  if (v <= 0.5f) return;
  t.moving++;
  float off = std::fabs(match::wrapAngle(std::atan2(b.vel.y, b.vel.x) - b.facing));
  float side = v * std::fabs(std::sin(off)), back = -v * std::cos(off);
  if (side > 2.6f) t.sideways++;
  if (back > 3.0f) t.backwards++;
  if (v > 4.0f && off > 1.0f) t.turnedFast++;
  t.maxSideways = std::max(t.maxSideways, side);
  // the ball well off to one side of the body: the head is turned that way
  float toBall = match::wrapAngle(std::atan2(ball.y - b.pos.y, ball.x - b.pos.x) - b.facing);
  // (the ball in play or to be played: after a goal the players celebrate
  // or take it in, and nobody watches the ball being taken back)
  if (ballLive && std::fabs(toBall) > 0.7f && std::fabs(toBall) < 2.0f && std::hypot(ball.x - b.pos.x, ball.y - b.pos.y) > 3.0f) {
    t.watching++;
    if (b.lookTurn * toBall > 0.0f && std::fabs(b.lookTurn) > 0.35f) t.headRight++;
  }
}

// Forward of the head (bind +Z) in the world, as an angle like Body::facing.
float headYaw(const render::Pose& p) {
  Vector3 a = Vector3Transform(Vector3Transform({0.0f, 1.62f, 0.0f}, p.skin[render::kHead]), p.model);
  Vector3 c = Vector3Transform(Vector3Transform({0.0f, 1.62f, 0.3f}, p.skin[render::kHead]), p.model);
  return std::atan2(c.z - a.z, c.x - a.x);
}
float chestYaw(const render::Pose& p) {
  Vector3 a = Vector3Transform(Vector3Transform({0.0f, 1.35f, 0.0f}, p.skin[render::kSpine]), p.model);
  Vector3 c = Vector3Transform(Vector3Transform({0.0f, 1.35f, 0.3f}, p.skin[render::kSpine]), p.model);
  return std::atan2(c.z - a.z, c.x - a.x);
}

}  // namespace

TEST_CASE("movimentação sem bola: ninguém corre de lado ou de costas em velocidade (jogadores, goleiros, árbitros)") {
  Tally t[4];  // outfield, keepers, referee, assistants
  for (uint64_t seed : {5ull, 23ull}) {
    match::Match m(locoConfig(seed));
    int steps = 0;
    while (m.phase() != match::Phase::FullTime && steps < 60 * 60 * 9) {
      m.step();
      ++steps;
      Vector2 ball = m.ballGround();
      for (int i = 0; i < static_cast<int>(m.players.size()); ++i) {
        const auto& p = m.players[i];
        // the taker of a restart walks to the ball he will play: a keeper
        // fetching a ball for a goal kick looks where he is going, not at the
        // one that went out
        if (!p.active || (m.phase() == match::Phase::Restart && i == m.restart.taker)) continue;
        count(t[p.keeper ? 1 : 0], p.body, ball, m.phase() != match::Phase::GoalPause);
      }
      for (size_t k = 0; k < m.officials.size(); ++k) count(t[k == 0 ? 2 : 3], m.officials[k].body, ball, m.phase() != match::Phase::GoalPause);
    }
  }
  const char* names[] = {"jogadores", "goleiros", "árbitro", "assistentes"};
  for (int k = 0; k < 4; ++k)
    std::printf("    %-11s em movimento %6.0f passos: de lado >2.6 m/s %5.2f%%, de costas >3 m/s %5.2f%%, >4 m/s virado >57° %5.2f%%, "
                "lateral máx %.1f m/s; bola ao lado: cabeça virada para ela %5.1f%% de %.0f\n",
                names[k], t[k].moving, t[k].sum(t[k].sideways), t[k].sum(t[k].backwards), t[k].sum(t[k].turnedFast), t[k].maxSideways,
                100.0 * t[k].headRight / std::max(1.0, t[k].watching), t[k].watching);
  // before (the whole body turned to the ball at any speed): players 35%,
  // 9% and 23%, the referee 48%, 10% and 24%, sideways up to 9 m/s
  CHECK(t[0].moving > 1000.0);
  CHECK(t[0].sum(t[0].sideways) < 5.0);
  CHECK(t[0].sum(t[0].backwards) < 0.3);
  CHECK(t[0].sum(t[0].turnedFast) < 0.3);
  CHECK(t[1].sum(t[1].sideways) < 3.0);
  CHECK(t[1].sum(t[1].backwards) < 0.3);
  CHECK(t[2].sum(t[2].sideways) < 10.0);
  CHECK(t[2].sum(t[2].backwards) < 0.3);
  CHECK(t[2].sum(t[2].turnedFast) < 0.3);
  // the assistants side-step along their line, but not at a sprint
  CHECK(t[3].sum(t[3].backwards) < 0.3);
  CHECK(t[3].maxSideways < 3.2f);
  // the ball off to the side: the head (not the whole body) watches it
  for (int k = 0; k < 4; ++k)
    if (t[k].watching > 200.0) CHECK(t[k].headRight > 0.8 * t[k].watching);
}

TEST_CASE("movimentação sem bola: a cabeça e o peito viram para o lado que o corpo olha") {
  for (float turn : {1.2f, -1.2f, 0.6f}) {
    render::FigureStyle st;
    st.seed = 5;
    match::Body b;
    b.facing = 0.4f;
    b.lookTurn = turn;
    render::AnimState s;
    render::Pose pose;
    for (int f = 0; f < 30; ++f) render::PlayerModel::computePose(b, st, f / 60.0f, 1.0f / 60.0f, s, pose);
    float head = match::wrapAngle(headYaw(pose) - b.facing);
    float chest = match::wrapAngle(chestYaw(pose) - b.facing);
    std::printf("    giro pedido %+.2f rad: cabeça %+.2f rad, peito %+.2f rad\n", turn, head, chest);
    CHECK(std::fabs(head - turn) < 0.3f);
    CHECK(chest * turn > 0.0f);                       // the shoulders go with it
    CHECK(std::fabs(chest) < std::fabs(head));        // the head the most
  }
}

TEST_CASE("movimentação sem bola: correndo virado para a bola as pernas seguem a corrida (sem abrir)") {
  // the body as the engine turns it running at speed with the ball off to
  // the side: a little towards it, the head the rest of the way
  for (float v : {4.0f, 5.5f, 7.5f}) {
    float look = 1.6f;
    match::Body b;
    b.height = 1.8f;
    b.vel = {v, 0.0f};
    b.facing = match::headingFor(look, b.vel, look, false);
    b.lookTurn = std::clamp(match::wrapAngle(look - b.facing), -match::kMaxLookTurn, match::kMaxLookTurn);
    render::gait::State gs;
    double across = 0, n = 0;
    float worst = 0;
    for (int f = 0; f < 300; ++f) {
      b.pos = {b.pos.x + b.vel.x / 60.0f, b.pos.y};
      render::gait::Plan pl = render::gait::update(gs, b, 1.0f, 1.0f / 60.0f, {});
      if (f < 60) continue;
      // how far apart the ankles are across the way it runs
      float w = std::fabs(pl.ankle[0].z - pl.ankle[1].z);
      across += w;
      ++n;
      worst = std::max(worst, w);
    }
    std::printf("    %.1f m/s, corpo a %.2f rad da corrida: pés afastados na transversal média %.2f m, máx %.2f m\n", v, b.facing,
                across / n, worst);
    CHECK(std::fabs(b.facing) < 0.6f);  // not square to the ball at a run
    CHECK(across / n < 0.3);
    CHECK(worst < 0.5f);
  }
}
