#include "matchday/ClearShot.hpp"

#include <algorithm>
#include <cmath>

#include "match/MatchTypes.hpp"
#include "raymath.h"

namespace rsf::matchday {

namespace {
constexpr float kInsideX = match::kHalfLength + 3.7f, kInsideZ = match::kHalfWidth + 3.7f;
}  // namespace

Vector2 insideBoards(Vector2 p) { return Vector2{match::clampf(p.x, -kInsideX, kInsideX), match::clampf(p.y, -kInsideZ, kInsideZ)}; }

bool inGoal(Vector2 p) { return std::fabs(p.x) > match::kHalfLength - 0.3f && std::fabs(p.y) < match::kGoalHalfWidth + 0.4f; }

float segmentDistance(Vector2 p, Vector2 a, Vector2 b) {
  const Vector2 ab = Vector2Subtract(b, a);
  const float l2 = Vector2DotProduct(ab, ab);
  const float t = l2 > 1e-6f ? match::clampf(Vector2DotProduct(Vector2Subtract(p, a), ab) / l2, 0.0f, 1.0f) : 0.0f;
  return match::dist(p, Vector2Add(a, Vector2Scale(ab, t)));
}

int blockers(Vector2 cam, Vector2 subject, std::span<const Vector2> people, float width, float round) {
  const float len = match::dist(cam, subject);
  const Vector2 d = len > 1e-3f ? Vector2Scale(Vector2Subtract(subject, cam), 1.0f / len) : Vector2{1.0f, 0.0f};
  int n = 0;
  for (const Vector2& q : people) {
    if (match::dist(q, subject) < round) continue;
    const float t = Vector2DotProduct(Vector2Subtract(q, cam), d);
    if (t < -0.4f || t > len - round) continue;
    if (segmentDistance(q, cam, subject) < width) ++n;
  }
  return n;
}

}  // namespace rsf::matchday
