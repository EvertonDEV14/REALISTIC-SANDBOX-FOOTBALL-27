#pragma once
#include <map>
#include <array>
#include <string>
#include <vector>

#include "core/Color.hpp"
#include "match/Ball.hpp"
#include "match/Kick.hpp"
#include "match/MatchEvents.hpp"
#include "match/MatchPlayer.hpp"
#include "match/PenaltyRun.hpp"
#include "match/RestartZones.hpp"
#include "match/Ceremony.hpp"
#include "match/Tactics.hpp"
#include "teams/Formation.hpp"
#include "teams/Kit.hpp"

namespace rsf::match {

// One side of a match, prepared by the pre-match screens (or by tests).
struct TeamSheet {
  std::string clubId;
  std::string name;
  std::string shortName;
  Rgb primary{30, 60, 160};
  Rgb secondary{255, 255, 255};
  Kit kit;
  Kit keeperKit;
  std::string formationId = "4-3-3";
  // The formation's slots as dragged before the match (item 3.2; empty: the
  // formation's own): the match starts with that shape.
  std::vector<FormationSlot> shape;
  std::vector<Player> starters;  // 11 players in formation slot order (slot 0 = goalkeeper)
  std::vector<Player> bench;
  // Physical condition at kick-off (0..1 by player id: a career's squad,
  // tired after the last matches); absent: fresh.
  std::map<std::string, float> condition;
  // The energy a player starts with (and comes on with): fresh = 1.
  float freshness(const std::string& playerId) const {
    auto it = condition.find(playerId);
    if (it == condition.end()) return 1.0f;
    return 0.55f + 0.45f * std::min(1.0f, std::max(0.0f, it->second));
  }
};

struct MatchConfig {
  std::array<TeamSheet, 2> teams;
  float halfMinutes = 5.0f;  // real minutes per half (the clock shows 45 game minutes)
  int difficulty = 2;        // 0..4 (CPU strength)
  int humanTeam = 0;         // team controlled with keyboard + mouse, -1 = CPU x CPU
  bool offside = true;
  // The computer makes substitutions for the teams it controls (tired
  // players after the hour; the human team never: the player decides).
  bool cpuSubstitutions = true;
  // Ceremonies of the stoppages (cards shown up close, goals celebrated,
  // reactions to missed chances). Off: the plain pauses of before.
  bool ceremonies = true;
  // A goal of the human team is celebrated by the player (item 6.1 of the
  // official Etapa 3): he runs the scorer where he wants and starts the
  // celebration with a button. Only when a scene follows the scorer on
  // screen (the match screen sets it from the cinematic scenes); without, the
  // computer celebrates for him.
  bool controlledCelebration = false;
  bool wetPitch = false;     // rain: faster, lower bounces
  NetTension netTension = NetTension::Loose;  // how the goal nets catch the ball
  uint64_t seed = 1;
};

enum class Phase : uint8_t {
  Kickoff,    // waiting for the kick-off
  Play,       // ball in play
  Restart,    // dead ball: players take positions for a restart
  GoalPause,  // short pause after a goal
  HalfTime,
  FullTime,
};
const char* phaseName(Phase p);

// How the clock of the half runs. Match::clockMode() is the one place that
// decides it and Match::updateClock() (once a simulation step, 60 a real
// second) is the only thing that moves the clock, so the scenes of a
// stoppage, the replays and the play can never add time twice or race it.
enum class ClockMode : uint8_t {
  Stopped,   // no time passes: waiting for a kick-off, a half over
  Gameplay,  // the ball in play, a throw-in, a goal kick: the configured
             // rate (45 game minutes in the real minutes of a half)
  Cutscene,  // a stoppage shown in full: a goal celebrated, a card shown, a
             // penalty, a free kick or a corner prepared and taken, a scene
             // of the presentation on screen: 1 game second a real second
  Replay,    // a replay on screen: frozen (the match is not stepped either)
};
const char* clockModeName(ClockMode m);

// What the presentation (matchday/Cinematics) has on screen over the match:
// the match itself, one of its scenes, or a replay.
enum class Presentation : uint8_t { Live, Scene, Replay };

// How long the referee lets the last play go on once the time of a half is
// up (real seconds; the end of the half: MatchRules.cpp).
namespace halfend {
inline constexpr float kPlayOn = 20.0f;        // an attack in progress
inline constexpr float kSetPiecePlay = 10.0f;  // the play from a set piece taken after the time was up
inline constexpr float kOvertimeCap = 60.0f;   // past this only a shot on its way and a penalty are waited for
inline constexpr float kShotWait = 4.0f;       // the outcome of a shot
inline constexpr float kWhistleGap = 1.0f;     // the whistle for a stoppage, then the end
}  // namespace halfend

// The taker's preparation of a restart, as a broadcast shows it (Etapa 3).
// A goal kick after the ball went out over the line: the keeper goes for the
// ball (where it stopped, or, out of his reach, a spare one from the stand
// beside the back of the goal), carries it in his hands to the goal area,
// puts it down, walks back to where his run-up starts and runs up to kick it.
// A direct free kick within shooting range: the ball is brought back to the
// spot of the foul, the taker walks up to it, picks it up, puts it down on
// the spot, steps back to the start of his run-up, takes aim and runs up.
// Restarts without a preparation stay at None: the taker walks up to the ball
// on the spot.
enum class PrepStage : uint8_t {
  None,
  Fetch,     // going for the ball
  Carry,     // carrying it in his hands to the spot
  Place,     // putting it down (Act::PlaceBall)
  Adjust,    // a penalty: standing over the ball, squaring up to the goal and the keeper
  StepBack,  // walking back to the start of his run-up
  Signal,    // a corner: at the start of his run-up, an arm raised to the box
  Set,       // at the start of the run-up: the kick can be ordered
  RunUp,     // running up to the ball; the kick goes when he is at it
};
// The taker is still preparing it (the skip key ends that: Match::skipRestartPrep).
inline bool preparingStage(PrepStage s) {
  return s == PrepStage::Fetch || s == PrepStage::Carry || s == PrepStage::Place || s == PrepStage::Adjust ||
         s == PrepStage::StepBack || s == PrepStage::Signal;
}

struct RestartState {
  RestartKind kind = RestartKind::None;
  int team = -1;          // team that takes it
  Vector2 spot{0.0f, 0.0f};
  int taker = -1;
  float timer = 0.0f;     // time since the whistle
  bool placed = false;    // the ball is on the spot
  bool ready = false;     // taker at the ball (the restart can be taken)
  float readyTime = 0.0f;
  float cpuDelay = 1.0f;  // a CPU taker waits this long once ready
  float held = 0.0f;      // `timer` when a ceremony (a card shown) last kept it waiting: people get clear from then on
  int offender = -1;      // foul / offside
  int victim = -1;
  std::array<int, 6> wall{-1, -1, -1, -1, -1, -1};
  int wallCount = 0;
  Vector2 wallCenter{0.0f, 0.0f};
  // the taker's preparation (PrepStage)
  PrepStage stage = PrepStage::None;
  float stageTime = 0.0f;
  Vector2 fetchAt{0.0f, 0.0f};  // where he is going: the ball, or the spare balls by the boards
  float byBall = 0.0f;          // how long he has been by it (hold::overBall)
  bool spare = false;           // a ball from beside the boards behind the goal (the one that went out is withdrawn)
  bool fetchOwn = false;        // the ball that went out stopped behind his goal: he picks that one up
  Vector2 kickDir{1.0f, 0.0f};  // the way the ball will be kicked
  // The way the taker faces to put the ball down: the kick's (a corner: from
  // beyond the touchline, clear of the corner flag).
  Vector2 placeDir{1.0f, 0.0f};
  Vector2 mark{0.0f, 0.0f};     // start of the run-up
  KickOrder runOrder{};         // the kick ordered at the mark, struck at the end of the run-up
  // A kick ordered while the taker walks back to his mark or before the
  // restart can be taken (the wall still forming): kept in runOrder, the
  // run-up starts as soon as it can.
  bool runQueued = false;
  bool ballBack = false;        // a free kick, a corner, a penalty: the ball has been brought back (to the spot, by the flag, by the spot); a goal kick: the spare one is there
  // A penalty's run-up (PenaltyStyle, PenaltyRun): how long he has been in
  // the check of his stride before the ball (the stutter, the pause;
  // seconds, < 0 not yet), whether the keeper went early (-1 not decided
  // yet, 0 stayed, 1 went), and the aim the taker still holds (the human may
  // change it while he waits on the keeper in the stutter).
  float stutter = -1.0f;
  int keeperEarly = -1;
  bool liveAim = false;
  Vector2 liveTarget{0.0f, 0.0f};
  float liveHeight = -1.0f;
  // How the penalty will be taken: it decides where his run-up starts (a
  // CPU taker makes up his mind as he goes to it; the player chooses).
  PenaltyStyle penStyle = PenaltyStyle::Normal;
  // A free kick aimed by the player: where his foot will meet the ball
  // (KickOrder::contact). It decides the angle of his run-up: wide to wrap
  // the inside of his foot round the ball, straighter to strike it through
  // the middle or with the outside of the foot. Not set: his natural curl.
  bool contactSet = false;
  Vector2 contact{0.0f, 0.0f};
};

// (A penalty's run-up in each style, its mark out to the side of his
// kicking foot as for the other run-ups: match/PenaltyRun.hpp.)

// A direct free kick close enough to the goal it attacks (`goal`, the centre
// of its line) for a shot: the taker prepares it (PrepStage) and the camera
// goes behind the ball.
bool shootingFreeKick(RestartKind kind, Vector2 spot, Vector2 goal);

struct Official {
  Body body;
  int role = 0;          // 0 referee, 1 assistant (far touchline), 2 assistant (near touchline)
  Vector2 target{0.0f, 0.0f};
  float flagUp = 0.0f;   // assistant flag raised (seconds left)
  float topSpeed = 7.0f;
  float bend = 0.0f;     // how far his way is bent round somebody (rad; traffic::bend)
};

// Team-wide AI memory.
struct TeamBrain {
  float think = 0.0f;
  int presser = -1;       // player pressing the ball
  int cover = -1;         // second defender
  float lineX = 0.0f;     // defensive line (absolute X)
  float blockX = 0.0f;    // centre of the team block (absolute X)
  float pressing = 0.8f;  // 0..1.2 intensity
  float riskTaking = 0.5f;
  float decisionNoise = 0.1f;
  float reaction = 0.25f; // seconds
  float accuracy = 1.0f;  // kick accuracy multiplier (skillScale)
};

struct TeamState {
  int score = 0;
  int attackDir = 1;  // +1: attacks the goal at +X
  const Formation* formation = nullptr;  // the formation chosen last (the shape may have been dragged since)
  TeamBrain brain;
  float possessionSeconds = 0.0f;
  // Tactics (Etapa 3): where each slot plays (x 0 left .. 1 right, y 0 own
  // goal .. 1 opponents' goal), the position that spot is and the role
  // asked of it. Set from the formation; changed during a pause.
  Shape shape{};
  std::array<Pos, 11> slotPos{};
  std::array<PlayerRole, 11> roles{};
  bool shapeEdited = false;  // dragged away from the formation
  // Substitutes: who is on the bench and whether he already came on (a
  // player taken off never comes back: he is not on the bench).
  std::vector<Player> bench;
  std::vector<bool> benchUsed;
  int subsMade = 0;
  int subStops = 0;        // stoppages used to make substitutions (half-time does not count)
  bool stopOpen = false;   // the current stoppage is already one of them
  float lastCpuSub = -1e9f;  // sim time of the computer's last substitution
};

// A substitution asked for, made at the next stoppage: `out` leaves the
// pitch, then the bench player comes on in his place (match index `out`).
struct PendingSub {
  int team = 0;
  int out = -1;
  int bench = -1;
  bool started = false;  // he is walking off
};

// Why a substitution cannot be made (SubCheck::Ok: it can).
enum class SubCheck : uint8_t {
  Ok,
  Finished,      // the match is over
  NotOnPitch,    // the player is not playing (sent off, already substituted)
  BenchInvalid,  // not a bench player, or he already came on
  NoneLeft,      // the five substitutions are used
  NoStopsLeft,   // the three stoppages for them are used
  Pending,       // one of the two is already in a substitution asked for
};
const char* subCheckMessage(SubCheck c);

// Pending foul waiting for the next stoppage (advantage played).
struct PendingCard {
  int player = -1;
  int kind = 0;  // 1 yellow, 2 red
};

// The match simulation: fixed time step, no rendering, deterministic for a
// given seed and the same commands. Rendering, audio and the HUD read its
// state and the events of the last step.
class Match {
 public:
  explicit Match(const MatchConfig& cfg);

  // Advances one fixed step (kDt seconds).
  void step();
  // Half time / full time: starts the second half (no effect otherwise).
  void continueAfterBreak();

  // ---- Human control ----
  void setHumanCommand(const PlayerCommand& c) { humanCmd_ = c; }
  int controlled() const { return controlled_; }
  void requestSwitch();          // E: next best player
  void switchTo(int player);
  bool humanTakesRestart() const;
  // Penalty defended by the human goalkeeper: -1 left, 0 centre, +1 right
  // (from the keeper's point of view), height 0 low .. 1 high.
  void setPenaltyDive(int dir, float height);
  // The human taker's aim during a penalty's stutter (target on the goal
  // line, aim height 0..1): the kick goes there if it changed before the strike.
  void setPenaltyAim(Vector2 target, float aimHeight);
  // How the penalty being prepared will be taken (before the kick is
  // ordered): the taker goes to the start of that run-up.
  void setPenaltyStyle(PenaltyStyle s);
  // Where the human taker of a free kick will strike the ball (as he aims
  // it, before the kick is ordered): he goes to the start of the run-up
  // that strike needs (RestartState::contact).
  void setFreeKickContact(Vector2 contact);

  // ---- Tactics (Etapa 3; the screen pauses the match to change them) ----
  Vector2 slotSpot(int team, int slot) const { return teams[team & 1].shape[static_cast<size_t>(slot)]; }
  Pos slotPos(int team, int slot) const { return teams[team & 1].slotPos[static_cast<size_t>(slot)]; }
  PlayerRole slotRole(int team, int slot) const { return teams[team & 1].roles[static_cast<size_t>(slot)]; }
  RoleTuning tuningOf(int i) const;
  // Player of `team` playing in `slot` (-1: nobody, the slot of a player sent off).
  int playerInSlot(int team, int slot) const;
  // Slots in use by a player on the pitch.
  std::array<bool, 11> usedSlots(int team) const;
  // Where a slot of the shape would go if dragged to `want` (inside the area
  // outfield players may use, clear of the other slots; the goalkeeper's
  // slot does not move): false when there is no room near it.
  bool resolveSlotSpot(int team, int slot, Vector2 want, Vector2* out) const;
  // Drags a slot: the resolved spot; a spot in another zone of the pitch
  // turns the slot into that position (a midfielder taken to the forward
  // line becomes a forward) with its natural role.
  bool moveSlot(int team, int slot, Vector2 want);
  bool setSlotRole(int team, int slot, PlayerRole role);
  // A formation from the list: its shape, positions and natural roles; the
  // players on the pitch are given the slots that suit them best (the
  // goalkeeper stays in goal).
  void setFormation(int team, const Formation& f);
  // Two players of the team exchange their places (not the goalkeeper).
  bool swapSlots(int team, int slotA, int slotB);
  // The outfield player of `slot` goes in goal and the goalkeeper takes his
  // place in the shape (item 3.2: dragged to the team's own goal, or the
  // keeper dropped on him); he wears the keeper's kit from then on. Not
  // while either of them has the ball in his hands or takes the restart.
  bool swapKeeper(int team, int slot);
  // The formation as it stands now: the lines of the slots in use and its
  // name ("4-3-3"; "5-2-3" once a midfielder is taken to the back line).
  ShapeLines shapeLines(int team) const { return ::rsf::match::shapeLines(teams[team & 1].shape, usedSlots(team & 1)); }
  std::string formationName(int team) const { return ::rsf::match::formationName(shapeLines(team)); }

  // ---- Substitutions ----
  SubCheck checkSubstitution(int team, int out, int bench) const;
  // Asks for a substitution: made at once at half-time, otherwise at the
  // next stoppage (the player walks off by the nearest point of the
  // boundary, then the substitute comes on at the halfway line).
  SubCheck requestSubstitution(int team, int out, int bench);
  bool cancelSubstitution(int team, int out);
  const std::vector<PendingSub>& pendingSubs() const { return pendingSubs_; }
  int subsLeft(int team) const;
  int subStopsLeft(int team) const;
  // A player walking off the pitch holds the restart up.
  bool substitutionUnderway() const;

  // ---- Cards ----
  // A foul of this severity and over is a yellow, a straight red.
  static constexpr float kYellowFoul = 0.74f, kRedFoul = 1.18f;

  // ---- Ceremonies (MatchCeremony.cpp) ----
  const Ceremony& ceremony() const { return ceremony_; }
  // The ceremony under way holds the restart (the card being shown, the
  // decisive miss); a goal's holds the kick-off.
  bool ceremonyHolds() const;
  // Ends the ceremony at once: gestures stop, the player sent off is off the
  // pitch, a goal's celebration jumps to the kick-off. Returns whether there
  // was one.
  bool skipCeremony();
  // A goal celebrated by the player (Ceremony::human): the scorer is his to
  // move from the moment the goal sinks in (Ceremony::react) until the
  // celebration starts. True while that is so.
  bool celebrationControl() const;
  // Whether the player will celebrate his team's goals himself (the match
  // screen sets it from its cinematic scenes, which follow the scorer).
  void setControlledCelebration(bool on) { cfg_.controlledCelebration = on; }
  // The celebration button: the scorer celebrates where he is, in a way that
  // fits the moment and was not seen in the last goals (the same as the
  // computer's choice). Returns whether it started.
  bool celebrateNow();
  // The confrontation before a straight red (match/Clash.hpp): it is under
  // way (the card not shown yet); `i` is in it, or being walked away from it.
  bool clashOn() const;
  Vector2 clashSpot() const;  // (the middle of the two)
  // ... and where one of those who come over (their teammates; the referee:
  // anybody else) waits by them, `middle` the middle of the two
  Vector2 clashPlace(int who, Vector2 middle) const;
  // `i` stands and watches it: the one who was fouled, up again, and whoever
  // takes the free kick, until they are all gone from round the ball.
  bool watchesClash(int i) const;
  bool clashing(int i) const;
  // The scorer stays within the stadium while the player runs him round it:
  // inside the advertising boards, out of the goals.
  static Vector2 celebrationBounds(Vector2 p);

  // ---- Presentation (matchday/Cinematics) ----
  // While a scene of the presentation is on screen (a card, a celebration,
  // a replay, the preparation of a penalty) the restart waits for it: the
  // kick-off or the set piece cannot be taken and a goal's pause does not
  // end. The hold lasts at most kPresentationHoldMax of match time in one
  // go, so that nothing is ever left waiting for good.
  static constexpr float kPresentationHoldMax = 40.0f;
  void setPresentationHold(bool on) {
    presentationHold_ = on;
    if (!on) presentationHeld_ = 0.0f;
  }
  bool presentationHold() const { return presentationHold_ && presentationHeld_ < kPresentationHoldMax; }
  // What it shows (each frame, with the hold): a scene runs the clock at one
  // game second a real second, a replay stops it (clockMode).
  void setPresentation(Presentation p) { presentation_ = p; }
  Presentation presentation() const { return presentation_; }
  // A goal's pause: the seconds of it still to go (the celebration), <= 0
  // when it would end now (0 in any other phase).
  float goalPauseLeft() const { return phase_ == Phase::GoalPause ? goalPauseLength() - phaseTime_ : 0.0f; }
  // A goal's celebration goes on a little longer (at most 4 s more each
  // time): the extended scene of the presentation shows more of it (the
  // beaten side, the fans for longer: item 6.5 of the official Etapa 3).
  void lengthenCeremony(float seconds) {
    if (ceremony_.kind == CeremonyKind::Goal) ceremony_.length += seconds < 0.0f ? 0.0f : (seconds > 4.0f ? 4.0f : seconds);
  }

  // ---- State ----
  const MatchConfig& config() const { return cfg_; }
  Phase phase() const { return phase_; }
  float phaseTime() const { return phaseTime_; }
  int half() const { return half_; }
  float clockSeconds() const { return static_cast<float>(clock_); }  // game seconds since kick-off of the half
  // The minute of the match being played (0..90 and over in added time, with
  // the fraction): the moment of the game the ceremonies and the scenes weigh.
  float matchMinute() const { return (half_ == 1 ? 0.0f : 45.0f) + clockSeconds() / 60.0f; }
  // How the clock runs now (see ClockMode) and how fast: game seconds a real
  // second (0 stopped or frozen, 1 in a scene, clockRate() in play).
  ClockMode clockMode() const;
  float clockSpeed() const;
  // A penalty, free kick or corner just taken: its kick still on its way
  // (nobody else has played the ball, it is not dead, at most
  // kSetPieceFlightMax): part of the set piece for the clock.
  bool setPieceInFlight() const;
  static constexpr float kSetPieceFlightMax = 4.0f;
  int displayMinute() const;                          // 0..45 (+added shown separately)
  int addedMinutes() const { return addedShown_; }    // announced added time (0 = not yet)
  bool inAddedTime() const { return clock_ >= 45.0f * 60.0f; }
  // The time of the half has been played: 45 minutes, the added time on the
  // board and the time lost during it (Law 7.3). The referee ends the half at
  // the first moment the play allows (MatchRules.cpp).
  bool timeUp() const;
  float overtime() const { return overtime_; }        // seconds played since the time was up (-1: not up)
  float simTime() const { return simTime_; }
  int kickoffTeam() const { return kickoffTeam_; }

  BallState ball;
  BallPhysics physics;
  std::vector<MatchPlayer> players;  // 0..10 home, 11..21 away
  std::array<Official, 3> officials;
  std::array<TeamState, 2> teams;
  MatchStats stats;
  RestartState restart;
  std::vector<MatchEvent> events;    // events of the last step

  int owner = -1;        // player with the ball at his feet / in his hands
  int lastTouch = -1;    // last player to touch the ball
  int lastTeam = -1;     // team of the last touch
  int lastKicker = -1;
  KickType lastKickType = KickType::Pass;
  int passReceiver = -1; // intended receiver of the ball in flight
  int lastPasser = -1;   // for assists: last pass between teammates
  float lastPassTime = -100.0f;
  bool shotInFlight = false;
  int shotTeam = -1;
  bool penaltyInProgress = false;
  int penaltyKicker = -1;
  PenaltyStyle penaltyStyle = PenaltyStyle::Normal;  // the way the penalty in progress was taken
  bool advantage = false;
  float advantageTime = 0.0f;
  int advantageTeam = -1;
  Vector2 advantageSpot{0.0f, 0.0f};
  std::vector<PendingCard> pendingCards;
  std::array<bool, 22> offsidePosition{};  // offside position when the last pass was played
  bool offsideArmed = false;
  int offsideTeam = -1;

  // Helpers used by AI, rendering and tests.
  int teamOf(int i) const { return i < kPlayersPerTeam ? 0 : 1; }
  int first(int team) const { return team * kPlayersPerTeam; }
  int keeperOf(int team) const;
  int attackDir(int team) const { return teams[team].attackDir; }
  Vector2 ownGoal(int team) const { return goalCenter(-attackDir(team)); }
  Vector2 oppGoal(int team) const { return goalCenter(attackDir(team)); }
  Vector2 ballGround() const { return ground(ball.pos); }
  bool ballInPlay() const { return phase_ == Phase::Play; }
  bool ballDead() const { return phase_ != Phase::Play && phase_ != Phase::Kickoff; }
  int possessionTeam() const;     // team of the owner, the team restarting a dead ball, else of the last touch (-1 at start)
  // Second-to-last defender line of `team` (absolute X) for offside.
  float offsideLine(int defendingTeam) const;
  // Base position of a player from the formation, the ball and the phase.
  Vector2 shapePosition(int i) const;
  Vector2 footPoint(int i) const;
  float timeToReach(int i, Vector2 point) const;
  // Where player i can meet the moving ball, while it is still in play (a
  // ball on its way out is met at the latest where it goes out; `inPlay`
  // false: not before it is out, or too high to be played on the way).
  Vector2 interceptPoint(int i, float* time, bool* inPlay = nullptr) const;
  // The predicted ball path from step k on is out of play (wholly over a
  // line): the first such index, kPathCount when it stays in.
  int pathLeavesAt() const;
  bool isPassTarget(int i) const { return passReceiver == i; }
  // The path of a kick by player i as ordered now (from the ball where it
  // is), without the execution error: the aim preview of a free kick.
  std::vector<Vector3> previewKick(int i, const KickOrder& o) const;
  float clockRate() const { return 45.0f / std::max(0.5f, cfg_.halfMinutes); }  // game s per real s in play
  Rng& rng() { return rng_; }

  // ---- Commands from the AI (filled every step) ----
  std::array<PlayerCommand, 22> commands{};
  // Predicted ball positions (ignoring players) every kPathDt seconds.
  static constexpr int kPathCount = 32;
  static constexpr float kPathDt = 0.1f;
  std::array<Vector3, kPathCount> ballPath{};
  Vector3 prevBallPos{0.0f, kBallRadius, 0.0f};  // ball position at the start of the step (swept tests)
  std::array<int, 22> assistFrom{};  // teammate whose pass this player touched first (-1 none)
  bool passPending = false;          // a pass is travelling (for completion stats)
  int passTeam = -1;

 private:
  friend struct MatchAccess;

  // Match.cpp
  void setupTeams();
  void updateClock();
  void applyCommand(int i, const PlayerCommand& c);
  void startFromHands(int i, Act act);
  void movePlayer(int i, const PlayerCommand& c);
  Vector2 wantedVel(int i, const PlayerCommand& c) const;
  float turnRate(int i, float speed) const;
  float turnTime(int i, float to) const;
  // What the studs hold on this pitch (motion::Limits): less when it is wet.
  float grip() const { return cfg_.wetPitch ? motion::kWetGrip : 1.0f; }
  void updateActions(int i);
  void updateBall();
  void dribble(int i, const Body& b, BallState& s) const;
  void stepBallPhysics();  // gravity, bounces, posts, net, boards (with their events)
  void ballInteractions();
  bool tryKickContact(int i);
  // When a kick or a header waiting for the ball will strike it (s), and how
  // he has the ball then (Body::actMeets, actBall, actOff).
  struct Strike {
    float in = -1.0f;
    bool meets = false;
    Vector3 ball{0.0f, 0.0f, 0.0f};
    float off = 0.0f;
  };
  Strike strikeAhead(int i) const;
  static Strike strikeFrom(const Body& b, Vector3 ball, float in);
  // How far off the way of his action (rad, Body::actOff) he will still be
  // turned in `in` s.
  float offWay(int i, float in) const;
  void executeKick(int i, const KickOrder& o);
  void collectOrDeflect();
  void bodyBlocks();
  void tackleContacts(int i);
  void shoulderDuels();
  void catchBreath();
  void playerCollisions();
  void giveBall(int i, bool cleanControl);
  void touch(int i, TouchKind how);
  void keeperHands(int i);
  void autoSwitch();
  void emit(EventType t, int team = -1, int player = -1, float value = 0.0f, int other = -1, int extra = 0);
  // Tactics.cpp / substitutions (MatchSubs.cpp)
  void initTactics(int team);
  void syncRoles(int team);
  void updateSubstitutions();
  void startSubstitution(PendingSub& s);
  void updateLeaving();
  void bringOn(int i, int bench);
  static Vector2 exitPoint(Vector2 pos);
  void sendOff(int i, float wait);
  void cpuSubstitutions();
  bool subsMayStart() const;

  // MatchCeremony.cpp
  void startCardCeremony(int player, int kind);
  // The confrontation before a straight red (MatchClash.cpp): whether this
  // foul brings one; it begins (the card held back until it is shown); who
  // comes into it, once the restart has its taker (nobody near: the referee
  // walks up to him as for any card); its commands and its stages; the card
  // held back is given.
  bool clashComes(int offender, int victim, float severity) const;
  void startClash(int offender, int victim);
  void castClash();
  void clashCommands();
  bool updateClash();  // (true while the card waits for it)
  void clashStage(ClashStage s, float until);
  void giveHeldCard();
  void startGoalCeremony(int scoringTeam, int scorer, int assist, int end);
  void startMissCeremony(int shooter, bool decisive);
  // A penalty given: the defending team at the referee (item 6.2 of the
  // official Etapa 3); `restart` is the penalty (its offender leads them).
  void startProtestCeremony();
  void ceremonyCommands();
  void updateCeremony();
  void watchShot();
  void gesture(int i, Gesture g, float dur, Vector2 dir = Vector2{1.0f, 0.0f});
  // The scorer and the teammate who goes into his arms (Ceremony::hugger):
  // when it is time, who, and the commands that bring them together.
  void updateHug();
  void hugCommands();
  bool hugging(int i, int j) const;  // these two (nothing keeps them apart)
  // How near two people of a scene may stand to each other (m; 0: as anybody).
  float sceneGap(int i, int j) const;
  float goalPauseLength() const;
  // How the scorer celebrates, from the moment of the match, never one of the
  // last three seen in this match unless the moment asks for nothing else.
  // `assist`: who set it up (-1 none); `running`: he will be running when
  // it starts (a knee slide needs it).
  CelebrationStyle chooseCelebration(int scorer, int scoring, int assist, bool running);
  void beginCelebration();  // the scorer's celebration starts where he is (Ceremony::arrived)

  // MatchRules.cpp
  void checkGoalAndOut();
  void onGoal(int scoringEnd);
  // (`down`: he goes down however slight the contact was: the staged ones)
  void callFoul(int offender, int victim, float severity, bool down, Vector2 where);
  // The contact of `by` on `victim`, `height` up the victim's body (0 the
  // feet .. 1 the shoulders): the change of velocity it gives him (Body::
  // hitPush), from the way and the speed they met at (`closing`, m/s; < 0:
  // from their velocities now), their masses and how firmly he stands;
  // `force` (m/s) is what the challenge itself carries (a reckless one more).
  void knock(int victim, int by, float height, float force, float closing = -1.0f);
  // What the contact he has just been given (knock) does to a player on his
  // feet: hard enough against his footing he goes down (true), otherwise he
  // is knocked off his stride and stays up (stagger). `ease`: how much
  // harder (> 1) or easier than from any contact he goes down; `moved`: his
  // velocity has the push in it already; `duration`: of the fall, at least.
  bool takeContact(int i, float ease = 1.0f, bool moved = false, float duration = 0.9f);
  void giveCard(int player, int kind);
  void checkOffsideOnTouch(int i);
  void armOffside(int passer);
  // (`offender`, `victim`: the foul it is for, -1 none)
  void startRestart(RestartKind kind, int team, Vector2 spot, int offender = -1, int victim = -1);
  void updateRestart();
  void takeRestartIfCpu();
  void chooseTaker();
  void setupKickoff(int team, bool resetPositions);
  void startSecondHalf();
  void endHalf();
  void updateAdvantage();
  void loseTime(float seconds, bool substantial);
  // end of the half (Law 7)
  void updateHalfEnd();
  bool refereeWaits() const;
  bool attackOn(int team) const;
  bool penaltyKickOpen() const;
  void playOnAfterRestart(RestartKind kind, int team, Vector2 spot);
  // the taker's preparation (MatchPrep.cpp)
  void beginGoalKickFetch();
  void beginFreeKickPrep();
  void beginPenaltyPrep();
  void beginCornerPrep();
  void updatePrep();
  void takePrepSpare();
  void putPrepBallDown(Vector3 at);
  // The start of the taker's run-up for the restart (RestartState::mark).
  void placeRunUpMark();
  void prepTakerCommand();
  void finishPenaltyOrder(KickOrder& o);

  // set pieces (ai/SetPieceAI.cpp)
  friend void setPieceCommands(Match& m);

  MatchConfig cfg_;
  Rng rng_;
  Phase phase_ = Phase::Kickoff;
  float phaseTime_ = 0.0f;
  int half_ = 1;
  // (a double: a float this far into a half would round every 1/60 s step
  // the same way and the clock would drift from one second a second)
  double clock_ = 0.0;
  float stoppage_ = 0.0f;  // seconds of stoppages for added time
  int addedShown_ = 0;
  bool clockRunning_ = false;
  float simTime_ = 0.0f;
  int kickoffTeam_ = 0;
  int firstHalfKickoff_ = 0;
  int controlled_ = -1;
  PlayerCommand humanCmd_;
  int penaltyDiveDir_ = 0;
  float penaltyDiveHeight_ = 0.3f;
  bool penaltyDiveSet_ = false;
  float penaltyDiveAt_ = -10.0f;
  // End of the half (MatchRules.cpp)
  float addedLost_ = 0.0f;       // time lost during the added time, played on top of it
  float overtime_ = -1.0f;       // seconds since the time was up (-1: not yet)
  float playOnUntil_ = 0.0f;     // overtime up to which the referee lets a play go on
  bool extendedPenalty_ = false; // the half is extended for a penalty kick (Law 7.4)
  bool penaltyKickLive_ = false; // a penalty kick not yet completed (Law 14): no other player has played the ball
  int touchCount_ = 0;
  float lastShotTime_ = -100.0f;
  int pendingGoalEnd_ = 0;
  std::vector<PendingSub> pendingSubs_;
  Ceremony ceremony_;
  // the celebrations of the last goals of the match, newest first (-1: none)
  std::array<int8_t, 3> recentCelebrations_{-1, -1, -1};
  int clashWish_ = 0;  // a confrontation: by the foul (clashComes); staged ones: always (1), never (-1)
  bool presentationHold_ = false;   // setPresentationHold
  float presentationHeld_ = 0.0f;   // match time it has held the restart
  Presentation presentation_ = Presentation::Live;  // setPresentation
  int setPieceKicker_ = -1;         // a set piece's kick on its way (setPieceInFlight): its taker
  float setPieceKickAt_ = 0.0f;     // ... when he struck it (simTime_)
  // the last shot, watched until it is settled (a missed chance gets a reaction)
  struct ShotWatch {
    int shooter = -1;
    float time = -100.0f;
    bool big = false;       // a clear chance (close, little in the way)
    bool decisive = false;  // ... late, one on one, for the equaliser
  } shotWatch_;

 public:
  // internal flags exposed for the AI modules
  bool restartJustTaken = false;
  bool humanCallsPress = false;   // human asks a teammate to press too
  bool humanKeeperRush = false;   // human asks the keeper to come out
  float lastBallTouchTime = 0.0f;
  // A free kick struck from behind a wall: the keeper cannot see the strike
  // and picks the ball up only as it comes over or round the wall (sim time;
  // < 0 for any other ball). KeeperAI counts his reaction from then.
  float shotHiddenUntil = -1.0f;
  // restriction zones of the current step (filled by zones::steer)
  std::array<zones::Region, 22> zoneRegion{};
  std::array<bool, 22> zoneClear{};  // clear of his zone when the step began
  bool zoneRestart = false;          // the step began with the ball dead for a restart
  // Ends the taker's preparation of a restart at once (skipping its
  // presentation): the ball on the spot, the taker at the start of his
  // run-up and the others where they were going (the wall built, the box
  // filled; keepers place themselves), as after a cut. The clock, the score
  // and the events are untouched. False when none was going on.
  bool skipRestartPrep();
  bool penaltyDiveSet() const { return penaltyDiveSet_; }
  // the human keeper is holding a side right now (set within the last 0.1 s)
  bool penaltyDiveHeld() const { return penaltyDiveSet_ && simTime_ - penaltyDiveAt_ < 0.1f; }
  int penaltyDiveDir() const { return penaltyDiveDir_; }
  float penaltyDiveHeight() const { return penaltyDiveHeight_; }
};

// AI entry points (src/ai).
void teamCommands(Match& m, int team);     // fills m.commands for the CPU-controlled players of `team`
void keeperCommand(Match& m, int i);       // goalkeeper i
void carrierCommand(Match& m, int i);      // player i has the ball
void setPieceCommands(Match& m);           // positions and takers during restarts
// Where each player goes for the current restart (has: placed by it; the
// wall chosen on the first call), each target out of its restriction zone.
void setPieceTargets(Match& m, std::array<Vector2, 22>& tgt, std::array<bool, 22>& has);
// The taker's command during the preparation of a restart (PrepStage).
PlayerCommand restartPrepCommand(const Match& m);
void officialsUpdate(Match& m);            // referee and assistants

}  // namespace rsf::match
