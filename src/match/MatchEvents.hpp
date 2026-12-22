#pragma once
#include <array>
#include <string>
#include <vector>

#include "match/MatchTypes.hpp"
#include "players/Position.hpp"

namespace rsf::match {

enum class RestartKind : uint8_t { None, Kickoff, ThrowIn, Corner, GoalKick, FreeKick, IndirectFreeKick, Penalty, DropBall };
const char* restartLabel(RestartKind k);  // "Lateral", "Escanteio"...

// How a player touched the ball (the Touch event's extra). The kinds marked
// (+) come with an event of their own in the same step, which says more
// about the contact: Kick, Save or Block.
enum class TouchKind : uint8_t {
  Control,  // brought under control: foot, thigh or chest
  Deflect,  // ran off the shin or the body
  Tackle,   // won with a tackle
  Catch,    // caught by the keeper (not a shot)
  Parry,    // pushed away by the keeper (not a shot)
  Strike,   // (+) kicked, headed or thrown: the Kick event
  Save,     // (+) a shot caught or parried: the Save event
  Block,    // (+) a shot blocked by an outfield player: the Block event
};

enum class EventType : uint8_t {
  Kick,          // value = speed, extra = KickType
  Touch,         // a player touched the ball (one a player and a step): value = ball speed, extra = TouchKind
  Bounce,        // value = impact speed
  Post,
  Crossbar,
  Net,           // ball hit the inner net (value = speed, extra = end)
  OuterNet,
  Boards,
  Goal,          // team scored; player = scorer, other = assist (-1), extra = 1 own goal
  Save,          // player = keeper, value = shot speed, extra 0 catch / 1 parry
  Block,         // shot blocked by an outfield player
  Tackle,        // player = tackler, other = victim, extra 1 = won the ball
  Foul,          // player = offender, other = victim, extra 1 = in the penalty area
  Card,          // player, value 1 yellow, 2 red, 3 second yellow (red)
  Advantage,     // team that benefits
  Offside,       // player = offender
  Out,           // extra = RestartKind awarded, team = team awarded
  Whistle,       // extra 0 short, 1 long, 2 three blasts (end of match)
  Kickoff,
  HalfTime,
  FullTime,
  Substitution,  // player = match index replaced (new player already in place), extra = bench index
  RestartTaken,  // extra = RestartKind
  Danger,        // dangerous attack (value 0..1)
  NearMiss,      // shot close to the goal
  Possession,    // team gained possession
};

struct MatchEvent {
  EventType type;
  int team = -1;
  int player = -1;
  int other = -1;
  float value = 0.0f;
  int extra = 0;
  Vector3 pos{0.0f, 0.0f, 0.0f};
};

struct GoalRecord {
  int team = 0;
  int scorer = -1;  // match player index at the time
  int assist = -1;
  bool ownGoal = false;
  bool penalty = false;
  int minute = 0;   // displayed minute (e.g. 45 + 2 -> 47 shown as "45+2")
  int added = 0;
  std::string scorerName, assistName;
  std::string scorerId;  // the player's id (the index may hold a substitute later)
};

struct CardRecord {
  int team = 0;
  int player = -1;
  int kind = 1;  // 1 yellow, 2 red, 3 second yellow
  int minute = 0;
  std::string name;
  std::string playerId;
};

struct SubRecord {
  int team = 0;
  int player = -1;  // match index (the substitute plays with it now)
  int minute = 0;   // displayed minute
  int added = 0;
  bool halfTime = false;
  std::string outName, inName;
  std::string outId, inId;
  int outNumber = 0, inNumber = 0;          // shirt numbers (0 = none)
  Pos outPos = Pos::CM, inPos = Pos::CM;    // main positions of the two players
};

struct TeamStats {
  int goals = 0;
  int shots = 0, shotsOnTarget = 0;
  int passes = 0, passesCompleted = 0;
  int tackles = 0, tacklesWon = 0;
  int fouls = 0, corners = 0, offsides = 0, saves = 0;
  int yellow = 0, red = 0;
  int substitutions = 0;
  float possessionTime = 0.0f;
};

struct MatchStats {
  std::array<TeamStats, 2> team{};
  std::vector<GoalRecord> goals;
  std::vector<CardRecord> cards;
  std::vector<SubRecord> subs;
  int possessionPercent(int t) const {
    float a = team[0].possessionTime, b = team[1].possessionTime;
    if (a + b < 1e-3f) return 50;
    return static_cast<int>(std::lround(100.0f * (t == 0 ? a : b) / (a + b)));
  }
};

}  // namespace rsf::match
