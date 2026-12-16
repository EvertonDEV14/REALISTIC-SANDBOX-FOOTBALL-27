#include "match/BallHold.hpp"

#include <algorithm>
#include <cmath>

namespace rsf::match::hold {

namespace {

float smooth01(float t) {
  t = std::clamp(t, 0.0f, 1.0f);
  return t * t * (3.0f - 2.0f * t);
}

// Key of a path: time (part of the action), point, and whether the hands
// stop there (zero speed) or pass through it.
struct Key {
  float t;
  Vector3 p;
  bool stop = false;
};

// Cubic Hermite through the keys, with finite-difference tangents.
template <size_t N>
Vector3 spline(const Key (&k)[N], float t) {
  if (t <= k[0].t) return k[0].p;
  if (t >= k[N - 1].t) return k[N - 1].p;
  size_t i = 0;
  while (i + 2 < N && t > k[i + 1].t) ++i;
  auto tangent = [&](size_t j) {
    if (k[j].stop || j == 0 || j == N - 1) return Vector3{0.0f, 0.0f, 0.0f};
    return Vector3Scale(Vector3Subtract(k[j + 1].p, k[j - 1].p), 1.0f / (k[j + 1].t - k[j - 1].t));
  };
  float h = k[i + 1].t - k[i].t;
  float u = (t - k[i].t) / h, u2 = u * u, u3 = u2 * u;
  Vector3 m0 = Vector3Scale(tangent(i), h), m1 = Vector3Scale(tangent(i + 1), h);
  Vector3 r = Vector3Scale(k[i].p, 2 * u3 - 3 * u2 + 1);
  r = Vector3Add(r, Vector3Scale(m0, u3 - 2 * u2 + u));
  r = Vector3Add(r, Vector3Scale(k[i + 1].p, -2 * u3 + 3 * u2));
  return Vector3Add(r, Vector3Scale(m1, u3 - u2));
}

// Where the ball was taken, kept in front of the body.
Vector3 fromPoint(const Body& b) {
  Vector3 f = b.holdFrom;
  f.x = std::max(f.x, 0.12f);
  return f;
}

// A low ball waits while the hands go down to it (a keeper is quicker than
// a throw-in taker bending down for the ball on the ground).
float reachTime(Vector3 from, bool keeper) {
  float low = std::clamp((0.75f - from.y) / 0.55f, 0.0f, 1.0f);
  return (keeper ? 0.20f : 0.38f) * low;
}

float liftTime(Vector3 from) { return std::clamp(0.16f + 0.38f * Vector3Distance(from, kChest), 0.16f, 0.55f); }

// Where the hands meet a low ball: a keeper gathers it in front of him,
// between his knees (the ball rolls on into his hands while he goes down); a
// throw-in taker bends down to the ball where it lies.
Vector3 meetPoint(Vector3 from, bool keeper) {
  if (!keeper || reachTime(from, keeper) <= 0.0f) return from;
  return Vector3{std::clamp(from.x, 0.36f, 0.45f), from.y, std::clamp(from.z, -0.06f, 0.06f)};
}

// From where the ball was taken to the chest, `time` s after taking it.
Point settle(const Body& b, bool keeper, float time) {
  Vector3 from = fromPoint(b);
  float r = reachTime(from, keeper);
  Vector3 meet = meetPoint(from, keeper);
  Point p;
  p.inHands = true;
  if (time < r) {
    float u = std::clamp(time / r, 0.0f, 1.0f);
    p.local = Vector3Lerp(from, meet, 1.0f - (1.0f - u) * (1.0f - u));  // rolling in, slowing down
    p.reach = smooth01(u);
    return p;
  }
  p.local = Vector3Lerp(meet, kChest, smooth01((time - r) / liftTime(meet)));
  return p;
}

// Height of the centre of a ball lying on the ground, in the figure's units.
float groundY(float scale) { return (kBallRadius + 0.02f) / scale; }

}  // namespace

float bodyScale(float heightM) { return std::clamp(heightM, 1.55f, 2.08f) / 1.80f; }

float gatherTime(const Body& b, bool keeper) {
  Vector3 from = fromPoint(b);
  return reachTime(from, keeper) + liftTime(meetPoint(from, keeper));
}

Point path(const Body& b, bool keeper, float scale) {
  float dur = std::max(b.actDur, 0.01f);
  float t = b.actTime / dur;
  float end = 1.0f + kFollow / dur;
  // the ball held in the hands never runs past the release point
  if (b.holdingBall) t = std::min(t, 1.0f);
  // the hold before the action, which it starts from
  auto start = [&] { return settle(b, keeper, std::max(0.0f, b.holdTime - b.actTime)).local; };
  Point p;
  switch (b.act) {
    case Act::ThrowIn: {
      // both hands: up in front of the face, behind the head, then over it
      // and released in front of the forehead
      const Key k[] = {{0.0f, start(), true},
                       {0.30f, {0.24f, 1.70f, 0.0f}},
                       {0.50f, {0.02f, 1.98f, 0.0f}},
                       {0.62f, {-0.24f, 1.88f, 0.0f}, true},
                       {0.85f, {0.08f, 2.00f, 0.0f}},
                       {1.0f, {0.36f, 1.90f, 0.0f}},
                       {end, {0.56f, 1.42f, 0.0f}, true}};
      p.local = spline(k, t);
      p.inHands = b.holdingBall || t < 1.0f;  // in the hands up to the instant it is let go
      return p;
    }
    case Act::GkThrow: {
      // overarm: the right hand takes the ball back behind the shoulder and
      // throws it over the top
      const Key k[] = {{0.0f, start(), true},
                       {0.22f, {0.12f, 1.30f, -0.30f}},
                       {0.55f, {-0.28f, 1.62f, -0.32f}, true},
                       {1.0f, {0.30f, 1.95f, -0.22f}},
                       {end, {0.50f, 1.10f, -0.14f}, true}};
      p.local = spline(k, t);
      p.inHands = b.holdingBall || t < 1.0f;
      p.oneHand = t >= 0.16f;
      return p;
    }
    case Act::GkVolley: {
      // held out in front, dropped, and kicked as it falls
      const Vector3 drop{0.45f, 1.05f, -0.05f};
      if (t < kVolleyDrop) {
        const Key k[] = {{0.0f, start(), true}, {0.25f, {0.40f, 1.09f, -0.03f}}, {kVolleyDrop, drop, true}};
        p.local = spline(k, t);
        p.inHands = true;
        return p;
      }
      float fall = (t - kVolleyDrop) * dur;
      float y = std::max(drop.y * scale - 0.5f * kGravity * fall * fall, kBallRadius);
      p.local = Vector3{drop.x, y / scale, drop.z};
      p.inHands = false;
      return p;
    }
    case Act::PlaceBall: {
      // down from the chest to the grass in front of the feet, let go there;
      // the hands then come back up without it
      const Vector3 down{kPlaceAhead, groundY(scale), 0.0f};
      if (t < kPlaceRelease) {
        const Key k[] = {{0.0f, start(), true}, {0.30f, {0.38f, 0.80f, 0.0f}}, {kPlaceRelease, down, true}};
        p.local = spline(k, t);
        p.inHands = true;
        return p;
      }
      const Key k[] = {{kPlaceRelease, down, true}, {1.0f, {0.30f, 0.95f, 0.0f}, true}};
      p.local = spline(k, std::min(t, 1.0f));
      p.inHands = false;
      return p;
    }
    case Act::GkDive: {
      // caught in the dive: held where it was taken, coming down with the keeper
      Vector3 from = fromPoint(b);
      float land = smooth01((b.actTime - 0.3f) / 0.4f);
      p.local = Vector3{from.x, from.y + (std::max(groundY(scale), 0.12f) - from.y) * land, from.z};
      p.inHands = true;
      return p;
    }
    case Act::GetUp: {
      Vector3 from = fromPoint(b);
      Vector3 low{from.x, std::max(groundY(scale), 0.12f), from.z};
      p.local = Vector3Lerp(low, kChest, smooth01(t));
      p.inHands = true;
      return p;
    }
    default: return settle(b, keeper, b.holdTime);
  }
}

Vector3 toWorld(const Body& b, Vector3 local, float scale) {
  Vector2 f = fromAngle(b.facing);
  Vector2 l{f.y, -f.x};
  return Vector3{b.pos.x + scale * (local.x * f.x + local.z * l.x), scale * local.y,
                 b.pos.y + scale * (local.x * f.y + local.z * l.y)};
}

Vector3 toLocal(const Body& b, Vector3 world, float scale) {
  Vector2 f = fromAngle(b.facing);
  Vector2 l{f.y, -f.x};
  Vector2 d{world.x - b.pos.x, world.z - b.pos.y};
  return Vector3{(d.x * f.x + d.y * f.y) / scale, world.y / scale, (d.x * l.x + d.y * l.y) / scale};
}

Vector3 ballPoint(const Body& b, bool keeper) {
  float s = bodyScale(b.height);
  return toWorld(b, path(b, keeper, s).local, s);
}

Vector3 releasePoint(const Body& b, bool keeper) {
  Body at = b;
  if (at.act == Act::ThrowIn || at.act == Act::GkThrow || at.act == Act::GkVolley) at.actTime = at.actDur;
  return ballPoint(at, keeper);
}

}  // namespace rsf::match::hold
