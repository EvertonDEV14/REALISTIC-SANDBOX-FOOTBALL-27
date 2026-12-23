#pragma once
#include <vector>

#include "match/Ball.hpp"
#include "match/MatchPlayer.hpp"

namespace rsf::match {

struct KickInput {
  KickOrder order;
  Vector3 ballPos{0.0f, 0.0f, 0.0f};
  Vector3 ballVel{0.0f, 0.0f, 0.0f};  // for first-time kicks
  Vector2 playerPos{0.0f, 0.0f};
  float playerFacing = 0.0f;
  Vector2 receiverVel{0.0f, 0.0f};
  int attackDir = 1;      // +1 / -1 (shots aim at that goal)
  float pressure = 0.0f;  // 0..1 (nearest opponent)
  float skillScale = 1.0f;  // difficulty multiplier on accuracy (CPU)
  const Skills* sk = nullptr;
  bool keeper = false;
  bool rightFooted = true;  // his preferred foot (a shaped kick is struck with it)
  bool exact = false;  // without the execution error (the aim preview of a free kick, a staged strike)
};

// The point of the ball a shaped kick strikes (KickOrder::contact, or the
// point that gives its curl and dip), within the unit circle.
Vector2 kickContact(const KickOrder& o);
// How the strike at `contact` meets the ball with the preferred foot: > 0
// the inside of the foot wrapped round it (his natural curl: a right-footer
// struck on the right of the ball), < 0 the outside of the foot (a
// "trivela"), about 0 through the middle with the laces.
float insideOfFoot(Vector2 contact, bool rightFooted);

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

// The path the ball takes for a kick struck without the execution error (the
// aim preview of a free kick): from in.ballPos as solveKick sends it, in the
// air and on the grass with the match physics (players ignored), a point
// every `dt` seconds for at most `maxTime` seconds or until it is past a
// goal line.
std::vector<Vector3> kickPath(const KickInput& in, const BallPhysics& physics, float dt, float maxTime);

// Initial speed of a ground pass that covers `distance` and still has
// `endSpeed` when it arrives (rolling resistance + drag, closed form).
float groundPassSpeed(const BallEnvironment& env, float distance, float endSpeed);
// Time a rolling ball launched at `launch` takes to cover `distance` (closed
// form of the same rolling model), or -1 when it stops before.
float groundRollTime(const BallEnvironment& env, float distance, float launch);

// Ground passes (to feet and through balls) follow one model, shared by the
// kick itself, the AI and the human assistant, so a pass takes the time the
// players expect it to take:
// - the speed it reaches the receiver with grows with the distance (a long
//   pass must be struck harder to keep its pace), with the power chosen, with
//   the passer's technique and with the pressure on him; a through ball is
//   weighted softer, for the runner to meet it;
// - the launch speed comes from the rolling physics, limited by what the
//   passer can strike.
float groundPassArrival(KickType type, float distance, float power, float pressure, const Skills& sk);
float groundPassLaunch(const BallEnvironment& env, KickType type, float distance, float power, float pressure,
                       const Skills& sk);
float groundPassTime(const BallEnvironment& env, KickType type, float distance, float power, float pressure,
                     const Skills& sk);
// Fastest ball the player can strike (m/s), from shot power and strength.
float maxStrikeSpeed(const Skills& sk);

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
