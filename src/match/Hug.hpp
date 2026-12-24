#pragma once
// Two people in each other's arms (Gesture::Hug, Body::mate): chest to chest,
// each looking a little past the other so that their heads go side by side.
// Whoever brings them together (the match after a goal, the title ceremony)
// stands them by these; the renderer puts the arms round them from the same
// places.
#include "match/MatchPlayer.hpp"

namespace rsf::match::hug {

// Of the other's size or less: his arms go round the waist and the other's
// over his shoulders (two of a size: the right one over, the left one round).
inline constexpr float kShorter = 0.945f;
// From this near the arms start to close round the other (for 1.80 m).
inline constexpr float kReach = 0.80f;
// How long one lasts, the last steps towards each other included (s); in a
// hurry, no less than this.
inline constexpr float kLength = 2.9f, kShortest = 2.2f;

// How far apart two people stand in each other's arms (m).
float gap(const Body& a, const Body& b);
// The way `me` faces his mate there.
float facing(const Body& me, const Body& mate);
// The velocity that takes `me` to his place before a mate who waits for him
// (`pace` at most), easing off as he gets there.
Vector2 approach(const Body& me, const Body& mate, float pace);

}  // namespace rsf::match::hug
