// The cinematic presentation (Etapa 3, items 2, 3, 7, 10, 11, 12 and 13):
// the scenes the broadcast cuts to when play stops, run on a real match
// exactly as the match screen runs them (the session's frames, the
// director's update, the replay drawn from the recorder), without a window.
//
//  - a card: the referee and the player, the card, the reaction, the walk
//    away (sent off: followed off the pitch, more dramatic); it cannot be
//    skipped in its first 2.5 s; then the foul again from three cameras,
//    the match held still meanwhile and untouched by it;
//  - a goal: the scorer, his teammates, the fans, the transition, the goal
//    again; the kick-off is set while the transition covers the screen and
//    is taken only after the replay; skipping goes from the celebration to
//    the replay and from the replay to the game, the goal counted once;
//  - a decisive miss holds the restart and is shown with the dramatic look;
//    an ordinary one only with the full presentation;
//  - the preparation of a penalty is always shown before the kick: the
//    defenders contesting it with the referee (item 6.2 of the official
//    Etapa 3: the award, the group, one of them close, the referee walking
//    away), then the taker going to the ball, picking it up, putting it on
//    the spot, squaring up, walking back, the keeper and the two of them
//    waiting (item 6.4); corners and goal kicks often, by the match's seed (a
//    corner: opening on the taker by the flag, the ball picked up and put
//    down in the arc, the steps back, the arm raised, item 6.3); skipping
//    puts the taker at his mark (during the protest too, in one press);
//  - a free kick: a shot at goal always (the player brought down and the
//    referee, the taker, the ball put down, the wall and the keeper; the kick
//    waits for it and the free-kick camera cuts in), the others now and then
//    and short; after a card the player brought down is not shown again;
//  - the end of the half ends everything; the hold on the restart has a
//    limit, so nothing waits for good.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <map>
#include <vector>

#include "TestFramework.hpp"
#include "controls/Bindings.hpp"
#include "controls/HumanController.hpp"
#include "leagues/Database.hpp"
#include "match/BallHold.hpp"
#include "match/Match.hpp"
#include "match/MatchAccess.hpp"
#include "match/Tactics.hpp"
#include "match/TeamSheetBuilder.hpp"
#include "matchday/Cinematics.hpp"
#include "matchday/MatchSession.hpp"
#include "render/MatchCamera.hpp"
#include "render/PlayerModel.hpp"
#include "render/StadiumModel.hpp"
#include "storage/Settings.hpp"

using namespace rsf;
using namespace rsf::match;
using matchday::CinematicDirector;
using matchday::CinematicLevel;
using matchday::CinematicPrefs;
using matchday::CineShot;
using matchday::CineView;
using match::ClockMode;
using matchday::Handback;
using matchday::ReplayLevel;
using matchday::SceneKind;

namespace {

Database& cineDb() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("cinematics-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  return db;
}

MatchConfig cineConfig(uint64_t seed, float halfMinutes = 45.0f, int humanTeam = -1) {
  Database& db = cineDb();
  const Club* h = db.club("bra-flamengo");
  const Club* a = db.club("bra-palmeiras");
  MatchConfig cfg;
  cfg.teams[0] = makeTeamSheet(db, *h, "home", autoLineup(db.squad(h->id), formationById("4-3-3"), 9));
  cfg.teams[1] = makeTeamSheet(db, *a, "away", autoLineup(db.squad(a->id), formationById("4-4-2"), 9));
  cfg.humanTeam = humanTeam;
  cfg.halfMinutes = halfMinutes;
  cfg.seed = seed;
  return cfg;
}

CinematicPrefs prefsOf(CinematicLevel scenes, ReplayLevel replays) {
  CinematicPrefs p;
  p.scenes = scenes;
  p.replays = replays;
  return p;
}

uint32_t directorSeed(uint64_t seed) { return static_cast<uint32_t>(seed * 2654435761ULL) | 1U; }

// A match on screen: the session, the director, the camera and the frame
// drawn, advanced the way the match screen advances them.
struct Rig {
  // (45-minute halves: the clock in real time in play; shorter ones run it faster)
  // (humanTeam: the team the player controls; -1: both teams by the computer)
  explicit Rig(uint64_t seed, CinematicPrefs prefs = CinematicPrefs{}, float halfMinutes = 45.0f, int humanTeam = -1)
      : session(cineConfig(seed, halfMinutes, humanTeam)), map(controls::defaultControls()) {
    cine.setPrefs(prefs);
    cine.setup(render::standVolumes(render::StadiumSpec{}), directorSeed(seed));
  }
  Match& m() { return session.match(); }

  matchday::MatchSession session;
  controls::ControlMap map;
  CinematicDirector cine;
  render::MatchCamera cam;
  render::SceneFrame frame;
  float t = 0.0f;
  std::vector<MatchEvent> events;   // every event of the match (its frames and the ones given by hand)
  std::vector<Handback> handbacks;  // how each scene gave the screen back
};

void tick(Rig& r, float dt = 1.0f / 60.0f) {
  const bool freeze = r.cine.view().freeze;
  r.session.frame(dt, !freeze, r.map, controls::AimInfo{}, false);
  const std::vector<MatchEvent>& ev = r.session.frameEvents();
  r.events.insert(r.events.end(), ev.begin(), ev.end());
  r.cine.onEvents(ev, r.m());
  r.t += dt;
  r.session.fillFrame(r.frame, r.t);
  r.cine.update(r.m(), r.session.replay(), r.frame, r.cam, dt, 16.0f / 9.0f);
  if (r.cine.view().replay) r.cine.fillReplay(r.frame);
  Handback h = r.cine.takeHandback();
  if (h != Handback::None) r.handbacks.push_back(h);
}

// What the rules emitted outside a step (a foul or a goal given by hand):
// the screen gets the match's events with its frames, so they are handed
// over the same way.
void deliver(Rig& r) {
  r.events.insert(r.events.end(), r.m().events.begin(), r.m().events.end());
  r.cine.onEvents(r.m().events, r.m());
}

// The skip key (the screen takes how the scene gave the screen back later
// in the same frame).
bool skipScene(Rig& r) {
  const bool done = r.cine.skip(r.m());
  Handback h = r.cine.takeHandback();
  if (h != Handback::None) r.handbacks.push_back(h);
  return done;
}

// A shot by `team` going out over the goal line wide of the post: a real goal
// kick, the keeper fetching a ball (MatchPrep.cpp).
void missedShot(Match& m, int team, Vector3 from, Vector3 vel) {
  int end = m.attackDir(team);
  int shooter = team * 11 + 9;
  m.ball = BallState{};
  m.ball.pos = Vector3{static_cast<float>(end) * from.x, from.y, from.z};
  m.ball.vel = Vector3{static_cast<float>(end) * vel.x, vel.y, vel.z};
  m.ball.onGround = from.y <= kBallRadius + 0.01f;
  m.owner = -1;
  m.lastTouch = shooter;
  m.lastTeam = team;
  m.lastKicker = shooter;
  m.lastKickType = KickType::Shot;
  m.players[static_cast<size_t>(shooter)].body.pos = Vector2{static_cast<float>(end) * (from.x - 1.0f), from.z - 0.5f};
  for (int i = 0; i < 22; ++i) {
    if (i == shooter || m.players[static_cast<size_t>(i)].keeper) continue;
    Body& b = m.players[static_cast<size_t>(i)].body;
    if (std::fabs(b.pos.x - m.ball.pos.x) < 14.0f && std::fabs(b.pos.y - m.ball.pos.z) < 12.0f)
      b.pos = Vector2{static_cast<float>(end) * 25.0f, b.pos.y};
  }
}

void run(Rig& r, float seconds) {
  for (int k = 0; k < static_cast<int>(std::lround(seconds * 60.0f)); ++k) tick(r);
}

void runToPlay(Rig& r) {
  for (int k = 0; k < 60 * 30 && r.m().phase() != Phase::Play; ++k) tick(r);
}

// The same, the player taking his team's kick-off (a short pass, as if its
// button had been pressed).
void runToPlayHuman(Rig& r) {
  for (int k = 0; k < 60 * 30 && r.m().phase() != Phase::Play; ++k) {
    Match& m = r.m();
    if (m.phase() == Phase::Kickoff && m.restart.ready && m.restart.taker >= 0 && m.restart.taker == m.controlled())
      r.session.human().orderKick(controls::Cmd::Pass, 0.35f);
    tick(r);
  }
}

int countEvents(const Rig& r, EventType type) {
  int n = 0;
  for (const MatchEvent& e : r.events) n += e.type == type ? 1 : 0;
  return n;
}

// An outfield player of `team` near the middle of the pitch.
int midfielder(const Match& m, int team) {
  int best = -1;
  float bd = 1e9f;
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    int i = m.first(team) + k;
    const MatchPlayer& p = m.players[static_cast<size_t>(i)];
    if (!p.active || p.keeper) continue;
    float d = std::fabs(p.body.pos.y) + 0.3f * std::fabs(p.body.pos.x);
    if (d < bd) bd = d, best = i;
  }
  return best;
}

bool anyGesture(const Match& m) {
  for (const MatchPlayer& p : m.players)
    if (p.body.act == Act::Celebrate || p.body.act == Act::React) return true;
  return false;
}

bool onPitch(Vector2 p) { return std::fabs(p.x) < kHalfLength + 0.4f && std::fabs(p.y) < kHalfWidth + 0.4f; }

// Where a point is on the screen of the director's camera (0..1 across and
// down; z: how far in front).
bool onScreen(const Rig& r, Vector3 at) {
  Vector3 p = render::screenPoint(r.cam.camera(), at, 16.0f / 9.0f);
  return p.z > 0.5f && p.x > -0.02f && p.x < 1.02f && p.y > -0.02f && p.y < 1.02f;
}

// A foul on team 0's attacking side, `out` metres from the goal line it
// attacks and `side` metres off the middle: the team-0 player nearest it
// brought down there by the team-1 player nearest it, two of whose
// teammates stand between them and the goal (he is not the last man).
// Severity 0.5: no card. Team 0's free kick (a penalty inside the box).
// `down` false: he goes down only if the contact is too much for him.
// `clash` 1: a red one with the confrontation before the card.
struct FoulGiven {
  int offender = -1, victim = -1;
};
FoulGiven foulAt(Match& m, float out, float side, float severity = 0.5f, bool down = true, int clash = -1) {
  const float end = static_cast<float>(m.attackDir(0));
  const Vector2 at{end * (kHalfLength - out), side};
  auto nearest = [&](int team, int skip) {
    int best = -1;
    float bd = 1e9f;
    for (int k = 0; k < kPlayersPerTeam; ++k) {
      int i = m.first(team) + k;
      const MatchPlayer& p = m.players[static_cast<size_t>(i)];
      if (!p.active || p.keeper || i == skip) continue;
      float d = dist(p.body.pos, at);
      if (d < bd) bd = d, best = i;
    }
    return best;
  };
  FoulGiven f;
  f.victim = nearest(0, -1);
  f.offender = nearest(1, -1);
  if (f.victim < 0 || f.offender < 0) return f;
  Body& vb = m.players[static_cast<size_t>(f.victim)].body;
  vb.pos = at;
  vb.vel = Vector2{0.0f, 0.0f};
  vb.facing = angleOf(Vector2{end, 0.0f});
  Body& ob = m.players[static_cast<size_t>(f.offender)].body;
  ob.pos = Vector2{at.x + end * 0.8f, at.y + 0.5f};
  ob.vel = Vector2{0.0f, 0.0f};
  for (int k = 0, placed = 0; k < kPlayersPerTeam && placed < 2; ++k) {
    int i = m.first(1) + k;
    MatchPlayer& p = m.players[static_cast<size_t>(i)];
    if (!p.active || p.keeper || i == f.offender) continue;
    p.body.pos = Vector2{end * (kHalfLength - out * 0.5f), placed == 0 ? -6.0f : 6.0f};
    p.body.vel = Vector2{0.0f, 0.0f};
    ++placed;
  }
  MatchAccess::foul(m, f.offender, f.victim, severity, down, clash);
  return f;
}

// The shots in the order they were shown (each once while it lasted).
// (add: once a frame, at 60 frames a second)
struct ShotLog {
  std::vector<CineShot> shots;
  std::vector<int> frames;  // how many frames each was on the screen
  void add(CineShot s) {
    if (s == CineShot::None) return;
    if (shots.empty() || shots.back() != s) {
      shots.push_back(s);
      frames.push_back(0);
    }
    ++frames.back();
  }
  int index(CineShot s) const {
    for (size_t k = 0; k < shots.size(); ++k)
      if (shots[k] == s) return static_cast<int>(k);
    return -1;
  }
  bool has(CineShot s) const { return index(s) >= 0; }
  // how long `s` stayed on the screen the first time it was shown (seconds)
  float seconds(CineShot s) const {
    int k = index(s);
    return k < 0 ? 0.0f : static_cast<float>(frames[static_cast<size_t>(k)]) / 60.0f;
  }
  // the shortest of them (seconds)
  float shortest() const {
    int f = 1 << 30;
    for (int n : frames) f = std::min(f, n);
    return frames.empty() ? 0.0f : static_cast<float>(f) / 60.0f;
  }
  // `want` shown in this order (others may come between)
  bool inOrder(std::initializer_list<CineShot> want) const {
    size_t k = 0;
    for (CineShot s : want) {
      while (k < shots.size() && shots[k] != s) ++k;
      if (k == shots.size()) return false;
      ++k;
    }
    return true;
  }
  void print(const char* what) const {
    std::printf("  %s:", what);
    for (size_t k = 0; k < shots.size(); ++k)
      std::printf(" [%s %.2f s]", matchday::cineShotLabel(shots[k]), static_cast<float>(frames[k]) / 60.0f);
    std::printf("\n");
  }
};

}  // namespace

TEST_CASE("cinemáticas: chaves das configurações e quais bolas paradas são apresentadas (a mesma semente, as mesmas escolhas)") {
  CHECK(matchday::cinematicLevelFromKey("off") == CinematicLevel::Off);
  CHECK(matchday::cinematicLevelFromKey("essential") == CinematicLevel::Essential);
  CHECK(matchday::cinematicLevelFromKey("full") == CinematicLevel::Full);
  CHECK(matchday::cinematicLevelFromKey("qualquer") == CinematicLevel::Full);
  CHECK(matchday::replayLevelFromKey("off") == ReplayLevel::Off);
  CHECK(matchday::replayLevelFromKey("goals") == ReplayLevel::Goals);
  CHECK(matchday::replayLevelFromKey("all") == ReplayLevel::GoalsAndFouls);

  // the settings keep them, refuse what they do not know, and an old file
  // without them gets the defaults (no migration needed)
  Settings s;
  CHECK_EQ(s.cinematics, std::string("full"));
  CHECK_EQ(s.replays, std::string("all"));
  s.cinematics = "essential";
  s.replays = "goals";
  Settings back = settingsFromJson(settingsToJson(s), Settings{});
  CHECK_EQ(back.cinematics, std::string("essential"));
  CHECK_EQ(back.replays, std::string("goals"));
  s.cinematics = "cinema";
  s.replays = "sempre";
  s.clamp();
  CHECK_EQ(s.cinematics, std::string("full"));
  CHECK_EQ(s.replays, std::string("all"));
  Json old = settingsToJson(Settings{});
  old["match"].erase("cinematics");
  old["match"].erase("replays");
  Settings fromOld = settingsFromJson(old, Settings{});
  CHECK_EQ(fromOld.cinematics, std::string("full"));
  CHECK_EQ(fromOld.replays, std::string("all"));

  auto rate = [](const CinematicDirector& d, RestartKind kind, float depth, bool shooting = false) {
    int n = 0;
    for (int serial = 1; serial <= 4000; ++serial) n += d.presents(kind, serial, depth, shooting) ? 1 : 0;
    return static_cast<float>(n) / 4000.0f;
  };
  CinematicDirector full;
  full.setup(render::StandVolumes{}, 1234);
  // the penalty always (item 10.3); corners often, goal kicks sometimes,
  // throw-ins now and then (more in the attacking third)
  CHECK(rate(full, RestartKind::Penalty, 1.0f) == 1.0f);
  CHECK(std::fabs(rate(full, RestartKind::Corner, 1.0f) - 0.75f) < 0.04f);
  CHECK(std::fabs(rate(full, RestartKind::GoalKick, -1.0f) - 0.40f) < 0.04f);
  CHECK(std::fabs(rate(full, RestartKind::ThrowIn, 0.0f) - 0.22f) < 0.04f);
  CHECK(std::fabs(rate(full, RestartKind::ThrowIn, 0.7f) - 0.35f) < 0.04f);
  // free kicks: a shot at goal always; the others the more often the nearer
  // the goal they attack
  CHECK(rate(full, RestartKind::FreeKick, 0.7f, true) == 1.0f);
  CHECK(std::fabs(rate(full, RestartKind::FreeKick, 0.5f) - 0.45f) < 0.04f);
  CHECK(std::fabs(rate(full, RestartKind::IndirectFreeKick, 0.0f) - 0.25f) < 0.04f);
  CHECK(std::fabs(rate(full, RestartKind::FreeKick, -0.6f) - 0.12f) < 0.04f);
  CHECK(rate(full, RestartKind::Kickoff, 0.0f) == 0.0f);

  CinematicDirector essential;
  essential.setPrefs(prefsOf(CinematicLevel::Essential, ReplayLevel::GoalsAndFouls));
  essential.setup(render::StandVolumes{}, 1234);
  CHECK(rate(essential, RestartKind::Penalty, 1.0f) == 1.0f);
  CHECK(rate(essential, RestartKind::Corner, 1.0f) == 0.0f);
  CHECK(rate(essential, RestartKind::ThrowIn, 0.7f) == 0.0f);
  CHECK(rate(essential, RestartKind::FreeKick, 0.7f, true) == 0.0f);

  CinematicDirector off;
  off.setPrefs(prefsOf(CinematicLevel::Off, ReplayLevel::Off));
  off.setup(render::StandVolumes{}, 1234);
  CHECK(rate(off, RestartKind::Penalty, 1.0f) == 0.0f);
  CHECK(rate(off, RestartKind::Corner, 1.0f) == 0.0f);
  CHECK(rate(off, RestartKind::FreeKick, 0.7f, true) == 0.0f);

  // the same seed, the same choices; another seed, other choices
  CinematicDirector again, other;
  again.setup(render::StandVolumes{}, 1234);
  other.setup(render::StandVolumes{}, 98765);
  int same = 0, differ = 0;
  for (int serial = 1; serial <= 400; ++serial) {
    same += full.presents(RestartKind::Corner, serial, 1.0f) == again.presents(RestartKind::Corner, serial, 1.0f) ? 1 : 0;
    differ += full.presents(RestartKind::GoalKick, serial, -1.0f) != other.presents(RestartKind::GoalKick, serial, -1.0f) ? 1 : 0;
  }
  CHECK_EQ(same, 400);
  CHECK(differ > 60);
}

TEST_CASE("cinemáticas: cartão amarelo — árbitro e jogador, o cartão, a reação, ele se afastando; o replay da falta congela a partida sem alterá-la") {
  Rig r(11);
  runToPlay(r);
  REQUIRE(r.m().phase() == Phase::Play);
  run(r, 3.0f);
  Match& m = r.m();
  const int off = midfielder(m, 0), vic = midfielder(m, 1);
  REQUIRE(off >= 0);
  REQUIRE(vic >= 0);
  const float foulT = m.simTime();
  MatchAccess::foul(m, off, vic, 0.9f);
  deliver(r);
  REQUIRE(m.stats.cards.size() == static_cast<size_t>(1));
  CHECK_EQ(m.stats.cards.back().kind, 1);
  REQUIRE(m.ceremony().kind == CeremonyKind::Card);

  tick(r);
  REQUIRE(r.cine.scene() == SceneKind::Card);
  CHECK(r.cine.view().camera);
  CHECK(r.cine.view().holdRestart);
  CHECK(r.cine.view().letterbox > 0.99f);
  CHECK(!r.cine.view().skippable);
  CHECK(r.cine.view().lockLeft > 2.0f);

  ShotLog card;
  bool restartTaken = false, dofSeen = false;
  for (int k = 0; k < 60 * 40 && r.cine.scene() == SceneKind::Card; ++k) {
    card.add(r.cine.view().shot);
    restartTaken = restartTaken || m.phase() == Phase::Play;
    dofSeen = dofSeen || r.cine.view().dof.on;
    tick(r);
  }
  card.print("cartão");
  CHECK(card.inOrder({CineShot::CardShown, CineShot::CardReaction, CineShot::CardWalkAway}));
  if (card.has(CineShot::CardTwoShot)) CHECK_EQ(card.index(CineShot::CardTwoShot), 0);
  CHECK(!card.has(CineShot::CardSentOff));
  CHECK(!restartTaken);  // the free kick waits for the card
  CHECK(dofSeen);        // the depth of field on the player (item 2.4)

  // the foul again (item 2.5): the transition, then three cameras
  REQUIRE(r.cine.scene() == SceneKind::FoulReplay);
  ShotLog replay;
  bool frozen = false, stillDuringFreeze = true, framesFromClip = true, foulShown = false, slowShown = false;
  float freezeSim = 0.0f, freezeClock = 0.0f;
  Vector2 freezePos{0.0f, 0.0f};
  Vector3 freezeBall{0.0f, 0.0f, 0.0f};
  float wipeMax = 0.0f;
  // the time of the picture (CineView::pace: the legs of the players go by
  // it) against how far the replay went on from one frame to the next
  float lastT = -1.0f, paceError = 0.0f;
  CineShot lastShot = CineShot::None;
  int heldStill = 0, slowFrames = 0;
  for (int k = 0; k < 60 * 30 && r.cine.scene() == SceneKind::FoulReplay; ++k) {
    const CineView& v = r.cine.view();
    wipeMax = std::max(wipeMax, v.wipe);
    if (v.replay) {
      const float t = r.cine.replayTime();
      if (lastT >= 0.0f && v.shot == lastShot) paceError = std::max(paceError, std::fabs(t - lastT - v.pace / 60.0f));
      if (v.pace == 0.0f) ++heldStill;
      else if (v.pace < 0.9f) ++slowFrames;
      lastT = t;
      lastShot = v.shot;
    } else {
      CHECK_EQ(v.pace, 1.0f);
    }
    if (v.freeze) {
      if (!frozen) {
        frozen = true;
        freezeSim = m.simTime();
        freezeClock = m.clockSeconds();
        freezePos = m.players[static_cast<size_t>(off)].body.pos;
        freezeBall = m.ball.pos;
      }
      stillDuringFreeze = stillDuringFreeze && m.simTime() == freezeSim && m.clockSeconds() == freezeClock &&
                          m.players[static_cast<size_t>(off)].body.pos.x == freezePos.x &&
                          m.players[static_cast<size_t>(off)].body.pos.y == freezePos.y && m.ball.pos.x == freezeBall.x &&
                          m.ball.pos.z == freezeBall.z;
    }
    if (v.replay) {
      replay.add(v.shot);
      const float t = r.cine.replayTime();
      CHECK(t >= r.cine.clip().start() - 1e-3f);
      CHECK(t <= r.cine.clip().end() + 1e-3f);
      Vector2 want = r.cine.clip().playerAt(off, t);
      framesFromClip = framesFromClip && dist(r.frame.players[static_cast<size_t>(off)].pos, want) < 0.05f;
      foulShown = foulShown || std::fabs(t - foulT) < 0.05f;
      slowShown = slowShown || v.replaySpeed < 0.6f;
    }
    tick(r);
  }
  replay.print("replay da falta");
  CHECK(frozen);
  CHECK(stillDuringFreeze);  // the match does not move while its past is shown
  CHECK(framesFromClip);     // the frame drawn is the replay's
  CHECK(foulShown);
  CHECK(slowShown);
  std::printf("    tempo da imagem no replay: %d quadros em câmera lenta, %d parados nas transições, erro %.4f s\n", slowFrames,
              heldStill, paceError);
  CHECK(slowFrames > 30);
  CHECK(heldStill > 5);
  CHECK(paceError < 0.002f);  // the picture moves at the pace it says
  CHECK(wipeMax > 0.99f);
  CHECK(replay.inOrder({CineShot::ReplayBroadcast, CineShot::ReplayReverse, CineShot::ReplayCloseUp}));
  CHECK(!r.cine.active());
  CHECK(!m.presentationHold());
  CHECK(std::find(r.handbacks.begin(), r.handbacks.end(), Handback::Cut) != r.handbacks.end());

  // then the free kick is taken; nothing was given twice
  for (int k = 0; k < 60 * 25 && m.phase() != Phase::Play; ++k) tick(r);
  CHECK(m.phase() == Phase::Play);
  CHECK_EQ(countEvents(r, EventType::Card), 1);
  CHECK_EQ(countEvents(r, EventType::Foul), 1);
  CHECK_EQ(m.stats.cards.size(), static_cast<size_t>(1));
}

TEST_CASE("cinemáticas: o árbitro mostra o cartão de frente — perto do jogador, virado para ele, a face do cartão para ele e para a câmera") {
  // (official Etapa 3, bug 4 of item 9: the referee showing the card could
  // only be seen from the side, the card edge on)
  struct Case {
    uint64_t seed;
    float severity;
  };
  for (const Case cs : {Case{11, 0.9f}, Case{12, 0.9f}, Case{13, 1.3f}}) {
    Rig r(cs.seed);
    runToPlay(r);
    run(r, 3.0f);
    Match& m = r.m();
    const int off = midfielder(m, 0), vic = midfielder(m, 1);
    REQUIRE(off >= 0);
    REQUIRE(vic >= 0);
    MatchAccess::foul(m, off, vic, cs.severity);
    deliver(r);
    REQUIRE(m.ceremony().kind == CeremonyKind::Card);
    const int kind = m.ceremony().cardKind;
    render::FigureStyle st;
    st.role = render::FigureRole::Referee;
    render::AnimState anim;
    render::Pose pose;
    float shownFor = 0.0f, gapAtCard = -1.0f, turnAtCard = 0.0f, turnRaised = 0.0f, maxTurnStep = 0.0f, minPx = 1e9f;
    int raised = 0, inView = 0, faceOn = 0, toPlayer = 0, fromFront = 0;
    tick(r);
    REQUIRE(r.cine.scene() == SceneKind::Card);
    float lastFacing = m.officials[0].body.facing;
    for (int k = 0; k < 60 * 20 && r.cine.scene() == SceneKind::Card; ++k) {
      tick(r);
      const match::Body& ref = r.frame.officials[0];
      render::PlayerModel::computePose(ref, st, r.t, 1.0f / 60.0f, anim, pose);
      const Vector2 P = r.frame.players[static_cast<size_t>(off)].pos;
      const Vector2 u = match::norm(Vector2{P.x - ref.pos.x, P.y - ref.pos.y});
      const Vector2 fr = match::fromAngle(ref.facing);
      const float turn = std::acos(std::clamp(fr.x * u.x + fr.y * u.y, -1.0f, 1.0f));
      // (the match's own referee, step to step: he turns, he does not snap round)
      const float facing = m.officials[0].body.facing;
      maxTurnStep = std::max(maxTurnStep, std::fabs(match::wrapAngle(facing - lastFacing)));
      lastFacing = facing;
      const Ceremony& c = m.ceremony();
      if (gapAtCard < 0.0f && c.kind == CeremonyKind::Card && c.cardAt >= 0.0f) {
        gapAtCard = dist(m.players[static_cast<size_t>(off)].body.pos, m.officials[0].body.pos);
        const Vector2 to = match::norm(Vector2{m.players[static_cast<size_t>(off)].body.pos.x - m.officials[0].body.pos.x,
                                               m.players[static_cast<size_t>(off)].body.pos.y - m.officials[0].body.pos.y});
        const Vector2 f = match::fromAngle(facing);
        turnAtCard = std::acos(std::clamp(f.x * to.x + f.y * to.y, -1.0f, 1.0f));
      }
      if (r.cine.view().shot != CineShot::CardShown) continue;
      shownFor += 1.0f / 60.0f;
      if (pose.propStyle != 2 || pose.card.y < pose.head.y + 0.25f) continue;  // (not up yet)
      ++raised;
      turnRaised = std::max(turnRaised, turn);
      const Camera3D& cam = r.cam.camera();
      if (onScreen(r, pose.card)) ++inView;
      const Vector3 toCam = Vector3Normalize(Vector3Subtract(cam.position, pose.card));
      if (std::fabs(Vector3DotProduct(pose.cardFace, toCam)) > 0.7f) ++faceOn;  // its face, not its edge
      const float fl = std::hypot(pose.cardFace.x, pose.cardFace.z);
      if (fl > 0.5f && std::fabs((pose.cardFace.x * u.x + pose.cardFace.z * u.y) / fl) > 0.8f) ++toPlayer;
      const Vector2 c2{cam.position.x - ref.pos.x, cam.position.z - ref.pos.y};
      const Vector2 cu = match::norm(c2), f = match::fromAngle(ref.facing);
      if (f.x * cu.x + f.y * cu.y > 0.6f) ++fromFront;  // the camera before him, not at his side
      // the card's height on a 1080-line picture
      const float d = Vector3Distance(cam.position, pose.card);
      minPx = std::min(minPx, 2.0f * render::kCardHalf.y / (2.0f * d * std::tan(0.5f * cam.fovy * DEG2RAD)) * 1080.0f);
    }
    std::printf("  semente %llu, cartão %d: o árbitro a %.2f m do jogador, virado %.0f° dele (no máximo %.0f° com o cartão erguido; "
                "o maior giro num passo %.1f°); o cartão na tela %.2f s, erguido %d quadros: na imagem %d, de frente para a câmera %d, "
                "para o jogador %d, a câmera à frente do árbitro %d; menor altura %.0f px\n",
                static_cast<unsigned long long>(cs.seed), kind, gapAtCard, turnAtCard * RAD2DEG, turnRaised * RAD2DEG, maxTurnStep * RAD2DEG,
                shownFor, raised, inView, faceOn, toPlayer, fromFront, minPx);
    CHECK(gapAtCard > 0.0f && gapAtCard < 3.3f);
    CHECK(turnAtCard < 0.35f);
    CHECK(turnRaised < 0.3f);
    CHECK(maxTurnStep < 0.15f);
    CHECK(shownFor >= 1.25f);
    CHECK(raised > 45);
    CHECK(inView >= raised * 95 / 100);
    CHECK(faceOn >= raised * 9 / 10);
    CHECK(toPlayer >= raised * 9 / 10);
    CHECK(fromFront >= raised * 9 / 10);
    CHECK(minPx > 28.0f);
  }
}

TEST_CASE("cinemáticas: o cartão só pode ser pulado depois de 2,5 s; pular leva ao replay da falta e pular de novo devolve o jogo") {
  Rig r(12);
  runToPlay(r);
  run(r, 3.0f);
  Match& m = r.m();
  MatchAccess::foul(m, midfielder(m, 0), midfielder(m, 1), 0.9f);
  deliver(r);
  tick(r);
  REQUIRE(r.cine.scene() == SceneKind::Card);
  while (r.cine.sceneTime() < 1.0f && r.cine.scene() == SceneKind::Card) tick(r);
  CHECK(!skipScene(r));  // the card cannot be skipped yet (item 2.6)
  CHECK(r.cine.scene() == SceneKind::Card);
  CHECK(m.ceremony().kind == CeremonyKind::Card);
  while (r.cine.sceneTime() < CinematicDirector::kCardLock + 0.05f && r.cine.scene() == SceneKind::Card) tick(r);
  REQUIRE(r.cine.scene() == SceneKind::Card);
  CHECK(r.cine.view().skippable);
  CHECK(skipScene(r));
  CHECK(m.ceremony().kind != CeremonyKind::Card);  // the card shown at once, in the match too
  CHECK(!anyGesture(m));                           // nobody left frozen in a gesture
  CHECK(r.cine.scene() == SceneKind::FoulReplay);
  run(r, 1.2f);
  REQUIRE(r.cine.scene() == SceneKind::FoulReplay);
  CHECK(r.cine.view().freeze);
  CHECK(skipScene(r));
  CHECK(!r.cine.active());
  CHECK(!m.presentationHold());
  REQUIRE(!r.handbacks.empty());
  CHECK(r.handbacks.back() == Handback::Cut);
  tick(r);
  CHECK(!r.cine.active());  // no other scene takes its place
  for (int k = 0; k < 60 * 25 && m.phase() != Phase::Play; ++k) tick(r);
  CHECK(m.phase() == Phase::Play);
  CHECK_EQ(countEvents(r, EventType::Card), 1);
  CHECK_EQ(m.stats.cards.size(), static_cast<size_t>(1));
}

TEST_CASE("cinemáticas: expulsão — mais dramática; a câmera o segue saindo de campo") {
  Rig r(13);
  runToPlay(r);
  run(r, 3.0f);
  Match& m = r.m();
  const int off = midfielder(m, 0);
  MatchAccess::foul(m, off, midfielder(m, 1), 1.3f);
  deliver(r);
  REQUIRE(m.stats.cards.size() == static_cast<size_t>(1));
  REQUIRE(m.stats.cards.back().kind == 2);
  tick(r);
  REQUIRE(r.cine.scene() == SceneKind::Card);
  ShotLog card;
  float vignette = 0.0f, followed = 0.0f;
  for (int k = 0; k < 60 * 40 && r.cine.scene() == SceneKind::Card; ++k) {
    card.add(r.cine.view().shot);
    if (r.cine.view().shot == CineShot::CardSentOff) vignette = std::max(vignette, r.cine.view().vignette);
    if (m.ceremony().kind != CeremonyKind::Card) followed += 1.0f / 60.0f;  // the card shown, him still followed
    tick(r);
  }
  card.print("expulsão");
  CHECK(card.inOrder({CineShot::CardShown, CineShot::CardReaction, CineShot::CardSentOff}));
  CHECK(!card.has(CineShot::CardWalkAway));
  CHECK(vignette > 0.59f);
  const MatchPlayer& p = m.players[static_cast<size_t>(off)];
  // followed until off the pitch, or for the seven seconds the shot lasts
  CHECK(followed > 6.5f || !onPitch(p.body.pos));
  CHECK(p.leaving || !onPitch(p.body.pos));  // walking off, never left standing
  CHECK(r.cine.scene() == SceneKind::FoulReplay);
}

// Wherever he is sent off, the camera stays with him until he is off the
// pitch (seven seconds at the most): with the shots of him walking off if he
// has some way to go, on him as he is if the line is a few steps away.
TEST_CASE("cinemáticas: expulsão em qualquer lugar do campo — longe da linha, a tomada dele saindo; junto dela, a câmera fica nele") {
  int with = 0, without = 0, seen = 0, frames = 0;
  float longest = 0.0f, nearest = 1e9f;
  int seed = 0;
  for (const float side : {0.0f, 9.0f, 18.0f, 24.0f, 28.0f, 30.0f, 31.5f, 33.0f})
    for (const float sign : {1.0f, -1.0f}) {
      ++seed;
      Rig r(static_cast<uint64_t>(seed), prefsOf(CinematicLevel::Full, ReplayLevel::Off));
      runToPlay(r);
      run(r, 2.0f + 0.4f * static_cast<float>(seed % 7));
      Match& m = r.m();
      for (int k = 0; k < 60 * 60 && m.phase() != Phase::Play; ++k) tick(r);
      REQUIRE(m.phase() == Phase::Play);
      const FoulGiven f = foulAt(m, 24.0f + 5.0f * static_cast<float>(seed % 5), sign * side, 1.4f);
      REQUIRE(f.offender >= 0);
      deliver(r);
      REQUIRE(m.stats.cards.back().kind == 2);
      tick(r);
      REQUIRE(r.cine.scene() == SceneKind::Card);
      const MatchPlayer& p = m.players[static_cast<size_t>(f.offender)];
      ShotLog card;
      float way = -1.0f, followed = 0.0f;
      for (int k = 0; k < 60 * 40 && r.cine.scene() == SceneKind::Card; ++k) {
        const CineShot shot = r.cine.view().shot;
        card.add(shot);
        if (p.leaving && way < 0.0f) way = dist(p.body.pos, p.exitTo);  // (as he starts to go)
        if (p.leaving) followed += 1.0f / 60.0f;
        if (p.leaving && shot != CineShot::CardShown) {  // (the card held up: the referee)
          const Vector3 at = render::screenPoint(r.cam.camera(), Vector3{p.body.pos.x, 1.2f, p.body.pos.y}, 16.0f / 9.0f);
          ++frames;
          seen += at.z > 0.1f && at.x > 0.0f && at.x < 1.0f && at.y > 0.0f && at.y < 1.0f;
        }
        tick(r);
      }
      const bool own = card.has(CineShot::CardSentOff);
      if (own) nearest = std::min(nearest, way);
      else longest = std::max(longest, way);
      (own ? with : without) += 1;
      std::printf("    a %.1f m da lateral: %.1f m até sair", static_cast<double>(34.0f - side), static_cast<double>(way));
      card.print("");
      CHECK(card.inOrder({CineShot::CardShown, CineShot::CardReaction}));
      CHECK(!card.has(CineShot::CardWalkAway));
      CHECK(followed > 6.5f || !onPitch(p.body.pos));
    }
  std::printf("  %d expulsões com a tomada da saída (a mais perto, com %.1f m a andar), %d sem (a mais longe, %.1f m); da reação em diante, ele na tela em %.1f%% dos quadros\n", with,
              static_cast<double>(nearest), without, static_cast<double>(longest), 100.0 * seen / std::max(1, frames));
  CHECK(with >= 8);
  CHECK(without >= 2);
  CHECK(longest < 6.0f);
  CHECK_EQ(seen, frames);
}

TEST_CASE("cinemáticas: gol — o artilheiro, os companheiros, a torcida, a transição e o replay; o reinício só depois") {
  Rig r(21);
  runToPlay(r);
  run(r, 4.0f);
  Match& m = r.m();
  const int scorer = midfielder(m, 0);
  MatchAccess::scoreGoal(m, scorer);
  deliver(r);
  REQUIRE(m.phase() == Phase::GoalPause);
  REQUIRE(m.ceremony().kind == CeremonyKind::Goal);
  tick(r);
  REQUIRE(r.cine.scene() == SceneKind::Goal);
  CHECK(r.cine.view().skippable);  // a goal's scenes can be skipped at once

  ShotLog goal;
  bool leftPause = false, crowdDof = false;
  float longest = 0.0f;
  for (int k = 0; k < 60 * 30 && r.cine.scene() == SceneKind::Goal; ++k) {
    goal.add(r.cine.view().shot);
    leftPause = leftPause || m.phase() != Phase::GoalPause;
    longest = std::max(longest, m.phaseTime());
    if (r.cine.view().shot == CineShot::GoalCrowd) crowdDof = crowdDof || r.cine.view().dof.on;
    tick(r);
  }
  goal.print("gol");
  REQUIRE(!goal.shots.empty());
  CHECK(goal.shots.front() == CineShot::GoalScorer);  // the scorer first (item 3)
  CHECK(goal.inOrder({CineShot::GoalScorer, CineShot::GoalTeammates, CineShot::GoalCrowd}));
  CHECK(crowdDof);
  CHECK(!leftPause);       // no kick-off while the celebration is on screen...
  CHECK(longest > 8.7f);   // ... even past the pause's own length (the hold)

  // the replay (item 11): the transition, the kick-off set behind it, the cameras
  REQUIRE(r.cine.scene() == SceneKind::GoalReplay);
  ShotLog replay;
  bool kickoffUnderCover = false, kickoffSeen = false, playDuring = false, stillDuringFreeze = true;
  float freezeSim = -1.0f;
  Phase before = m.phase();
  for (int k = 0; k < 60 * 40 && r.cine.scene() == SceneKind::GoalReplay; ++k) {
    tick(r);
    const CineView& v = r.cine.view();
    if (before == Phase::GoalPause && m.phase() == Phase::Kickoff) {
      kickoffSeen = true;
      kickoffUnderCover = v.wipe > 0.99f;  // the players moved to their places while the screen was covered
    }
    before = m.phase();
    playDuring = playDuring || m.phase() == Phase::Play;
    if (v.freeze) {
      if (freezeSim < 0.0f) freezeSim = m.simTime();
      stillDuringFreeze = stillDuringFreeze && m.simTime() == freezeSim;
    }
    if (v.replay) replay.add(v.shot);
  }
  replay.print("replay do gol");
  CHECK(kickoffSeen);
  CHECK(kickoffUnderCover);
  CHECK(!playDuring);  // the kick-off is taken only after the replay
  CHECK(stillDuringFreeze);
  REQUIRE(replay.shots.size() >= 3);
  CHECK(replay.shots[0] == CineShot::ReplayBroadcast);
  CHECK(replay.shots[1] == CineShot::ReplayBehindGoal || replay.shots[1] == CineShot::ReplayCloseUp);
  CHECK(replay.shots[2] == CineShot::ReplayCinematic);  // the first goal of the match (odd): the cinematic camera
  CHECK(!r.cine.active());
  CHECK(!m.presentationHold());
  CHECK(std::find(r.handbacks.begin(), r.handbacks.end(), Handback::Cut) != r.handbacks.end());

  for (int k = 0; k < 60 * 15 && m.phase() != Phase::Play; ++k) tick(r);
  CHECK(m.phase() == Phase::Play);
  CHECK_EQ(m.teams[0].score, 1);
  CHECK_EQ(m.teams[1].score, 0);
  CHECK_EQ(countEvents(r, EventType::Goal), 1);
  CHECK_EQ(m.stats.goals.size(), static_cast<size_t>(1));
}

TEST_CASE("cinemáticas: gol do jogador — a câmera vai atrás do autor do gol, que ele leva aonde quer; no botão ele comemora, depois companheiros, torcida e replay") {
  Rig r(23, CinematicPrefs{}, 45.0f, 0);  // team 0 is the player's
  r.m().setControlledCelebration(true);   // as the match screen does with the scenes on
  runToPlayHuman(r);
  run(r, 4.0f);
  Match& m = r.m();
  REQUIRE(m.phase() == Phase::Play);
  const int scorer = midfielder(m, 0);
  MatchAccess::scoreGoal(m, scorer);
  deliver(r);
  REQUIRE(m.ceremony().kind == CeremonyKind::Goal);
  REQUIRE(m.ceremony().human);
  tick(r);
  REQUIRE(r.cine.scene() == SceneKind::Goal);
  CHECK(r.cine.view().shot == CineShot::GoalRun);
  CHECK_EQ(m.controlled(), scorer);
  CHECK(!r.cine.view().control);  // the moment it sinks in: nobody moves him yet

  // his: the scene lets the input through, up away from the main camera (as
  // in play); the camera after him, keeping him in the picture, its direction
  // steady, held by hand (it wanders a little while he stands still)
  bool control = false, framed = true, yawSteady = true;
  float wander = 0.0f, wanderMax = 0.0f;
  Vector3 still{};
  int stillFrames = 0;
  for (int k = 0; k < 60 * 4; ++k) {
    tick(r);
    const CineView& v = r.cine.view();
    if (!v.control) continue;
    control = true;
    CHECK(std::fabs(v.controlYaw + 0.5f * PI) < 1e-4f);
    const Body& b = m.players[static_cast<size_t>(scorer)].body;
    framed = framed && onScreen(r, Vector3{b.pos.x, 1.2f, b.pos.y});
    const float yaw = r.cam.yaw();
    yawSteady = yawSteady && std::fabs(match::wrapAngle(yaw + 0.5f * PI)) < 30.0f * DEG2RAD;
    // (once he has stood still a second: the camera has caught up with him)
    if (std::hypot(b.vel.x, b.vel.y) < 0.05f) {
      const Vector3 p = r.cam.camera().position;
      if (++stillFrames == 60) still = p;
      if (stillFrames > 60) wander = std::max(wander, Vector3Distance(p, still));
    } else {
      stillFrames = 0;
    }
    wanderMax = std::max(wanderMax, wander);
  }
  std::printf("  corrida do autor do gol: controle %s; enquadrado %s; direção firme %s; tremor da câmera com ele parado %.3f m\n",
              control ? "sim" : "não", framed ? "sim" : "não", yawSteady ? "sim" : "não", wanderMax);
  CHECK(control);
  CHECK(framed);
  CHECK(yawSteady);
  CHECK(stillFrames > 90);
  CHECK(wanderMax > 0.01f);  // a subtle shake...
  CHECK(wanderMax < 0.2f);   // ...not a wobble
  CHECK(r.cine.view().shot == CineShot::GoalRun);
  CHECK(m.phase() == Phase::GoalPause);

  // the key: he celebrates where he is, the scene goes on to his teammates,
  // the fans and the replay; the kick-off waits for all of it
  r.session.human().celebrate();
  tick(r);
  CHECK(m.ceremony().arrived >= 0.0f);
  CHECK(!m.celebrationControl());
  ShotLog goal;
  bool leftPause = false, controlAfter = false, celebrated = false;
  for (int k = 0; k < 60 * 30 && r.cine.scene() == SceneKind::Goal; ++k) {
    goal.add(r.cine.view().shot);
    leftPause = leftPause || m.phase() != Phase::GoalPause;
    controlAfter = controlAfter || r.cine.view().control;
    celebrated = celebrated || m.players[static_cast<size_t>(scorer)].body.act == Act::Celebrate;
    tick(r);
  }
  goal.print("gol do jogador");
  CHECK(celebrated);
  CHECK(!controlAfter);
  CHECK(!leftPause);
  CHECK(goal.inOrder({CineShot::GoalRun, CineShot::GoalTeammates, CineShot::GoalCrowd}));
  CHECK(r.cine.scene() == SceneKind::GoalReplay);
  for (int k = 0; k < 60 * 60 && m.phase() != Phase::Play; ++k) tick(r);
  CHECK(m.phase() == Phase::Play);
  CHECK_EQ(m.teams[0].score, 1);
  CHECK_EQ(countEvents(r, EventType::Goal), 1);
}

TEST_CASE("cinemáticas: gol do jogador sem o botão — a comemoração começa sozinha e a cena segue") {
  Rig r(24, CinematicPrefs{}, 45.0f, 0);
  r.m().setControlledCelebration(true);
  runToPlayHuman(r);
  run(r, 4.0f);
  Match& m = r.m();
  REQUIRE(m.phase() == Phase::Play);
  const int scorer = midfielder(m, 0);
  MatchAccess::scoreGoal(m, scorer);
  deliver(r);
  REQUIRE(m.ceremony().human);
  ShotLog goal;
  float began = -1.0f;
  for (int k = 0; k < 60 * 40 && (r.cine.scene() == SceneKind::Goal || r.cine.scene() == SceneKind::None); ++k) {
    tick(r);
    goal.add(r.cine.view().shot);
    if (began < 0.0f && m.ceremony().kind == CeremonyKind::Goal && m.ceremony().arrived >= 0.0f) began = m.ceremony().time;
  }
  goal.print("gol do jogador, sem o botão");
  std::printf("  a comemoração começou sozinha aos %.2f s\n", began);
  CHECK(began > 7.0f);
  CHECK(began < 8.5f);
  CHECK(goal.inOrder({CineShot::GoalRun, CineShot::GoalTeammates, CineShot::GoalCrowd}));
  CHECK(r.cine.scene() == SceneKind::GoalReplay);
}

TEST_CASE("cinemáticas: pular a comemoração vai ao replay; pular o replay volta ao jogo (o gol conta uma vez, ninguém parado)") {
  Rig r(22);
  runToPlay(r);
  run(r, 4.0f);
  Match& m = r.m();
  MatchAccess::scoreGoal(m, midfielder(m, 0));
  deliver(r);
  run(r, 1.0f);
  REQUIRE(r.cine.scene() == SceneKind::Goal);
  CHECK(skipScene(r));
  CHECK(r.cine.scene() == SceneKind::GoalReplay);
  run(r, 1.4f);  // the transition up, the kick-off set behind it
  REQUIRE(r.cine.scene() == SceneKind::GoalReplay);
  CHECK(m.phase() == Phase::Kickoff);
  CHECK(r.cine.view().freeze);
  CHECK(skipScene(r));
  CHECK(!r.cine.active());
  CHECK(!m.presentationHold());
  REQUIRE(!r.handbacks.empty());
  CHECK(r.handbacks.back() == Handback::Cut);
  CHECK(m.ceremony().kind == CeremonyKind::None);
  for (int k = 0; k < 60 * 15 && m.phase() != Phase::Play; ++k) tick(r);
  CHECK(m.phase() == Phase::Play);
  CHECK(!anyGesture(m));
  CHECK_EQ(countEvents(r, EventType::Goal), 1);
  CHECK_EQ(m.teams[0].score, 1);

  // skipped in the transition, before the kick-off was set: it is set at once
  Rig q(23);
  runToPlay(q);
  run(q, 4.0f);
  MatchAccess::scoreGoal(q.m(), midfielder(q.m(), 0));
  deliver(q);
  run(q, 0.5f);
  REQUIRE(q.cine.scene() == SceneKind::Goal);
  CHECK(skipScene(q));
  tick(q);
  REQUIRE(q.cine.scene() == SceneKind::GoalReplay);
  CHECK(q.m().phase() == Phase::GoalPause);
  CHECK(skipScene(q));
  CHECK(!q.cine.active());
  for (int k = 0; k < 60 * 15 && q.m().phase() != Phase::Play; ++k) tick(q);
  CHECK(q.m().phase() == Phase::Play);
  CHECK_EQ(countEvents(q, EventType::Goal), 1);
}

// A goal from a real strike `out` metres out by `striker`; its replay
// watched: per angle, the frames with its subject on screen (a little room at
// the edges for the camera catching up with a hard shot): the wide angles the
// ball all the way into the net, the close ones the striker (within 10 m of
// the camera) and the ball while it is at his feet. False when the shot did
// not go in.
struct AngleLog {
  std::vector<CineShot> shots;
  std::vector<int> frames, inView;
  std::vector<int> keeperFrames, keeperInView;  // from the strike to the net
};
bool replayOfStrike(Rig& r, int striker, float out, AngleLog& log) {
  Match& m = r.m();
  bool struck = false;
  for (int k = 0; k < 60 * 6 && m.phase() == Phase::Play; ++k) {
    if (!struck) struck = MatchAccess::strikeToScore(m, striker, out);
    tick(r);
  }
  if (!struck || m.phase() != Phase::GoalPause || m.stats.goals.empty() || m.stats.goals.back().scorer != striker) return false;
  for (int k = 0; k < 60 && r.cine.scene() != SceneKind::Goal; ++k) tick(r);
  if (r.cine.scene() != SceneKind::Goal) return false;
  skipScene(r);  // straight to the replay
  for (int k = 0; k < 60 * 3 && r.cine.replaySegment() < 0; ++k) tick(r);
  if (r.cine.scene() != SceneKind::GoalReplay) return false;
  auto onScreen = [&](Vector3 at) {
    Vector3 p = render::screenPoint(r.cam.camera(), at, 16.0f / 9.0f);
    return p.z > 0.5f && p.x > -0.05f && p.x < 1.05f && p.y > -0.05f && p.y < 1.05f;
  };
  for (int k = 0; k < 60 * 40 && r.cine.scene() == SceneKind::GoalReplay; ++k) {
    tick(r);
    const int seg = r.cine.replaySegment();
    if (seg < 0 || !r.cine.view().replay) continue;
    const size_t i = static_cast<size_t>(seg);
    if (log.shots.size() <= i) {
      log.shots.resize(i + 1, CineShot::None);
      log.frames.resize(i + 1, 0);
      log.inView.resize(i + 1, 0);
      log.keeperFrames.resize(i + 1, 0);
      log.keeperInView.resize(i + 1, 0);
    }
    const CineShot shot = r.cine.view().shot;
    log.shots[i] = shot;
    const Vector3 ball = r.frame.ball.pos;
    const Vector2 who = r.frame.players[static_cast<size_t>(striker)].pos;
    const bool close = shot == CineShot::ReplayCloseUp || shot == CineShot::ReplayCinematic;
    // (the set-up put him at the strike spot a moment before the strike: the
    // close angles are judged from there on, the way a real striker is there)
    const float fe = static_cast<float>(m.attackDir(m.teamOf(striker)));
    if (close && match::dist(who, Vector2{fe * (kHalfLength - out), -5.0f}) > 4.0f) continue;
    const Vector3 cp = r.cam.camera().position;
    const float camDist = match::dist(Vector2{cp.x, cp.z}, who);
    // the moment shown: before the strike, its flight, in the net
    const float t = r.cine.replayTime();
    const matchday::TimedEvent* kick = r.cine.clip().findLast(EventType::Kick, striker);
    const matchday::TimedEvent* scored = r.cine.clip().findLast(EventType::Goal);  // (this strike's: an earlier goal may be in the clip)
    const float kickT = kick != nullptr ? kick->time : -1e9f, goalT = scored != nullptr ? scored->time : 1e9f;
    // Every angle keeps the ball in the picture (official Etapa 3, bug 3 of
    // item 9: no camera stays on what is near it while the ball goes away);
    // a close one is close on the striker as he strikes it, not far off
    bool ok = onScreen(ball);
    if (close && t < kickT + 0.05f) ok = ok && onScreen(Vector3{who.x, 1.0f, who.y}) && camDist < 10.0f;
    // and the keeper beaten, from the strike to the net
    int keeper = -1;
    for (int q = 0; q < 22; ++q)
      if (m.players[static_cast<size_t>(q)].keeper && m.teamOf(q) != m.teamOf(striker)) keeper = q;
    if (keeper >= 0 && t > kickT + 0.05f && t < goalT) {
      const Vector2 g = r.frame.players[static_cast<size_t>(keeper)].pos;
      ++log.keeperFrames[i];
      if (onScreen(Vector3{g.x, 1.0f, g.y})) ++log.keeperInView[i];
    }
    if (close && std::getenv("RSF_DEBUG_REPLAY") != nullptr && log.frames[i] % 40 == 0)
      std::printf("    perto: ângulo %d quadro %d câmera a %.1f m do jogador (%.1f %.1f), câmera (%.1f %.1f %.1f)\n", seg, log.frames[i],
                  camDist, who.x, who.y, cp.x, cp.y, cp.z);
    ++log.frames[i];
    if (ok) ++log.inView[i];
    else if (std::getenv("RSF_DEBUG_REPLAY") != nullptr)
      std::printf("    fora: ângulo %d quadro %d bola (%.1f %.1f %.1f) jogador (%.1f %.1f) cam (%.1f %.1f %.1f)->(%.1f %.1f %.1f)\n", seg,
                  log.frames[i], ball.x, ball.y, ball.z, who.x, who.y, r.cam.camera().position.x, r.cam.camera().position.y,
                  r.cam.camera().position.z, r.cam.camera().target.x, r.cam.camera().target.y, r.cam.camera().target.z);
  }
  return true;
}

TEST_CASE("cinemáticas: o replay de um gol de chute mostra a bola em todos os ângulos (o chute, o voo, a rede) e o goleiro batido") {
  int checked = 0;
  bool seen[16] = {};
  for (uint64_t seed : {31u, 32u, 33u}) {
    Rig r(seed);
    runToPlay(r);
    run(r, 3.0f);
    const int striker = r.m().first(0) + kPlayersPerTeam - 1;
    // the first goal from 15 m (the close-up and the cinematic camera), the
    // second from 21 m (behind the goal and the side camera)
    for (float out : {15.0f, 21.0f}) {
      AngleLog log;
      if (!replayOfStrike(r, striker, out, log)) {
        std::printf("  semente %llu, %.0f m: o chute não entrou (fase %d)\n", static_cast<unsigned long long>(seed), out,
                    static_cast<int>(r.m().phase()));
        break;
      }
      CHECK(log.shots.size() >= 3);
      for (size_t i = 0; i < log.shots.size(); ++i) {
        if (log.frames[i] == 0) continue;
        seen[static_cast<int>(log.shots[i]) & 15] = true;
        float share = static_cast<float>(log.inView[i]) / static_cast<float>(log.frames[i]);
        float keeperShare =
            log.keeperFrames[i] > 0 ? static_cast<float>(log.keeperInView[i]) / static_cast<float>(log.keeperFrames[i]) : 1.0f;
        std::printf("  semente %llu, %.0f m, ângulo %d (%s): a bola (e o batedor no chute) na imagem em %.0f%% de %d quadros; "
                    "o goleiro em %.0f%% de %d\n",
                    static_cast<unsigned long long>(seed), out, static_cast<int>(i), matchday::cineShotKey(log.shots[i]),
                    100.0f * share, log.frames[i], 100.0f * keeperShare, log.keeperFrames[i]);
        CHECK(share > 0.95f);
        CHECK(keeperShare > 0.9f);
      }
      ++checked;
      runToPlay(r);  // the kick-off after the replay
      run(r, 2.0f);
    }
  }
  CHECK(checked >= 4);  // the strikes score (the keeper caught at his near post)
  for (CineShot s : {CineShot::ReplayBroadcast, CineShot::ReplayBehindGoal, CineShot::ReplaySide, CineShot::ReplayCloseUp,
                     CineShot::ReplayCinematic})
    CHECK(seen[static_cast<int>(s) & 15]);  // every angle of a goal replay was watched
}

TEST_CASE("cinemáticas: o replay de um gol de pênalti segue a bola até a rede com o goleiro na imagem (não fica só no batedor)") {
  // (official Etapa 3, bug 3 of item 9: the close camera stayed on the taker
  // while the ball and the keeper's dive went out of the picture)
  int watched = 0;
  for (uint64_t seed = 51; seed < 63 && watched < 2; ++seed) {
    Rig r(seed);
    runToPlay(r);
    run(r, 3.0f);
    Match& m = r.m();
    MatchAccess::startRestart(m, RestartKind::Penalty, 0, Vector2{static_cast<float>(m.attackDir(0)) * (kHalfLength - 11.0f), 0.0f});
    REQUIRE(m.phase() == Phase::Restart);
    for (int k = 0; k < 60 * 40 && m.phase() != Phase::GoalPause && r.cine.scene() != SceneKind::Goal; ++k) {
      if (r.cine.scene() == SceneKind::PenaltyPrep) skipScene(r);
      tick(r);
      if (m.phase() == Phase::Play && m.ball.inGoal == 0 && m.owner >= 0) break;  // saved or missed: play on
    }
    if (m.stats.goals.empty() || !m.stats.goals.back().penalty) continue;
    const int taker = m.stats.goals.back().scorer;
    for (int k = 0; k < 60 && r.cine.scene() != SceneKind::Goal; ++k) tick(r);
    REQUIRE(r.cine.scene() == SceneKind::Goal);
    skipScene(r);  // straight to the replay
    for (int k = 0; k < 60 * 3 && r.cine.replaySegment() < 0; ++k) tick(r);
    REQUIRE(r.cine.scene() == SceneKind::GoalReplay);
    int keeper = -1;
    for (int q = 0; q < 22; ++q)
      if (m.players[static_cast<size_t>(q)].keeper && m.teamOf(q) == 1) keeper = q;
    REQUIRE(keeper >= 0);
    int frames = 0, ball = 0, keeperFrames = 0, keeperIn = 0, takerFrames = 0, takerIn = 0;
    bool close = false;
    for (int k = 0; k < 60 * 40 && r.cine.scene() == SceneKind::GoalReplay; ++k) {
      tick(r);
      if (r.cine.replaySegment() < 0 || !r.cine.view().replay || r.cine.view().shot != CineShot::ReplayCloseUp) continue;
      close = true;
      const float t = r.cine.replayTime();
      const matchday::TimedEvent* kick = r.cine.clip().findLast(EventType::Kick, taker);
      const matchday::TimedEvent* scored = r.cine.clip().findLast(EventType::Goal);
      const float kickT = kick != nullptr ? kick->time : -1e9f, goalT = scored != nullptr ? scored->time : 1e9f;
      ++frames;
      if (onScreen(r, r.frame.ball.pos)) ++ball;
      const Vector2 g = r.frame.players[static_cast<size_t>(keeper)].pos;
      const Vector2 w = r.frame.players[static_cast<size_t>(taker)].pos;
      if (t > kickT + 0.05f && t < goalT) {
        ++keeperFrames;
        if (onScreen(r, Vector3{g.x, 1.0f, g.y})) ++keeperIn;
      }
      if (t < kickT) {
        ++takerFrames;
        const Vector3 cp = r.cam.camera().position;
        if (onScreen(r, Vector3{w.x, 1.0f, w.y}) && match::dist(Vector2{cp.x, cp.z}, w) < 10.0f) ++takerIn;
      }
    }
    std::printf("  semente %llu, pênalti: close %s; a bola na imagem em %d de %d quadros; o goleiro em %d de %d (do chute à rede); "
                "o batedor de perto em %d de %d (antes do chute)\n",
                static_cast<unsigned long long>(seed), close ? "sim" : "não", ball, frames, keeperIn, keeperFrames, takerIn, takerFrames);
    CHECK(close);
    CHECK(frames > 0 && ball >= frames * 95 / 100);
    CHECK(keeperFrames > 10 && keeperIn >= keeperFrames * 9 / 10);
    CHECK(takerFrames > 10 && takerIn >= takerFrames * 9 / 10);
    ++watched;
  }
  CHECK(watched >= 1);
}

TEST_CASE("cinemáticas: sem cenas, o replay do gol espera a comemoração (a câmera da partida segue sob a transição)") {
  Rig r(24, prefsOf(CinematicLevel::Off, ReplayLevel::Goals));
  runToPlay(r);
  run(r, 4.0f);
  Match& m = r.m();
  MatchAccess::scoreGoal(m, midfielder(m, 0));
  deliver(r);
  bool goalScene = false;
  for (int k = 0; k < 60 * 15 && r.cine.scene() != SceneKind::GoalReplay; ++k) {
    goalScene = goalScene || r.cine.scene() == SceneKind::Goal;
    tick(r);
  }
  CHECK(!goalScene);
  REQUIRE(r.cine.scene() == SceneKind::GoalReplay);
  CHECK(m.phaseTime() > 6.0f);       // the celebration shown live, nearly to its end
  CHECK(!r.cine.view().camera);      // the match camera under the rising transition
  for (int k = 0; k < 60 * 40 && r.cine.active(); ++k) tick(r);
  CHECK(!r.cine.active());
  for (int k = 0; k < 60 * 15 && m.phase() != Phase::Play; ++k) tick(r);
  CHECK(m.phase() == Phase::Play);
  CHECK_EQ(countEvents(r, EventType::Goal), 1);

  // nothing at all: the match as it was before the presentation
  Rig n(25, prefsOf(CinematicLevel::Off, ReplayLevel::Off));
  runToPlay(n);
  run(n, 4.0f);
  MatchAccess::scoreGoal(n.m(), midfielder(n.m(), 0));
  deliver(n);
  bool any = false;
  for (int k = 0; k < 60 * 20 && n.m().phase() != Phase::Play; ++k) {
    any = any || n.cine.active() || n.m().presentationHold();
    tick(n);
  }
  CHECK(!any);
  CHECK(n.m().phase() == Phase::Play);
}

TEST_CASE("cinemáticas: chance decisiva perdida — tarjas, vinheta, segura a cobrança; a comum só na apresentação completa") {
  auto setup = [](Rig& r, bool decisive) {
    runToPlay(r);
    run(r, 3.0f);
    Match& m = r.m();
    const int i = midfielder(m, 0);
    MatchAccess::startRestart(m, RestartKind::GoalKick, 1, Vector2{static_cast<float>(m.attackDir(0)) * (kHalfLength - 5.0f), 3.0f});
    MatchAccess::missCeremony(m, i, decisive);
    REQUIRE(m.ceremony().kind == CeremonyKind::Miss);
    tick(r);
  };
  {
    Rig r(31);
    setup(r, true);
    REQUIRE(r.cine.scene() == SceneKind::Miss);
    CHECK(r.cine.view().shot == CineShot::MissDecisive);
    CHECK(r.cine.view().letterbox > 0.99f);
    CHECK(r.cine.view().vignette > 0.5f);
    CHECK(r.cine.view().holdRestart);
    float shown = 0.0f;
    bool taken = false;
    for (int k = 0; k < 60 * 10 && r.cine.scene() == SceneKind::Miss; ++k) {
      shown += 1.0f / 60.0f;
      taken = taken || r.m().phase() != Phase::Restart;
      tick(r);
    }
    CHECK(shown > 4.1f);  // held on him (item 13.1)
    CHECK(!taken);
  }
  {
    Rig r(32, prefsOf(CinematicLevel::Essential, ReplayLevel::GoalsAndFouls));
    setup(r, false);
    bool scene = false;
    for (int k = 0; k < 60 * 3; ++k) {
      scene = scene || r.cine.scene() == SceneKind::Miss;
      tick(r);
    }
    CHECK(!scene);  // an ordinary miss is not among the essential scenes
  }
  {
    Rig r(33);
    setup(r, false);
    REQUIRE(r.cine.scene() == SceneKind::Miss);
    CHECK(r.cine.view().shot == CineShot::MissReaction);
    CHECK(r.cine.view().letterbox < 0.01f);
    float shown = 0.0f;
    for (int k = 0; k < 60 * 10 && r.cine.scene() == SceneKind::Miss; ++k, shown += 1.0f / 60.0f) tick(r);
    CHECK(shown < 2.8f);
  }
  {
    Rig r(34);
    setup(r, true);
    REQUIRE(r.cine.scene() == SceneKind::Miss);
    run(r, 0.5f);
    CHECK(skipScene(r));
    CHECK(r.m().ceremony().kind == CeremonyKind::None);
    CHECK(!anyGesture(r.m()));
    REQUIRE(!r.handbacks.empty());
    CHECK(r.handbacks.back() == Handback::Smooth);
  }
}

TEST_CASE("cinemáticas: pênalti — o cobrador já perto da bola aparece inteiro, da cabeça aos pés") {
  // (after the protest or the replay of the foul he may be a couple of
  // metres from the spot: the camera ahead of him is then close to him)
  for (uint32_t seed : {47u, 48u}) {
    Rig r(seed, prefsOf(CinematicLevel::Full, ReplayLevel::Off));
    runToPlay(r);
    run(r, 3.0f);
    Match& m = r.m();
    const float end = static_cast<float>(m.attackDir(0));
    const Vector2 spot{end * (kHalfLength - 11.0f), 0.0f};
    MatchAccess::startRestart(m, RestartKind::Penalty, 0, spot);
    REQUIRE(m.phase() == Phase::Restart);
    REQUIRE(m.restart.taker >= 0);
    m.players[static_cast<size_t>(m.restart.taker)].body.pos = Vector2{spot.x - end * 3.2f, 1.5f};
    tick(r);
    int frames = 0, whole = 0;
    ShotLog log;
    for (int k = 0; k < 60 * 30 && (r.cine.scene() == SceneKind::PenaltyPrep || r.cine.scene() == SceneKind::PenaltyProtest);
         ++k) {
      log.add(r.cine.view().shot);
      if (r.cine.scene() == SceneKind::PenaltyProtest) {
        // (still getting up from the foul while they argue: he is a few
        // metres from the ball when the preparation begins)
        Body& tb = m.players[static_cast<size_t>(m.restart.taker)].body;
        tb.pos = Vector2{spot.x - end * 3.2f, 1.5f};
        tb.vel = Vector2{0.0f, 0.0f};
      }
      if (r.cine.view().shot == CineShot::PrepTaker && r.cine.shotTime() > 0.3f) {
        ++frames;
        const Vector2 t = r.frame.players[static_cast<size_t>(m.restart.taker)].pos;
        whole += onScreen(r, Vector3{t.x, 1.8f, t.y}) && onScreen(r, Vector3{t.x, 0.08f, t.y}) ? 1 : 0;
      }
      tick(r);
    }
    log.print("cobrador perto");
    std::printf("  cobrador perto da bola (seed %u): inteiro %d/%d\n", seed, whole, frames);
    CHECK(frames > 20);  // his shot was shown
    CHECK(whole == frames);
  }
}

TEST_CASE("cinemáticas: pênalti — a preparação é sempre apresentada (cobrador, bola, ajuste, recuo, goleiro, tensão) e o chute espera por ela") {
  auto award = [](Rig& r) {
    runToPlay(r);
    run(r, 3.0f);
    Match& m = r.m();
    MatchAccess::startRestart(m, RestartKind::Penalty, 0,
                              Vector2{static_cast<float>(m.attackDir(0)) * (kHalfLength - 11.0f), 0.0f});
    REQUIRE(m.phase() == Phase::Restart);
  };
  auto penaltyScene = [](const Rig& r) {
    return r.cine.scene() == SceneKind::PenaltyPrep || r.cine.scene() == SceneKind::PenaltyProtest;
  };
  {
    Rig r(41, prefsOf(CinematicLevel::Essential, ReplayLevel::GoalsAndFouls));
    award(r);
    tick(r);
    // (the defenders at the referee first, when any are near him)
    const bool protest = r.m().ceremony().kind == CeremonyKind::Protest;
    REQUIRE(r.cine.scene() == (protest ? SceneKind::PenaltyProtest : SceneKind::PenaltyPrep));
    CHECK(r.cine.view().holdRestart);
    ShotLog log;
    bool taken = false;
    for (int k = 0; k < 60 * 40 && penaltyScene(r); ++k) {
      log.add(r.cine.view().shot);
      taken = taken || r.m().phase() != Phase::Restart;
      tick(r);
    }
    log.print("pênalti");
    // item 6.4 of the official Etapa 3, in its order
    CHECK(log.inOrder({CineShot::PrepTaker, CineShot::PrepPickUp, CineShot::PrepPlacing, CineShot::PrepAdjust,
                       CineShot::PrepStepBack, CineShot::PrepKeeper, CineShot::PrepTension}));
    CHECK(log.shortest() > 0.85f);  // none of them a flash
    CHECK(!taken);
    REQUIRE(!r.handbacks.empty());
    CHECK(r.handbacks.back() == Handback::Cut);  // the penalty camera cuts in
    for (int k = 0; k < 60 * 25 && r.m().phase() == Phase::Restart; ++k) tick(r);
    CHECK(r.m().phase() != Phase::Restart);  // then it is taken
  }
  {
    Rig r(42, prefsOf(CinematicLevel::Off, ReplayLevel::Off));
    award(r);
    bool any = false;
    for (int k = 0; k < 60 * 3; ++k) {
      tick(r);
      any = any || r.cine.active();
    }
    CHECK(!any);
  }
  {
    Rig r(43);
    award(r);
    tick(r);
    tick(r);
    REQUIRE(penaltyScene(r));
    CHECK(skipScene(r));
    CHECK(!r.cine.active());
    const RestartState& rs = r.m().restart;
    REQUIRE(rs.taker >= 0);
    CHECK(dist(r.m().players[static_cast<size_t>(rs.taker)].body.pos, rs.mark) < 0.01f);  // at his mark at once
    REQUIRE(!r.handbacks.empty());
    CHECK(r.handbacks.back() == Handback::Cut);
  }
}

namespace {

// A foul in the box of team 1 on an attacker of team 0, the referee close by
// and two defenders between it and the goal (no clear chance: no card): the
// penalty, contested.
void penaltyFoulInBox(Rig& r) {
  Match& m = r.m();
  const float end = static_cast<float>(m.attackDir(0));
  int off = -1, vic = -1;
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    int i = m.first(1) + k, j = m.first(0) + k;
    if (off < 0 && m.players[i].active && m.players[i].role == Pos::CB) off = i;
    if (vic < 0 && m.players[j].active && m.players[j].role == Pos::ST) vic = j;
  }
  REQUIRE(off >= 0);
  REQUIRE(vic >= 0);
  m.players[vic].body.pos = Vector2{end * (kHalfLength - 9.0f), 3.0f};
  m.players[vic].body.vel = Vector2{0.0f, 0.0f};
  m.players[off].body.pos = Vector2{end * (kHalfLength - 8.2f), 2.4f};
  m.players[off].body.vel = Vector2{0.0f, 0.0f};
  m.officials[0].body.pos = Vector2{end * (kHalfLength - 19.0f), -6.0f};
  int cover = 0;
  for (int k = 0; k < kPlayersPerTeam && cover < 2; ++k) {
    int i = m.first(1) + k;
    if (i == off || !m.players[i].active || m.players[i].keeper) continue;
    m.players[i].body.pos = Vector2{end * (kHalfLength - 4.5f), cover == 0 ? -5.0f : 6.5f};
    m.players[i].body.vel = Vector2{0.0f, 0.0f};
    ++cover;
  }
  MatchAccess::foul(m, off, vic, 0.3f);
  deliver(r);
  REQUIRE(m.restart.kind == RestartKind::Penalty);
}

}  // namespace

TEST_CASE("cinemáticas: pênalti contestado — o árbitro, o grupo, um deles de perto, o árbitro se afastando; depois a preparação (E3 6.2)") {
  {
    Rig r(44, prefsOf(CinematicLevel::Essential, ReplayLevel::Off));
    runToPlay(r);
    run(r, 3.0f);
    REQUIRE(r.m().phase() == Phase::Play);
    penaltyFoulInBox(r);
    REQUIRE(r.m().ceremony().kind == CeremonyKind::Protest);
    tick(r);
    REQUIRE(r.cine.scene() == SceneKind::PenaltyProtest);
    CHECK(r.cine.view().holdRestart);
    CHECK(r.cine.view().letterbox > 0.99f);
    CHECK(r.cine.view().skippable);
    ShotLog log;
    for (int k = 0; k < 60 * 12 && r.cine.scene() == SceneKind::PenaltyProtest; ++k) {
      log.add(r.cine.view().shot);
      tick(r);
    }
    log.print("reclamação");
    CHECK(log.inOrder({CineShot::ProtestAward, CineShot::ProtestGroup, CineShot::ProtestReaction, CineShot::ProtestWalkAway}));
    CHECK(log.shortest() > 0.95f);
    // the taker's preparation on the same screen: the match camera did not come back in between
    CHECK(r.cine.scene() == SceneKind::PenaltyPrep);
    CHECK(r.handbacks.empty());
    CHECK(r.m().phase() == Phase::Restart);
  }
  {
    // one press: the protest and the preparation skipped, the taker at his mark
    Rig r(45, prefsOf(CinematicLevel::Essential, ReplayLevel::Off));
    runToPlay(r);
    run(r, 3.0f);
    REQUIRE(r.m().phase() == Phase::Play);
    penaltyFoulInBox(r);
    run(r, 1.5f);
    REQUIRE(r.cine.scene() == SceneKind::PenaltyProtest);
    CHECK(skipScene(r));
    CHECK(!r.cine.active());
    CHECK(r.m().ceremony().kind == CeremonyKind::None);
    const RestartState& rs = r.m().restart;
    CHECK(rs.stage == PrepStage::Set);
    CHECK(dist(r.m().players[static_cast<size_t>(rs.taker)].body.pos, rs.mark) < 0.01f);
    REQUIRE(!r.handbacks.empty());
    CHECK(r.handbacks.back() == Handback::Cut);
    bool again = false;
    for (int k = 0; k < 60 * 15 && r.m().phase() == Phase::Restart; ++k) {
      tick(r);
      again = again || r.cine.active();
    }
    CHECK(!again);  // no preparation scene after it
    CHECK(r.m().phase() != Phase::Restart);  // taken
  }
  {
    // no presentation: the protest happens all the same, shown by the match camera
    Rig r(46, prefsOf(CinematicLevel::Off, ReplayLevel::Off));
    runToPlay(r);
    run(r, 3.0f);
    REQUIRE(r.m().phase() == Phase::Play);
    penaltyFoulInBox(r);
    CHECK(r.m().ceremony().kind == CeremonyKind::Protest);
    bool any = false;
    for (int k = 0; k < 60 * 4; ++k) {
      tick(r);
      any = any || r.cine.active();
    }
    CHECK(!any);
  }
}

namespace {

// How a shot's picture is spoilt, frame by frame: somebody else between the
// lens and the one it shows, or right against the lens inside the picture.
struct Spoilt {
  int shots = 0, frames = 0, hidden = 0, lens = 0;
  int most = 0;  // the longest it was in one shot (frames)
  int now = 0;
};

// Whoever of `shown` is hidden, or somebody else at the lens (metres from it)
// in this frame. (0-21 players, 22-24 officials.)
void lookAt(const Rig& r, std::initializer_list<int> shown, std::initializer_list<int> belong, Spoilt& s) {
  const Camera3D& cam = r.cam.camera();
  const Vector2 C{cam.position.x, cam.position.z};
  const float look = angleOf(Vector2{cam.target.x - C.x, cam.target.z - C.y});
  const float half = std::atan(std::tan(0.5f * cam.fovy * DEG2RAD) * 16.0f / 9.0f);
  auto there = [&](int id) { return id < 22 ? r.frame.players[static_cast<size_t>(id)].pos : r.frame.officials[static_cast<size_t>(id - 22)].pos; };
  auto way = [&](Vector2 q) { return angleOf(Vector2{q.x - C.x, q.y - C.y}); };
  bool hidden = false, lens = false;
  for (int id = 0; id < 25; ++id) {
    if (id < 22 && !r.frame.active[static_cast<size_t>(id)]) continue;
    if (std::find(shown.begin(), shown.end(), id) != shown.end() || std::find(belong.begin(), belong.end(), id) != belong.end()) continue;
    const Vector2 q = there(id);
    const float d = std::max(dist(q, C), 0.05f);
    lens = lens || (d < 1.6f && std::fabs(wrapAngle(way(q) - look)) < half + std::atan(0.22f / d));
    for (int who : shown) {
      const Vector2 w = there(who);
      if (std::fabs(wrapAngle(way(w) - look)) > half) continue;  // (still coming into the picture)
      hidden = hidden || (d < dist(w, C) - 0.3f && std::fabs(wrapAngle(way(q) - way(w))) < std::atan(0.24f / d));
    }
  }
  ++s.frames;
  s.hidden += hidden;
  s.lens += lens;
  s.now = hidden || lens ? s.now + 1 : 0;
  s.most = std::max(s.most, s.now);
}

}  // namespace

// The free kick's places and the players running back to them come between
// the camera and the referee, and past the lens: the shots of a card and of
// a protest take a place where nobody does, for as long as they last.
TEST_CASE("cinemáticas: cartão e protesto — ninguém na frente de quem a câmera mostra, nem encostado na lente") {
  std::map<CineShot, Spoilt> all;
  auto watch = [&](Rig& r, SceneKind scene, auto shows) {
    CineShot last = CineShot::None;
    for (int k = 0; k < 60 * 25 && r.cine.scene() == scene; ++k) {
      const CineShot shot = r.cine.view().shot;
      Spoilt& s = all[shot];
      if (shot != last) ++s.shots, s.now = 0;
      last = shot;
      shows(shot, s);
      tick(r);
    }
  };
  for (int seed = 1; seed <= 32; ++seed) {
    Rig r(static_cast<uint64_t>(seed), prefsOf(CinematicLevel::Full, ReplayLevel::Off));
    runToPlay(r);
    run(r, 2.0f + 0.5f * static_cast<float>(seed % 12));
    for (int k = 0; k < 60 * 60 && r.m().phase() != Phase::Play; ++k) tick(r);
    REQUIRE(r.m().phase() == Phase::Play);
    // all over the attacking half, one in four sent off
    const FoulGiven f = foulAt(r.m(), 20.0f + 6.0f * static_cast<float>(seed % 6), -24.0f + 12.0f * static_cast<float>(seed % 5), seed % 4 == 3 ? 1.4f : 0.9f);
    REQUIRE(f.offender >= 0);
    deliver(r);
    tick(r);
    REQUIRE(r.cine.scene() == SceneKind::Card);
    watch(r, SceneKind::Card, [&](CineShot shot, Spoilt& s) {
      if (shot == CineShot::CardTwoShot) lookAt(r, {f.offender, 22}, {}, s);
      else if (shot == CineShot::CardShown) lookAt(r, {22}, {f.offender}, s);
      else lookAt(r, {f.offender}, {}, s);
    });
  }
  for (int seed = 1; seed <= 24; ++seed) {
    Rig r(static_cast<uint64_t>(seed), prefsOf(CinematicLevel::Full, ReplayLevel::Off));
    runToPlay(r);
    run(r, 0.5f * static_cast<float>(seed % 40));
    for (int k = 0; k < 60 * 60 && r.m().phase() != Phase::Play; ++k) tick(r);
    REQUIRE(r.m().phase() == Phase::Play);
    penaltyFoulInBox(r);
    tick(r);
    REQUIRE(r.cine.scene() == SceneKind::PenaltyProtest);
    watch(r, SceneKind::PenaltyProtest, [&](CineShot shot, Spoilt& s) {
      if (shot == CineShot::ProtestAward || shot == CineShot::ProtestWalkAway) lookAt(r, {22}, {}, s);
      else lookAt(r, {}, {22}, s);
    });
  }
  auto share = [](int n, int of) { return of > 0 ? 100.0f * static_cast<float>(n) / static_cast<float>(of) : 0.0f; };
  for (const auto& [shot, s] : all)
    std::printf("  %-28s %3d tomadas: alguém na frente em %4.1f%% dos quadros, na lente em %4.1f%%; o pior trecho %.2f s\n", matchday::cineShotLabel(shot), s.shots,
                share(s.hidden, s.frames), share(s.lens, s.frames), static_cast<float>(s.most) / 60.0f);
  for (const CineShot shot : {CineShot::CardShown, CineShot::CardReaction, CineShot::CardWalkAway, CineShot::CardSentOff}) {
    CHECK(all[shot].shots > 0);
    CHECK(share(all[shot].hidden, all[shot].frames) < 3.0f);
    CHECK(share(all[shot].lens, all[shot].frames) < 3.0f);
  }
  // (the referee runs up to him from far away, the others cross meanwhile)
  CHECK(all[CineShot::CardTwoShot].shots > 20);
  CHECK(share(all[CineShot::CardTwoShot].hidden, all[CineShot::CardTwoShot].frames) < 6.0f);
  CHECK(share(all[CineShot::CardTwoShot].lens, all[CineShot::CardTwoShot].frames) < 2.0f);
  // (the group round the referee: somebody's shoulder may come into the close-up)
  for (const CineShot shot : {CineShot::ProtestAward, CineShot::ProtestGroup, CineShot::ProtestReaction, CineShot::ProtestWalkAway}) {
    CHECK_EQ(all[shot].shots, 24);
    CHECK(share(all[shot].hidden, all[shot].frames) < 4.0f);
    CHECK(share(all[shot].lens, all[shot].frames) < 10.0f);
  }
}

namespace {

// In the picture, and in the part of it the black bars leave in the clear.
bool betweenBars(const Rig& r, Vector3 at) {
  const float bar = matchday::kLetterboxBar * r.cine.view().letterbox;
  const Vector3 p = render::screenPoint(r.cam.camera(), at, 16.0f / 9.0f);
  return p.z > 0.1f && p.x > 0.0f && p.x < 1.0f && p.y > bar && p.y < 1.0f - bar;
}

// What a preparation shot is about, frame by frame: how many of its frames
// have all of it in the clear.
struct Framed {
  int frames = 0, whole = 0;
};

// Runs the set piece given to the kick and measures each of its shots: the
// taker as he is drawn (bent over the ball, upright: his real pose), his
// hands, the ball; the keeper on his line.
void framedShots(Rig& r, SceneKind scene, std::map<CineShot, Framed>& out) {
  Match& m = r.m();
  render::FigureStyle st;
  render::AnimState anim;
  render::Pose pose;
  int taker = -1;
  for (int k = 0; k < 60 * 45 && m.phase() == Phase::Restart; ++k) {
    tick(r);
    if (m.restart.taker < 0) continue;
    if (taker != m.restart.taker) {
      taker = m.restart.taker;
      st = render::FigureStyle{};
      st.heightScale = m.players[static_cast<size_t>(taker)].body.height / 1.8f;
      anim = render::AnimState{};
    }
    const Body& b = r.frame.players[static_cast<size_t>(taker)];
    render::PlayerModel::computePose(b, st, r.t, 1.0f / 60.0f, anim, pose);
    if (r.cine.scene() != scene || r.cine.view().replay) continue;
    const Vector3 crown = Vector3Transform(Vector3Transform(Vector3{0.0f, 1.76f, 0.0f}, pose.skin[render::kHead]), pose.model);
    const Vector3 feet{b.pos.x, 0.04f, b.pos.y};
    const Vector3 ball = pose.holdsBall ? pose.ball : m.ball.pos;
    const Vector3 ballLow{ball.x, ball.y - kBallRadius, ball.z};
    const int k1 = m.keeperOf(1 - m.restart.team);
    const Vector2 K = k1 >= 0 ? r.frame.players[static_cast<size_t>(k1)].pos : Vector2{};
    bool in = true;
    switch (r.cine.view().shot) {
      case CineShot::PrepTaker:
      case CineShot::PrepStepBack: in = betweenBars(r, crown) && betweenBars(r, feet); break;
      case CineShot::PrepPickUp:
        in = betweenBars(r, crown) && betweenBars(r, ballLow) && betweenBars(r, pose.handL) && betweenBars(r, pose.handR);
        break;
      case CineShot::PrepPlacing: in = betweenBars(r, ballLow); break;
      case CineShot::PrepAdjust: in = betweenBars(r, crown) && betweenBars(r, ballLow); break;
      case CineShot::PrepKeeper: in = betweenBars(r, Vector3{K.x, 1.85f, K.y}) && betweenBars(r, Vector3{K.x, 0.04f, K.y}); break;
      case CineShot::PrepTension: in = betweenBars(r, crown) && betweenBars(r, feet) && betweenBars(r, Vector3{K.x, 1.5f, K.y}); break;
      default: continue;
    }
    Framed& f = out[r.cine.view().shot];
    ++f.frames;
    f.whole += in ? 1 : 0;
  }
}

}  // namespace

TEST_CASE("cinemáticas: pênalti e escanteio — o cobrador, as mãos e a bola inteiros em cada plano, entre as barras pretas") {
  for (const bool corner : {false, true}) {
    std::map<CineShot, Framed> shots;
    for (uint32_t seed : {41u, 42u, 43u, 44u}) {
      Rig r(seed);
      runToPlay(r);
      run(r, 3.0f);
      if (r.m().phase() != Phase::Play) runToPlay(r);
      if (corner) {
        const float end = static_cast<float>(r.m().attackDir(0)), side = seed % 2 ? 1.0f : -1.0f;
        MatchAccess::startRestart(r.m(), RestartKind::Corner, 0, Vector2{end * (kHalfLength - 0.35f), side * (kHalfWidth - 0.35f)});
      } else {
        penaltyFoulInBox(r);
      }
      framedShots(r, corner ? SceneKind::CornerPrep : SceneKind::PenaltyPrep, shots);
    }
    CHECK(shots[CineShot::PrepPickUp].frames > 60);
    CHECK(shots[CineShot::PrepPlacing].frames > 60);
    CHECK(shots[CineShot::PrepStepBack].frames > 30);
    if (!corner) CHECK(shots[CineShot::PrepAdjust].frames > 60);
    if (!corner) CHECK(shots[CineShot::PrepTension].frames > 60);
    for (const auto& [shot, f] : shots) {
      std::printf("  %s, %s: inteiro em %d de %d quadros\n", corner ? "escanteio" : "pênalti", matchday::cineShotLabel(shot), f.whole, f.frames);
      CHECK_EQ(f.whole, f.frames);
    }
  }
}

TEST_CASE("cinemáticas: gol num contra-ataque — a cena dos companheiros espera por eles, ninguém cruza a lente") {
  // the player's scorer alone at the box, his side far behind, celebrating
  // at once: his teammates need a few seconds to get to him
  int cases = 0;
  for (uint32_t seed : {1u, 2u, 3u}) {
    for (const float after : {1.5f, 2.5f, 4.0f}) {
      Rig r(seed, prefsOf(CinematicLevel::Essential, ReplayLevel::Off), 45.0f, 0);
      r.m().setControlledCelebration(true);
      runToPlayHuman(r);
      run(r, 2.0f);
      Match& m = r.m();
      REQUIRE(m.phase() == Phase::Play);
      const float end = static_cast<float>(m.attackDir(0));
      const int scorer = midfielder(m, 0);
      int k = 0;
      for (int i = m.first(0); i < m.first(0) + kPlayersPerTeam; ++i) {
        if (m.players[static_cast<size_t>(i)].keeper) continue;
        Body& b = m.players[static_cast<size_t>(i)].body;
        b.vel = Vector2{0.0f, 0.0f};
        if (i == scorer) {
          b.pos = Vector2{end * 42.0f, static_cast<float>(static_cast<int>(seed) - 2) * 7.0f};
        } else {
          b.pos = Vector2{end * (12.0f - 3.0f * static_cast<float>(k / 3)), -16.0f + 8.0f * static_cast<float>(k % 5)};
          ++k;
        }
      }
      MatchAccess::scoreGoal(m, scorer);
      deliver(r);
      REQUIRE(m.ceremony().human);
      int frames = 0, together = 0, atLens = 0;
      float t = 0.0f;
      bool asked = false;
      for (int q = 0; q < 60 * 30; ++q, t += 1.0f / 60.0f) {
        tick(r);
        if (t > 1.0f && r.cine.scene() != SceneKind::Goal) break;
        if (!asked && t >= after) {
          r.session.human().celebrate();
          asked = true;
        }
        if (r.cine.view().shot != CineShot::GoalTeammates) continue;
        ++frames;
        const Vector3 cam = r.cam.camera().position;
        auto whole = [&](int i) {
          const Vector2 p = r.frame.players[static_cast<size_t>(i)].pos;
          return onScreen(r, Vector3{p.x, 1.75f, p.y}) && onScreen(r, Vector3{p.x, 0.9f, p.y});
        };
        int with = 0;
        for (int j = 0; j < m.ceremony().mateCount; ++j) with += whole(m.ceremony().mates[j]) ? 1 : 0;
        together += with > 0 && whole(scorer) ? 1 : 0;
        for (int i = 0; i < render::kScenePlayers; ++i) {
          const Vector2 p = r.frame.players[static_cast<size_t>(i)].pos;
          if (r.frame.active[static_cast<size_t>(i)] && std::hypot(p.x - cam.x, p.y - cam.z) < 2.6f && onScreen(r, Vector3{p.x, 1.6f, p.y})) {
            ++atLens;
            break;
          }
        }
      }
      ++cases;
      std::printf("  semente %u, comemorou %.1f s depois do gol: com ele, um companheiro inteiro em %d de %d quadros; alguém na lente em %d\n",
                  seed, after, together, frames, atLens);
      CHECK(frames > 60);
      CHECK_EQ(together, frames);
      CHECK_EQ(atLens, 0);
    }
  }
  CHECK_EQ(cases, 9);
}

TEST_CASE("cinemáticas: gol — o abraço aparece inteiro, sem ninguém na frente dos dois") {
  int hugs = 0;
  for (uint32_t seed = 1; seed <= 12; ++seed) {
    const bool human = seed % 2 == 0;
    Rig r(seed, prefsOf(CinematicLevel::Essential, ReplayLevel::Off), 45.0f, human ? 0 : -1);
    if (human) {
      r.m().setControlledCelebration(true);
      runToPlayHuman(r);
    } else {
      runToPlay(r);
    }
    run(r, 2.0f + 0.4f * static_cast<float>(seed % 5));
    Match& m = r.m();
    if (m.phase() != Phase::Play) continue;
    const int scorer = midfielder(m, static_cast<int>(seed / 2) % 2 == 0 || human ? 0 : 1);
    MatchAccess::scoreGoal(m, scorer);
    deliver(r);
    REQUIRE(m.ceremony().kind == CeremonyKind::Goal);
    int frames = 0, whole = 0, hidden = 0, held = 0;
    bool asked = false;
    float t = 0.0f;
    for (int q = 0; q < 60 * 30; ++q, t += 1.0f / 60.0f) {
      tick(r);
      if (t > 1.0f && r.cine.scene() != SceneKind::Goal) break;
      if (human && !asked && t >= 2.0f) {
        r.session.human().celebrate();
        asked = true;
      }
      const Ceremony& c = m.ceremony();
      if (r.cine.view().shot != CineShot::GoalTeammates || c.hugger < 0) continue;
      const Vector2 a = r.frame.players[static_cast<size_t>(c.actor)].pos, b = r.frame.players[static_cast<size_t>(c.hugger)].pos;
      const float since = c.time - c.hugAt;
      if (since > c.hugFor) continue;  // (over: they let go)
      ++frames;
      held += match::dist(a, b) < 0.6f ? 1 : 0;
      whole += betweenBars(r, Vector3{a.x, 1.78f, a.y}) && betweenBars(r, Vector3{a.x, 0.03f, a.y}) && betweenBars(r, Vector3{b.x, 1.78f, b.y}) &&
                       betweenBars(r, Vector3{b.x, 0.03f, b.y})
                   ? 1
                   : 0;
      // somebody nearer to the lens than the two of them, over one of them
      const Vector3 cam = r.cam.camera().position;
      const Vector2 lens{cam.x, cam.z}, middle{(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f};
      const float far = match::dist(lens, middle);
      bool over = false;
      auto before = [&](Vector2 p) {
        const Vector2 d{(middle.x - lens.x) / far, (middle.y - lens.y) / far};
        const float along = (p.x - lens.x) * d.x + (p.y - lens.y) * d.y, off = std::fabs((p.x - lens.x) * d.y - (p.y - lens.y) * d.x);
        return along > 0.0f && along < far - 0.45f && off < 0.32f;
      };
      for (int i = 0; i < render::kScenePlayers; ++i)
        over = over || (i != c.actor && i != c.hugger && r.frame.active[static_cast<size_t>(i)] && before(r.frame.players[static_cast<size_t>(i)].pos));
      for (const Body& o : r.frame.officials) over = over || (r.frame.officialsVisible && before(o.pos));
      hidden += over ? 1 : 0;
    }
    std::printf("  semente %u%s: abraço em cena por %.1f s (%.1f s já juntos), inteiro em %d de %d quadros, alguém na frente em %d\n", seed,
                human ? " (gol do jogador)" : "", static_cast<float>(frames) / 60.0f, static_cast<float>(held) / 60.0f, whole, frames, hidden);
    if (frames == 0) continue;
    ++hugs;
    CHECK(held > 60);
    CHECK_EQ(whole, frames);
    CHECK(hidden * 10 <= frames);  // (one passing for a moment, at most)
  }
  CHECK(hugs >= 9);
}

TEST_CASE("cinemáticas: escanteio e tiro de meta — a preparação segue o cobrador e devolve a câmera da partida suavemente") {
  // a corner the seed presents
  bool cornerDone = false;
  for (uint64_t seed = 51; seed < 61 && !cornerDone; ++seed) {
    Rig r(seed);
    runToPlay(r);
    run(r, 3.0f);
    Match& m = r.m();
    if (m.phase() != Phase::Play) continue;
    if (!r.cine.presents(RestartKind::Corner, r.cine.restartsSeen() + 1, 1.0f)) continue;
    cornerDone = true;
    const float end = static_cast<float>(m.attackDir(0));
    MatchAccess::startRestart(m, RestartKind::Corner, 0, Vector2{end * (kHalfLength - 0.35f), kHalfWidth - 0.35f});
    // it opens on him already by the flag (item 6.3 of the official Etapa 3)
    for (int k = 0; k < 60 * 20 && !r.cine.active() && m.phase() == Phase::Restart; ++k) tick(r);
    REQUIRE(r.cine.scene() == SceneKind::CornerPrep);
    const Vector2 flag{end * kHalfLength, kHalfWidth};
    CHECK(dist(m.players[static_cast<size_t>(m.restart.taker)].body.pos, flag) < 5.5f);
    CHECK(!r.cine.view().holdRestart);  // the corner is not held for it
    CHECK(r.cine.view().letterbox < 0.01f);
    ShotLog log;
    for (int k = 0; k < 60 * 20 && r.cine.scene() == SceneKind::CornerPrep; ++k) {
      log.add(r.cine.view().shot);
      tick(r);
    }
    log.print("escanteio");
    REQUIRE(!log.shots.empty());
    CHECK(log.shots.front() == CineShot::PrepTaker);
    // by the flag, the ball picked up and put down in the arc, the steps
    // back, the arm raised; each on the screen for its moment (not a flash
    // before the camera goes back) though the corner is not held
    CHECK(log.inOrder({CineShot::PrepTaker, CineShot::PrepPickUp, CineShot::PrepPlacing, CineShot::PrepStepBack,
                       CineShot::PrepSignal}));
    CHECK(log.seconds(CineShot::PrepPlacing) > 1.15f);
    CHECK(log.shortest() > 0.95f);
    CHECK(!r.cine.active());
    REQUIRE(!r.handbacks.empty());
    CHECK(r.handbacks.back() == Handback::Smooth);
    for (int k = 0; k < 60 * 20 && m.phase() == Phase::Restart; ++k) tick(r);
    CHECK(m.phase() != Phase::Restart);  // taken
  }
  CHECK(cornerDone);
  // the player's corner: the same, and never held
  bool mineDone = false;
  for (uint64_t seed = 51; seed < 61 && !mineDone; ++seed) {
    Rig r(seed, CinematicPrefs{}, 45.0f, 0);
    runToPlay(r);
    run(r, 3.0f);
    Match& m = r.m();
    if (m.phase() != Phase::Play) continue;
    if (!r.cine.presents(RestartKind::Corner, r.cine.restartsSeen() + 1, 1.0f)) continue;
    mineDone = true;
    const float end = static_cast<float>(m.attackDir(0));
    MatchAccess::startRestart(m, RestartKind::Corner, 0, Vector2{end * (kHalfLength - 0.35f), kHalfWidth - 0.35f});
    for (int k = 0; k < 60 * 20 && !r.cine.active() && m.phase() == Phase::Restart; ++k) tick(r);
    REQUIRE(r.cine.scene() == SceneKind::CornerPrep);
    ShotLog log;
    bool held = false;
    for (int k = 0; k < 60 * 20 && r.cine.scene() == SceneKind::CornerPrep; ++k) {
      log.add(r.cine.view().shot);
      held = held || r.cine.view().holdRestart;
      tick(r);
    }
    log.print("escanteio do jogador");
    CHECK(log.inOrder({CineShot::PrepTaker, CineShot::PrepPickUp, CineShot::PrepPlacing, CineShot::PrepStepBack,
                       CineShot::PrepSignal}));
    CHECK(log.seconds(CineShot::PrepPlacing) > 1.15f);
    CHECK(log.shortest() > 0.95f);
    CHECK(!held);
    CHECK(!r.cine.active());
    CHECK(m.restart.ready);  // his to take
    CHECK(m.phase() == Phase::Restart);
  }
  CHECK(mineDone);

  // a goal kick the seed presents: the keeper fetching the ball, putting it down, walking back
  bool goalKickDone = false;
  for (uint64_t seed = 61; seed < 81 && !goalKickDone; ++seed) {
    Rig r(seed);
    runToPlay(r);
    run(r, 3.0f);
    Match& m = r.m();
    if (m.phase() != Phase::Play) continue;
    if (!r.cine.presents(RestartKind::GoalKick, r.cine.restartsSeen() + 1, -1.0f)) continue;
    goalKickDone = true;
    missedShot(m, 1, Vector3{kHalfLength - 3.0f, 0.3f, 12.0f}, Vector3{14.0f, 0.5f, 0.0f});
    for (int k = 0; k < 60 * 8 && r.cine.scene() != SceneKind::GoalKickPrep; ++k) tick(r);
    REQUIRE(m.restart.kind == RestartKind::GoalKick);
    REQUIRE(r.cine.scene() == SceneKind::GoalKickPrep);
    ShotLog log;
    for (int k = 0; k < 60 * 30 && r.cine.scene() == SceneKind::GoalKickPrep; ++k) {
      log.add(r.cine.view().shot);
      tick(r);
    }
    log.print("tiro de meta");
    CHECK(log.inOrder({CineShot::PrepTaker, CineShot::PrepPlacing, CineShot::PrepStepBack}));
    CHECK(log.shortest() > 0.95f);  // (the ball put down used to flash by)
    CHECK(!r.cine.active());
    REQUIRE(!r.handbacks.empty());
    CHECK(r.handbacks.back() == Handback::Smooth);
    for (int k = 0; k < 60 * 25 && m.phase() == Phase::Restart; ++k) tick(r);
    CHECK(m.phase() != Phase::Restart);
  }
  CHECK(goalKickDone);
}

TEST_CASE("cinemáticas: falta perigosa — o derrubado e o árbitro, o cobrador, a bola, a barreira e o goleiro; a cobrança espera e a câmera da falta entra com um corte") {
  Rig r(71);
  runToPlay(r);
  run(r, 3.0f);
  Match& m = r.m();
  REQUIRE(m.phase() == Phase::Play);
  const FoulGiven f = foulAt(m, 21.0f, 3.0f);
  REQUIRE(f.victim >= 0);
  deliver(r);
  REQUIRE(m.phase() == Phase::Restart);
  REQUIRE(m.restart.kind == RestartKind::FreeKick);
  REQUIRE(m.restart.team == 0);
  REQUIRE(m.restart.stage == PrepStage::Fetch);  // a shot at goal: the taker prepares it
  CHECK(countEvents(r, EventType::Card) == 0);
  tick(r);
  REQUIRE(r.cine.scene() == SceneKind::FreeKickPrep);
  CHECK(r.cine.view().holdRestart);          // the kick waits for it
  CHECK(r.cine.view().letterbox > 0.99f);    // a shot at goal: the bars
  CHECK(r.cine.view().shot == CineShot::FoulDown);
  ShotLog log;
  bool taken = false, notCutscene = false;
  int downFrames = 0, downSeen = 0, refSeen = 0, refNear = 0, wallFrames = 0, wallSeen = 0, keeperSeen = 0;
  const int keeper = m.keeperOf(1);
  for (int k = 0; k < 60 * 25 && r.cine.scene() == SceneKind::FreeKickPrep; ++k) {
    const CineShot shot = r.cine.view().shot;
    log.add(shot);
    taken = taken || m.phase() != Phase::Restart;
    notCutscene = notCutscene || m.clockMode() != ClockMode::Cutscene;
    if (shot == CineShot::FoulDown && r.cine.shotTime() > 0.1f) {
      // him on the grass and, when near, the referee coming over
      ++downFrames;
      const Vector2 v = r.frame.players[static_cast<size_t>(f.victim)].pos;
      downSeen += onScreen(r, Vector3{v.x, 0.4f, v.y}) && Vector3Distance(r.cam.camera().position, Vector3{v.x, 0.4f, v.y}) < 8.0f;
      const Vector2 ref = r.frame.officials[0].pos;
      if (dist(ref, v) < 12.0f) {
        ++refNear;
        refSeen += onScreen(r, Vector3{ref.x, 1.2f, ref.y});
      }
    }
    if (shot == CineShot::PrepWall && r.cine.shotTime() > 0.3f) {
      ++wallFrames;
      wallSeen += onScreen(r, Vector3{m.restart.wallCenter.x, 1.2f, m.restart.wallCenter.y});
      const Vector2 kp = r.frame.players[static_cast<size_t>(keeper)].pos;
      keeperSeen += onScreen(r, Vector3{kp.x, 1.0f, kp.y});
    }
    tick(r);
  }
  log.print("falta perigosa");
  std::printf("  o derrubado na tela %d/%d, o árbitro %d/%d; a barreira %d/%d, o goleiro %d/%d\n", downSeen, downFrames,
              refSeen, refNear, wallSeen, wallFrames, keeperSeen, wallFrames);
  CHECK(log.inOrder({CineShot::FoulDown, CineShot::PrepTaker, CineShot::PrepPlacing, CineShot::PrepWall}));
  // none of them flashes by: each has its moment (the ball put down: the
  // hands, then it resting on the spot)
  CHECK(log.seconds(CineShot::FoulDown) > 1.95f);
  CHECK(log.seconds(CineShot::PrepTaker) > 0.95f);
  CHECK(log.seconds(CineShot::PrepPlacing) > 1.35f);
  CHECK(log.seconds(CineShot::PrepWall) > 1.75f);
  CHECK(!taken);
  CHECK(!notCutscene);  // the clock at one game second a real second all along
  CHECK(!r.cine.active());
  REQUIRE(!r.handbacks.empty());
  CHECK(r.handbacks.back() == Handback::Cut);  // the free-kick camera cuts in
  CHECK(m.restart.stage == PrepStage::Set);    // the taker at his mark
  CHECK(m.restart.wallCount > 0);
  REQUIRE(downFrames > 60);
  CHECK(downSeen == downFrames);
  CHECK(refSeen == refNear);
  REQUIRE(wallFrames > 30);
  CHECK(wallSeen == wallFrames);
  CHECK(keeperSeen == wallFrames);
  // then it is taken
  for (int k = 0; k < 60 * 25 && m.phase() == Phase::Restart; ++k) tick(r);
  CHECK(m.phase() != Phase::Restart);
}

TEST_CASE("cinemáticas: a falta em quem ficou de pé — ele aparece inteiro entre as barras, e o árbitro chegando") {
  for (const float away : {8.0f, 25.0f}) {  // the referee near, and far off
    Rig r(71);
    runToPlay(r);
    run(r, 3.0f);
    Match& m = r.m();
    REQUIRE(m.phase() == Phase::Play);
    const float end = static_cast<float>(m.attackDir(0));
    m.officials[0].body.pos = Vector2{end * (kHalfLength - 21.0f - 0.8f * away), 3.0f + 0.6f * away};
    m.officials[0].body.vel = Vector2{0.0f, 0.0f};
    const FoulGiven f = foulAt(m, 21.0f, 3.0f, 0.4f, false);  // not a hard one: he takes it on his feet
    REQUIRE(f.victim >= 0);
    const Body& victim = m.players[static_cast<size_t>(f.victim)].body;
    CHECK(victim.act != Act::Fall);
    CHECK(match::stagger::now(victim) > 0.0f);  // knocked off his stride
    deliver(r);
    REQUIRE(m.phase() == Phase::Restart);
    tick(r);
    REQUIRE(r.cine.scene() == SceneKind::FreeKickPrep);
    REQUIRE(r.cine.view().shot == CineShot::FoulDown);
    int frames = 0, whole = 0, near = 0, seen = 0, fell = 0;
    for (int k = 0; k < 60 * 6 && r.cine.scene() == SceneKind::FreeKickPrep && r.cine.view().shot == CineShot::FoulDown; ++k) {
      const Body& v = r.frame.players[static_cast<size_t>(f.victim)];
      fell += v.act == Act::Fall;
      if (r.cine.shotTime() > 0.4f) {
        ++frames;
        whole += betweenBars(r, Vector3{v.pos.x, v.height, v.pos.y}) && betweenBars(r, Vector3{v.pos.x, 0.04f, v.pos.y});
        const Vector2 ref = r.frame.officials[0].pos;
        if (dist(ref, v.pos) < 12.0f) {
          ++near;
          seen += onScreen(r, Vector3{ref.x, 1.7f, ref.y});
        }
      }
      tick(r);
    }
    std::printf("  árbitro a %.0f m: ele inteiro em %d de %d quadros; o árbitro por perto na tela em %d de %d\n", away, whole, frames, seen, near);
    CHECK_EQ(fell, 0);
    REQUIRE(frames > 60);
    CHECK_EQ(whole, frames);
    CHECK_EQ(seen, near);
    if (away < 12.0f) CHECK(near > 30);
  }
}

TEST_CASE("cinemáticas: falta perigosa do time do jogador — os mesmos planos, nenhum deles relâmpago; a câmera da falta entra e a cobrança fica com ele") {
  Rig r(71, CinematicPrefs{}, 45.0f, 0);  // team 0 is the player's
  runToPlay(r);
  run(r, 3.0f);
  Match& m = r.m();
  REQUIRE(m.phase() == Phase::Play);
  const FoulGiven f = foulAt(m, 21.0f, 3.0f);
  REQUIRE(f.victim >= 0);
  deliver(r);
  REQUIRE(m.phase() == Phase::Restart);
  REQUIRE(m.restart.kind == RestartKind::FreeKick);
  REQUIRE(m.restart.team == 0);
  REQUIRE(m.restart.stage == PrepStage::Fetch);
  tick(r);
  REQUIRE(r.cine.scene() == SceneKind::FreeKickPrep);
  CHECK(r.cine.view().holdRestart);
  CHECK(r.cine.view().shot == CineShot::FoulDown);
  ShotLog log;
  bool taken = false, ready = false, notCutscene = false;
  for (int k = 0; k < 60 * 25 && r.cine.scene() == SceneKind::FreeKickPrep; ++k) {
    log.add(r.cine.view().shot);
    taken = taken || m.phase() != Phase::Restart;
    ready = ready || m.restart.ready;
    notCutscene = notCutscene || m.clockMode() != ClockMode::Cutscene;
    tick(r);
  }
  log.print("falta perigosa do jogador");
  CHECK(log.inOrder({CineShot::FoulDown, CineShot::PrepTaker, CineShot::PrepPlacing, CineShot::PrepWall}));
  CHECK(log.seconds(CineShot::FoulDown) > 1.95f);
  CHECK(log.seconds(CineShot::PrepTaker) > 0.95f);
  CHECK(log.seconds(CineShot::PrepPlacing) > 1.35f);
  CHECK(log.seconds(CineShot::PrepWall) > 1.75f);
  CHECK(log.shortest() > 0.95f);
  CHECK(!taken);
  CHECK(!ready);  // the kick waits for the presentation
  CHECK(!notCutscene);
  CHECK(!r.cine.active());
  REQUIRE(!r.handbacks.empty());
  CHECK(r.handbacks.back() == Handback::Cut);  // the free-kick camera cuts in
  CHECK(m.restart.stage == PrepStage::Set);    // the taker at his mark
  CHECK(m.restart.taker == m.controlled());    // the player has him
  // the kick is his to take: ready, and nobody takes it for him
  run(r, 1.0f);
  CHECK(m.restart.ready);
  run(r, 6.0f);
  CHECK(m.phase() == Phase::Restart);
  CHECK(m.clockMode() == ClockMode::Cutscene);  // the free kick: still one game second a real second
}

TEST_CASE("cinemáticas: falta longe do gol — às vezes (pela semente), curta: o derrubado e o cobrador, sem segurar a cobrança") {
  bool done = false;
  for (uint64_t seed = 72; seed < 100 && !done; ++seed) {
    Rig r(seed);
    runToPlay(r);
    run(r, 3.0f);
    Match& m = r.m();
    if (m.phase() != Phase::Play) continue;
    // in the middle of the pitch (depth 0): a quarter of them are shown
    if (!r.cine.presents(RestartKind::FreeKick, r.cine.restartsSeen() + 1, 0.0f)) continue;
    done = true;
    const FoulGiven f = foulAt(m, kHalfLength, -8.0f);
    REQUIRE(f.victim >= 0);
    deliver(r);
    REQUIRE(m.phase() == Phase::Restart);
    REQUIRE(m.restart.kind == RestartKind::FreeKick);
    REQUIRE(m.restart.stage == PrepStage::None);  // no shot at goal: nothing to prepare
    tick(r);
    REQUIRE(r.cine.scene() == SceneKind::FreeKickPrep);
    CHECK(!r.cine.view().holdRestart);
    CHECK(r.cine.view().letterbox < 0.01f);
    ShotLog log;
    for (int k = 0; k < 60 * 20 && r.cine.scene() == SceneKind::FreeKickPrep; ++k) {
      log.add(r.cine.view().shot);
      tick(r);
    }
    log.print("falta no meio-campo");
    CHECK(log.inOrder({CineShot::FoulDown, CineShot::PrepTaker}));
    CHECK(!log.has(CineShot::PrepWall));
    CHECK(r.cine.sceneTime() < 9.0f);
    REQUIRE(!r.handbacks.empty());
    CHECK(r.handbacks.back() == Handback::Smooth);
    for (int k = 0; k < 60 * 20 && m.phase() == Phase::Restart; ++k) tick(r);
    CHECK(m.phase() != Phase::Restart);  // taken
  }
  CHECK(done);
}

TEST_CASE("cinemáticas: falta com cartão — o cartão e o replay primeiro; a cena da falta depois, sem repetir o derrubado") {
  Rig r(74);
  runToPlay(r);
  run(r, 3.0f);
  Match& m = r.m();
  REQUIRE(m.phase() == Phase::Play);
  const FoulGiven f = foulAt(m, 22.0f, -2.0f, 0.9f);  // a yellow card
  REQUIRE(f.victim >= 0);
  deliver(r);
  tick(r);
  REQUIRE(r.cine.scene() == SceneKind::Card);
  while (r.cine.sceneTime() < CinematicDirector::kCardLock + 0.05f && r.cine.scene() == SceneKind::Card) tick(r);
  REQUIRE(skipScene(r));
  if (r.cine.scene() == SceneKind::FoulReplay) {
    for (int k = 0; k < 60 && r.cine.scene() == SceneKind::FoulReplay; ++k) tick(r);  // (past its transition)
    if (r.cine.scene() == SceneKind::FoulReplay) REQUIRE(skipScene(r));
  }
  ShotLog log;
  for (int k = 0; k < 60 * 2 && !r.cine.active(); ++k) tick(r);
  REQUIRE(r.cine.scene() == SceneKind::FreeKickPrep);
  for (int k = 0; k < 60 * 25 && r.cine.scene() == SceneKind::FreeKickPrep; ++k) {
    log.add(r.cine.view().shot);
    tick(r);
  }
  log.print("falta com cartão");
  CHECK(!log.has(CineShot::FoulDown));  // the card and its replay already showed the foul
  CHECK(log.has(CineShot::PrepWall));
  REQUIRE(!r.handbacks.empty());
  CHECK(r.handbacks.back() == Handback::Cut);
}

TEST_CASE("cinemáticas: pular a cena da falta põe o cobrador na marca; na apresentação essencial a falta não tem cena") {
  {
    Rig r(75);
    runToPlay(r);
    run(r, 3.0f);
    Match& m = r.m();
    REQUIRE(m.phase() == Phase::Play);
    REQUIRE(foulAt(m, 20.0f, 4.0f).victim >= 0);
    deliver(r);
    tick(r);
    REQUIRE(r.cine.scene() == SceneKind::FreeKickPrep);
    run(r, 0.5f);
    CHECK(skipScene(r));
    CHECK(!r.cine.active());
    const RestartState& rs = m.restart;
    REQUIRE(rs.taker >= 0);
    CHECK(rs.placed);
    CHECK(dist(m.players[static_cast<size_t>(rs.taker)].body.pos, rs.mark) < 0.01f);  // at his mark at once
    REQUIRE(!r.handbacks.empty());
    CHECK(r.handbacks.back() == Handback::Cut);
    CHECK(m.clockMode() == ClockMode::Cutscene);  // the free kick itself still at 1:1 until taken
    for (int k = 0; k < 60 * 25 && m.phase() == Phase::Restart; ++k) tick(r);
    CHECK(m.phase() != Phase::Restart);
  }
  {
    Rig r(76, prefsOf(CinematicLevel::Essential, ReplayLevel::GoalsAndFouls));
    runToPlay(r);
    run(r, 3.0f);
    Match& m = r.m();
    REQUIRE(m.phase() == Phase::Play);
    REQUIRE(foulAt(m, 20.0f, 4.0f).victim >= 0);
    deliver(r);
    bool any = false;
    for (int k = 0; k < 60 * 3; ++k) {
      tick(r);
      any = any || r.cine.scene() == SceneKind::FreeKickPrep;
    }
    CHECK(!any);
  }
}

// The match clock seen frame by frame on the screen: for each clock mode
// (frames in which it changed are left out) the seconds of the screen (its
// frame times), the seconds simulated in them and the clock seconds passed.
struct FrameClock {
  double wall[4] = {}, sim[4] = {}, game[4] = {};
  void frame(Rig& r, float dt) {
    Match& m = r.m();
    const ClockMode before = m.clockMode();
    const double c0 = m.clockSeconds(), s0 = m.simTime();
    tick(r, dt);
    if (m.clockMode() != before) return;
    const int k = static_cast<int>(before);
    wall[k] += dt;
    sim[k] += static_cast<double>(m.simTime()) - s0;
    game[k] += static_cast<double>(m.clockSeconds()) - c0;
  }
  double wallIn(ClockMode md) const { return wall[static_cast<int>(md)]; }
  double simIn(ClockMode md) const { return sim[static_cast<int>(md)]; }
  double gameIn(ClockMode md) const { return game[static_cast<int>(md)]; }
  void print(const char* what) const {
    std::printf("  %s:", what);
    for (int k = 0; k < 4; ++k)
      if (wall[k] > 0.0)
        std::printf(" %s %.2f s de tela -> %.2f s de jogo;", match::clockModeName(static_cast<ClockMode>(k)), wall[k], game[k]);
    std::printf("\n");
  }
};

// Frame times of an uneven screen (30 to 144 frames a second, mixed).
float unevenDt(int k) {
  static const float dts[] = {1.0f / 30.0f, 1.0f / 144.0f, 1.0f / 60.0f, 1.0f / 45.0f, 1.0f / 90.0f, 1.0f / 24.0f};
  return dts[k % 6];
}

TEST_CASE("cinemáticas e relógio: gol — toda a comemoração a 1 s por s, o replay congelado, o pontapé inicial parado, depois o normal (com quadros irregulares)") {
  Rig r(41, CinematicPrefs{}, 5.0f);  // 5-minute halves: 9 clock seconds a second in play
  runToPlay(r);
  run(r, 3.0f);
  Match& m = r.m();
  REQUIRE(std::fabs(m.clockRate() - 9.0f) < 1e-4f);
  const float atGoal = m.clockSeconds();
  MatchAccess::scoreGoal(m, midfielder(m, 0));
  deliver(r);
  FrameClock fc;
  bool replaySeen = false;
  float clockAtReplay = -1.0f, wallInParty = 0.0f;
  int k = 0;
  for (; k < 60 * 80 && (r.cine.active() || m.phase() != Phase::Play); ++k) {
    const float dt = unevenDt(k);
    if (r.cine.scene() == SceneKind::Goal) wallInParty += dt;
    fc.frame(r, dt);
    if (r.cine.view().freeze) {
      if (!replaySeen) clockAtReplay = m.clockSeconds();
      replaySeen = true;
      CHECK(m.clockSeconds() == clockAtReplay);  // the replay: not a second more
      CHECK(m.clockMode() == ClockMode::Replay);
    }
  }
  for (int j = 0; j < 120; ++j) fc.frame(r, unevenDt(k + j));  // two seconds of play after it
  fc.print("gol com cenas e replay");
  REQUIRE(replaySeen);
  CHECK(m.phase() == Phase::Play);
  // the celebration (the scenes holding the pause): one clock second a second of the screen
  CHECK(fc.wallIn(ClockMode::Cutscene) > 8.0);
  CHECK(std::fabs(fc.gameIn(ClockMode::Cutscene) - fc.simIn(ClockMode::Cutscene)) < 1e-3);
  CHECK(std::fabs(fc.gameIn(ClockMode::Cutscene) - fc.wallIn(ClockMode::Cutscene)) < 0.05);
  CHECK(std::fabs((clockAtReplay - atGoal) - wallInParty) < 0.6f);  // what the board shows: the time it was celebrated
  // the replay and the kick-off waiting: nothing
  CHECK(fc.wallIn(ClockMode::Replay) > 3.0);
  CHECK(fc.gameIn(ClockMode::Replay) == 0.0);
  CHECK(fc.gameIn(ClockMode::Stopped) == 0.0);
  // play again: the configured rate, back by itself
  CHECK(fc.simIn(ClockMode::Gameplay) > 1.0);
  CHECK(std::fabs(fc.gameIn(ClockMode::Gameplay) / fc.simIn(ClockMode::Gameplay) - m.clockRate()) < 1e-2);
}

TEST_CASE("cinemáticas e relógio: lateral apresentado a 1 s por s só enquanto a cena está na tela; pular o cartão e o replay mantém a falta a 1 s por s até a cobrança") {
  {
    Rig r(42, CinematicPrefs{}, 5.0f);
    runToPlay(r);
    run(r, 2.0f);
    Match& m = r.m();
    r.cine.presentNext();
    MatchAccess::startRestart(m, RestartKind::ThrowIn, 0, Vector2{static_cast<float>(m.attackDir(0)) * 20.0f, kHalfWidth});
    FrameClock scene, after;
    for (int k = 0; k < 60 * 2 && r.cine.scene() != SceneKind::ThrowInPrep; ++k) tick(r);
    REQUIRE(r.cine.scene() == SceneKind::ThrowInPrep);
    CHECK(m.clockMode() == ClockMode::Cutscene);
    for (int k = 0; k < 60 * 20 && r.cine.scene() == SceneKind::ThrowInPrep; ++k) scene.frame(r, unevenDt(k));
    CHECK(!r.cine.active());
    // the scene over, the throw-in not yet taken: the configured rate
    for (int k = 0; k < 60 * 20 && m.phase() == Phase::Restart; ++k) after.frame(r, unevenDt(k));
    scene.print("cena do lateral");
    after.print("o lateral depois da cena");
    CHECK(scene.wallIn(ClockMode::Cutscene) > 1.0);
    CHECK(scene.wallIn(ClockMode::Gameplay) == 0.0);
    CHECK(std::fabs(scene.gameIn(ClockMode::Cutscene) - scene.simIn(ClockMode::Cutscene)) < 1e-3);
    CHECK(after.wallIn(ClockMode::Cutscene) == 0.0);
    REQUIRE(after.simIn(ClockMode::Gameplay) > 0.2);
    CHECK(std::fabs(after.gameIn(ClockMode::Gameplay) / after.simIn(ClockMode::Gameplay) - m.clockRate()) < 1e-2);
  }
  {
    Rig r(43, CinematicPrefs{}, 5.0f);
    runToPlay(r);
    run(r, 3.0f);
    Match& m = r.m();
    MatchAccess::foul(m, midfielder(m, 0), midfielder(m, 1), 0.9f);
    deliver(r);
    tick(r);
    REQUIRE(r.cine.scene() == SceneKind::Card);
    FrameClock fc;
    int k = 0;
    while (r.cine.sceneTime() < CinematicDirector::kCardLock + 0.05f && r.cine.scene() == SceneKind::Card) fc.frame(r, unevenDt(k++));
    REQUIRE(skipScene(r));  // to the replay of the foul
    REQUIRE(r.cine.scene() == SceneKind::FoulReplay);
    for (int j = 0; j < 60 && r.cine.scene() == SceneKind::FoulReplay; ++j) fc.frame(r, unevenDt(k++));
    const float atSkip = m.clockSeconds();
    REQUIRE(skipScene(r));  // back to the game: the free kick still to be taken
    CHECK(m.clockSeconds() == atSkip);
    CHECK(m.phase() == Phase::Restart);
    CHECK(m.clockMode() == ClockMode::Cutscene);
    for (int j = 0; j < 60 * 30 && m.phase() == Phase::Restart; ++j) fc.frame(r, unevenDt(k++));
    REQUIRE(m.phase() == Phase::Play);
    FrameClock play;  // its kick played on, then play
    for (int j = 0; j < 60 * 8; ++j) play.frame(r, unevenDt(k++));
    fc.print("cartão, replay da falta pulado, a cobrança");
    play.print("a cobrança jogada, o jogo");
    CHECK(fc.wallIn(ClockMode::Gameplay) == 0.0);  // never raced while the card and the free kick were on
    CHECK(fc.gameIn(ClockMode::Replay) == 0.0);
    CHECK(std::fabs(fc.gameIn(ClockMode::Cutscene) - fc.simIn(ClockMode::Cutscene)) < 1e-3);
    REQUIRE(play.simIn(ClockMode::Gameplay) > 1.0);  // the normal rate again, by itself
    CHECK(std::fabs(play.gameIn(ClockMode::Gameplay) / play.simIn(ClockMode::Gameplay) - m.clockRate()) < 1e-2);
  }
}

TEST_CASE("cinemáticas: o fim do tempo encerra tudo; a espera da apresentação tem limite") {
  Rig r(61);
  runToPlay(r);
  run(r, 3.0f);
  Match& m = r.m();
  MatchAccess::scoreGoal(m, midfielder(m, 0));
  deliver(r);
  run(r, 1.0f);
  REQUIRE(r.cine.scene() == SceneKind::Goal);
  MatchAccess::endHalf(m);
  tick(r);
  CHECK(!r.cine.active());
  CHECK(!m.presentationHold());
  CHECK(!r.cine.goalReplayPending());
  run(r, 2.0f);
  CHECK(!r.cine.active());

  // a hold left on is let go after kPresentationHoldMax of match time
  Match h(cineConfig(62));
  for (int k = 0; k < 60 * 20 && h.phase() != Phase::Play; ++k) h.step();
  h.setPresentationHold(true);
  CHECK(h.presentationHold());
  for (int k = 0; k < static_cast<int>((Match::kPresentationHoldMax + 0.5f) * 60.0f); ++k) h.step();
  CHECK(!h.presentationHold());
  h.setPresentationHold(false);
  h.setPresentationHold(true);
  CHECK(h.presentationHold());  // a new hold starts its own count
}


// ---------------------------------------------------------------------------
// The extended scenes (item 6.5 of the official Etapa 3): complete scenes in
// the important moments, a little longer, never slow; each can be skipped.
// ---------------------------------------------------------------------------

namespace {

CinematicPrefs extendedPrefs(matchday::ExtendedLevel level, CinematicLevel scenes = CinematicLevel::Full,
                             ReplayLevel replays = ReplayLevel::GoalsAndFouls) {
  CinematicPrefs p = prefsOf(scenes, replays);
  p.extended = level;
  return p;
}

// Whether `who` stands between the director's camera and `at` (a body: a
// vertical capsule 0.28 m round and 1.85 m tall): in the picture is not
// enough, it has to be seen.
bool hiddenBy(const Rig& r, Vector3 at, int who) {
  const Vector3 cam = r.cam.camera().position;
  const Vector2 p = r.frame.players[static_cast<size_t>(who)].pos;
  const Vector2 a{cam.x, cam.z}, b{at.x, at.z};
  const Vector2 ab{b.x - a.x, b.y - a.y};
  const float len2 = ab.x * ab.x + ab.y * ab.y;
  if (len2 < 1e-4f) return false;
  const float t = std::clamp(((p.x - a.x) * ab.x + (p.y - a.y) * ab.y) / len2, 0.0f, 1.0f);
  if (t < 0.02f || t > 0.97f) return false;
  const Vector2 q{a.x + ab.x * t, a.y + ab.y * t};
  if (dist(q, p) > 0.28f) return false;
  return cam.y + (at.y - cam.y) * t < 1.85f;  // the line passes through him, not over his head
}

}  // namespace

TEST_CASE("cenas estendidas (E3 6.5): quais momentos são importantes — desligadas, nos momentos importantes, sempre, jogo grande") {
  using matchday::ExtendedLevel;
  using matchday::Moment;
  CHECK(matchday::extendedLevelFromKey("off") == ExtendedLevel::Off);
  CHECK(matchday::extendedLevelFromKey("always") == ExtendedLevel::Always);
  CHECK(matchday::extendedLevelFromKey("important") == ExtendedLevel::Important);
  CHECK(matchday::extendedLevelFromKey("???") == ExtendedLevel::Important);
  CHECK(CinematicPrefs{}.extended == ExtendedLevel::Important);  // the default
  CHECK(std::string(matchday::cineShotLabel(CineShot::GoalConceded)).size() > 3);
  CHECK(std::string(matchday::cineShotKey(CineShot::PrepBox)) == "prep-box");
  CHECK(std::string(matchday::cineShotKey(CineShot::PrepGoalView)) == "prep-goalview");

  const CinematicPrefs p = extendedPrefs(ExtendedLevel::Important);
  Rig r(81, p);
  Match& m = r.m();
  runToPlay(r);
  run(r, 2.0f);
  // early on, level: a penalty and a red card only
  CHECK(r.cine.extendedFor(m, Moment::Penalty));
  CHECK(r.cine.extendedFor(m, Moment::Card, true));
  CHECK(!r.cine.extendedFor(m, Moment::Card, false));
  CHECK(!r.cine.extendedFor(m, Moment::Goal));
  CHECK(!r.cine.extendedFor(m, Moment::Corner));
  CHECK(!r.cine.extendedFor(m, Moment::FreeKick));
  // the last quarter of an hour, a goal in it: all of them
  MatchAccess::setHalf(m, 2);
  MatchAccess::setClock(m, 33.0f * 60.0f, 0);  // 78'
  MatchAccess::setScore(m, 1, 0);
  CHECK(m.matchMinute() > 77.9f);
  CHECK(m.matchMinute() < 78.1f);
  CHECK(r.cine.extendedFor(m, Moment::Goal));
  CHECK(r.cine.extendedFor(m, Moment::Corner));
  CHECK(r.cine.extendedFor(m, Moment::FreeKick));
  CHECK(r.cine.extendedFor(m, Moment::Card, false));
  // ... not in a rout (the penalty still)
  MatchAccess::setScore(m, 3, 0);
  CHECK(!r.cine.extendedFor(m, Moment::Goal));
  CHECK(!r.cine.extendedFor(m, Moment::Corner));
  CHECK(r.cine.extendedFor(m, Moment::Penalty));
  // a goal from the 70th minute that levels it or puts a side ahead
  MatchAccess::setScore(m, 1, 1);
  MatchAccess::setClock(m, 26.0f * 60.0f, 0);  // 71'
  CHECK(r.cine.extendedFor(m, Moment::Goal));
  CHECK(!r.cine.extendedFor(m, Moment::Corner));
  // off: nothing, not even a penalty; always: everything, whatever the moment
  r.cine.setPrefs(extendedPrefs(ExtendedLevel::Off));
  CHECK(!r.cine.extendedFor(m, Moment::Penalty));
  CHECK(!r.cine.extendedFor(m, Moment::Card, true));
  r.cine.setPrefs(extendedPrefs(ExtendedLevel::Always));
  MatchAccess::setHalf(m, 1);
  MatchAccess::setClock(m, 60.0f, 0);
  MatchAccess::setScore(m, 4, 0);
  CHECK(r.cine.extendedFor(m, Moment::Corner));
  CHECK(r.cine.extendedFor(m, Moment::Goal));
  // a big match (a final, a title at stake): every moment at the default level
  r.cine.setPrefs(p);
  CHECK(!r.cine.extendedFor(m, Moment::Corner));
  r.cine.setup(render::standVolumes(render::StadiumSpec{}), directorSeed(81), true);
  CHECK(r.cine.bigMatch());
  CHECK(r.cine.extendedFor(m, Moment::Corner));
  CHECK(r.cine.extendedFor(m, Moment::Goal));
  r.cine.setPrefs(extendedPrefs(ExtendedLevel::Off));
  CHECK(!r.cine.extendedFor(m, Moment::Corner));  // off is off
  // in its extended scene a corner is always presented, a free kick in the
  // half it attacks too; the essential presentation shows neither
  r.cine.setPrefs(p);
  int corners = 0, plain = 0;
  for (int serial = 1; serial <= 16; ++serial) {
    corners += r.cine.presents(RestartKind::Corner, serial, 1.0f, false, true) ? 1 : 0;
    plain += r.cine.presents(RestartKind::Corner, serial, 1.0f, false, false) ? 1 : 0;
    CHECK(r.cine.presents(RestartKind::FreeKick, serial, 0.4f, false, true));
  }
  CHECK_EQ(corners, 16);
  CHECK(plain < 16);
  r.cine.setPrefs(extendedPrefs(ExtendedLevel::Important, CinematicLevel::Essential));
  CHECK(!r.cine.presents(RestartKind::Corner, 1, 1.0f, false, true));
  CHECK(!r.cine.presents(RestartKind::FreeKick, 1, 0.4f, false, true));
}

TEST_CASE("cenas estendidas (E3 6.5): gol — comemoração um pouco mais longa, quem sofreu o gol, a torcida por mais tempo e o replay com todos os ângulos") {
  struct Seen {
    ShotLog goal, replay;
    float length = 0.0f, scene = 0.0f, replaySeconds = 0.0f;
    int keeperFrames = 0, keeperSeen = 0;
  };
  auto watch = [](matchday::ExtendedLevel level) {
    Rig r(21, extendedPrefs(level));
    runToPlay(r);
    run(r, 4.0f);
    Match& m = r.m();
    MatchAccess::scoreGoal(m, midfielder(m, 0));
    deliver(r);
    tick(r);
    Seen s;
    REQUIRE(r.cine.scene() == SceneKind::Goal);
    s.length = m.ceremony().length;
    const int keeper = m.ceremony().keeper;
    int frames = 0;
    for (int k = 0; k < 60 * 30 && r.cine.scene() == SceneKind::Goal; ++k, ++frames) {
      s.goal.add(r.cine.view().shot);
      if (r.cine.view().shot == CineShot::GoalConceded && r.cine.shotTime() > 0.25f && keeper >= 0) {
        ++s.keeperFrames;
        const Vector2 kp = r.frame.players[static_cast<size_t>(keeper)].pos;
        s.keeperSeen += onScreen(r, Vector3{kp.x, 0.6f, kp.y}) ? 1 : 0;
      }
      tick(r);
    }
    s.scene = static_cast<float>(frames) / 60.0f;
    frames = 0;
    for (int k = 0; k < 60 * 40 && r.cine.scene() == SceneKind::GoalReplay; ++k, ++frames) {
      tick(r);
      if (r.cine.view().replay) s.replay.add(r.cine.view().shot);
    }
    s.replaySeconds = static_cast<float>(frames) / 60.0f;
    for (int k = 0; k < 60 * 15 && m.phase() != Phase::Play; ++k) tick(r);
    CHECK(m.phase() == Phase::Play);  // and the game goes on
    CHECK_EQ(m.teams[0].score, 1);
    CHECK_EQ(countEvents(r, EventType::Goal), 1);
    return s;
  };
  const Seen off = watch(matchday::ExtendedLevel::Off);
  const Seen ext = watch(matchday::ExtendedLevel::Always);
  off.goal.print("gol, cenas estendidas desligadas");
  ext.goal.print("gol, cena estendida");
  off.replay.print("replay, cenas estendidas desligadas");
  ext.replay.print("replay estendido");
  std::printf("  comemoração %.1f s -> %.1f s, cena %.1f s -> %.1f s, replay %.1f s -> %.1f s; goleiro na tela %d/%d\n", off.length,
              ext.length, off.scene, ext.scene, off.replaySeconds, ext.replaySeconds, ext.keeperSeen, ext.keeperFrames);
  // the celebration a little longer, the beaten side shown, then the scorer again
  CHECK(std::fabs(ext.length - off.length - 1.6f) < 0.05f);
  CHECK(!off.goal.has(CineShot::GoalConceded));
  CHECK(ext.goal.inOrder({CineShot::GoalScorer, CineShot::GoalConceded, CineShot::GoalScorer, CineShot::GoalCrowd}));
  CHECK(ext.goal.seconds(CineShot::GoalConceded) > 1.6f);
  REQUIRE(ext.keeperFrames > 30);
  CHECK(ext.keeperSeen == ext.keeperFrames);
  CHECK(ext.goal.seconds(CineShot::GoalCrowd) > off.goal.seconds(CineShot::GoalCrowd) + 1.0f);
  // more of it, never much more (not slow)
  CHECK(ext.scene > off.scene + 0.5f);
  CHECK(ext.scene < off.scene + 4.5f);
  // one camera more: the low one from the touchline and the slow one round
  // the scorer, both (one of them in turn otherwise)
  CHECK_EQ(ext.replay.shots.size(), off.replay.shots.size() + 1);
  CHECK(ext.replay.has(CineShot::ReplaySide));
  CHECK(ext.replay.has(CineShot::ReplayCinematic));
  CHECK(ext.replay.has(CineShot::ReplayBehindGoal) || ext.replay.has(CineShot::ReplayCloseUp));
  CHECK(ext.replaySeconds < off.replaySeconds + 9.0f);
}

TEST_CASE("cenas estendidas (E3 6.5): pênalti — a reclamação, o lance de novo, a preparação na mesma tela; pular no replay leva o cobrador à marca") {
  {
    // the default (the important moments: a penalty always is one)
    Rig r(44, prefsOf(CinematicLevel::Essential, ReplayLevel::GoalsAndFouls));
    runToPlay(r);
    run(r, 3.0f);
    REQUIRE(r.m().phase() == Phase::Play);
    penaltyFoulInBox(r);
    // (the foul event says it was in the box: what the replay is chosen by)
    bool inBox = false;
    for (const MatchEvent& e : r.events) inBox = inBox || (e.type == EventType::Foul && e.extra == 1);
    CHECK(inBox);
    tick(r);
    REQUIRE(r.cine.scene() == SceneKind::PenaltyProtest);
    int frames = 0;
    for (int k = 0; k < 60 * 12 && r.cine.scene() == SceneKind::PenaltyProtest; ++k, ++frames) tick(r);
    const float protest = static_cast<float>(frames) / 60.0f;
    REQUIRE(r.cine.scene() == SceneKind::FoulReplay);  // the foul again
    CHECK(r.cine.extended());
    CHECK(r.cine.view().holdRestart);
    run(r, 1.0f);
    CHECK(std::string(r.cine.view().skipLabel) == "pular o replay e a preparação");  // what the key does
    ShotLog replay;
    frames = 0;
    for (int k = 0; k < 60 * 20 && r.cine.scene() == SceneKind::FoulReplay; ++k, ++frames) {
      if (r.cine.view().replay) replay.add(r.cine.view().shot);
      tick(r);
    }
    const float again = static_cast<float>(frames) / 60.0f;
    replay.print("o lance do pênalti de novo");
    CHECK(replay.inOrder({CineShot::ReplayBroadcast, CineShot::ReplayBehindGoal, CineShot::ReplayCloseUp}));
    // then the preparation on the same screen (the match camera not back in
    // between), the transition clearing off it
    REQUIRE(r.cine.scene() == SceneKind::PenaltyPrep);
    CHECK(r.handbacks.empty());
    CHECK(r.m().phase() == Phase::Restart);
    CHECK(r.cine.view().wipe > 0.5f);
    run(r, 0.6f);
    CHECK(r.cine.view().wipe < 0.01f);
    frames = 0;
    for (int k = 0; k < 60 * 30 && r.cine.scene() == SceneKind::PenaltyPrep; ++k, ++frames) tick(r);
    const float prep = static_cast<float>(frames) / 60.0f + 0.6f;
    std::printf("  reclamação %.1f s, replay %.1f s, preparação %.1f s\n", protest, again, prep);
    CHECK(again < 11.0f);
    for (int k = 0; k < 60 * 20 && r.m().phase() == Phase::Restart; ++k) tick(r);
    CHECK(r.m().phase() != Phase::Restart);  // taken
  }
  {
    // skipped during the replay: the taker at his mark, nothing more
    Rig r(45, prefsOf(CinematicLevel::Essential, ReplayLevel::GoalsAndFouls));
    runToPlay(r);
    run(r, 3.0f);
    penaltyFoulInBox(r);
    for (int k = 0; k < 60 * 14 && r.cine.scene() != SceneKind::FoulReplay; ++k) tick(r);
    REQUIRE(r.cine.scene() == SceneKind::FoulReplay);
    run(r, 1.5f);
    CHECK(skipScene(r));
    CHECK(!r.cine.active());
    const RestartState& rs = r.m().restart;
    CHECK(rs.stage == PrepStage::Set);
    CHECK(dist(r.m().players[static_cast<size_t>(rs.taker)].body.pos, rs.mark) < 0.01f);
    bool again = false;
    for (int k = 0; k < 60 * 15 && r.m().phase() == Phase::Restart; ++k) {
      tick(r);
      again = again || r.cine.active();
    }
    CHECK(!again);
    CHECK(r.m().phase() != Phase::Restart);
  }
  {
    // the extended scenes off, or the replays of fouls off: no replay
    for (int variant = 0; variant < 2; ++variant) {
      Rig r(46, variant == 0 ? extendedPrefs(matchday::ExtendedLevel::Off, CinematicLevel::Essential)
                             : extendedPrefs(matchday::ExtendedLevel::Always, CinematicLevel::Essential, ReplayLevel::Goals));
      runToPlay(r);
      run(r, 3.0f);
      penaltyFoulInBox(r);
      bool replayed = false;
      for (int k = 0; k < 60 * 14 && r.cine.scene() != SceneKind::PenaltyPrep; ++k) {
        replayed = replayed || r.cine.scene() == SceneKind::FoulReplay;
        tick(r);
      }
      CHECK(!replayed);
      CHECK(r.cine.scene() == SceneKind::PenaltyPrep);
    }
  }
}

TEST_CASE("cenas estendidas (E3 6.5): escanteio — sempre apresentado; depois do braço levantado, a área esperando a cobrança") {
  Rig r(51, extendedPrefs(matchday::ExtendedLevel::Always));
  runToPlay(r);
  run(r, 3.0f);
  Match& m = r.m();
  REQUIRE(m.phase() == Phase::Play);
  const float end = static_cast<float>(m.attackDir(0));
  MatchAccess::startRestart(m, RestartKind::Corner, 0, Vector2{end * (kHalfLength - 0.35f), kHalfWidth - 0.35f});
  for (int k = 0; k < 60 * 20 && !r.cine.active() && m.phase() == Phase::Restart; ++k) tick(r);
  REQUIRE(r.cine.scene() == SceneKind::CornerPrep);
  CHECK(r.cine.extended());
  CHECK(r.cine.view().holdRestart);  // the computer's corner waits for the box
  ShotLog log;
  bool taken = false;
  int boxFrames = 0, boxPlayers = 0, boxSeen = 0, frames = 0;
  for (int k = 0; k < 60 * 25 && r.cine.scene() == SceneKind::CornerPrep; ++k, ++frames) {
    log.add(r.cine.view().shot);
    taken = taken || m.phase() != Phase::Restart;
    if (r.cine.view().shot == CineShot::PrepBox && r.cine.shotTime() > 0.4f) {
      ++boxFrames;
      for (int i = 0; i < render::kScenePlayers; ++i) {
        if (!r.frame.active[static_cast<size_t>(i)] || i == m.restart.taker) continue;
        const Vector2 p = r.frame.players[static_cast<size_t>(i)].pos;
        if (p.x * end > kHalfLength - kPenaltyAreaDepth + 1.0f && std::fabs(p.y) < kPenaltyAreaHalfWidth - 1.0f) {
          ++boxPlayers;
          boxSeen += onScreen(r, Vector3{p.x, 1.0f, p.y}) ? 1 : 0;
        }
      }
    }
    tick(r);
  }
  log.print("escanteio estendido");
  std::printf("  cena %.1f s; jogadores da área na tela %d/%d\n", static_cast<float>(frames) / 60.0f, boxSeen, boxPlayers);
  CHECK(log.inOrder({CineShot::PrepTaker, CineShot::PrepPlacing, CineShot::PrepStepBack, CineShot::PrepSignal, CineShot::PrepBox}));
  CHECK(log.seconds(CineShot::PrepBox) > 1.7f);
  CHECK(log.shots.back() == CineShot::PrepBox);
  CHECK(!taken);
  REQUIRE(boxFrames > 60);
  REQUIRE(boxPlayers > 0);
  CHECK(boxSeen >= boxPlayers * 9 / 10);
  CHECK(static_cast<float>(frames) / 60.0f < 16.0f);
  REQUIRE(!r.handbacks.empty());
  CHECK(r.handbacks.back() == Handback::Smooth);
  for (int k = 0; k < 60 * 15 && m.phase() == Phase::Restart; ++k) tick(r);
  CHECK(m.phase() != Phase::Restart);  // then it is taken
}

TEST_CASE("cenas estendidas (E3 6.5): falta perigosa — depois da barreira, a barreira vista do gol; então a câmera da falta") {
  Rig r(71, extendedPrefs(matchday::ExtendedLevel::Always));
  runToPlay(r);
  run(r, 3.0f);
  Match& m = r.m();
  REQUIRE(m.phase() == Phase::Play);
  const FoulGiven f = foulAt(m, 21.0f, 3.0f);
  REQUIRE(f.victim >= 0);
  deliver(r);
  REQUIRE(m.restart.kind == RestartKind::FreeKick);
  tick(r);
  REQUIRE(r.cine.scene() == SceneKind::FreeKickPrep);
  CHECK(r.cine.extended());
  ShotLog log;
  bool taken = false;
  int viewFrames = 0, wallSeen = 0, ballSeen = 0, takerSeen = 0, frames = 0;
  for (int k = 0; k < 60 * 30 && r.cine.scene() == SceneKind::FreeKickPrep; ++k, ++frames) {
    log.add(r.cine.view().shot);
    taken = taken || m.phase() != Phase::Restart;
    if (r.cine.view().shot == CineShot::PrepGoalView && r.cine.shotTime() > 0.3f) {
      ++viewFrames;
      // the wall from their heads to their legs
      wallSeen += onScreen(r, Vector3{m.restart.wallCenter.x, 1.85f, m.restart.wallCenter.y}) &&
                          onScreen(r, Vector3{m.restart.wallCenter.x, 0.4f, m.restart.wallCenter.y})
                      ? 1
                      : 0;
      // the ball and the taker in the picture, and seen: over or past the wall
      const Vector3 ball{m.ball.pos.x, 0.11f, m.ball.pos.z};
      const Vector2 t = r.frame.players[static_cast<size_t>(m.restart.taker)].pos;
      const Vector3 taker{t.x, 1.4f, t.y};
      bool ballHidden = false, takerHidden = false;
      for (int k = 0; k < m.restart.wallCount; ++k) {
        const int w = m.restart.wall[static_cast<size_t>(k)];
        if (w < 0) continue;
        ballHidden = ballHidden || hiddenBy(r, ball, w);
        takerHidden = takerHidden || hiddenBy(r, taker, w);
      }
      ballSeen += onScreen(r, ball) && !ballHidden ? 1 : 0;
      takerSeen += onScreen(r, taker) && !takerHidden ? 1 : 0;
    }
    tick(r);
  }
  log.print("falta perigosa estendida");
  std::printf("  cena %.1f s; a barreira %d/%d, a bola %d/%d, o cobrador %d/%d\n", static_cast<float>(frames) / 60.0f, wallSeen,
              viewFrames, ballSeen, viewFrames, takerSeen, viewFrames);
  CHECK(log.inOrder({CineShot::FoulDown, CineShot::PrepTaker, CineShot::PrepPlacing, CineShot::PrepWall, CineShot::PrepGoalView}));
  CHECK(log.seconds(CineShot::PrepGoalView) > 1.7f);
  CHECK(!taken);
  REQUIRE(viewFrames > 60);
  CHECK(wallSeen == viewFrames);
  CHECK(ballSeen == viewFrames);
  CHECK(takerSeen == viewFrames);
  CHECK(static_cast<float>(frames) / 60.0f < 20.0f);
  REQUIRE(!r.handbacks.empty());
  CHECK(r.handbacks.back() == Handback::Cut);
  for (int k = 0; k < 60 * 25 && m.phase() == Phase::Restart; ++k) tick(r);
  CHECK(m.phase() != Phase::Restart);
}

namespace {

// Where the ball is, the player nearest to it is brought down by the nearest
// opponent. The rest: a red card's foul, and somebody comes for him (item
// 2.2; match/Clash.hpp).
FoulGiven clashAt(Match& m, int seed, float severity = 1.4f, int clash = 1) {
  auto nearest = [&](int team) {
    int best = -1;
    float bd = 1e9f;
    for (int k = 0; k < kPlayersPerTeam; ++k) {
      const int i = m.first(team) + k;
      const MatchPlayer& p = m.players[static_cast<size_t>(i)];
      if (!p.active || p.keeper) continue;
      if (const float d = dist(p.body.pos, m.ballGround()); d < bd) bd = d, best = i;
    }
    return best;
  };
  FoulGiven f;
  f.victim = nearest(seed % 2);
  f.offender = nearest(1 - seed % 2);
  const Vector2 v = m.players[static_cast<size_t>(f.victim)].body.pos;
  const float a = static_cast<float>(seed);
  m.players[static_cast<size_t>(f.offender)].body.pos = Vector2{v.x + 0.9f * std::cos(a), v.y + 0.9f * std::sin(a)};
  MatchAccess::foul(m, f.offender, f.victim, severity, true, clash);
  return f;
}

void playOn(Rig& r, int seed) {
  runToPlay(r);
  run(r, 2.0f + 0.7f * static_cast<float>(seed % 17));
  for (int k = 0; k < 60 * 60 && r.m().phase() != Phase::Play; ++k) tick(r);
}

bool clashShot(CineShot s) {
  return s == CineShot::ClashArrives || s == CineShot::ClashPair || s == CineShot::ClashGrip || s == CineShot::ClashParted;
}

}  // namespace

// The confrontation is on the screen from the rival's arrival to the card
// (which comes at its end), then the foul again.
TEST_CASE("cinemáticas: o confronto antes do vermelho — a chegada, frente a frente, agarrados, o árbitro no meio, o cartão, o replay") {
  std::map<CineShot, Spoilt> all;
  std::map<CineShot, Framed> framed;
  int seen = 0, one = 0;  // confrontations; frames with one of the two behind the other
  float shortest = 99.0f, longest = 0.0f;
  for (int seed = 1; seed <= 24; ++seed) {
    Rig r(static_cast<uint64_t>(seed), prefsOf(CinematicLevel::Full, ReplayLevel::GoalsAndFouls), 10.0f);
    playOn(r, seed);
    Match& m = r.m();
    REQUIRE(m.phase() == Phase::Play);
    const size_t cards = m.stats.cards.size();  // (some may have been booked already)
    const FoulGiven f = clashAt(m, seed);
    deliver(r);
    if (m.ceremony().clash.rival < 0) {
      // nobody near enough: the card straight away, its scene too
      CHECK_EQ(m.stats.cards.size(), cards + 1);
      tick(r);
      CHECK(r.cine.scene() == SceneKind::Card);
      CHECK(r.cine.view().shot == CineShot::CardTwoShot || r.cine.view().shot == CineShot::CardShown);
      continue;
    }
    ++seen;
    const int rival = m.ceremony().clash.rival;
    CHECK_EQ(m.stats.cards.size(), cards);
    // the match camera keeps the foul for a moment
    float before = 0.0f;
    for (int k = 0; k < 60 && !r.cine.active(); ++k, before += 1.0f / 60.0f) tick(r);
    CHECK(before > 0.3f && before < 0.8f);
    REQUIRE(r.cine.scene() == SceneKind::Card);
    ShotLog log;
    bool shown = false;
    CineShot last = CineShot::None;
    for (int k = 0; k < 60 * 40 && r.cine.scene() == SceneKind::Card; ++k) {
      const CineShot shot = r.cine.view().shot;
      const Ceremony& c = m.ceremony();
      log.add(shot);
      shown = shown || m.stats.cards.size() > cards;
      CHECK(!clashShot(shot) || !shown);  // (the card cuts to its own shot)
      if (clashShot(shot)) {
        Spoilt& s = all[shot];
        if (shot != last) ++s.shots, s.now = 0;
        const bool to = c.clash.stage == ClashStage::Over;  // (the referee turned to him)
        if (shot == CineShot::ClashParted && to) lookAt(r, {f.offender, 22}, {rival, c.clash.holds[0], c.clash.holds[1]}, s);
        else if (shot == CineShot::ClashParted) lookAt(r, {f.offender, rival, 22}, {c.clash.holds[0], c.clash.holds[1]}, s);
        else if (shot == CineShot::ClashArrives) lookAt(r, {f.offender}, {rival}, s);
        else lookAt(r, {f.offender, rival}, {}, s);
        // both of them (the rival once he is there) between the bars, from the waist up
        Framed& fr = framed[shot];
        bool whole = true;
        for (const int who : {f.offender, rival}) {
          if (who == rival && (shot == CineShot::ClashArrives || (shot == CineShot::ClashParted && to))) continue;
          const Body& b = r.frame.players[static_cast<size_t>(who)];
          whole = whole && betweenBars(r, Vector3{b.pos.x, b.height, b.pos.y}) && betweenBars(r, Vector3{b.pos.x, 1.0f, b.pos.y});
        }
        ++fr.frames;
        fr.whole += whole;
        if (shot == CineShot::ClashPair || shot == CineShot::ClashGrip) {
          // neither hides the other
          const Vector3& cam = r.cam.camera().position;
          const Vector2 a = r.frame.players[static_cast<size_t>(f.offender)].pos, b = r.frame.players[static_cast<size_t>(rival)].pos;
          const float off = std::fabs(wrapAngle(angleOf(Vector2{a.x - cam.x, a.y - cam.z}) - angleOf(Vector2{b.x - cam.x, b.y - cam.z})));
          one += off * dist(a, Vector2{cam.x, cam.z}) < 0.32f;
        }
      }
      last = shot;
      tick(r);
    }
    CHECK(log.inOrder({CineShot::ClashArrives, CineShot::ClashPair, CineShot::ClashParted, CineShot::CardShown, CineShot::CardReaction, CineShot::CardSentOff}));
    CHECK(!log.has(CineShot::CardTwoShot));
    for (size_t k = 0; k < log.shots.size(); ++k)
      if (clashShot(log.shots[k])) {
        shortest = std::min(shortest, static_cast<float>(log.frames[k]) / 60.0f);
        longest = std::max(longest, static_cast<float>(log.frames[k]) / 60.0f);
      }
    CHECK_EQ(m.stats.cards.size(), cards + 1);
    // then the foul again: why he was sent off
    CHECK(r.cine.scene() == SceneKind::FoulReplay);
  }
  auto share = [](int n, int of) { return of > 0 ? 100.0f * static_cast<float>(n) / static_cast<float>(of) : 0.0f; };
  std::printf("  %d confrontos; tomadas de %.1f a %.1f s; um atrás do outro em %d quadros\n", seen, shortest, longest, one);
  for (const auto& [shot, s] : all)
    std::printf("  %-28s %3d tomadas: alguém na frente em %4.1f%% dos quadros, na lente em %4.1f%%; inteiros entre as barras em %5.1f%%\n", matchday::cineShotLabel(shot),
                s.shots, share(s.hidden, s.frames), share(s.lens, s.frames), share(framed[shot].whole, framed[shot].frames));
  CHECK(seen >= 20);
  CHECK(shortest > 1.05f);
  CHECK_EQ(one, 0);
  for (const auto& [shot, s] : all) {
    // (the others run over to them, the referee too, some across the picture:
    // 6% of the frames over 640 of them)
    CHECK(share(s.hidden, s.frames) < (shot == CineShot::ClashArrives || shot == CineShot::ClashPair ? 16.0f : 3.0f));
    CHECK(share(s.lens, s.frames) < 4.0f);
    CHECK(share(framed[shot].whole, framed[shot].frames) > 97.0f);
  }
}

TEST_CASE("cinemáticas: pular o confronto — só depois de 2,5 s; o cartão dado uma vez, e o replay da falta logo em seguida") {
  for (int seed = 1; seed <= 8; ++seed) {
    Rig r(static_cast<uint64_t>(seed), prefsOf(CinematicLevel::Full, ReplayLevel::GoalsAndFouls), 10.0f);
    playOn(r, seed);
    Match& m = r.m();
    const FoulGiven f = clashAt(m, seed);
    deliver(r);
    if (m.ceremony().clash.rival < 0) continue;
    for (int k = 0; k < 60 && !r.cine.active(); ++k) tick(r);
    REQUIRE(r.cine.scene() == SceneKind::Card);
    run(r, 2.2f);
    CHECK(!r.cine.view().skippable);
    CHECK(!skipScene(r));
    run(r, 0.4f + 0.9f * static_cast<float>(seed - 1));
    REQUIRE(r.cine.scene() == SceneKind::Card);
    CHECK(skipScene(r));
    // no picture of the match in between: the transition to the replay straight away
    CHECK(r.cine.scene() == SceneKind::FoulReplay);
    CHECK(m.ceremony().kind != CeremonyKind::Card);
    CHECK(!m.players[static_cast<size_t>(f.offender)].active);
    tick(r);
    CHECK(r.cine.scene() == SceneKind::FoulReplay);
    CHECK_EQ(m.stats.cards.size(), static_cast<size_t>(1));
    for (int k = 0; k < 60 * 60 && m.phase() != Phase::Play; ++k) tick(r);
    CHECK(m.phase() == Phase::Play);
    CHECK_EQ(m.stats.cards.size(), static_cast<size_t>(1));
  }
  // the scenes switched off: the match camera stays, the card is given all the same
  Rig r(5, prefsOf(CinematicLevel::Off, ReplayLevel::Off), 10.0f);
  playOn(r, 5);
  clashAt(r.m(), 5);
  deliver(r);
  for (int k = 0; k < 60 * 60 && r.m().phase() != Phase::Play; ++k) {
    tick(r);
    CHECK(!r.cine.active());
  }
  CHECK_EQ(r.m().stats.cards.size(), static_cast<size_t>(1));
  CHECK(r.m().phase() == Phase::Play);
}

TEST_CASE("cinemáticas: cartões — nenhuma tomada relâmpago, perto da linha ou com o árbitro já ao lado") {
  int scenes = 0, byLine = 0;
  float shortest = 99.0f;
  for (int seed = 1; seed <= 60; ++seed) {
    Rig r(static_cast<uint64_t>(seed), prefsOf(CinematicLevel::Full, ReplayLevel::Off), 10.0f);
    playOn(r, seed);
    Match& m = r.m();
    REQUIRE(m.phase() == Phase::Play);
    // half of them by a touchline or a goal line: the way off is short
    const bool line = seed % 2 == 0;
    if (line) {
      const float side = seed % 4 == 0 ? 1.0f : -1.0f;
      const Vector2 at = seed % 3 == 0 ? Vector2{side * (kHalfLength - 1.5f), 14.0f} : Vector2{6.0f, side * (kHalfWidth - 1.5f)};
      for (int i = 0; i < 2 * kPlayersPerTeam; ++i) {
        // (the two of them there, whoever was there somewhere else)
        Body& b = m.players[static_cast<size_t>(i)].body;
        if (dist(b.pos, at) < 3.0f) b.pos = Vector2{0.0f, 3.0f * static_cast<float>(i - 11)};
      }
      const int v = midfielder(m, seed % 2), o = midfielder(m, 1 - seed % 2);
      m.players[static_cast<size_t>(v)].body.pos = at;
      m.players[static_cast<size_t>(o)].body.pos = Vector2{at.x - 0.9f, at.y};
      MatchAccess::foul(m, o, v, seed % 3 == 1 ? 0.9f : 1.4f, true, seed % 3 == 0 ? 1 : -1);
      ++byLine;
    } else {
      clashAt(m, seed, seed % 3 == 1 ? 0.9f : 1.4f, seed % 3 == 0 ? 1 : -1);
    }
    deliver(r);
    for (int k = 0; k < 60 && !r.cine.active(); ++k) tick(r);
    REQUIRE(r.cine.scene() == SceneKind::Card);
    ++scenes;
    // (a cut: another shot, or the same one from somewhere else)
    CineShot shot = CineShot::None;
    Vector3 was{0.0f, 0.0f, 0.0f};
    int frames = 0;
    auto over = [&] {
      if (shot == CineShot::None) return;
      const float secs = static_cast<float>(frames) / 60.0f;
      if (secs < 1.0f) std::printf("    semente %d: %s so por %.2f s\n", seed, matchday::cineShotLabel(shot), secs);
      CHECK(secs > 1.0f);
      shortest = std::min(shortest, secs);
    };
    for (int k = 0; k < 60 * 40 && r.cine.scene() == SceneKind::Card; ++k) {
      const Vector3 cam = r.cam.camera().position;
      const float jump = std::hypot(cam.x - was.x, cam.y - was.y, cam.z - was.z);
      if (r.cine.view().shot != shot || jump > 1.0f) {
        over();
        shot = r.cine.view().shot;
        frames = 0;
      }
      was = cam;
      ++frames;
      tick(r);
    }
    over();
    CHECK(r.cine.scene() != SceneKind::Card);
  }
  std::printf("  %d cenas (%d junto a uma linha); a tomada mais curta: %.2f s\n", scenes, byLine, shortest);
}

// The foul again (item 2.5: the player must be able to see why the referee
// decided so): a natural duel, and from every camera both of them from head
// to foot, before it, as it happens and where the one brought down ends up.
TEST_CASE("cinemáticas: replay da falta — quem fez e quem sofreu inteiros na tela em todas as câmeras, um ao lado do outro") {
  struct Shown {
    int shots = 0, frames = 0, victim = 0, offender = 0, near = 0, behind = 0, covered = 0;
    float size = 0.0f;
    int sized = 0;
  };
  std::map<CineShot, Shown> all;
  int fouls = 0;
  for (int seed = 1; seed <= 30; ++seed) {
    Rig r(static_cast<uint64_t>(seed), prefsOf(CinematicLevel::Full, ReplayLevel::GoalsAndFouls), 10.0f);
    playOn(r, seed);
    Match& m = r.m();
    // two opponents beside each other at the ball
    FoulGiven f;
    for (int k = 0; k < 60 * 60 && f.victim < 0; ++k) {
      tick(r);
      if (m.phase() != Phase::Play || r.cine.active()) continue;
      for (int i = 0; i < 2 * kPlayersPerTeam && f.victim < 0; ++i)
        for (int j = 0; j < 2 * kPlayersPerTeam; ++j) {
          const MatchPlayer &v = m.players[static_cast<size_t>(i)], &o = m.players[static_cast<size_t>(j)];
          if (!v.active || !o.active || v.keeper || o.keeper || v.team == o.team || v.body.act != Act::None || o.body.act != Act::None) continue;
          if (dist(v.body.pos, m.ballGround()) > 1.5f || dist(v.body.pos, o.body.pos) > 1.3f) continue;
          f.victim = i, f.offender = j;
          break;
        }
    }
    if (f.victim < 0) continue;
    MatchAccess::foul(m, f.offender, f.victim, 0.9f, seed % 3 != 0);  // (one in three stays on his feet)
    deliver(r);
    for (int k = 0; k < 60 * 30 && !r.cine.view().replay; ++k) {
      if (r.cine.scene() == SceneKind::Card) r.cine.skip(m);
      tick(r);
    }
    REQUIRE(r.cine.scene() == SceneKind::FoulReplay);
    ++fouls;
    int cut = -1;
    for (int k = 0; k < 60 * 40 && r.cine.view().replay; ++k, tick(r)) {
      if (r.cine.replaySegment() < 0) continue;
      Shown& s = all[r.cine.view().shot];
      if (r.cine.replaySegment() != cut) cut = r.cine.replaySegment(), ++s.shots;
      const Camera3D& cam = r.cam.camera();
      const Vector2 c{cam.position.x, cam.position.z};
      const Body &v = r.frame.players[static_cast<size_t>(f.victim)], &o = r.frame.players[static_cast<size_t>(f.offender)];
      auto whole = [&](const Body& b) {
        const bool down = b.act == Act::Fall || b.act == Act::Slide;
        return onScreen(r, Vector3{b.pos.x, 0.05f, b.pos.y}) && onScreen(r, Vector3{b.pos.x, down ? 0.4f : b.height, b.pos.y});
      };
      ++s.frames;
      s.victim += whole(v) ? 1 : 0;
      if (dist(v.pos, o.pos) < 10.0f) ++s.near, s.offender += whole(o) ? 1 : 0;
      if (v.act != Act::Fall) {
        const Vector3 foot = render::screenPoint(cam, Vector3{v.pos.x, 0.0f, v.pos.y}, 16.0f / 9.0f);
        const Vector3 head = render::screenPoint(cam, Vector3{v.pos.x, v.height, v.pos.y}, 16.0f / 9.0f);
        s.size += std::fabs(head.y - foot.y), ++s.sized;
      }
      if (cam.position.y > 4.0f) continue;  // (from above nobody is hidden)
      const Vector2 toV{v.pos.x - c.x, v.pos.y - c.y}, toO{o.pos.x - c.x, o.pos.y - c.y};
      if (std::fabs(cross(toV, toO)) / std::max({len(toV), len(toO), 0.5f}) < 0.25f) ++s.behind;
      bool covered = false;
      for (int i = 0; i < render::kSceneFigures; ++i) {
        if (i == f.victim || i == f.offender || (i < render::kScenePlayers && !r.frame.active[static_cast<size_t>(i)])) continue;
        const Vector2 q = i < render::kScenePlayers ? r.frame.players[static_cast<size_t>(i)].pos
                                                    : r.frame.officials[static_cast<size_t>(i - render::kScenePlayers)].pos;
        const Vector2 to{q.x - c.x, q.y - c.y};
        const float d = len(to);
        covered = covered || (d < len(toV) - 0.3f && std::fabs(cross(to, toV)) / len(toV) < 0.24f && dot(to, toV) > 0.0f);
      }
      s.covered += covered ? 1 : 0;
    }
  }
  CHECK(fouls >= 24);
  for (const auto& [shot, s] : all) {
    const float n = static_cast<float>(std::max(1, s.frames));
    std::printf("  %-22s %2d vezes: quem sofreu inteiro em %.1f%% dos quadros, quem fez em %.1f%%; um atrás do outro %.1f%%, coberto por outro %.1f%%; "
                "%.0f%% da altura da tela\n",
                matchday::cineShotLabel(shot), s.shots, 100.0f * static_cast<float>(s.victim) / n,
                100.0f * static_cast<float>(s.offender) / static_cast<float>(std::max(1, s.near)), 100.0f * static_cast<float>(s.behind) / n,
                100.0f * static_cast<float>(s.covered) / n, 100.0f * s.size / static_cast<float>(std::max(1, s.sized)));
    CHECK(static_cast<float>(s.victim) > 0.98f * n);
    CHECK(static_cast<float>(s.offender) > 0.97f * static_cast<float>(s.near));
    CHECK(static_cast<float>(s.behind) < 0.08f * n);
    CHECK(static_cast<float>(s.covered) < 0.08f * n);
    // near enough to see it
    CHECK(s.size / static_cast<float>(std::max(1, s.sized)) > (shot == CineShot::ReplayBroadcast ? 0.14f : 0.25f));
  }
  CHECK(all.count(CineShot::ReplayBroadcast) == 1 && all.count(CineShot::ReplayReverse) == 1 && all.count(CineShot::ReplayCloseUp) == 1);
}

// The taker going to the ball, picking it up and putting it down: all of him
// in the picture as he runs by or bends down to it, with nobody in front of
// him (the assistant on the line, players going back to their places).
TEST_CASE("cinemáticas: lateral e falta — o cobrador inteiro na tela, também correndo e agachado, e ninguém na frente dele") {
  std::map<CineShot, Spoilt> clear;
  std::map<CineShot, Framed> framed;
  int throwIns = 0, freeKicks = 0;
  float shortest = 99.0f;
  for (int seed = 1; seed <= 120; ++seed) {
    Rig r(static_cast<uint64_t>(seed), prefsOf(CinematicLevel::Full, ReplayLevel::Off), 10.0f);
    playOn(r, seed);
    Match& m = r.m();
    REQUIRE(m.phase() == Phase::Play);
    const bool line = seed % 2 == 0;
    if (line) MatchAccess::startRestart(m, RestartKind::ThrowIn, seed % 4 / 2, Vector2{m.ballGround().x, m.ballGround().y >= 0.0f ? kHalfWidth : -kHalfWidth});
    else foulAt(m, 24.0f + 1.5f * static_cast<float>(seed % 20), static_cast<float>(seed % 11) - 5.0f, 0.5f);
    deliver(r);
    const SceneKind scene = line ? SceneKind::ThrowInPrep : SceneKind::FreeKickPrep;
    for (int k = 0; k < 60 && !r.cine.active(); ++k) tick(r);
    if (r.cine.scene() != scene) continue;  // (a throw-in has its scene now and then)
    ++(line ? throwIns : freeKicks);
    CineShot last = CineShot::None;
    ShotLog log;
    for (int k = 0; k < 60 * 20 && r.cine.scene() == scene; ++k, tick(r)) {
      const CineShot shot = r.cine.view().shot;
      log.add(shot);
      if (shot != CineShot::PrepTaker && shot != CineShot::PrepPickUp) {
        last = shot;
        continue;
      }
      const int who = m.restart.taker;
      REQUIRE(who >= 0);
      if (shot != last) ++clear[shot].shots, clear[shot].now = 0;
      last = shot;
      lookAt(r, {who}, {}, clear[shot]);
      const Body& b = r.frame.players[static_cast<size_t>(who)];
      // from head to foot; picking the ball up: him (as low as his hips when
      // he is down there) and the ball
      const Vector3 ball = b.holdingBall ? match::hold::ballPoint(b, false) : r.frame.ball.pos;
      const bool down = ball.y < 0.8f, picks = shot == CineShot::PrepPickUp;
      Framed& q = framed[shot];
      ++q.frames;
      if (onScreen(r, Vector3{b.pos.x, picks && down ? 0.9f : b.height, b.pos.y}) && onScreen(r, picks ? ball : Vector3{b.pos.x, 0.0f, b.pos.y})) ++q.whole;
    }
    shortest = std::min(shortest, log.shortest());
  }
  std::printf("  %d laterais e %d faltas; a tomada mais curta %.2f s\n", throwIns, freeKicks, shortest);
  CHECK(shortest > 0.95f);
  CHECK(throwIns >= 6);
  CHECK(freeKicks >= 20);
  for (const auto& [shot, s] : clear) {
    const float n = static_cast<float>(std::max(1, s.frames));
    const Framed& q = framed[shot];
    std::printf("  %-18s %2d tomadas: inteiro em %.1f%% dos quadros, coberto em %.1f%%, alguém na lente em %.1f%%\n", matchday::cineShotLabel(shot), s.shots,
                100.0f * static_cast<float>(q.whole) / n, 100.0f * static_cast<float>(s.hidden) / n, 100.0f * static_cast<float>(s.lens) / n);
    CHECK(static_cast<float>(q.whole) > 0.95f * n);
    CHECK(static_cast<float>(s.hidden) < 0.05f * n);
    CHECK(static_cast<float>(s.lens) < 0.03f * n);
  }
}

// The corner's ball picked up and carried to the arc: he bends down to it
// facing out of the pitch and turns to the flag with it, and the camera is
// where the ball is seen all the time, never behind his back.
TEST_CASE("cinemáticas: escanteio — a bola nas mãos à vista, nunca atrás das costas do cobrador, nos quatro cantos") {
  Spoilt clear;
  int corners = 0, held = 0, behind = 0, frames = 0, whole = 0, flagged = 0;
  std::array<int, 4> each{};
  for (int seed = 1; seed <= 48; ++seed) {
    Rig r(static_cast<uint64_t>(seed), prefsOf(CinematicLevel::Full, ReplayLevel::Off), 10.0f);
    playOn(r, seed);
    Match& m = r.m();
    REQUIRE(m.phase() == Phase::Play);
    const int team = seed % 4 / 2;
    const float end = static_cast<float>(m.attackDir(team)), side = seed % 2 == 0 ? 1.0f : -1.0f;
    MatchAccess::startRestart(m, RestartKind::Corner, team, Vector2{end * (kHalfLength - 0.35f), side * (kHalfWidth - 0.35f)});
    for (int k = 0; k < 60 * 20 && !r.cine.active() && m.phase() == Phase::Restart; ++k) tick(r);
    if (r.cine.scene() != SceneKind::CornerPrep) continue;
    ++corners, ++each[static_cast<size_t>(seed % 4)];
    ++clear.shots, clear.now = 0;
    for (int k = 0; k < 60 * 20 && r.cine.scene() == SceneKind::CornerPrep; ++k, tick(r)) {
      if (r.cine.view().shot != CineShot::PrepPickUp) continue;
      const int who = m.restart.taker;
      REQUIRE(who >= 0);
      lookAt(r, {who}, {}, clear);
      const Body& b = r.frame.players[static_cast<size_t>(who)];
      const Vector3 ball = b.holdingBall ? match::hold::ballPoint(b, false) : r.frame.ball.pos;
      ++frames;
      if (onScreen(r, ball) && onScreen(r, Vector3{b.pos.x, ball.y < 0.8f ? 0.9f : b.height, b.pos.y})) ++whole;
      // (behind his back: more than 105 degrees from the way he faces)
      const Vector3 c = r.cam.camera().position;
      if (std::fabs(wrapAngle(angleOf(Vector2{c.x - b.pos.x, c.z - b.pos.y}) - b.facing)) > 105.0f * DEG2RAD) ++behind;
      if (b.holdingBall && ball.y > 0.8f) ++held;
      // (the flag, whichever way the wind blows it, over his chest or face)
      if (match::segmentDistance(Vector2{end * kHalfLength, side * kHalfWidth}, Vector2{c.x, c.z}, b.pos) < 0.4f) ++flagged;
    }
  }
  const float n = static_cast<float>(std::max(1, frames));
  std::printf("  %d escanteios (%d, %d, %d, %d por canto): visto de costas em %.1f%% dos quadros, atrás da bandeirinha em %.1f%%; ele e a bola na tela em %.1f%%, coberto em %.1f%%, alguém na lente em %.1f%%\n",
              corners, each[0], each[1], each[2], each[3], 100.0f * static_cast<float>(behind) / n, 100.0f * static_cast<float>(flagged) / n, 100.0f * static_cast<float>(whole) / n, 100.0f * static_cast<float>(clear.hidden) / n,
              100.0f * static_cast<float>(clear.lens) / n);
  for (int k : each) CHECK(k >= 5);
  CHECK(held > 20 * corners);
  CHECK(static_cast<float>(behind) < 0.05f * n);
  CHECK(static_cast<float>(flagged) < 0.05f * n);
  CHECK(static_cast<float>(whole) > 0.95f * n);
  CHECK(static_cast<float>(clear.hidden) < 0.05f * n);
  CHECK(static_cast<float>(clear.lens) < 0.03f * n);
}
