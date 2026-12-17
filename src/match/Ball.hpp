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

// How low the roof hangs halfway back, averaged across its width (the middle
// hangs lower than along the sides): a firm net is hung tight, a loose one
// droops as in the reference pictures. The cloth of the renderer hangs in the
// same shape (NetCloth::tuning).
inline constexpr float kNetRoofSagFirm = 0.12f;
inline constexpr float kNetRoofSagLoose = 0.30f;
inline float netRoofSag(NetTension t) { return t == NetTension::Firm ? kNetRoofSagFirm : kNetRoofSagLoose; }

// Surface and air parameters (wet pitches roll faster and bounce lower).
struct BallEnvironment {
  float rollingDecel = 0.62f;   // m/s^2 on dry grass
  float restitution = 0.60f;    // vertical bounce coefficient
  float groundFriction = 0.42f; // tangential friction on impact
  float skidFriction = 0.40f;   // sliding friction of a ball skidding over the grass (not yet rolling)
  float drag = 0.0125f;         // quadratic drag (1/m)
  float magnus = 0.0052f;       // spin to lateral acceleration
  float spinDecayAir = 0.35f;   // 1/s
  // Inside of the net (spring and damper per unit mass): how far the ball
  // goes into the pocket and how little of its speed it keeps.
  float netStiffness = 380.0f;  // 1/s^2 (loose net, the default)
  float netDamping = 30.0f;     // 1/s
  float netGrip = 7.0f;         // 1/s, the cords holding the ball as it slides
  float netRoofSag = kNetRoofSagLoose;  // m, how low the roof of the net hangs halfway back
  void setNetTension(NetTension t);
  // Air drag on a ball rolling on the grass: the same air as in flight.
  float rollingDrag() const { return drag; }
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
  // `freeFlight` flies it as if the goal frame and the nets were not there:
  // the kick solvers aim by where the ball crosses the goal line, and a trial
  // ball that clips the bar and comes back must not read as one that fell
  // short (the solve converged on the bar instead of the height asked for).
  float timeToPlaneX(const BallState& b, float planeX, float maxTime, Vector3* hit, bool freeFlight = false) const;

 private:
  void substep(BallState& b, float h, std::vector<BallContact>* contacts, bool goalFrame = true) const;
  void collideFrame(BallState& b, std::vector<BallContact>* contacts) const;
  void collideNet(BallState& b, float h, std::vector<BallContact>* contacts) const;
};

// Net pocket geometry shared with the renderer (one end; mirror X for the
// other): a box net. The back panel hangs straight down kGoalDepthGround
// behind the goal line, from a rope at the height of the top of the crossbar
// to the ground frame; the roof runs from the crossbar to that rope and sags
// in between; the side panels close the box from the posts to the back.
inline constexpr float kNetBackTopHeight = kGoalHeight + kPostRadius;  // 2.50 m
// Height of the roof at depth d behind the goal line.
inline float netRoofY(float d, float sag) {
  float t = clampf(d / kGoalDepthTop, 0.0f, 1.0f);
  return kNetBackTopHeight - sag * std::sin(t * PI);
}

}  // namespace rsf::match
