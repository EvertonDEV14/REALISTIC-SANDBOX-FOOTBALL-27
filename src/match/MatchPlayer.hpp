#pragma once
#include <string>

#include "match/MatchTypes.hpp"
#include "players/Player.hpp"

namespace rsf::match {

// Timed actions of a player (also drive the animation).
enum class Act : uint8_t {
  None,
  Kick,      // pass / shot / cross / clearance with the foot
  Header,
  Tackle,    // standing tackle
  Slide,     // slide tackle
  Fall,      // fouled or knocked over (lying on the ground)
  GetUp,
  ThrowIn,   // holding the ball overhead, then throwing
  GkDive,    // actDir = dive direction, actParam = height (0 low .. 1 high)
  GkCatch,   // standing/jumping catch
  GkHold,    // keeper holding the ball
  GkThrow,   // keeper throwing the ball (overarm)
  GkVolley,  // keeper kicking the ball from the hands (dropped, kicked as it falls)
  Signal,    // referee: arm signal (actDir = direction)
  Card,      // referee showing a card (actParam 1 = yellow, 2 = red)
  Whistle,   // referee whistling
  PlaceBall, // putting the ball held in the hands down on the grass in front (set pieces)
  // Gestures of the ceremonies of a stoppage (Etapa 3, MatchCeremony.cpp):
  // actParam = the Gesture, actDir = where it is aimed (a pointing arm).
  Celebrate, // a goal celebrated (the scorer, his teammates)
  React,     // a reaction: to a card, a goal conceded, a chance missed
};

// What a Celebrate / React act shows (Body::actParam).
enum class Gesture : uint8_t {
  // Celebrate
  KneeSlide,   // sliding on the knees, leaning back, arms out
  Point,       // an arm pointing (at a teammate, at the crowd)
  Jump,        // a jump with a fist up (actSpeed > 0: one every so many
               // seconds, the arm kept up: the right one, the left one with
               // actDir.x < 0, both with actDir.y > 0.5)
  ArmsOpen,    // arms wide open
  Hug,         // arms round the teammates (group celebration)
  ArmsUp,      // both arms up (actSpeed 0..1: straight up, people close by)
  Applaud,     // clapping (actSpeed 0 at the chest .. 1 over the head)
  // React
  HandsOnHips,
  HandsOnHead,
  Crouch,      // squatting, hands on the knees
  LookUp,      // head back, hands on the head
  Protest,     // arms out, palms up
  HeadDown,    // head bowed, a hand raised in acceptance
  KneelHead,   // on the knees, hands on the head (the decisive miss)
  Sit,         // sitting on the grass (a keeper after conceding)
  Calm,        // arms out in front: a teammate holding someone back
  Despair,     // the decisive miss: down on the knees, face down on the grass, back on the knees, hands on the head
  // Celebrate (added with the controlled celebration, official Etapa 3)
  BadgeKiss,   // the crest on the shirt held and kissed, then a fist to the stands
  CupEar,      // a hand cupped to the ear, leaning to the stands: "can't hear you"
  Shush,       // a finger on the lips (to the home crowd, away from home)
  SkyPoint,    // both hands pointing to the sky, head back
  // The title ceremony (official Etapa 3, item 5)
  // The trophy in both hands, wherever the ceremony has it: Body::holdFrom is
  // the middle between the hands (body frame, 1.80 m figure), actDir.x half
  // the width between them (m), actDir.y the head bowed to kiss it (0..1),
  // actSpeed how far the knees give under it (0..1).
  Trophy,
  Medal,       // the head bowed for the medal put round the neck
  Present,     // an authority's hands up in front, putting a medal round a neck
  Anticipate,  // crouched, hands on the knees, bouncing: the moment before the lift
  PhotoKneel,  // on one knee in the front row of the team photo, a hand on the other (actDir.x < 0: on the left one)
  // A penalty contested (official Etapa 3, item 6.2)
  Plead,       // both hands together in front of the chest, pumped at the referee: "please"
  WaveOff,     // one hand up in front waving side to side, the head shaking: "no, never" (the referee: "away")
  // The corner (official Etapa 3, item 6.3)
  RaiseArm,    // one arm straight up, the hand open: the signal before the corner is taken (the arm on Body::actDir's side)
  // Short of breath at a stoppage (official Etapa 3, item 8.2)
  Winded,      // bent over, the hands on the knees, breathing hard
  // The confrontation before a straight red (Etapa 3, item 2.2; match/Clash.hpp),
  // with Body::mate the other one of the two
  FaceOff,     // squared up to him, chin out: the arms out and low, or (actSpeed 1) a finger jabbed at his chest
  Shove,       // both palms into his chest, the arms driven out (clash::kShoveHit)
  Grab,        // his shirt in both hands: at the chest, or (actSpeed 1) at the shoulders, pulled and pushed
  HoldBack,    // both hands kept on the chest of a teammate, leaning into him: "leave it"
  Part,        // the referee between two of them: the arms out to either side, the palms to them
  Count
};
inline float gestureParam(Gesture g) { return static_cast<float>(g); }
inline Gesture gestureOf(float actParam) {
  int k = static_cast<int>(actParam + 0.5f);
  return k >= 0 && k < static_cast<int>(Gesture::Count) ? static_cast<Gesture>(k) : Gesture::ArmsUp;
}
// Gestures with the body down on the grass (the legs follow the pose, not the feet).
inline bool groundGesture(Gesture g) {
  return g == Gesture::KneeSlide || g == Gesture::KneelHead || g == Gesture::Sit || g == Gesture::Despair ||
         g == Gesture::PhotoKneel;
}

enum class KickType : uint8_t {
  Pass,       // ground pass (short or long by power)
  Through,    // pass into space ahead of the receiver
  Lofted,     // high pass
  Cross,
  Shot,       // normal / powerful
  Finesse,    // placed, curled
  LowShot,    // driven along the ground
  Lob,        // high arc over the keeper
  Clear,      // clearance
  Header,
  ThrowShort,
  ThrowLong,
  GoalKick,
  Penalty,
};
const char* kickTypeName(KickType t);
inline bool isShot(KickType t) {
  return t == KickType::Shot || t == KickType::Finesse || t == KickType::LowShot || t == KickType::Lob ||
         t == KickType::Penalty;
}

// How a penalty is taken (item 3.3): the style is the player's own
// (players/PenaltyStyle.hpp: traditional, stutter, short run, pause, long
// run, short steps); the run-up of each is in match/PenaltyRun.hpp.
using rsf::PenaltyStyle;
using rsf::kPenaltyStyleCount;
using rsf::penaltyStyleLabel;

struct KickOrder {
  KickType type = KickType::Pass;
  Vector2 target{0.0f, 0.0f};  // ground aim point (for shots: point on/near the goal line)
  float power = 0.5f;          // 0..1
  int receiver = -1;           // match player index (passes)
  float aimHeight = -1.0f;     // shots: 0..1 of the goal height (-1 = from power)
  // A shot from a set piece whose spin the kicker chose (Etapa 3, free
  // kicks): `curl` -1..1 bends it to his left (-) or to his right (+), `dip`
  // -1..1 floats it with backspin (-) or makes it dip with topspin (+). The
  // target is still where it goes: the spin changes the way it gets there
  // (round or over the wall).
  bool shaped = false;
  float curl = 0.0f;
  float dip = 0.0f;
  // Where the foot meets the ball (item 3.4): the point of the ball the
  // kicker strikes, as he sees it from behind: x -1 its left side .. 1 its
  // right side, y -1 its bottom .. 1 its top (within the unit circle). Set
  // for a shaped kick, it decides the spin (the curl and dip above follow
  // from it): struck on its right the ball bends to the left, under the
  // middle it rises with backspin, over it it dips with topspin, through
  // the middle it goes straight and fastest. Not set: the point that gives
  // `curl` and `dip`.
  bool contactSet = false;
  Vector2 contact{0.0f, 0.0f};
  // A penalty: the timing of the strike (the accuracy ring around the ball
  // when the kick was ordered: 0 at its smallest, green, .. 1 at its
  // largest, red; < 0 not timed) and the way it is taken.
  float timing = -1.0f;
  PenaltyStyle penStyle = PenaltyStyle::Normal;
  // Staged (MatchAccess: the tests, the screenshot tour): struck as it was
  // meant, without the kicker's error. No controller sets it.
  bool exact = false;
};

// What a controller (human or AI) wants a player to do during one step.
struct PlayerCommand {
  Vector2 move{0.0f, 0.0f};  // desired direction (length 0..1; < 1 walks/jogs)
  bool sprint = false;
  bool hasFace = false;      // explicit facing point (e.g. look at the ball)
  Vector2 face{0.0f, 0.0f};
  // The facing point is only where to look (the ball, an opponent): the body
  // turns to it as far as its speed allows (see headingFor) and the head and
  // shoulders turn the rest of the way. Without it the body turns to face
  // the point (aiming a kick, squaring up to a shot).
  bool lookOnly = false;
  bool kick = false;
  KickOrder order;
  bool tackle = false;       // standing tackle
  bool slide = false;        // slide tackle
  bool shield = false;       // protect the ball
  bool jockey = false;       // contain the ball carrier (defensive stance)
  bool celebrate = false;    // the celebration button, in a goal celebrated by the player (Match::celebrateNow)
};

// Motion and animation state, shared by the simulation, the intro
// choreography and the renderer.
struct Body {
  Vector2 pos{0.0f, 0.0f};
  Vector2 vel{0.0f, 0.0f};
  float facing = 0.0f;   // yaw in the XZ plane (atan2(z, x))
  float stride = 0.0f;   // accumulated stride cycles (legs follow the distance covered)
  float turn = 0.0f;     // angular velocity (rad/s)
  // How far the head and shoulders are turned from the facing to look at
  // something (rad, + as the facing angle grows): a body running one way
  // while watching the ball on its side.
  float lookTurn = 0.0f;
  // Height of what the feet stand on (m): 0 on the pitch; a presentation
  // puts it up on a stage (the podium of a title ceremony). The match never
  // sets it.
  float floorY = 0.0f;
  Act act = Act::None;
  float actTime = 0.0f;
  float actDur = 0.0f;
  Vector2 actDir{1.0f, 0.0f};
  float actParam = 0.0f;
  float actSpeed = 0.0f;     // keeper dive, slide: speed reached at the end of the push-off
  KickType actKick = KickType::Pass;  // Kick / Header: what kind (how the leg swings)
  // Kick: a shaped strike (a free kick) and the point of the ball the foot
  // meets (KickOrder::contact): the inside or the outside of the foot, the
  // body over the ball or leaning back.
  bool actShaped = false;
  Vector2 actContact{0.0f, 0.0f};
  // Kick / Header: actTime when the ball was struck (or when the swing went
  // through without it, the ball never coming); < 0 before. The leg swings
  // through the ball at that moment, however long the ball took to come.
  float actHit = -1.0f;
  // Kick / Header still waiting for the ball: seconds until it is expected
  // to be struck (Match::strikeAhead); < 0 when not waiting. The renderer
  // times the swing with it, so that the foot (the head) meets the ball.
  float actEta = -1.0f;
  // Kick / Header: where he has the ball as it is struck (in the body frame,
  // as holdFrom) and how far the way it is to go is off the way he faces
  // then (rad, + to his right, as Body::facing); expected until it is, and
  // as it was from then on. `actMeets` false: nothing says where (a ball
  // that will not come, one thrown, a body outside a match).
  // Tackle: `actOff` as the foot is in (tackle::kFootIn).
  bool actMeets = false;
  Vector3 actBall{0.0f, 0.0f, 0.0f};
  float actOff = 0.0f;
  bool hasBall = false;      // dribbling
  bool holdingBall = false;  // hands (keeper, throw-in)
  // Ball in the hands (see match/BallHold.hpp): time since it was taken, and
  // where it was taken in the body frame (x forward, y up, z left, 1.80 m
  // figure). The default is the chest (hold::kChest): nothing to gather.
  float holdTime = 0.0f;
  Vector3 holdFrom{0.29f, 1.15f, 0.0f};
  // ... and how: picked up from where it lay, standing over it (hold::pickUp),
  // not caught or gathered in play.
  bool pickedUp = false;
  // Act::PlaceBall: the hands put the ball on this point of the grass (world
  // XZ) when it has to go on a given spot (a free kick, on the spot of the
  // foul), as far as they reach; otherwise in front of the feet.
  bool placeOnSpot = false;
  Vector2 placeSpot{0.0f, 0.0f};
  float height = 1.80f;      // metres (from the player data)
  // The length of his steps against his usual ones (< 1: shorter and
  // quicker; a penalty run-up taken in short steps). The gait follows it.
  float stepScale = 1.0f;
  // The last contact that shook him or knocked him down (a tackle, a
  // shoulder challenge, a foul, a collision): the change of velocity it gave
  // him (world XZ, m/s: the way he was pushed and how hard), how high on his
  // body it came (0 the feet .. 1 the shoulders) and how long ago (s; large
  // when there was none). Knocked down (fall::knockedDown), the renderer
  // makes him fall by the physics of it (render/Ragdoll); staying up, he
  // gives way to it and finds his balance again.
  Vector2 hitPush{0.0f, 0.0f};
  float hitHeight = 0.5f;
  float hitAge = 1.0e3f;
  // Knocked down (fall::start): the velocity he went down with, the contact
  // included (m/s). The fall goes on from it (fall::distance).
  Vector2 fallVel{0.0f, 0.0f};
  // Shaken by that contact and still on his feet (stagger::start): how much
  // of his balance it took when it came (0..1). He finds it again over the
  // next steps (stagger::now).
  float stumble = 0.0f;
  // Shoulder to shoulder with an opponent running beside him: how far he
  // leans on him (rad, + to his left; Match::shoulderDuels).
  float jostle = 0.0f;
  // Out of breath: 0 fresh .. 1 spent (MatchPlayer::breathe).
  float tired = 0.0f;
  // Whoever he has in his arms (Gesture::Hug, match/Hug.hpp) or his hands on
  // (match/Clash.hpp), by the place of that one among the people of the scene
  // (the players first); -1: nobody.
  int mate = -1;
  // His physique for the physics of contacts and falls, estimated from his
  // height, build and strength (setPhysique): mass (kg) and how firmly he
  // holds himself and keeps his balance (0..1). Internal values of the
  // simulation, never shown as data about the player.
  float mass = 75.0f;
  float firm = 0.5f;
};

// Facing while moving, for players and officials. Walking, a body can face
// anywhere (it steps backwards or sideways watching the ball); the faster it
// goes, the closer it must face the way it goes, since nobody runs sideways
// or backwards at speed: past that it faces as near to what it watches as
// the speed allows and the head turns the rest of the way. `shuffle` is the
// stance of a keeper or a jockeying defender, square a little faster.
// Largest angle (rad) between the facing and the way a body moving at
// `speed` m/s goes.
float maxFacingOffset(float speed, bool shuffle);
// The facing for a body facing `facing` that goes with velocity `vel` and
// wants to look along `lookYaw`. Looking straight back it keeps turning the
// way it already is turned (no flip from one side to the other).
float headingFor(float facing, Vector2 vel, float lookYaw, bool shuffle);
// The way to turn the body for, for a body moving with `vel` that is heading
// for `desired`: setting off or speeding up the way it goes, mostly the way it
// heads for (it turns before it runs off); still carrying speed some other
// way, the way it goes (a runner brakes and curves facing the way the
// momentum takes it: it cannot face a new way and slide there sideways).
Vector2 facingWay(Vector2 vel, Vector2 desired);
// Highest turn of the head and shoulders from the facing (rad).
inline constexpr float kMaxLookTurn = 2.0f;

// Cached attributes (0..1) used every step.
struct Skills {
  float acceleration, pace, agility, reactions, balance;
  float control, dribbling, composure, vision;
  float shortPass, longPass, crossing;
  float finishing, shotPower, longShots;
  float heading, jumping, strength, stamina, aggression;
  float tackling, marking, interceptions, positioning;
  float gkDiving, gkHandling, gkKicking, gkReflexes, gkPositioning;
};
Skills skillsFrom(const Player& p);
// The body of a player from his data: his height (1.80 m when unknown) and,
// for the physics of contacts, an estimated mass (from the height, his build
// and his strength: a footballer's body mass index, about 21 to 25) and how
// firmly he stands (strength and balance). Estimates for the simulation only.
void setPhysique(Body& b, const Player& p, const Skills& sk);

// Goalkeeper dive, shared by the physics (Match) and the keeper AI. The
// keeper first pushes off the ground (his speed builds up), then flies with
// the sideways speed slowly decaying, then lands; the arms stretch out beyond
// the head during the first quarter of a second.
namespace dive {
inline constexpr float kPushOff = 0.18f;  // s
inline constexpr float kFlight = 0.35f;   // s
inline constexpr float kArm = 1.05f;      // m: hands beyond the body centre
inline constexpr float kArmTime = 0.25f;  // s
inline constexpr float kDuration = 1.15f; // s: until he starts getting up
inline constexpr float kGetUp = 0.5f;     // s: up again quickly for the next one...
inline constexpr float kGetUpHeld = 0.95f; // ... and with no hurry with the ball safe in his hands
// Top speed of the push-off (m/s).
float topSpeed(const Skills& sk);
// Radius around the stretched arms within which the ball is reached.
float handReach(const Skills& sk);
// Sideways distance of the body centre `t` s into a dive from a standstill.
float bodyTravel(float speed, float t);
// Sideways distance the hands reach `t` s into a dive from a standstill.
float cover(float speed, float t, float handReach);
// Where the stretched hands are (world; y up) `b.actTime` s into the dive
// `b` is doing: towards the dive from the body centre, as high as the dive
// goes (`b.actParam` 0 low .. 1 high).
Vector3 hands(const Body& b);
inline float getUp(const Body& b) { return b.holdingBall ? kGetUpHeld : kGetUp; }
}  // namespace dive

// How a player speeds up, brakes and turns on his feet (m/s^2 of his body).
// He drives off hardest from a standstill and less and less as he nears his
// top speed (the speed curve of a sprint: 10 m take him as long as with an
// even MatchPlayer::accel(), but the first steps are the quick ones and the
// last metres per second come slowly). Braking and turning take what the
// studs hold and what his legs can stand: an agile player does both better,
// a heavy body carries on further, faster it turns wider, and tired legs give
// less of everything.
namespace motion {
inline constexpr float kWetGrip = 0.88f;  // the studs on a wet pitch, against a dry one
struct Limits {
  float drive = 0.0f;  // speeding up the way he goes
  float brake = 0.0f;  // slowing down
  float turn = 0.0f;   // across the way he goes
};
// The change of velocity of one step of `dt` s from `vel` towards `want`:
// what he uses to slow down he does not have to turn (and the other way
// round), so a sharp turn at speed is a brake, a cut and a new start.
Vector2 change(Vector2 vel, Vector2 want, const Limits& l, float dt);
// How fast he turns (rad/s) in the next step of `dt` s, turning at `rate` now
// and with `off` still to go (rad), `most` the quickest he can: a body has
// weight turning too. It takes him some hundredths of a second to get up to
// speed, and he slows down in time to end up facing the way he wants.
inline constexpr float kTurnUp = 14.0f;    // 1/s: speeding up, of the quickest he turns
inline constexpr float kTurnDown = 24.0f;  // ... and slowing down
float turning(float rate, float off, float most, float dt);
}  // namespace motion

// Speed a player loses per second while an action holds him where he is
// (getting up, a throw-in and the other actions that lock the movement).
inline constexpr float kLockedDrag = 9.0f;

// A body knocked off its feet by a contact (a foul, a tackle that takes the
// legs): it goes on with most of the momentum of the run and of the contact
// while it goes down (the legs are left behind: kAirKeep), loses some more
// landing (the hands, the knees and the chest take it: kLandKeep) and slides
// out on the grass, which slows it evenly, as friction does (kSlide). The
// renderer's physics of the fall (render/Ragdoll) is steered the same way,
// so the body is drawn where the match has it; the numbers are those the
// physics gives for falls of every kind (tests/test_ragdoll.cpp).
namespace fall {
inline constexpr float kAirTime = 0.40f;   // s going down
inline constexpr float kAirKeep = 0.90f;   // of the speed he went down with, kept meanwhile
inline constexpr float kLandKeep = 0.80f;  // of it, kept once he lands
inline constexpr float kSlide = 4.7f;      // m/s^2: the grass slowing a body sliding on it
inline constexpr float kGetUp = 0.9f;      // s getting up (from lying on the front or the back)
// Down for at least this long once the body is still: it is arranged to get
// up meanwhile (render/Ragdoll::kSettle) (s).
inline constexpr float kArrange = 0.6f;
// From the contact until he starts to get up, however slight it was: the
// body has come down by then (a slow topple takes up to about a second) and
// been arranged (s).
inline constexpr float kDownAtLeast = 1.5f;
// Knocked down by a contact: falling (Act::Fall) since the contact, not lying
// down by himself (a keeper in dismay at a goal goes down without one).
bool knockedDown(const Body& b);
// How far (m) a body knocked down at `speed` (m/s) has gone `t` s into the
// fall, how fast it goes then (m/s), and when it stops (s).
float distance(float speed, float t);
float speedAt(float speed, float t);
float restTime(float speed);
// Knocks him down for `duration` s (at least until the body has stopped and
// been arranged to get up): the push of the contact (Body::hitPush, given by
// Match::knock) goes into his velocity, which the fall starts with (`moved`:
// it is in it already, the momentum of two bodies meeting).
void start(Body& b, float duration, bool moved = false);
}  // namespace fall

// A contact he takes on his feet (a tackle on the shins, a shoulder, two
// runners meeting): it knocks him off his stride, his legs give less for a
// moment and he finds his balance again over the next steps. Whether he stays
// up or goes down comes from how hard it was on him against the footing he
// has (his balance and strength, the breath he has left): no chance in it.
namespace stagger {
// Until the hardest contact he can take on his feet is over (s); a lighter
// one is over sooner.
inline constexpr float kTime = 1.0f;
// A foul takes him down more easily than the same contact in a fair duel (he
// is not braced for it): the share of his footing he has against it.
inline constexpr float kFoulFooting = 0.8f;
// How hard the last contact is on his feet (m/s): the push itself
// (Body::hitPush; at the shoulders, braced for it, a good deal less) and, the
// lower it came (Body::hitHeight), a share of the run he was on: with his
// legs held the rest of him goes on over them.
float load(const Body& b);
// The hardest one he stays up from (m/s).
float footing(const Skills& sk, float energy);
// He stays up: `share` of his balance (0..1) gone. `moved`: his velocity has
// the push in it already (two bodies meeting exchange their momentum);
// otherwise it goes into it here, and legs held lose him some of his run.
void start(Body& b, float share, bool moved);
// What is still missing of his balance (0..1), from the time since the contact.
float now(const Body& b);
}  // namespace stagger

// Slide tackle: the player goes down and slides on, his speed dying away
// (the tackle reaches for the ball meanwhile), then gets up where the body
// comes to rest, the movement still locked.
namespace tackle {
inline constexpr float kDuration = 0.42f;
inline constexpr float kFootIn = 0.35f;  // share of it when the foot is at the ball
}  // namespace tackle

namespace slide {
inline constexpr float kDuration = 1.15f;  // s on the ground
inline constexpr float kPushOff = 0.10f;   // s of them throwing himself into it: up to its speed, its way
inline constexpr float kDrag = 2.1f;       // 1/s: speed lost while sliding
inline constexpr float kGetUp = 0.55f;     // s getting up
// How much further the body goes until it is up from the slide, from the
// speed `speed` (m/s) at `t` s on the ground (kDuration + the time getting
// up once getting up).
float restDistance(float speed, float t);
// ... and where that is.
Vector2 restPlace(const Body& b);
}  // namespace slide

struct MatchPlayer {
  // identity
  Player info;            // copy of the squad data (attributes, number, appearance)
  int team = 0;
  int slot = 0;           // formation slot (0..10)
  Pos role = Pos::CM;     // position played in the formation
  bool keeper = false;
  Skills sk{};
  // state
  Body body;
  // What he has left (fresh = 1): `reserve` is what the match has taken from
  // his legs, for good; `energy` the breath he has now, never more than that:
  // a sprint takes it quickly, a jog or a rest gives it back.
  float energy = 1.0f;
  float reserve = 1.0f;
  float still = 0.0f;      // s he has been standing
  // getting his breath back at a stoppage (Match::catchBreath): the hands on
  // the hips from kRestTired (Body::tired) on, on the knees from kBentTired
  bool resting = false;
  static constexpr float kRestTired = 0.08f, kBentTired = 0.42f;
  bool active = true;      // on the pitch (false after a red card, or while walking off)
  // Walking off the pitch (substituted): drawn, but out of the game. He
  // leaves at `exitTo`; then `subBench` (the bench player replacing him)
  // comes on with this match index.
  bool leaving = false;
  Vector2 exitTo{0.0f, 0.0f};
  float leaveTime = 0.0f;
  int subBench = -1;
  float leaveWait = 0.0f;  // sent off: seconds he stays (the card shown) before he walks off
  float onSince = 0.0f;    // game minute he came on (0: started the match)
  int yellows = 0;
  float touchCooldown = 0.0f;  // cannot control the ball right after kicking
  float recover = 0.0f;        // stumble / recovery time (cannot act)
  float topSpeed = 7.5f;       // m/s at full energy
  float bend = 0.0f;           // how far his run is bent round somebody (rad; traffic::steer)
  // pending orders
  bool kickPending = false;
  KickOrder pendingKick;
  float kickBuffer = 0.0f;     // seconds left for a first-time kick to happen
  bool kickReleased = false;   // the current kick action already touched the ball
  // AI scratch
  Vector2 aiTarget{0.0f, 0.0f};
  float aiThink = 0.0f;
  int aiMark = -1;

  void setFresh(float level);  // starts the match, or comes on, with this much
  // One step of running (or resting) at `speed` m/s; `share`: how much of the
  // usual ten minutes of play a second of this match stands for.
  void breathe(float speed, float dt, float share);
  void halfTime();             // a rest in the dressing room
  // How much more breath he has now than the usual (which his ratings are
  // for): above 0 he is a little quicker than they say, below it slower.
  float freshness() const;
  float maxSpeed() const;      // with energy
  static constexpr float kJog = 0.64f;  // how much of it a run that is not a sprint has
  float accel() const;         // speeding up from a standstill, evened out over a run of some 10 m (m/s^2)
  float braking(float grip = 1.0f) const;  // slowing down (m/s^2)
  motion::Limits limits(float speed, float grip = 1.0f) const;
  // Metres he still needs to stop from `speed` (m/s), and the fastest he may
  // go `distance` m before a point where he is to stand (m/s), braking with
  // `share` of what he can.
  float stopDistance(float speed, float grip = 1.0f) const;
  float arriveSpeed(float distance, float share = 0.8f) const;
  // ... and for the last steps up to something he is going to stop at (a ball
  // to pick up), braked calmly and evenly.
  float lastSteps(float distance) const { return arriveSpeed(distance, 0.2f); }
};

}  // namespace rsf::match
