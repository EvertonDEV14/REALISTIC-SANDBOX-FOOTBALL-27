#pragma once
// Shared types of the match engine. The engine has no window or GPU
// dependency (it runs in tests and headless simulations); it only uses the
// raylib math types and raymath helpers.
//
// World units are metres. Origin at the centre spot, X along the length of
// the pitch (goal to goal), Z across it, Y up. Ground positions use Vector2
// with .x = world X and .y = world Z.
#include <algorithm>
#include <cmath>
#include <cstdint>

#include "core/Random.hpp"
#include "raylib.h"
#include "raymath.h"

namespace rsf::match {

// ---- Pitch (IFAB, 105 x 68) ----
inline constexpr float kHalfLength = 52.5f;
inline constexpr float kHalfWidth = 34.0f;
inline constexpr float kGoalHalfWidth = 3.66f;
inline constexpr float kGoalHeight = 2.44f;
inline constexpr float kPostRadius = 0.06f;
// Box net held by two stanchions behind the goal: the roof runs back from
// the crossbar and the back panel hangs straight down to the ground frame.
inline constexpr float kGoalDepthTop = 2.0f;     // roof of the net
inline constexpr float kGoalDepthGround = 2.0f;  // net pegs on the ground
inline constexpr float kPenaltyAreaDepth = 16.5f;
inline constexpr float kPenaltyAreaHalfWidth = 20.16f;
inline constexpr float kGoalAreaDepth = 5.5f;
inline constexpr float kGoalAreaHalfWidth = 9.16f;
inline constexpr float kPenaltySpot = 11.0f;  // from the goal line
inline constexpr float kCircleRadius = 9.15f;
inline constexpr float kCornerArc = 1.0f;
inline constexpr float kWallDistance = 9.15f;
// Advertising boards around the pitch, this far behind the lines (0.9 m high).
inline constexpr float kBoardsBehind = 4.5f;

// ---- Ball ----
inline constexpr float kBallRadius = 0.11f;
inline constexpr float kGravity = 9.81f;

// ---- Simulation ----
inline constexpr float kSimHz = 60.0f;
inline constexpr float kDt = 1.0f / kSimHz;
inline constexpr int kBallSubsteps = 4;
inline constexpr int kPlayersPerTeam = 11;
inline constexpr float kPlayerRadius = 0.36f;

enum class Team : uint8_t { Home = 0, Away = 1 };
inline int other(int team) { return 1 - team; }

// How the goal nets are hung (Configurações > Partida). A firm net gives
// little and springs back quickly; a loose one swallows the ball, swings
// more and settles slowly. The pocket that stops the ball (BallPhysics) and
// the cloth drawn by the renderer follow the same choice.
enum class NetTension : uint8_t { Firm = 0, Loose = 1 };

// ---- Vector helpers ----
inline Vector2 v2(float x, float z) { return Vector2{x, z}; }
inline Vector3 v3(float x, float y, float z) { return Vector3{x, y, z}; }
inline Vector2 ground(Vector3 p) { return Vector2{p.x, p.z}; }
inline Vector3 at(Vector2 g, float h = 0.0f) { return Vector3{g.x, h, g.y}; }
inline float len(Vector2 v) { return std::sqrt(v.x * v.x + v.y * v.y); }
inline float len2(Vector2 v) { return v.x * v.x + v.y * v.y; }
inline float dist(Vector2 a, Vector2 b) { return len(Vector2{a.x - b.x, a.y - b.y}); }
inline float dist2(Vector2 a, Vector2 b) { return len2(Vector2{a.x - b.x, a.y - b.y}); }
inline Vector2 norm(Vector2 v) {
  float l = len(v);
  return l > 1e-6f ? Vector2{v.x / l, v.y / l} : Vector2{0, 0};
}
inline float dot(Vector2 a, Vector2 b) { return a.x * b.x + a.y * b.y; }
inline float cross(Vector2 a, Vector2 b) { return a.x * b.y - a.y * b.x; }
inline Vector2 perp(Vector2 v) { return Vector2{-v.y, v.x}; }
inline Vector2 fromAngle(float a) { return Vector2{std::cos(a), std::sin(a)}; }
inline float angleOf(Vector2 v) { return std::atan2(v.y, v.x); }
inline float wrapAngle(float a) {
  while (a > PI) a -= 2 * PI;
  while (a < -PI) a += 2 * PI;
  return a;
}
inline float approachAngle(float from, float to, float maxStep) {
  float d = wrapAngle(to - from);
  if (std::fabs(d) <= maxStep) return to;
  return wrapAngle(from + (d > 0 ? maxStep : -maxStep));
}
inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
inline float smooth01(float t) {
  t = clampf(t, 0.0f, 1.0f);
  return t * t * (3 - 2 * t);
}
inline float attr01(int v) { return clampf((static_cast<float>(v) - 1.0f) / 98.0f, 0.0f, 1.0f); }
inline Vector2 clampToRect(Vector2 p, float hx, float hz) { return Vector2{clampf(p.x, -hx, hx), clampf(p.y, -hz, hz)}; }

// Distance from point p to segment ab, and the parameter of the closest point.
inline float segmentDistance(Vector2 p, Vector2 a, Vector2 b, float* tOut = nullptr) {
  Vector2 ab{b.x - a.x, b.y - a.y};
  float l2 = len2(ab);
  float t = l2 > 1e-8f ? clampf(dot(Vector2{p.x - a.x, p.y - a.y}, ab) / l2, 0.0f, 1.0f) : 0.0f;
  if (tOut) *tOut = t;
  return dist(p, Vector2{a.x + ab.x * t, a.y + ab.y * t});
}

// Distance from point p to segment [a, b] in 3D (t = position along it).
inline float segmentDistance3(Vector3 p, Vector3 a, Vector3 b, float* tOut = nullptr) {
  Vector3 ab = Vector3Subtract(b, a);
  float l2 = Vector3DotProduct(ab, ab);
  float t = l2 > 1e-8f ? clampf(Vector3DotProduct(Vector3Subtract(p, a), ab) / l2, 0.0f, 1.0f) : 0.0f;
  if (tOut) *tOut = t;
  return Vector3Distance(p, Vector3Add(a, Vector3Scale(ab, t)));
}

// Closest distance between segments [p1, q1] and [p2, q2] (s, t along each).
inline float segmentSegmentDistance(Vector3 p1, Vector3 q1, Vector3 p2, Vector3 q2, float* sOut = nullptr,
                                    float* tOut = nullptr) {
  Vector3 d1 = Vector3Subtract(q1, p1), d2 = Vector3Subtract(q2, p2), r = Vector3Subtract(p1, p2);
  float a = Vector3DotProduct(d1, d1), e = Vector3DotProduct(d2, d2), f = Vector3DotProduct(d2, r);
  float s = 0.0f, t = 0.0f;
  if (a <= 1e-8f && e <= 1e-8f) {
    s = t = 0.0f;
  } else if (a <= 1e-8f) {
    t = clampf(f / e, 0.0f, 1.0f);
  } else {
    float c = Vector3DotProduct(d1, r);
    if (e <= 1e-8f) {
      s = clampf(-c / a, 0.0f, 1.0f);
    } else {
      float b = Vector3DotProduct(d1, d2);
      float den = a * e - b * b;
      s = den > 1e-8f ? clampf((b * f - c * e) / den, 0.0f, 1.0f) : 0.0f;
      t = (b * s + f) / e;
      if (t < 0.0f) {
        t = 0.0f;
        s = clampf(-c / a, 0.0f, 1.0f);
      } else if (t > 1.0f) {
        t = 1.0f;
        s = clampf((b - c) / a, 0.0f, 1.0f);
      }
    }
  }
  if (sOut) *sOut = s;
  if (tOut) *tOut = t;
  Vector3 c1 = Vector3Add(p1, Vector3Scale(d1, s)), c2 = Vector3Add(p2, Vector3Scale(d2, t));
  return Vector3Distance(c1, c2);
}

// ---- Random helpers (deterministic per match) ----
inline float frand(Rng& r, float lo, float hi) { return lo + (hi - lo) * static_cast<float>(r.uniform()); }
inline float gauss(Rng& r) {
  // Box-Muller (one value)
  double u1 = std::max(1e-12, r.uniform()), u2 = r.uniform();
  return static_cast<float>(std::sqrt(-2.0 * std::log(u1)) * std::cos(2.0 * PI * u2));
}
inline bool chance(Rng& r, float p) { return static_cast<float>(r.uniform()) < p; }

// ---- Pitch geometry helpers (team attacking towards +dir on X) ----
inline float goalLineX(int attackDir) { return attackDir * kHalfLength; }  // opponent goal line
inline Vector2 goalCenter(int attackDir) { return Vector2{attackDir * kHalfLength, 0.0f}; }
inline bool insidePitch(Vector2 p) { return std::fabs(p.x) <= kHalfLength && std::fabs(p.y) <= kHalfWidth; }
// Inside the penalty area at the end x = sign * kHalfLength.
inline bool inPenaltyArea(Vector2 p, int endSign) {
  float d = endSign * p.x;
  return d >= kHalfLength - kPenaltyAreaDepth && d <= kHalfLength && std::fabs(p.y) <= kPenaltyAreaHalfWidth;
}
inline bool inGoalArea(Vector2 p, int endSign) {
  float d = endSign * p.x;
  return d >= kHalfLength - kGoalAreaDepth && d <= kHalfLength + 0.5f && std::fabs(p.y) <= kGoalAreaHalfWidth;
}

}  // namespace rsf::match
