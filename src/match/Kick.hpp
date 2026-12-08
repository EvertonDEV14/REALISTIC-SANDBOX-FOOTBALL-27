#pragma once
#include "match/Ball.hpp"
#include "match/MatchPlayer.hpp"

namespace rsf::match {

struct KickInput {
  KickOrder order;
  Vector3 ballPos;
  Vector3 ballVel;        // for first-time kicks
  Vector2 playerPos;
  float playerFacing = 0.0f;
  Vector2 receiverVel{0.0f, 0.0f};
  int attackDir = 1;      // +1 / -1 (shots aim at that goal)
  float pressure = 0.0f;  // 0..1 (nearest opponent)
  float skillScale = 1.0f;  // difficulty multiplier on accuracy (CPU)
  const Skills* sk = nullptr;
  bool keeper = false;
};

struct KickResult {
  Vector3 vel{0.0f, 0.0f, 0.0f};
  Vector3 spin{0.0f, 0.0f, 0.0f};
  float errorAngle = 0.0f;  // radians applied (for statistics / tests)
};

// Turns an intention (type, target, power) into the ball's initial velocity
// and spin using the same physics as the match (so passes arrive where they
// were aimed, crosses land in the area and shots cross the goal line at the
// chosen height), then applies a bounded error that depends on the player's
// attributes, the power used, the body angle and the pressure.
KickResult solveKick(const KickInput& in, const BallPhysics& physics, Rng& rng);

// Initial speed of a ground pass that covers `distance` and still has
// `endSpeed` when it arrives (rolling resistance + drag, closed form).
float groundPassSpeed(const BallEnvironment& env, float distance, float endSpeed);

// Speed for a lofted kick at `elevation` (radians) to land `distance` away
// (with `backspin` rad/s of backspin, which makes the ball float further).
float loftedSpeed(const BallPhysics& physics, float distance, float elevation, float startHeight = kBallRadius,
                  float backspin = 0.0f);

// Spin helpers (world axes; yaw is the direction of travel in the XZ plane).
Vector3 backspinFor(float yaw, float rate);  // lifts the ball (floating pass, chip)
Vector3 topspinFor(float yaw, float rate);   // makes it dip (driven shot)
// Sign of spin.y that bends the ball towards `side` (a ground direction).
float sideSpinTowards(float yaw, Vector2 side, float rate);

}  // namespace rsf::match
