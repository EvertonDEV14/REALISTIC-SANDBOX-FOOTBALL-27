#include "match/Ball.hpp"

namespace rsf::match {

namespace {

constexpr float kR = kBallRadius;
constexpr float kBoardOffset = kBoardsBehind;  // advertising boards behind the lines
constexpr float kBoardHeight = 0.9f;
constexpr float kStandWall = 13.0f;    // first row of the stands (ball stops there)

struct Segment {
  Vector3 a, b;
};

Vector3 closestOnSegment(Vector3 p, Vector3 a, Vector3 b) {
  Vector3 ab = Vector3Subtract(b, a);
  float l2 = Vector3DotProduct(ab, ab);
  float t = l2 > 1e-8f ? clampf(Vector3DotProduct(Vector3Subtract(p, a), ab) / l2, 0.0f, 1.0f) : 0.0f;
  return Vector3Add(a, Vector3Scale(ab, t));
}

// Soft surface response: pushes the ball back along `n` (unit, pointing away
// from the surface into the free side) proportionally to the penetration and
// damps the velocity into the surface (both ways with `absorb`: the cords
// that gave way hold the ball on its way back too). Returns the inward speed.
float softPush(BallState& b, Vector3 n, float penetration, float h, float k, float c, float grip, bool absorb = false) {
  float vInto = -Vector3DotProduct(b.vel, n);  // > 0 when moving into the surface
  float a = k * penetration + c * (absorb ? vInto : std::max(0.0f, vInto));
  b.vel = Vector3Add(b.vel, Vector3Scale(n, a * h));
  // tangential grip (the net catches the ball)
  Vector3 vn = Vector3Scale(n, Vector3DotProduct(b.vel, n));
  Vector3 vt = Vector3Subtract(b.vel, vn);
  b.vel = Vector3Add(vn, Vector3Scale(vt, std::max(0.0f, 1.0f - grip * h)));
  b.spin = Vector3Scale(b.spin, std::max(0.0f, 1.0f - 3.0f * h));
  if (penetration > 1.1f) b.pos = Vector3Add(b.pos, Vector3Scale(n, penetration - 1.1f));
  return vInto;
}

}  // namespace

void BallPhysics::step(BallState& b, float dt, std::vector<BallContact>* contacts) const {
  float h = dt / static_cast<float>(kBallSubsteps);
  for (int i = 0; i < kBallSubsteps; ++i) substep(b, h, contacts);
}

void BallPhysics::substep(BallState& b, float h, std::vector<BallContact>* contacts, bool goalFrame) const {
  Vector3 prev = b.pos;
  bool airborne = b.pos.y > kR + 0.004f || b.vel.y > 0.05f;
  if (airborne) {
    b.onGround = false;
    float sp = Vector3Length(b.vel);
    Vector3 acc{0.0f, -kGravity, 0.0f};
    acc = Vector3Add(acc, Vector3Scale(b.vel, -env.drag * sp));
    acc = Vector3Add(acc, Vector3Scale(Vector3CrossProduct(b.spin, b.vel), env.magnus));
    b.vel = Vector3Add(b.vel, Vector3Scale(acc, h));
    b.spin = Vector3Scale(b.spin, std::max(0.0f, 1.0f - env.spinDecayAir * h));
  } else {
    b.onGround = true;
    b.pos.y = kR;
    b.vel.y = 0.0f;
    // Skidding: a ball that lands, or is struck along the grass, without the
    // spin of a rolling ball slides on its contact point. Sliding friction
    // slows it and spins it up until it rolls; it rolls on with what is left
    // (5/7 of the speed of a ball sliding without spin). The spin is not
    // simply set to rolling: that gave the ball its full speed back.
    Vector2 slip{b.vel.x + b.spin.z * kR, b.vel.z - b.spin.x * kR};
    float slipLen = len(slip);
    bool skidding = slipLen > 0.02f;
    if (skidding) {
      // the contact point slows 3.5 times as fast as the centre (solid sphere, as for the bounces)
      float dv = std::min(env.skidFriction * kGravity * h, slipLen / 3.5f);
      Vector2 dir{slip.x / slipLen, slip.y / slipLen};
      b.vel.x -= dir.x * dv;
      b.vel.z -= dir.y * dv;
      b.spin.x += dv * dir.y * (2.5f / kR);
      b.spin.z += -dv * dir.x * (2.5f / kR);
    }
    // Rolling resistance of the grass and the air drag: the same air as in
    // flight (a third of it made passes into space roll on far too fast).
    float s = std::sqrt(b.vel.x * b.vel.x + b.vel.z * b.vel.z);
    if (s > 0.0f) {
      float dec = env.rollingDecel + env.rollingDrag() * s * s;
      float ns = std::max(0.0f, s - dec * h);
      if (ns < 0.03f) ns = 0.0f;
      b.vel.x *= ns / s;
      b.vel.z *= ns / s;
      // A little side spin still bends a rolling ball.
      if (ns > 0.5f && std::fabs(b.spin.y) > 1.0f) {
        Vector3 bend = Vector3Scale(Vector3CrossProduct(b.spin, b.vel), env.magnus * 0.25f);
        b.vel.x += bend.x * h;
        b.vel.z += bend.z * h;
      }
    }
    b.spin.y *= std::max(0.0f, 1.0f - 2.5f * h);
    if (!skidding) {
      // rolling: the spin goes with the speed (the resistance slows both)
      b.spin.x = b.vel.z / kR;
      b.spin.z = -b.vel.x / kR;
    }
  }

  b.pos = Vector3Add(b.pos, Vector3Scale(b.vel, h));

  // Ground contact
  if (b.pos.y < kR) {
    b.pos.y = kR;
    if (b.vel.y < 0.0f) {
      float vn = -b.vel.y;
      if (vn > 0.45f) {
        float e = env.restitution * (vn < 4.0f ? 0.8f + 0.05f * vn : 1.0f);
        b.vel.y = vn * e;
        Vector2 slip{b.vel.x + b.spin.z * kR, b.vel.z - b.spin.x * kR};
        float slipLen = len(slip);
        if (slipLen > 1e-4f) {
          float dvt = std::min(env.groundFriction * (1.0f + e) * vn, slipLen * (2.0f / 7.0f));
          Vector2 dir{slip.x / slipLen, slip.y / slipLen};
          b.vel.x -= dir.x * dvt;
          b.vel.z -= dir.y * dvt;
          b.spin.x += dvt * dir.y * (2.5f / kR);
          b.spin.z += -dvt * dir.x * (2.5f / kR);
        }
        b.spin.y *= 0.7f;
        if (contacts) contacts->push_back({ContactKind::Bounce, vn, b.pos, 0});
      } else {
        b.vel.y = 0.0f;
        b.onGround = true;
      }
    }
  }

  if (goalFrame) collideFrame(b, contacts);

  // Goal entry/exit tracking (the ball is "in the net" after crossing the
  // goal line inside the mouth).
  for (int s : {1, -1}) {
    float dPrev = s * prev.x - kHalfLength;
    float dNow = s * b.pos.x - kHalfLength;
    if (b.inGoal == 0 && dPrev <= 0.0f && dNow > 0.0f && std::fabs(b.pos.z) < kGoalHalfWidth &&
        b.pos.y < kGoalHeight)
      b.inGoal = s;
    if (b.inGoal == s && dNow < -0.05f) b.inGoal = 0;
  }
  if (goalFrame) collideNet(b, h, contacts);

  // Advertising boards and the stands
  float boardZ = kHalfWidth + kBoardOffset, boardX = kHalfLength + kBoardOffset;
  if (std::fabs(b.pos.z) + kR > boardZ && std::fabs(prev.z) + kR <= boardZ && b.pos.y < kBoardHeight + kR) {
    float s = b.pos.z > 0 ? 1.0f : -1.0f;
    b.pos.z = s * (boardZ - kR);
    if (contacts) contacts->push_back({ContactKind::Boards, std::fabs(b.vel.z), b.pos, 0});
    b.vel.z = -b.vel.z * 0.35f;
    b.vel.x *= 0.7f;
  }
  if (std::fabs(b.pos.x) + kR > boardX && std::fabs(prev.x) + kR <= boardX && b.pos.y < kBoardHeight + kR) {
    float s = b.pos.x > 0 ? 1.0f : -1.0f;
    b.pos.x = s * (boardX - kR);
    if (contacts) contacts->push_back({ContactKind::Boards, std::fabs(b.vel.x), b.pos, 0});
    b.vel.x = -b.vel.x * 0.35f;
    b.vel.z *= 0.7f;
  }
  float wallZ = kHalfWidth + kStandWall, wallX = kHalfLength + kStandWall;
  if (std::fabs(b.pos.z) > wallZ || std::fabs(b.pos.x) > wallX) {
    b.pos.z = clampf(b.pos.z, -wallZ, wallZ);
    b.pos.x = clampf(b.pos.x, -wallX, wallX);
    b.vel = Vector3Scale(b.vel, 0.1f);
  }

  // Visual rotation
  float w = Vector3Length(b.spin);
  if (w > 1e-3f) {
    Quaternion q = QuaternionFromAxisAngle(Vector3Scale(b.spin, 1.0f / w), w * h);
    b.rot = QuaternionNormalize(QuaternionMultiply(q, b.rot));
  }
  if (b.onGround && b.groundSpeed() < 0.03f) {
    b.vel = {0.0f, 0.0f, 0.0f};
    b.spin = {0.0f, 0.0f, 0.0f};
  }
}

void BallPhysics::collideFrame(BallState& b, std::vector<BallContact>* contacts) const {
  const float barY = kGoalHeight + kPostRadius;
  const float postZ = kGoalHalfWidth + kPostRadius;
  for (int s : {1, -1}) {
    float x = s * kHalfLength;
    if (std::fabs(b.pos.x - x) > 0.5f) continue;
    Segment segs[3] = {{{x, 0.0f, -postZ}, {x, barY, -postZ}},
                       {{x, 0.0f, postZ}, {x, barY, postZ}},
                       {{x, barY, -postZ}, {x, barY, postZ}}};
    for (int i = 0; i < 3; ++i) {
      Vector3 c = closestOnSegment(b.pos, segs[i].a, segs[i].b);
      Vector3 d = Vector3Subtract(b.pos, c);
      float dl = Vector3Length(d);
      float minD = kPostRadius + kR;
      if (dl >= minD || dl < 1e-5f) continue;
      Vector3 n = Vector3Scale(d, 1.0f / dl);
      b.pos = Vector3Add(c, Vector3Scale(n, minD));
      float vn = Vector3DotProduct(b.vel, n);
      if (vn < 0.0f) {
        b.vel = Vector3Subtract(b.vel, Vector3Scale(n, (1.0f + 0.7f) * vn));
        Vector3 vnv = Vector3Scale(n, Vector3DotProduct(b.vel, n));
        b.vel = Vector3Add(vnv, Vector3Scale(Vector3Subtract(b.vel, vnv), 0.9f));
        b.spin = Vector3Scale(b.spin, 0.6f);
        if (contacts) contacts->push_back({i < 2 ? ContactKind::Post : ContactKind::Crossbar, -vn, b.pos, s});
      }
    }
  }
}

void BallPhysics::collideNet(BallState& b, float h, std::vector<BallContact>* contacts) const {
  // Soft surfaces: inner pocket (after a goal) and outer netting. The pocket
  // gives as the nets are hung (BallEnvironment::setNetTension).
  const float kInnerK = env.netStiffness, kInnerC = env.netDamping, kInnerGrip = env.netGrip;
  constexpr float kOuterK = 1800.0f, kOuterC = 60.0f, kOuterGrip = 3.0f;
  for (int s : {1, -1}) {
    float d = s * b.pos.x - kHalfLength;  // depth behind the goal line
    if (d < -kR || d > kGoalDepthGround + 1.5f) continue;
    float az = std::fabs(b.pos.z);
    float zs = b.pos.z >= 0 ? 1.0f : -1.0f;
    // the back panel hangs straight down: penetration past it from the inside
    float backPen = d + kR - kGoalDepthGround;
    float roofY = netRoofY(d, env.netRoofSag);
    if (b.inGoal == s) {
      bool hit = false;
      float into = 0.0f;
      if (backPen > 0.0f) {
        into = std::max(into, softPush(b, Vector3{-static_cast<float>(s), 0.0f, 0.0f}, backPen, h, kInnerK, kInnerC, kInnerGrip,
                                       true));
        hit = true;
      }
      if (az + kR > kGoalHalfWidth) {
        into = std::max(into, softPush(b, Vector3{0.0f, 0.0f, -zs}, az + kR - kGoalHalfWidth, h, kInnerK, kInnerC, kInnerGrip,
                                       true));
        hit = true;
      }
      if (b.pos.y + kR > roofY) {
        into = std::max(into, softPush(b, Vector3{0.0f, -1.0f, 0.0f}, b.pos.y + kR - roofY, h, kInnerK, kInnerC, kInnerGrip,
                                       true));
        hit = true;
      }
      if (hit && into > 1.5f && contacts) contacts->push_back({ContactKind::Net, into, b.pos, s});
      continue;
    }
    if (d <= 0.0f) continue;
    // Outer netting (shots into the side netting, on top of the goal or
    // into the back of the net from behind it).
    bool withinDepth = d < kGoalDepthGround + kR;
    if (withinDepth && b.pos.y < roofY + kR && az > kGoalHalfWidth - 0.4f && az - kR < kGoalHalfWidth) {
      float into = softPush(b, Vector3{0.0f, 0.0f, zs}, kGoalHalfWidth + kR - az, h, kOuterK, kOuterC, kOuterGrip);
      if (into > 1.5f && contacts) contacts->push_back({ContactKind::OuterNet, into, b.pos, s});
    } else if (az < kGoalHalfWidth && d < kGoalDepthTop && b.pos.y - kR < roofY && b.pos.y > roofY - 0.4f) {
      float into = softPush(b, Vector3{0.0f, 1.0f, 0.0f}, roofY + kR - b.pos.y, h, kOuterK, kOuterC, kOuterGrip);
      if (into > 1.5f && contacts) contacts->push_back({ContactKind::OuterNet, into, b.pos, s});
    } else if (az < kGoalHalfWidth && b.pos.y < kNetBackTopHeight && backPen < 2.0f * kR && backPen > -0.4f) {
      // from behind the goal: push towards the outside of the back panel
      float pen = 2.0f * kR - backPen;
      if (pen > 0.0f) {
        float into = softPush(b, Vector3{static_cast<float>(s), 0.0f, 0.0f}, pen, h, kOuterK, kOuterC, kOuterGrip);
        if (into > 1.5f && contacts) contacts->push_back({ContactKind::OuterNet, into, b.pos, s});
      }
    }
  }
}

void BallEnvironment::setNetTension(NetTension t) {
  // A firm net stops the ball closer to where it hangs and lets it bounce a
  // little; a loose one lets it in deeper and keeps it there.
  if (t == NetTension::Firm) {
    netStiffness = 1400.0f;
    netDamping = 48.0f;
    netGrip = 4.5f;
  } else {
    netStiffness = 380.0f;
    netDamping = 30.0f;
    netGrip = 7.0f;
  }
  netRoofSag = match::netRoofSag(t);
}

void BallPhysics::predict(const BallState& b, float interval, int count, Vector3* out) const {
  BallState s = b;
  int sub = std::max(1, static_cast<int>(interval / (kDt / kBallSubsteps) + 0.5f));
  float h = interval / static_cast<float>(sub);
  for (int i = 0; i < count; ++i) {
    for (int k = 0; k < sub; ++k) substep(s, h, nullptr);
    out[i] = s.pos;
  }
}

float BallPhysics::timeToPlaneX(const BallState& b, float planeX, float maxTime, Vector3* hit, bool freeFlight) const {
  BallState s = b;
  float h = kDt / kBallSubsteps;
  float t = 0.0f;
  float side = s.pos.x - planeX;
  while (t < maxTime) {
    Vector3 p = s.pos;
    substep(s, h, nullptr, !freeFlight);
    t += h;
    float ns = s.pos.x - planeX;
    if ((side <= 0.0f) != (ns <= 0.0f)) {
      float f = std::fabs(side) / std::max(1e-6f, std::fabs(side) + std::fabs(ns));
      if (hit) *hit = Vector3Lerp(p, s.pos, f);
      return t - h * (1.0f - f);
    }
    side = ns;
    if (s.onGround && s.groundSpeed() < 0.05f) break;
  }
  return -1.0f;
}

}  // namespace rsf::match
