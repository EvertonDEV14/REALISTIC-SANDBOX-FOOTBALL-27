// People finding their way round each other: a player running somewhere
// looks a moment ahead and bends his run round whoever he would walk into (a
// teammate, an opponent he has no business with, the referee), as anybody
// does. Duels are left alone: the ball, the man on it and those fighting for
// it are what they run at.
#pragma once
#include <span>

#include "raylib.h"

namespace rsf::match {

class Match;

namespace traffic {

// The room two people passing each other leave between them (m, from the
// middle of one to the middle of the other), how far ahead they look (s) and
// the most a run is bent for it (rad).
inline constexpr float kRoom = 1.05f;
inline constexpr float kAhead = 1.4f;
inline constexpr float kBend = 0.63f;

// Somebody on his way: where he is, how he moves.
struct Walker {
  Vector2 pos{0.0f, 0.0f};
  Vector2 vel{0.0f, 0.0f};
};

// How far somebody at `pos`, on his way at `want` (m/s), bends his run to
// pass the others with room (rad, as the angles of the pitch: + to his
// right), from how far he is bending it already (`now`: he keeps the side he
// has chosen). 0 when nobody is in his way. Of two running straight at each
// other, each goes to his own right.
float bend(Vector2 pos, Vector2 want, std::span<const Walker> others, float now);

// The next bend of the run, from `now` towards `target`, within a step.
float ease(float now, float target, float dt);

// The velocity `want` of somebody the match moves by itself, bent round
// everybody else on the pitch: an official (`self` < 0), a player walking off,
// the people of a scene (`to`: whoever he is going to, not in his way).
// `bend` is his, eased on by this step.
Vector2 round(const Match& m, int self, Vector2 pos, Vector2 want, float& bend, int to, float dt);

// Where somebody on his way from `p` to `at` heads for to keep `room` from
// `c`: straight there, or past it by the side his place is on.
Vector2 past(Vector2 p, Vector2 at, Vector2 c, float room);

// Bends the commands of the players the computer moves (before the restart
// zones, which have the last word: zones::steer).
void steer(Match& m);

}  // namespace traffic
}  // namespace rsf::match
