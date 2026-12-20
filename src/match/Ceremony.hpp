// Ceremonies of a stoppage (Etapa 3): the referee showing a card, a goal
// celebrated, a big chance missed. They are part of the match: people move
// and gesture (MatchCeremony.cpp) while the clock is stopped, the restart
// waits for them, and Match::skipCeremony() ends one at once with the match
// in the state it would have reached (nobody left frozen in a gesture, the
// player sent off already off the pitch, the kick-off set). The presentation
// (matchday/Cinematics) reads them to frame its shots; it never moves anybody.
#pragma once
#include <cstdint>

#include "raylib.h"

namespace rsf::match {

enum class CeremonyKind : uint8_t { None, Card, Goal, Miss };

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

enum class CelebrationStyle : uint8_t { KneeSlide, Point, Jump, ArmsOpen, Group, ArmsUp, Count };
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
  // ---- goal ----
  CelebrationStyle style = CelebrationStyle::ArmsUp;
  Vector2 spot{0.0f, 0.0f};    // where the scorer celebrates (a corner flag, the crowd)
  float arrived = -1.0f;       // when he got there
  bool celebrated = false;     // his celebration started (once, on arrival)
  bool followed = false;       // ... and its second part (after a jump: arms up)
  int assist = -1;             // who he points at (Point)
  int keeper = -1;             // the goalkeeper who conceded
  KeeperReaction keeperReaction = KeeperReaction::LookAtBall;
  int complainTo = -1;         // the defender he complains to
  bool rout = false;           // a heavy defeat: he kicks the ball away instead of throwing it to halfway
  int end = 0;                 // end of the goal scored in (+1 / -1)
  int mates[6] = {-1, -1, -1, -1, -1, -1};  // teammates who join the scorer, in ring order
  int mateCount = 0;
  float ballOut = -1.0f;       // when the keeper sent the ball back to halfway
  // ---- miss ----
  MissReaction miss = MissReaction::HandsOnHead;
  bool decisive = false;       // late, one on one, the equaliser: the special reaction
};

}  // namespace rsf::match
