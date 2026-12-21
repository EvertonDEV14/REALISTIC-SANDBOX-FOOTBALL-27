// Replays (Etapa 3, items 2.5 and 11): the last seconds of the match are kept
// step by step as they were drawn; a stretch of them shows the goal (or the
// foul) again exactly as it happened, from any moment, slowed down or not,
// without touching the match.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>

#include "TestFramework.hpp"
#include "leagues/Database.hpp"
#include "match/Match.hpp"
#include "match/MatchAccess.hpp"
#include "match/Tactics.hpp"
#include "match/TeamSheetBuilder.hpp"
#include "matchday/MatchSession.hpp"
#include "matchday/Replay.hpp"

using namespace rsf;
using namespace rsf::match;
using matchday::ReplayClip;
using matchday::ReplayRecorder;

namespace {

Database& repDb() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("replay-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  return db;
}

MatchConfig repConfig(uint64_t seed) {
  Database& db = repDb();
  const Club* h = db.club("bra-flamengo");
  const Club* a = db.club("bra-palmeiras");
  MatchConfig cfg;
  cfg.teams[0] = makeTeamSheet(db, *h, "home", autoLineup(db.squad(h->id), formationById("4-3-3"), 9));
  cfg.teams[1] = makeTeamSheet(db, *a, "away", autoLineup(db.squad(a->id), formationById("4-4-2"), 9));
  cfg.humanTeam = -1;
  cfg.halfMinutes = 45.0f;
  cfg.seed = seed;
  return cfg;
}

bool sameBody(const Body& a, const Body& b) {
  return a.pos.x == b.pos.x && a.pos.y == b.pos.y && a.facing == b.facing && a.act == b.act && a.actTime == b.actTime &&
         a.stride == b.stride && a.holdingBall == b.holdingBall;
}

}  // namespace

TEST_CASE("replay: o gravador guarda os últimos segundos, um quadro por passo, e esquece os mais antigos") {
  Match m(repConfig(5));
  ReplayRecorder rec(6.0f);
  CHECK(rec.empty());
  for (int k = 0; k < 60 * 15; ++k) {
    m.step();
    rec.record(m);
  }
  CHECK_EQ(rec.size(), rec.capacity());  // full: the ring has turned
  CHECK(std::fabs(rec.latest() - m.simTime()) < 1e-4f);
  CHECK(std::fabs((rec.latest() - rec.earliest()) - 6.0f) < 0.05f);
  ReplayClip all = rec.clip(rec.earliest(), rec.latest());
  CHECK_EQ(all.frames.size(), rec.size());
  bool rising = true;
  for (size_t k = 1; k < all.frames.size(); ++k) rising = rising && all.frames[k].time > all.frames[k - 1].time;
  CHECK(rising);
  // only the events still within the frames kept
  for (const auto& e : rec.events()) CHECK(e.time >= rec.earliest() - 1e-4f);
  // the newest frame is the match as it is now
  const auto& last = all.frames.back();
  bool same = true;
  for (size_t i = 0; i < m.players.size(); ++i) same = same && sameBody(last.players[i], m.players[i].body);
  CHECK(same);
  CHECK(last.ball.pos.x == m.ball.pos.x && last.ball.pos.z == m.ball.pos.z);
  rec.clear();
  CHECK(rec.empty());
  CHECK(rec.clip(0.0f, 100.0f).empty());
}

TEST_CASE("replay: o trecho mostra exatamente o que aconteceu em cada passo, e entre os passos fica no meio") {
  Match m(repConfig(6));
  ReplayRecorder rec(10.0f);
  for (int k = 0; k < 60 * 4; ++k) {
    m.step();
    rec.record(m);
  }
  // what the match was at three moments, kept aside while it goes on
  std::vector<float> times;
  std::vector<std::array<Body, 22>> bodies;
  std::vector<Vector3> balls;
  for (int k = 0; k < 60 * 6; ++k) {
    m.step();
    rec.record(m);
    if (k == 30 || k == 200 || k == 333) {
      times.push_back(m.simTime());
      std::array<Body, 22> b{};
      for (size_t i = 0; i < 22; ++i) b[i] = m.players[i].body;
      bodies.push_back(b);
      balls.push_back(m.ball.pos);
    }
  }
  ReplayClip clip = rec.clip(times.front() - 1.0f, times.back() + 0.5f);
  REQUIRE(!clip.empty());
  auto frame = std::make_unique<render::SceneFrame>();
  for (size_t s = 0; s < times.size(); ++s) {
    clip.sample(times[s], *frame);
    bool same = true;
    for (size_t i = 0; i < 22; ++i) same = same && sameBody(frame->players[i], bodies[s][i]);
    CHECK(same);
    CHECK(Vector3Distance(frame->ball.pos, balls[s]) < 1e-5f);
    CHECK(Vector3Distance(clip.ballAt(times[s]), balls[s]) < 1e-5f);
  }
  // half way between two steps: between the two positions (nobody jumps)
  float t = times[1] + 0.5f * kDt;
  clip.sample(t, *frame);
  const auto& a = clip.frames;
  auto it = std::find_if(a.begin(), a.end(), [&](const matchday::ReplayFrame& f) { return f.time > t; });
  REQUIRE(it != a.end() && it != a.begin());
  for (size_t i = 0; i < 22; ++i) {
    Vector2 p0 = (it - 1)->players[i].pos, p1 = it->players[i].pos;
    Vector2 q = frame->players[i].pos;
    float lo = std::min(p0.x, p1.x) - 1e-4f, hi = std::max(p0.x, p1.x) + 1e-4f;
    CHECK(q.x >= lo && q.x <= hi);
  }
  // outside the clip: its first and last frames
  clip.sample(clip.start() - 5.0f, *frame);
  CHECK(frame->players[3].pos.x == clip.frames.front().players[3].pos.x);
  clip.sample(clip.end() + 5.0f, *frame);
  CHECK(frame->players[3].pos.x == clip.frames.back().players[3].pos.x);
  // nothing of the player's controls in a replay
  CHECK_EQ(frame->controlled, -1);
  CHECK(!frame->showAim);
}

TEST_CASE("replay: um gol de verdade fica no trecho — o chute do autor antes, a bola atrás da linha no gol") {
  bool found = false;
  for (uint64_t seed = 8; seed <= 24 && !found; ++seed) {
    matchday::MatchSession session(repConfig(seed));
    Match& m = session.match();
    controls::ControlMap map = controls::defaultControls();
    controls::AimInfo aim;
    float goalAt = -1.0f;
    int scorer = -1, end = 0;
    for (int k = 0; k < 60 * 60 * 12 && goalAt < 0.0f; ++k) {
      session.frame(kDt, true, map, aim, false);
      for (const MatchEvent& e : session.frameEvents())
        if (e.type == EventType::Goal && e.value < 0.5f && e.player >= 0) {
          goalAt = m.simTime();
          scorer = e.player;
          end = m.attackDir(e.team);
        }
    }
    if (goalAt < 0.0f) continue;
    // the celebration goes on: the goal is still kept well after it
    for (int k = 0; k < 60 * 2; ++k) session.frame(kDt, true, map, aim, false);
    const ReplayRecorder& rec = session.replay();
    ReplayClip clip = rec.clip(goalAt - 6.0f, goalAt + 1.5f);
    REQUIRE(!clip.empty());
    const matchday::TimedEvent* goal = clip.find(EventType::Goal);
    REQUIRE(goal != nullptr);
    CHECK(std::fabs(goal->time - goalAt) < 1e-4f);
    // the scorer's last strike before it
    const matchday::TimedEvent* kick = clip.findLast(EventType::Kick, scorer, goal->time);
    REQUIRE(kick != nullptr);
    Vector3 atKick = clip.ballAt(kick->time);
    Vector2 feet = clip.playerAt(scorer, kick->time);
    float reach = std::hypot(atKick.x - feet.x, atKick.z - feet.y);
    Vector3 atGoal = clip.ballAt(goal->time);
    std::printf("    semente %llu: gol aos %.1f s; chute %.2f s antes, bola a %.2f m do autor; no gol x = %.2f\n",
                static_cast<unsigned long long>(seed), goalAt, goal->time - kick->time, reach, atGoal.x);
    CHECK(goal->time - kick->time < 4.0f);
    CHECK(reach < 2.2f);                                                  // struck where he stood
    CHECK(atGoal.x * static_cast<float>(end) > kHalfLength - 0.3f);       // over the line (or on it) at that end
    CHECK(std::fabs(atGoal.z) < kGoalHalfWidth + 0.5f);
    found = true;
  }
  CHECK(found);
}
