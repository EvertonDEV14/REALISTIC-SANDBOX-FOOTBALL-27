// The cinematic presentation of a match (Etapa 3, items 2, 3, 7, 10, 11, 12
// and 13): the scenes the broadcast cuts to when play stops, and the one way
// to skip them.
//
//  - a card: the referee and the player, the card shown, his reaction, him
//    walking away (sent off: leaving the pitch, more dramatic), then the foul
//    again from other cameras;
//  - a goal: the scorer running to celebrate, his teammates round him, the
//    scoring team's fans, a transition with the competition's logo, the goal
//    again from several cameras, back to the game;
//  - a big chance missed: the shooter's reaction (the decisive one: on the
//    grass, held longer);
//  - the preparation of set pieces: corners (often, a hand-held camera, the
//    ball put down in the arc, the walk back), throw-ins (now and then), goal
//    kicks (the keeper fetching the ball, putting it down, walking back),
//    penalties (always) and free kicks (a shot at goal always, the others
//    now and then, more often the nearer the goal: the player brought down
//    and the referee just after the foul, the taker going to the ball, the
//    ball put down on the spot, the wall and the keeper from behind it).
//
// What happens in those moments is the match's own (MatchCeremony.cpp,
// MatchPrep.cpp): this director only chooses the cameras, the depth of field
// and the overlays, holds the restart while a scene is on screen
// (Match::setPresentationHold) and freezes the match while a replay shows the
// past (ReplayRecorder), so that nothing of the match has to be put back
// afterwards. Skipping ends the scene at once and finishes, in the match,
// what the scene was showing (the ceremony, the preparation) with the
// match's own skip; a card cannot be skipped in its first 2.5 seconds. The
// match clock is not its business either: it tells the match what is on
// screen (Match::setPresentation) and the match's clock decides (a scene at
// one game second a real second, a replay stopped: Match::clockMode).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "match/Match.hpp"
#include "matchday/Replay.hpp"
#include "render/DepthOfField.hpp"
#include "render/MatchCamera.hpp"
#include "render/MatchScene.hpp"
#include "render/StadiumModel.hpp"

namespace rsf::matchday {

// Configurações > Partida.
enum class CinematicLevel : uint8_t {
  Off,        // no cinematic camera: the match camera shows everything
  Essential,  // cards, goals, decisive misses and penalties
  Full,       // also the other misses and the preparation of free kicks, corners, throw-ins and goal kicks
};
enum class ReplayLevel : uint8_t { Off, Goals, GoalsAndFouls };
struct CinematicPrefs {
  CinematicLevel scenes = CinematicLevel::Full;
  ReplayLevel replays = ReplayLevel::GoalsAndFouls;
};
CinematicLevel cinematicLevelFromKey(const std::string& key);  // "off" | "essential" | "full"
ReplayLevel replayLevelFromKey(const std::string& key);        // "off" | "goals" | "all"

enum class SceneKind : uint8_t {
  None,
  Card,          // the card shown, the reaction, the walk away (sent off: off the pitch)
  FoulReplay,    // the foul again, after the card
  Goal,          // the scorer, his teammates, the fans
  GoalReplay,    // the logo, the goal from several cameras, back to the game
  Miss,          // a big chance missed: the reaction
  CornerPrep,
  ThrowInPrep,
  GoalKickPrep,
  PenaltyPrep,
  FreeKickPrep,  // a foul's free kick: the player brought down, the taker, the ball, the wall
};
const char* sceneKindLabel(SceneKind k);

enum class CineShot : uint8_t {
  None,
  CardTwoShot,      // the referee walking up to the player
  CardShown,        // over the player's shoulder: the referee holding up the card
  CardReaction,     // close on the player
  CardWalkAway,     // him walking away
  CardSentOff,      // sent off: walking off the pitch
  GoalScorer,       // the scorer running to celebrate
  GoalRun,          // the player's scorer, run where he wants (the camera follows him)
  GoalTeammates,    // the teammates round him
  GoalCrowd,        // the scoring team's fans
  ReplayBroadcast,  // the replays' cameras
  ReplayBehindGoal,
  ReplaySide,
  ReplayCloseUp,
  ReplayCinematic,
  ReplayReverse,    // the foul from the other side
  MissReaction,
  MissDecisive,
  PrepTaker,        // the taker walking up / fetching the ball
  PrepPlacing,      // close on the ball being put down
  PrepStepBack,     // the walk back to the start of the run-up
  PrepKeeper,       // a penalty: the keeper on his line
  PrepBall,         // a penalty: the ball on the spot
  PrepPickUp,       // a throw-in: the ball picked up
  FoulDown,         // a free kick: the player brought down, the referee coming over
  PrepWall,         // a free kick: the wall and the keeper, from behind the ball
};
const char* cineShotLabel(CineShot s);  // "Câmera atrás do gol"...
const char* cineShotKey(CineShot s);    // "replay-behind"... (the screenshot tour's names)

// What the screen does in this frame.
struct CineView {
  SceneKind scene = SceneKind::None;
  CineShot shot = CineShot::None;
  bool camera = false;       // the cinematic camera is on screen (the match camera waits)
  bool replay = false;       // the frame comes from the replay (fillReplay)
  bool freeze = false;       // the match is held still (a replay and its transitions)
  bool holdRestart = false;  // the restart (the kick-off) waits while this is shown
  // The player moves somebody in the scene (the scorer of his goal, item 6.1
  // of the official Etapa 3): his input goes on, "up" towards `controlYaw`
  // (as with the match camera), the hint `controlLabel` on its key.
  bool control = false;
  float controlYaw = 0.0f;
  const char* controlLabel = "";
  float letterbox = 0.0f;    // 0..1 the black bars of the cinematic shots
  float vignette = 0.0f;     // 0..1 the darkened edges of the dramatic ones
  float wipe = 0.0f;         // 0..1 the logo transition covering the screen
  float replaySpeed = 1.0f;  // 1 normal, < 1 slow motion
  float replayProgress = 0.0f;
  render::DofParams dof;
  bool skippable = false;
  const char* skipLabel = "";
  float lockLeft = 0.0f;  // a card: seconds until it can be skipped
};

// The match camera after a scene: eased back from the last shot, or a cut
// (the screen was covered by the transition, or people were moved).
enum class Handback : uint8_t { None, Smooth, Cut };

class CinematicDirector {
 public:
  static constexpr float kCardLock = 2.5f;  // a card scene cannot be skipped before

  // What it has on screen, as the match clock sees it (given to the match
  // with the hold every frame): nothing, a scene (1:1), a replay (stopped).
  match::Presentation presentationNow() const;

  // The stands (the fans of each side, the crowd shot) and the match seed
  // (which set pieces are presented: the same seed, the same choices).
  void setup(const render::StandVolumes& stands, uint32_t seed);
  void setPrefs(const CinematicPrefs& p) { prefs_ = p; }
  const CinematicPrefs& prefs() const { return prefs_; }

  // The events of this frame (a foul: kept for the replay of its card).
  void onEvents(const std::vector<match::MatchEvent>& events, const match::Match& m);
  // Advances the scene (or starts one: a goal or a card the match has just
  // recorded, a miss, a set piece, a replay that was waiting), keeps the
  // replays' clips, moves the camera while a scene has it and holds the
  // match's restart while one is shown. `live`: the match as it is drawn
  // now (interpolated).
  void update(match::Match& m, const ReplayRecorder& rec, const render::SceneFrame& live, render::MatchCamera& cam,
              float dt, float aspect);
  // The skip key: ends what is shown (and, in the match, what it showed).
  // False when there is nothing to skip now (or a card in its first 2.5 s).
  bool skip(match::Match& m);
  // Everything ends at once, nothing pending (the half-time, the tour).
  void stop(match::Match& m);

  const CineView& view() const { return view_; }
  bool active() const { return scene_ != SceneKind::None; }
  SceneKind scene() const { return scene_; }
  float sceneTime() const { return sceneT_; }
  float shotTime() const { return shotT_; }
  // The replay's frame: everybody where they were at the moment shown.
  void fillReplay(render::SceneFrame& f) const;
  const ReplayClip& clip() const { return clip_; }
  float replayTime() const { return playT_; }
  // Set when a scene has just ended (read once).
  Handback takeHandback() {
    Handback h = handback_;
    handback_ = Handback::None;
    return h;
  }
  // Which set pieces are presented (the same seed, the same choices).
  // `shooting`: a direct free kick close enough to shoot (always shown).
  bool presents(match::RestartKind kind, int serial, float attackDepth, bool shooting = false) const;
  int restartsSeen() const { return restartSerial_; }
  // The replays waiting for their moment.
  bool goalReplayPending() const { return goalReplayNext_; }
  bool foulReplayPending() const { return foulReplayNext_; }
  // The replay's camera on screen (0 the first), -1 when none is playing.
  int replaySegment() const;
  // The screenshot tour: the next set piece (a corner, a throw-in, a goal
  // kick, a free kick) is presented whatever the match's seed would choose.
  void presentNext() { presentNext_ = true; }

 private:
  struct Segment {
    CineShot shot = CineShot::None;
    float from = 0.0f, to = 0.0f, speed = 1.0f;
  };
  struct Memo {  // a foul or a goal, kept for its replay
    float time = -1.0f;
    int player = -1, other = -1, team = -1, end = 1;
    bool penalty = false, captured = false;
    ReplayClip clip;
  };
  // A replay: the transition over the screen, the match settled behind it
  // (a goal: the kick-off set), the logo, the cameras, the transition back.
  enum class ReplayStage : uint8_t { WipeIn, Settle, Cover, Play, WipeOut, Reveal };

  void start(SceneKind k);
  void end(Handback h);
  void setShot(CineShot s);
  void startReplay(SceneKind k, const ReplayClip& clip, std::vector<Segment> segments);
  void goalSegments(std::vector<Segment>& out) const;
  void foulSegments(std::vector<Segment>& out) const;
  void pollNewScenes(match::Match& m);
  void onGoal(const match::Match& m, const match::GoalRecord& g);
  void onCard(const match::Match& m, const match::CardRecord& c);
  float eventTime(match::EventType type, int player, float fallback) const;
  void capture(const match::Match& m, bool force);
  bool startGoalReplay(const match::Match& m);
  bool startFoulReplay(const match::Match& m);
  void finishCard(match::Match& m);
  void finishGoal(match::Match& m);
  void defaultsFor(SceneKind k);

  // the scenes, each frame
  void updateScene(match::Match& m, const render::SceneFrame& live);
  void updateCard(match::Match& m, const render::SceneFrame& live);
  void updateGoal(match::Match& m, const render::SceneFrame& live);
  void updateMiss(match::Match& m, const render::SceneFrame& live);
  void updatePrep(match::Match& m, const render::SceneFrame& live);
  void updateReplay(match::Match& m);
  void replayCamera(const Segment& s);

  // the camera of the shot
  void aim(Vector3 pos, Vector3 target, float fov, float rate, bool xray = false);
  void focusOn(Vector3 subject, float range, float strength);
  int crowdSection(int team) const;

  CinematicPrefs prefs_;
  render::StandVolumes stands_;
  uint32_t seed_ = 1;

  SceneKind scene_ = SceneKind::None;
  CineShot shot_ = CineShot::None;
  float sceneT_ = 0.0f, shotT_ = 0.0f;
  int beat_ = 0;      // a part of the shot (the sent-off: the long lens, then the wide)
  bool cut_ = false;  // the next aim is a cut
  int actor_ = -1, other_ = -1, team_ = -1, cardKind_ = 0;
  float endedAt_ = -1.0f;  // a card: when the ceremony ended (the one sent off still walking)
  bool settling_ = false;  // a goal without a replay: waiting for the kick-off to be set
  Vector2 from_{0.0f, 0.0f};  // where the scorer ran from (his camera beyond his spot)
  float orbit0_ = 0.0f;       // where an orbit starts
  float orbitDir_ = 1.0f;
  bool humanTaker_ = false;
  float readyAt_ = -1.0f;     // a throw-in, a free kick played short: when it could be taken
  bool shootingFk_ = false;   // a free kick: a shot at goal (prepared, the wall; the kick waits for it)
  bool decisive_ = false;
  int restartSerial_ = 0;      // restarts seen
  bool restartSeen_ = false;   // the current one has been looked at
  bool restartWanted_ = false;     // ... and is to be presented
  bool restartPresented_ = false;  // ... and was
  bool restartShooting_ = false;   // ... a direct free kick to shoot from
  bool presentNext_ = false;       // the tour asked for the next one
  match::RestartKind restartKind_ = match::RestartKind::None;
  Vector2 restartSpot_{0.0f, 0.0f};
  float missSeen_ = -100.0f;   // the simulation time the last miss looked at began
  Memo foul_, goal_;
  bool primed_ = false;  // the match's records already there when it started are not new
  size_t goalsSeen_ = 0, cardsSeen_ = 0;
  bool foulReplayNext_ = false, goalReplayNext_ = false;
  int goals_ = 0;

  // replay
  ReplayClip clip_;
  std::vector<Segment> segments_;
  size_t seg_ = 0;
  float playT_ = 0.0f;
  ReplayStage stage_ = ReplayStage::WipeIn;
  float stageT_ = 0.0f;
  bool settleAsked_ = false;
  bool liveUnder_ = false;  // the match camera was on screen when the transition began (it goes on under it)
  int replayActor_ = -1, replayOther_ = -1, replayEnd_ = 1;
  // a goal's replay: the keeper beaten, and the teammate whose pass set it up
  // (-1 none), kept in the picture with the ball and the striker
  int replayKeeper_ = -1, replayPasser_ = -1;
  float replayPassT_ = -1.0f;
  float replayKickT_ = 0.0f;
  Vector2 replayAnchor_{0.0f, 0.0f};  // the strike (the foul): the close cameras are set round it
  Vector3 smoothSubject_{0.0f, 0.0f, 0.0f};
  Vector3 lastSubject_{0.0f, 0.0f, 0.0f};  // the replay's subject at the frame before (a jump: a cut)
  static constexpr float kReplayJump = 5.0f;  // m between two frames

  // the frame
  const ReplayRecorder* rec_ = nullptr;
  render::MatchCamera* cam_ = nullptr;
  float dt_ = 0.0f, aspect_ = 16.0f / 9.0f;
  CineView view_;
  Handback handback_ = Handback::None;
};

}  // namespace rsf::matchday
