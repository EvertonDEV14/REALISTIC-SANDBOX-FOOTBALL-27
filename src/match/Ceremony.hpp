// Ceremonies of a stoppage (Etapa 3): the referee showing a card, a goal
// celebrated, a big chance missed, a penalty contested (item 6.2 of the
// official Etapa 3). They are part of the match: people move
// and gesture (MatchCeremony.cpp) while the clock is stopped, the restart
// waits for them, and Match::skipCeremony() ends one at once with the match
// in the state it would have reached (nobody left frozen in a gesture, the
// player sent off already off the pitch, the kick-off set). The presentation
// (matchday/Cinematics) reads them to frame its shots; it never moves anybody.
#pragma once
#include <cstdint>

#include "raylib.h"

namespace rsf::match {

enum class CeremonyKind : uint8_t { None, Card, Goal, Miss, Protest };

// Four ways a yellow card is taken and four a red one (two straight reds,
// two second yellows), picked from the moment of the match.
enum class CardScene : uint8_t {
  YellowAccept,     // a hand raised, head down: he knows
  YellowProtest,    // arms out at the referee
  YellowHandsOnHips,
  YellowDisbelief,  // hands on the head
  RedDisbelief,     // straight red: hands on the head, then off
  RedProtest,       // straight red: protests, then off
  SecondYellowHeadDown,  // yellow then red: head down, straight off
  SecondYellowArgue,     // yellow then red: argues, then off
  Count
};
const char* cardSceneName(CardScene s);
inline bool cardSceneRed(CardScene s) { return s >= CardScene::RedDisbelief; }

// How the scorer celebrates. The first six from Etapa 3; the last four came
// with the controlled celebration (item 6.1 of the official Etapa 3): a kiss
// of the crest, a hand cupped to the ear at the stands, a finger on the lips
// (at the home crowd, away from home) and both hands pointing at the sky.
enum class CelebrationStyle : uint8_t {
  KneeSlide, Point, Jump, ArmsOpen, Group, ArmsUp, BadgeKiss, CupEar, Shush, SkyPoint, Count
};
const char* celebrationName(CelebrationStyle s);

// The goalkeeper who has just conceded (chosen by what happened, not at random).
enum class KeeperReaction : uint8_t {
  LieDown,     // face down on the grass: a late goal that cost his team
  Sit,         // sitting where his dive left him
  Complain,    // at the defender who should have stopped it
  LookAtBall,  // turned to the ball in the net (a shot from distance, the default)
  Count
};
const char* keeperReactionName(KeeperReaction r);

enum class MissReaction : uint8_t { HandsOnHead, Crouch, LookUp, Disbelief, Kneel, Count };

// The confrontation that now and then comes before a straight red card
// (match/Clash.hpp): the offender (Ceremony::actor) and a teammate of the one
// he fouled, until they are taken apart. The card waits for its end.
enum class ClashStage : uint8_t {
  None,     // there is none (or not yet: nobody has been found for it)
  Comes,    // the rival runs at the offender, who gets up and faces him
  FaceOff,  // nose to nose
  Shove,    // one of them shoves the other in the chest
  Back,     // ... who comes back at him
  Grab,     // each has the other by the shirt
  Parted,   // the referee between them, a teammate holding each of them back
  Over,     // taken apart: the card is shown
};
const char* clashStageName(ClashStage s);
struct Clash {
  ClashStage stage = ClashStage::None;
  float at = 0.0f;            // when this stage began (Ceremony::time)
  float until = 0.0f;         // how long it lasts (s; Comes, Back, Grab: at the most)
  bool pending = false;       // the card is still to be given (Match::giveCard)
  int victim = -1;            // the one who was fouled
  int rival = -1;             // who runs at the offender
  int holds[2] = {-1, -1};    // who takes them away: a teammate of the offender, one of the rival
  int others[2] = {-1, -1};   // one more of each team who comes over
  Vector2 spot{0.0f, 0.0f};   // where the offender goes to meet him, clear of the one on the grass; then
                              // the middle the two are taken apart from
  Vector2 way{1.0f, 0.0f};    // from the offender to the rival (unit)
  Vector2 side{0.0f, 1.0f};   // square to it: their teammates come from there, the referee from the other side
  bool returns = false;       // the shoved one will shove back
  bool shoved = false;        // ... has done so
  bool offenderShoves = false;  // the shove under way is the offender's
  bool protests = false;      // the offender has had his say as the rival came
};

struct Ceremony {
  CeremonyKind kind = CeremonyKind::None;
  float time = 0.0f;     // seconds since it began
  float prev = -1.0f;    // ... at the step before (a moment is reached once: prev < at <= time)
  float length = 0.0f;   // when it ends
  int actor = -1;        // card: the player booked; goal: the scorer (celebrating); miss: the shooter
  int team = -1;         // his team (goal: the scoring team)
  // ---- card ----
  int cardKind = 0;      // 1 yellow, 2 red, 3 second yellow
  CardScene card = CardScene::YellowAccept;
  float cardAt = -1.0f;  // when the referee showed it (-1: still on his way)
  Vector2 refSpot{0.0f, 0.0f};
  bool confrontation = false;  // a teammate steps in to take him away (rare)
  int other = -1;              // that teammate
  float walkFrom = 0.0f;       // when the referee set off to show it (after a confrontation: its end)
  Clash clash;                 // the confrontation before a straight red (rarer still)
  Vector2 refLook{0.0f, 0.0f}; // ... and what the referee is turned to in it
  // ---- goal ----
  CelebrationStyle style = CelebrationStyle::ArmsUp;
  Vector2 spot{0.0f, 0.0f};    // where the scorer celebrates (a corner flag, the crowd)
  float arrived = -1.0f;       // when his celebration began (at his spot, or where the player chose)
  bool celebrated = false;     // his celebration started (once, on arrival)
  // The moment the goal sinks in: until then the scorer runs on with what is
  // left of his run, slowing down, and nobody celebrates yet (a goal was not
  // celebrated at once the instant the ball went in).
  float react = 0.0f;
  // The player's own team scored (and the presentation follows him): he
  // takes the scorer where he wants, within the stadium, and the celebration
  // button starts it there (Match::celebrateNow); without it, it starts by
  // itself at `freeUntil`.
  bool human = false;
  float freeUntil = 0.0f;
  bool followed = false;       // ... and its second part (after a jump: arms up)
  int assist = -1;             // who he points at (Point)
  int keeper = -1;             // the goalkeeper who conceded
  KeeperReaction keeperReaction = KeeperReaction::LookAtBall;
  int complainTo = -1;         // the defender he complains to
  bool rout = false;           // a heavy defeat: he kicks the ball away instead of throwing it to halfway
  int end = 0;                 // end of the goal scored in (+1 / -1)
  int mates[6] = {-1, -1, -1, -1, -1, -1};  // teammates who join the scorer, in ring order
  int mateCount = 0;
  Vector2 ring[6] = {};        // where each of them gathers
  float ballOut = -1.0f;       // when the keeper sent the ball back to halfway
  float keeperByBall = 0.0f;   // how long he has been by the ball in his net (hold::overBall)
  // The teammate who goes into the scorer's arms once he has had his moment
  // (-1: nobody yet), when they turned to each other and how long it lasts.
  int hugger = -1;
  float hugAt = -1.0f;
  float hugFor = 0.0f;
  // ---- miss ----
  MissReaction miss = MissReaction::HandsOnHead;
  bool decisive = false;       // late, one on one, the equaliser: the special reaction
  // ---- protest (a penalty given: the defending team at the referee) ----
  // `team` is the team that contests it, `actor` the one who leads (the
  // offender, or the nearest), `refSpot` where the referee stands his ground.
  // Each of the group goes to his own place round the referee (`around`, from
  // him) and makes his own gestures, one after another (`script`), from his
  // own moment (`due`): never the same gesture at the same moment.
  static constexpr int kProtesters = 4;
  int crowd[kProtesters] = {-1, -1, -1, -1};  // [0] the leader, then the others by how far they come from
  int crowdCount = 0;
  Vector2 around[kProtesters] = {};           // their places, from the referee
  float due[kProtesters] = {0.0f, 0.0f, 0.0f, 0.0f};  // when each one's gestures start
  uint8_t step[kProtesters] = {0, 0, 0, 0};   // the gesture of his script he is at
  float gap[kProtesters] = {0.0f, 0.0f, 0.0f, 0.0f};   // his pause between two gestures
  float scale[kProtesters] = {1.0f, 1.0f, 1.0f, 1.0f};  // his gestures a little longer or shorter
  int calmer = -1;             // a teammate who comes to take the leader away (now and then)
  int cheer = -1;              // an attacker who applauds the decision
  bool heated = false;         // late in a close match: more of them, for longer
  float refLeaves = 0.0f;      // when the referee walks away to the spot (they follow him a few steps)
  bool keeperProtests = false; // the keeper, on his way to his line, at the referee too
};

// A protester's gestures (the leader, the second, the one who stays back in
// disbelief, the fourth), with their lengths in seconds.
struct ProtestBeat {
  uint8_t gesture = 0;  // match::Gesture
  float length = 0.0f;
};
const ProtestBeat* protestScript(int k, int* count);

}  // namespace rsf::match
