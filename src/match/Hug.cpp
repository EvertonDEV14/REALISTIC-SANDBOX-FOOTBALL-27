#include "match/Hug.hpp"

#include <algorithm>
#include <cmath>

#include "match/BallHold.hpp"

namespace rsf::match::hug {

namespace {
// Between two people of 1.80 m: their chests meet as both lean in a little,
// and nobody's head is in the other's (measured on their bodies, from 1.62 m
// to 2.03 m, slight to heavy).
constexpr float kGap = 0.41f;
constexpr float kPast = 0.08f;  // (rad, to his own left)
}  // namespace

float gap(const Body& a, const Body& b) { return kGap * 0.5f * (hold::bodyScale(a.height) + hold::bodyScale(b.height)); }

float facing(const Body& me, const Body& mate) {
  const Vector2 to{mate.pos.x - me.pos.x, mate.pos.y - me.pos.y};
  return len(to) > 1e-3f ? wrapAngle(angleOf(to) - kPast) : me.facing;
}

Vector2 approach(const Body& me, const Body& mate, float pace) {
  const Vector2 to{mate.pos.x - me.pos.x, mate.pos.y - me.pos.y};
  const float L = len(to);
  if (L < 1e-3f) return {0.0f, 0.0f};
  const float v = clampf((L - gap(me, mate)) * 4.5f, -0.3f, pace);
  return {to.x / L * v, to.y / L * v};
}

}  // namespace rsf::match::hug
