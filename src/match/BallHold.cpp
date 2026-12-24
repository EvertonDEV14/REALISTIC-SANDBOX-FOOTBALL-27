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

// Kicked from the hands: let go here, on ahead of him with a little toss
// (m/s), and met by the foot at this height.
constexpr Vector3 kDrop{0.46f, 1.05f, 0.0f};
constexpr float kToss = 0.40f, kKickedAt = 0.31f;

// Where a diving keeper holds the ball he took: in front of the body. A ball
// taken level with the hips (or a little behind them, at full stretch) is
// drawn forward over the first moments of the hold, not moved there in one
// step.
Vector3 fromPoint(const Body& b) {
  Vector3 f = b.holdFrom;
  f.x += (std::max(f.x, 0.12f) - f.x) * smooth01(b.holdTime / 0.15f);
  return f;
}

// Height of the centre of a ball lying on the ground, in the figure's units.
float groundY(float scale) { return (kBallRadius + 0.02f) / scale; }

// Caught in a dive: held where it was taken, coming down with the keeper as
// he lands. The descent counts from the catch: a ball taken as he already
// comes down (or lies on the grass) goes on down with him from where his
// hands took it, never faster than it would fall, instead of dropping at once
// to where the landing has got to.
Vector3 diveHold(const Body& b, float scale) {
  Vector3 from = fromPoint(b);
  float low = std::max(groundY(scale), 0.12f);
  float caught = std::max(0.0f, b.actTime - b.holdTime);
  float start = std::max(caught, 0.3f);
  float fall = std::clamp(std::sqrt(2.0f * std::max(0.0f, from.y - low) * scale / kGravity), 0.25f, 0.6f);
  float end = std::max(0.7f, start + fall);
  float land = smooth01((b.actTime - start) / (end - start));
  return Vector3{from.x, from.y + (low - from.y) * land, from.z};
}

// How low the ball was taken: 0 at the waist and above, 1 down at the shins.
float lowness(Vector3 from) { return std::clamp((0.75f - from.y) / 0.55f, 0.0f, 1.0f); }

// A low ball waits while the hands go down to it (`quick`: a keeper gathering
// it in play, against somebody who bends down to a ball lying still).
float reachTime(Vector3 from, bool quick) { return (quick ? 0.20f : 0.38f) * lowness(from); }

float liftTime(Vector3 from) { return std::clamp(0.16f + 0.38f * Vector3Distance(from, kChest), 0.16f, 0.55f); }

// Where the hands meet a low ball: a keeper in play gathers it in front of
// him, between his knees (the ball rolls on into his hands while he goes
// down); one that lies still is picked up where it lies. The lower the ball,
// the further in a keeper gathers it: one taken at the waist is lifted from
// where his hands took it, not pulled across in the instant they need to
// reach it.
Vector3 meetPoint(Vector3 from, bool quick) {
  if (!quick) return from;
  Vector3 knees{std::clamp(from.x, 0.36f, 0.45f), from.y, std::clamp(from.z, -0.06f, 0.06f)};
  return Vector3Lerp(from, knees, lowness(from));
}

// From where the ball was taken to the chest, `time` s after taking it. The
// path starts exactly where the hands took it.
Point settle(const Body& b, bool keeper, float time) {
  Vector3 from = b.holdFrom;
  const bool quick = keeper && !b.pickedUp;
  float r = reachTime(from, quick);
  Vector3 meet = meetPoint(from, quick);
  Point p;
  p.inHands = true;
  if (time < r) {
    float u = std::clamp(time / r, 0.0f, 1.0f);
    p.local = Vector3Lerp(from, meet, 1.0f - (1.0f - u) * (1.0f - u));  // rolling in, slowing down
    p.reach = smooth01(u);
    return p;
  }
  const float up = smooth01((time - r) / liftTime(meet));
  p.local = Vector3Lerp(meet, kChest, up);
  // (a low ball comes up in front of the bent knees, not through the thighs)
  p.local.x += 0.10f * lowness(meet) * std::sin(PI * up);
  return p;
}

}  // namespace

float bodyScale(float heightM) { return std::clamp(heightM, 1.55f, 2.08f) / 1.80f; }

Vector2 throwInPlace(Vector2 spot, float scale) {
  return Vector2{spot.x, spot.y + (spot.y > 0.0f ? 1.0f : -1.0f) * kPickAhead * scale};
}

float throwInFacing(Vector2 spot) { return spot.y > 0.0f ? -PI / 2 : PI / 2; }

float volleyFall(float scale) { return std::sqrt(2.0f * (kDrop.y - kKickedAt) * scale / kGravity); }

float gatherTime(const Body& b, bool keeper) {
  Vector3 from = b.holdFrom;
  const bool quick = keeper && !b.pickedUp;
  return reachTime(from, quick) + liftTime(meetPoint(from, quick));
}

bool overBall(const Body& b, Vector3 ball, float scale, float byIt) {
  const Vector3 at = toLocal(b, ball, scale);
  if (byIt > kHeldUp && at.x > 0.0f && std::hypot(at.x, at.z) < 0.8f && at.y < 0.6f && len(b.vel) < 2.4f) return true;
  return std::fabs(at.x - kPickAhead) < 0.08f && std::fabs(at.z) < 0.12f && at.y < 0.2f && len(b.vel) < 0.45f && std::fabs(b.turn) < 2.0f;
}

void pickUp(Body& b, Vector3 ball, float scale) {
  b.holdingBall = true;
  b.holdTime = 0.0f;
  b.holdFrom = toLocal(b, ball, scale);
  b.pickedUp = true;
}

bool liftsBall(const Body& b) {
  return b.holdingBall && b.pickedUp && b.holdTime < reachTime(b.holdFrom, false) + 0.65f * liftTime(b.holdFrom);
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
      // overarm: the right hand takes the ball up over his shoulder, back
      // beside his head, and throws it over the top, the arm going on round
      // stretched
      const Key k[] = {{0.0f, start(), true},
                       {0.25f, {0.24f, 1.44f, -0.20f}},
                       {0.45f, {0.02f, 1.68f, -0.33f}},
                       {0.62f, {-0.20f, 1.74f, -0.37f}, true},
                       {1.0f, {0.36f, 1.99f, -0.22f}},
                       {1.0f + 0.25f * (end - 1.0f), {0.72f, 1.82f, -0.18f}},
                       {1.0f + 0.55f * (end - 1.0f), {0.84f, 1.46f, -0.12f}},
                       {end, {0.72f, 1.12f, -0.02f}, true}};
      p.local = spline(k, t);
      p.inHands = b.holdingBall || t < 1.0f;
      p.oneHand = smooth01(t / 0.40f);
      return p;
    }
    case Act::GkVolley: {
      // held out in front, dropped, and kicked as it falls
      const float lets = std::max(0.2f, 1.0f - volleyFall(scale) / dur);
      if (t < lets) {
        const Key k[] = {{0.0f, start(), true}, {lets, kDrop, true}};
        p.local = spline(k, t);
        p.inHands = true;
        return p;
      }
      const float fall = (t - lets) * dur;
      const float y = std::max(kDrop.y * scale - 0.5f * kGravity * fall * fall, kBallRadius);
      p.local = Vector3{kDrop.x + kToss * fall / scale, y / scale, kDrop.z};
      p.inHands = false;
      return p;
    }
    case Act::PlaceBall: {
      // down from the chest to the grass in front of the feet (or on the
      // spot it must go on, within reach of them), let go there; the hands
      // then come back up without it
      Vector3 down{kPlaceAhead, groundY(scale), 0.0f};
      if (b.placeOnSpot) {
        Vector3 on = toLocal(b, Vector3{b.placeSpot.x, 0.0f, b.placeSpot.y}, scale);
        down.x = std::clamp(on.x, 0.22f, 0.62f);
        down.z = std::clamp(on.z, -0.30f, 0.30f);
      }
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
      p.local = diveHold(b, scale);
      p.inHands = true;
      return p;
    }
    case Act::GetUp: {
      // (a keeper gets up with the ball only after a dive) from where the
      // dive left it, low by then unless it was taken at the very end, to
      // where the hold goes on from when he is up: the chest
      Body dv = b;
      dv.act = Act::GkDive;
      dv.holdTime = std::max(0.0f, b.holdTime - b.actTime);
      dv.actTime = std::max(dive::kDuration, dv.holdTime);
      p.local = Vector3Lerp(diveHold(dv, scale), settle(b, keeper, b.holdTime).local, smooth01(t));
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

Vector3 carried(Body& b, bool keeper, Vector3 ball) {
  if (!b.pickedUp || b.holdTime >= reachTime(b.holdFrom, false)) return ballPoint(b, keeper);
  b.holdFrom = toLocal(b, ball, bodyScale(b.height));
  return ball;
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
