#pragma once
// Room for a camera on the pitch: inside the advertising boards, nobody
// between the lens and what it shows. Shared by the scenes of the match
// (Cinematics) and the title ceremony.
#include <span>

#include "raylib.h"

namespace rsf::matchday {

// The nearest point inside the advertising boards.
Vector2 insideBoards(Vector2 p);
// Inside one of the goals (the net round the lens).
bool inGoal(Vector2 p);
// How far p is from the segment a-b.
float segmentDistance(Vector2 p, Vector2 a, Vector2 b);
// How many of `people` stand in the way of a camera at `cam` looking at
// `subject` (between the two, within `width` of the line, or where the lens
// is): who would hide it. Nobody within `round` of the subject counts.
int blockers(Vector2 cam, Vector2 subject, std::span<const Vector2> people, float width = 0.6f, float round = 0.45f);

}  // namespace rsf::matchday
