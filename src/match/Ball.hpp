#pragma once
#include <vector>

#include "match/MatchTypes.hpp"

namespace rsf::match {

struct BallState {
  Vector3 pos{0.0f, kBallRadius, 0.0f};
  Vector3 vel{0.0f, 0.0f, 0.0f};
  Vector3 spin{0.0f, 0.0f, 0.0f};  // angular velocity (rad/s, world axes)
  Quaternion rot{0.0f, 0.0f, 0.0f, 1.0f};  // visual orientation
  int inGoal = 0;      // +1/-1 while inside the net at that end, 0 otherwise
  bool onGround = true;

  float speed() const { return Vector3Length(vel); }
  float groundSpeed() const { return std::sqrt(vel.x * vel.x + vel.z * vel.z); }
};

enum class ContactKind : uint8_t { Bounce, Post, Crossbar, Net, OuterNet, Boards };

struct BallContact {
  ContactKind kind;
  float speed;     // impact speed along the normal (m/s)
  Vector3 point;
  int end = 0;     // goal end (+1/-1) for posts, bar and nets
};

// Surface and air parameters (wet pitches roll faster and bounce lower).
struct BallEnvironment {
  float rollingDecel = 0.62f;   // m/s^2 on dry grass
  float restitution = 0.60f;    // vertical bounce coefficient
  float groundFriction = 0.42f; // tangential friction on impact
  float drag = 0.0125f;         // quadratic drag (1/m)
  float magnus = 0.0052f;       // spin to lateral acceleration
  float spinDecayAir = 0.35f;   // 1/s
};

// Ball integrator: gravity, quadratic drag, Magnus effect, bounces with
// friction and spin transfer, rolling resistance, goal posts and crossbar,
// soft net pockets (the gameplay model of the net: a spring-damper surface
// that stops the ball the same way at every graphics quality) and the
// advertising boards around the pitch.
class BallPhysics {
 public:
  BallEnvironment env;

  void step(BallState& b, float dt, std::vector<BallContact>* contacts) const;
  // Samples future positions (ignoring players) every `interval` seconds.
  void predict(const BallState& b, float interval, int count, Vector3* out) const;
  // Time for a rolling/airborne ball to reach the plane x = planeX (or -1).
  float timeToPlaneX(const BallState& b, float planeX, float maxTime, Vector3* hit) const;

 private:
  void substep(BallState& b, float h, std::vector<BallContact>* contacts) const;
  void collideFrame(BallState& b, std::vector<BallContact>* contacts) const;
  void collideNet(BallState& b, float h, std::vector<BallContact>* contacts) const;
};

// Net pocket geometry shared with the renderer (one end; mirror X for the other).
// Depth of the net (from the goal line) at height y.
inline float netDepthAt(float y) {
  float t = clampf(y / 2.3f, 0.0f, 1.0f);
  return lerpf(kGoalDepthGround, kGoalDepthTop, t);
}
inline constexpr float kNetBackTopHeight = 2.3f;

}  // namespace rsf::match
