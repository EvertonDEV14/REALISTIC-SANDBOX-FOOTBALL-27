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
//  - the preparation of a penalty is always shown before the kick; corners
//    and goal kicks often, by the match's seed; skipping puts the taker at
//    his mark;
//  - the end of the half ends everything; the hold on the restart has a
//    limit, so nothing waits for good.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <vector>

#include "TestFramework.hpp"
#include "controls/Bindings.hpp"
#include "controls/HumanController.hpp"
#include "leagues/Database.hpp"
#include "match/Match.hpp"
#include "match/MatchAccess.hpp"
#include "match/Tactics.hpp"
#include "match/TeamSheetBuilder.hpp"
#include "matchday/Cinematics.hpp"
#include "matchday/MatchSession.hpp"
#include "render/MatchCamera.hpp"
#include "render/StadiumModel.hpp"
#include "storage/Settings.hpp"

using namespace rsf;
using namespace rsf::match;
using matchday::CinematicDirector;
using matchday::CinematicLevel;
using matchday::CinematicPrefs;
using matchday::CineShot;
using matchday::CineView;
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

MatchConfig cineConfig(uint64_t seed) {
  Database& db = cineDb();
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
  explicit Rig(uint64_t seed, CinematicPrefs prefs = CinematicPrefs{})
      : session(cineConfig(seed)), map(controls::defaultControls()) {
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

// The shots in the order they were shown (each once while it lasted).
struct ShotLog {
  std::vector<CineShot> shots;
  void add(CineShot s) {
    if (s != CineShot::None && (shots.empty() || shots.back() != s)) shots.push_back(s);
  }
  int index(CineShot s) const {
    for (size_t k = 0; k < shots.size(); ++k)
      if (shots[k] == s) return static_cast<int>(k);
    return -1;
  }
  bool has(CineShot s) const { return index(s) >= 0; }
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
    for (CineShot s : shots) std::printf(" [%s]", matchday::cineShotLabel(s));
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

  auto rate = [](const CinematicDirector& d, RestartKind kind, float depth) {
    int n = 0;
    for (int serial = 1; serial <= 4000; ++serial) n += d.presents(kind, serial, depth) ? 1 : 0;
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
  CHECK(rate(full, RestartKind::FreeKick, 0.5f) == 0.0f);
  CHECK(rate(full, RestartKind::Kickoff, 0.0f) == 0.0f);

  CinematicDirector essential;
  essential.setPrefs(prefsOf(CinematicLevel::Essential, ReplayLevel::GoalsAndFouls));
  essential.setup(render::StandVolumes{}, 1234);
  CHECK(rate(essential, RestartKind::Penalty, 1.0f) == 1.0f);
  CHECK(rate(essential, RestartKind::Corner, 1.0f) == 0.0f);
  CHECK(rate(essential, RestartKind::ThrowIn, 0.7f) == 0.0f);

  CinematicDirector off;
  off.setPrefs(prefsOf(CinematicLevel::Off, ReplayLevel::Off));
  off.setup(render::StandVolumes{}, 1234);
  CHECK(rate(off, RestartKind::Penalty, 1.0f) == 0.0f);
  CHECK(rate(off, RestartKind::Corner, 1.0f) == 0.0f);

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
  for (int k = 0; k < 60 * 30 && r.cine.scene() == SceneKind::FoulReplay; ++k) {
    const CineView& v = r.cine.view();
    wipeMax = std::max(wipeMax, v.wipe);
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
    // a close angle is close: the striker large in the image, not far off
    bool ok = close ? onScreen(Vector3{who.x, 1.0f, who.y}) && camDist < 10.0f &&
                          (match::dist(who, Vector2{ball.x, ball.z}) > 2.0f || onScreen(ball))
                    : onScreen(ball);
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

TEST_CASE("cinemáticas: o replay de um gol de chute mostra a bola em todos os ângulos (o chute, o voo, a rede)") {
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
        std::printf("  semente %llu, %.0f m, ângulo %d (%s): o assunto na imagem em %.0f%% de %d quadros\n",
                    static_cast<unsigned long long>(seed), out, static_cast<int>(i), matchday::cineShotKey(log.shots[i]),
                    100.0f * share, log.frames[i]);
        CHECK(share > 0.95f);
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

TEST_CASE("cinemáticas: pênalti — a preparação é sempre apresentada (cobrador, bola, goleiro) e o chute espera por ela") {
  auto award = [](Rig& r) {
    runToPlay(r);
    run(r, 3.0f);
    Match& m = r.m();
    MatchAccess::startRestart(m, RestartKind::Penalty, 0,
                              Vector2{static_cast<float>(m.attackDir(0)) * (kHalfLength - 11.0f), 0.0f});
    REQUIRE(m.phase() == Phase::Restart);
  };
  {
    Rig r(41, prefsOf(CinematicLevel::Essential, ReplayLevel::GoalsAndFouls));
    award(r);
    tick(r);
    REQUIRE(r.cine.scene() == SceneKind::PenaltyPrep);
    CHECK(r.cine.view().holdRestart);
    ShotLog log;
    bool taken = false;
    for (int k = 0; k < 60 * 20 && r.cine.scene() == SceneKind::PenaltyPrep; ++k) {
      log.add(r.cine.view().shot);
      taken = taken || r.m().phase() != Phase::Restart;
      tick(r);
    }
    log.print("pênalti");
    CHECK(log.inOrder({CineShot::PrepTaker, CineShot::PrepBall, CineShot::PrepKeeper}));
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
    REQUIRE(r.cine.scene() == SceneKind::PenaltyPrep);
    CHECK(skipScene(r));
    CHECK(!r.cine.active());
    const RestartState& rs = r.m().restart;
    REQUIRE(rs.taker >= 0);
    CHECK(dist(r.m().players[static_cast<size_t>(rs.taker)].body.pos, rs.mark) < 0.01f);  // at his mark at once
    REQUIRE(!r.handbacks.empty());
    CHECK(r.handbacks.back() == Handback::Cut);
  }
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
    tick(r);
    REQUIRE(r.cine.scene() == SceneKind::CornerPrep);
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
    CHECK(!r.cine.active());
    REQUIRE(!r.handbacks.empty());
    CHECK(r.handbacks.back() == Handback::Smooth);
    for (int k = 0; k < 60 * 20 && m.phase() == Phase::Restart; ++k) tick(r);
    CHECK(m.phase() != Phase::Restart);  // taken
  }
  CHECK(cornerDone);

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
    CHECK(!r.cine.active());
    REQUIRE(!r.handbacks.empty());
    CHECK(r.handbacks.back() == Handback::Smooth);
    for (int k = 0; k < 60 * 25 && m.phase() == Phase::Restart; ++k) tick(r);
    CHECK(m.phase() != Phase::Restart);
  }
  CHECK(goalKickDone);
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
