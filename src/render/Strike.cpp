#include "render/Strike.hpp"

#include <algorithm>
#include <cmath>

#include "match/BallHold.hpp"
#include "match/MatchPlayer.hpp"
#include "raymath.h"

namespace rsf::render::strike {

using match::Act;
using match::Body;
using match::KickType;

namespace {

constexpr float kStep = match::kDt;
// The foot of the figure, as the gait has it, and where the hips of a man
// kicking are.
constexpr float kAnkleH = 0.081f, kHeel = 0.055f, kToe = 0.205f;
constexpr float kHipX = 0.095f, kHipY = 0.89f, kHipsBack = 0.03f;
// The leg, hip to ankle: long after the ball is gone; it reaches this far
// without a care, and no further than a little more than that.
constexpr float kLongLeg = 0.83f, kReachEasy = 0.832f, kReachLast = 0.02f;
// A tackle: when the foot is in and when it is drawn back (shares of its time).
constexpr float kTackleIn = match::tackle::kFootIn, kTackleOut = 0.65f;
constexpr float kLandPitch = -0.10f;  // the supporting foot comes down on its heel
constexpr float kPunt = 0.36f;        // s: the swing at a ball dropped from the hands
constexpr float kHardest = 230.0f;    // m/s2: as hard as a leg is thrown at a ball
constexpr float kTurnsMost = 900.0f;  // rad/s2, ...
constexpr float kLongMost = 600.0f;   // ... m/s2: ... and at one that is somewhere else all of a sudden

float smooth01(float t) {
  t = std::clamp(t, 0.0f, 1.0f);
  return t * t * (3.0f - 2.0f * t);
}
float lerpf(float a, float b, float t) { return a + (b - a) * t; }
float wrap(float a) { return std::remainder(a, 2.0f * PI); }
float approach(float rate, float dt) { return 1.0f - std::exp(-rate * dt); }
// Up from nothing and back to it (u 0..1), 1 halfway, starting and ending
// without a jerk.
float hump(float u) {
  u = std::clamp(u, 0.0f, 1.0f);
  return 16.0f * u * u * (1.0f - u) * (1.0f - u);
}
// The same for a foot that stands on the grass: off it at once, up before it
// goes ahead.
float hop(float u) {
  u = std::clamp(u, 0.0f, 1.0f);
  return 0.5f * (hump(u) + 6.75f * u * (1.0f - u) * (1.0f - u));
}
// `y`, but no lower than `least`, and going over into it without a corner
// (`soft`: from about that much above it).
float over(float y, float least, float soft) {
  const float d = y - least;
  return soft > 1e-4f ? least + 0.5f * (d + std::sqrt(d * d + soft * soft)) : std::max(y, least);
}
Vector2 dirOf(float angle) { return {std::cos(angle), std::sin(angle)}; }
Vector2 leftOf(Vector2 d) { return {d.y, -d.x}; }
float dot(Vector2 a, Vector2 b) { return a.x * b.x + a.y * b.y; }
Vector2 along2(Vector2 a, float x, Vector2 b, float y) { return {a.x * x + b.x * y, a.y * x + b.y * y}; }

// How long the leg is wound up for a kick (a header).
float windUp(const Body& b) { return b.act == Act::GkVolley ? std::min(b.actDur, kPunt) : b.actDur; }

// Seconds until the ball is met (the foot of a tackle is in).
float metIn(const Body& b) { return b.act == Act::Tackle ? std::max(0.0f, kTackleIn * b.actDur - b.actTime) : strikeIn(b); }

// `dt` on along the way to `to`, there `left` seconds from now going at
// `rate`: a cubic, of all the ways there the one with the least acceleration.
void glide(Way& w, float to, float rate, float left, float dt) {
  if (dt >= left - 1e-5f) {
    w = {to, rate};
    return;
  }
  const float u = dt / left, d = to - w.at, m0 = w.rate * left, m1 = rate * left;
  const float b = 3.0f * d - 2.0f * m0 - m1, c = m0 + m1 - 2.0f * d;
  w = {w.at + u * (m0 + u * (b + u * c)), (m0 + u * (2.0f * b + 3.0f * u * c)) / left};
}

// ... pushed no harder than `most` (/s2) from the way it goes, wherever that
// leaves it.
void glide(Way& w, float to, float rate, float left, float dt, float most) {
  Way there = w;
  glide(there, to, rate, left, dt);
  const float on = w.at + w.rate * dt, push = there.rate - w.rate, off = there.at - on;
  const float k = std::min({1.0f, most * dt / std::max(1e-6f, std::fabs(push)), most * dt * dt / std::max(1e-6f, std::fabs(off))});
  w = {on + k * off, w.rate + k * push};
}

// The most a foot is pushed on such a way (m/s2) from `p` going `v` to `q`
// going `w` in `t` seconds: at one of its two ends.
float push(Vector3 p, Vector3 v, Vector3 q, Vector3 w, float t) {
  const Vector3 d = Vector3Scale(Vector3Subtract(q, p), 6.0f / (t * t));
  const Vector3 first = Vector3Subtract(d, Vector3Scale(Vector3Add(Vector3Scale(v, 4.0f), Vector3Scale(w, 2.0f)), 1.0f / t));
  const Vector3 last = Vector3Subtract(Vector3Scale(Vector3Add(Vector3Scale(v, 2.0f), Vector3Scale(w, 4.0f)), 1.0f / t), d);
  return std::max(Vector3Length(first), Vector3Length(last));
}

// A leg from its hip: the ankle `r` from it, going `v` against it (in the
// axes of the world), for a pelvis turned to `hips`.
Leg legOf(Vector3 r, Vector3 v, Way hips) {
  const Vector2 f = dirOf(hips.at), l = leftOf(f);
  const float a = dot({r.x, r.z}, f), side = dot({r.x, r.z}, l);
  // (as seen by somebody turning with it)
  const float da = dot({v.x, v.z}, f) - hips.rate * side, dside = dot({v.x, v.z}, l) + hips.rate * a;
  const float len = std::max(0.05f, Vector3Length(r)), flat2 = std::max(0.0025f, a * a + r.y * r.y);
  const float sn = std::clamp(side / len, -0.95f, 0.95f);
  Leg g;
  g.length = {len, (a * da + r.y * v.y + side * dside) / len};
  g.turn = {std::atan2(a, -r.y), (a * v.y - da * r.y) / flat2};
  g.side = {std::asin(sn), (dside - sn * g.length.rate) / (len * std::sqrt(1.0f - sn * sn))};
  return g;
}
// ... and back, the leg `shorter` by the bend of the knee.
Vector3 ankleOf(const Leg& g, float shorter, float hips) {
  float len = g.length.at - shorter;
  if (len > kReachEasy) len = kReachEasy + kReachLast * std::tanh((len - kReachEasy) / kReachLast);
  const Vector2 f = dirOf(hips), l = leftOf(f);
  const float out = len * std::sin(g.side.at), down = len * std::cos(g.side.at), a = down * std::sin(g.turn.at);
  return {f.x * a + l.x * out, -down * std::cos(g.turn.at), f.y * a + l.y * out};
}

// The boot, as balls along it that have its shape: from the ankle, figure
// metres (the left one; + `out` its outside).
struct Round {
  float out, up, ahead, r;
};
constexpr Round kBoot[] = {{0.000f, -0.045f, -0.040f, 0.036f}, {0.006f, -0.043f, 0.020f, 0.040f}, {0.009f, -0.043f, 0.070f, 0.044f},
                           {0.005f, -0.050f, 0.120f, 0.045f},  {0.004f, -0.058f, 0.165f, 0.038f}, {-0.004f, -0.062f, 0.196f, 0.018f}};

// Where the ankle is as the boot, turned to `yaw` and pitched `pitch`, going
// the way of the kick, comes to touch the ball: the sole just over the grass
// (or as much higher as the ball is in the air), the part of the foot `part`
// from the ankle on the line of the ball.
Vector3 bootOn(const Aim& m, float radius, float yaw, float pitch, float part, bool left) {
  const float c = std::cos(pitch), s = std::sin(pitch);
  const Vector2 f = dirOf(yaw), l = leftOf(f);
  auto place = [&](float out, float up, float ahead) {
    const float fwd = ahead * c + up * s, side = left ? out : -out;
    return Vector3{f.x * fwd + l.x * side, up * c - ahead * s, f.y * fwd + l.y * side};
  };
  const float sole = kAnkleH * c + (s > 0.0f ? kToe * s : -kHeel * s);
  const float high = 0.012f + sole + std::max(0.0f, m.ball.y - radius - 0.01f);
  const Vector3 on = place(0.0f, -0.045f, part);
  const float beside = dot({m.ball.x - on.x, m.ball.z - on.z}, m.left);
  // the soonest one of them touches it
  float at = 1e9f;
  for (const Round& q : kBoot) {
    const Vector3 p = place(q.out, q.up, q.ahead);
    const Vector3 off{m.left.x * beside + p.x - m.ball.x, high + p.y - m.ball.y, m.left.y * beside + p.z - m.ball.z};
    const float along = off.x * m.way.x + off.z * m.way.y, r = q.r + radius;
    const float d = along * along - Vector3DotProduct(off, off) + r * r;
    if (d >= 0.0f) at = std::min(at, -along - std::sqrt(d));
  }
  if (at > 1e8f) at = dot({m.ball.x - on.x, m.ball.z - on.z}, m.way) - radius;
  at += 0.004f;  // (the ball gives a little)
  return {m.left.x * beside + m.way.x * at, high, m.left.y * beside + m.way.y * at};
}

// The moment the ball is met, as far as it does not hang on the leg.
Aim meeting(const Body& b, float hs) {
  Aim m;
  const bool kick = kicks(b);
  const float left = metIn(b), l = std::hypot(b.actDir.x, b.actDir.y);
  m.body = {b.pos.x + b.vel.x * left, b.pos.y + b.vel.y * left};
  m.way = l > 0.1f ? Vector2{b.actDir.x / l, b.actDir.y / l} : dirOf(b.facing);
  m.left = leftOf(m.way);
  const float to = std::atan2(m.way.y, m.way.x);
  m.facing = !kick || b.actMeets ? to - b.actOff : to;
  if (kick && b.actMeets) {
    const Vector2 f = dirOf(m.facing), at = along2(f, b.actBall.x, leftOf(f), b.actBall.z);
    m.ball = {at.x, b.actBall.y, at.y};
  } else {
    m.ball = {0.38f * m.way.x, match::kBallRadius / hs, 0.38f * m.way.y};
  }
  return m;
}

// The hip of a leg then (figure metres, from the body; `side` + the left one).
Vector2 hipThen(const Aim& m, float side) { return along2(m.way, -kHipsBack, leftOf(dirOf(m.hips)), side * kHipX); }

// ... and the kicking leg: the foot at the ball.
void withLeg(Aim& m, const Body& b, float hs, bool right) {
  const float k = right ? 1.0f : -1.0f;  // + turns it out
  if (b.act == Act::Tackle) {
    // stretched out low to the ball, the side of the boot to it
    const Vector2 at = along2(m.way, 0.60f, m.left, -k * 0.30f);
    m.hips = m.facing;
    m.ankle = {at.x, 0.105f, at.y};
    m.yaw = m.facing + 0.45f * k;
    m.pitch = -0.2f;
  } else {
    // the hips open towards the ball's way, and for the inside of the foot
    // to it; the foot turns no further from them than a hip goes
    const KickStyle s = styleOf(b, right);
    const float to = std::atan2(m.way.y, m.way.x), off = wrap(to - m.facing);
    m.hips = m.facing + std::clamp(0.6f * off, -0.45f, 0.45f) + 0.3f * k * std::clamp(s.turnOut, 0.0f, 1.0f);
    m.yaw = m.hips + k * std::clamp(k * wrap(to + k * s.turnOut - m.hips), -0.40f, 0.62f);
    m.pitch = s.pitch;
    const float open = std::fabs(wrap(m.yaw - to));
    m.ankle = bootOn(m, match::kBallRadius / hs, m.yaw, m.pitch, lerpf(0.135f, 0.055f, smooth01(open / 0.9f)), !right);
    m.ankle.y = std::min(m.ankle.y, 0.78f);
  }
  // (as far as he gets, the hips going to meet it)
  const Vector2 hip = hipThen(m, -k);
  const Vector3 v{m.ankle.x - hip.x, m.ankle.y - kHipY, m.ankle.z - hip.y};
  if (const float l = Vector3Length(v), most = 0.95f; l > most)
    m.ankle = {hip.x + v.x * most / l, std::max(kAnkleH, kHipY + v.y * most / l), hip.y + v.z * most / l};
}

// How the boot goes at the ball, against the body, the pelvis turned to
// `hips`: the way of the kick, up with the leg, and the knee opening.
Leg going(const State& s, const Body& b, float hs, Leg g, float hips) {
  if (b.act == Act::Tackle) {
    g.turn.rate = g.length.rate = g.side.rate = 0.0f;
    return g;
  }
  const Vector2 v{(s.aim.way.x * s.speed - b.vel.x) / hs, (s.aim.way.y * s.speed - b.vel.y) / hs};
  // (the knee is not straight before the ball is gone)
  g = legOf(ankleOf(g, 0.0f, hips), {v.x, 0.0f, v.y}, {hips, 0.0f});
  g.length.rate = std::clamp(g.length.rate, -2.0f, 2.0f * std::max(0.0f, kLongLeg - g.length.at) / 0.05f);
  return g;
}

// One way of doing it: `plant` the supporting foot. Returns what it costs
// (m/s2: how hard the feet are pushed about for it, and what is awkward).
float option(State& s, const Body& b, float hs, bool rightFooted, const std::array<FootNow, 2>& feet, float dt) {
  const bool kick = kicks(b), right = s.plant == 0;
  const FootNow& kf = feet[static_cast<size_t>(1 - s.plant)];
  const FootNow& pf = feet[static_cast<size_t>(s.plant)];
  const float t = std::max(0.02f, metIn(b) + dt), k = right ? 1.0f : -1.0f;
  s.on = true;
  s.total = t;
  s.aim = meeting(b, hs);
  withLeg(s.aim, b, hs, right);
  const Aim& m = s.aim;
  const Vector2 was{b.pos.x - b.vel.x * dt, b.pos.y - b.vel.y * dt};  // (as the feet are from then)
  auto fromBody = [&](Vector3 w) { return Vector3{(w.x - was.x) / hs, w.y / hs, (w.z - was.y) / hs}; };
  auto against = [&](Vector3 v) { return Vector3{(v.x - b.vel.x) / hs, v.y / hs, (v.z - b.vel.y) / hs}; };

  // the foot that kicks: through the ball as fast as such a kick asks, or
  // slower when it would have to be thrown at it
  float kicks = 1e9f;
  if (kick) {
    const float least = dot(b.vel, m.way) + 2.5f, most = std::max(least, styleOf(b, right).speed);
    for (int i = 0; i <= 8 && kicks > kHardest; ++i) {
      const float speed = lerpf(most, least, 0.125f * static_cast<float>(i));
      const float c = push(fromBody(kf.ankle), against(kf.vel), m.ankle, against({m.way.x * speed, 0.0f, m.way.y * speed}), t);
      if (c < kicks) kicks = c, s.speed = speed;
    }
  } else {
    kicks = push(fromBody(kf.ankle), against(kf.vel), m.ankle, {0.0f, 0.0f, 0.0f}, t);
  }

  // the foot that carries him: where it stands, if that will do as the ball
  // is met, or by a step (the one it is on, mostly) to where it gets with the
  // least effort
  const float side = k, line = dot({m.ball.x, m.ball.z}, m.left);  // + the left foot
  const Vector2 hip = hipThen(m, side);
  const float room = kick ? 0.17f : 0.0f;  // m between it and the line of the ball
  auto awkward = [&](Vector2 r) {
    const float reach = std::hypot(r.x - hip.x, r.y - hip.y), beside = side * (dot(r, m.left) - (kick ? line : 0.0f));
    return 1000.0f * std::max(0.0f, reach - 0.26f) + 2500.0f * std::max(0.0f, reach - 0.46f) + 1500.0f * std::max(0.0f, room - beside);
  };
  float stands = 1e9f;
  s.stepping = false;
  if (pf.planted) {
    s.at = pf.at;
    s.yaw = pf.yaw.at;
    stands = awkward({(pf.at.x - m.body.x) / hs, (pf.at.y - m.body.y) / hs});
  }
  for (float share : {0.5f, 0.64f, 0.78f, 0.9f}) {
    const float in = share * t;
    const Vector2 free{(pf.ankle.x + 0.5f * pf.vel.x * in - m.body.x) / hs, (pf.ankle.z + 0.5f * pf.vel.z * in - m.body.y) / hs};
    const float ahead = std::clamp(dot(free, m.way), -0.20f, 0.26f);
    const float off = std::clamp(side * (dot(free, m.left) - (kick ? line : 0.0f)), room, room + 0.13f);
    Vector2 r = along2(m.way, ahead, m.left, (kick ? line : 0.0f) + side * off);
    const Vector2 leg{r.x - hip.x, r.y - hip.y};
    if (const float l = std::hypot(leg.x, leg.y), most = 0.36f; l > most) r = {hip.x + leg.x * most / l, hip.y + leg.y * most / l};
    const Vector3 down{m.body.x + r.x * hs, kAnkleH * hs, m.body.y + r.y * hs};
    float c = push(pf.ankle, pf.vel, down, {0.0f, 0.0f, 0.0f}, in) / hs + awkward(r);
    if (pf.planted) c += 60.0f + 1.6f / (in * in);  // (up off the grass and down again)
    if (c >= stands) continue;
    stands = c;
    s.stepping = true;
    s.along = dot(r, m.way);
    s.beside = dot(r, m.left) - line;
    s.stepTime = in;
    s.early = t - in;
  }

  float cost = std::max(kicks, stands) + 0.35f * std::min(kicks, stands);
  const bool pass = !kick || b.actKick == KickType::Pass || b.actKick == KickType::Through;
  if (right != rightFooted) cost += pass ? 45.0f : 110.0f;
  if (kick) {
    // the outside of the foot; a leg going across the other one
    cost += 200.0f * std::max(0.0f, -k * wrap(m.yaw - std::atan2(m.way.y, m.way.x)) - 0.1f);
    cost += 600.0f * std::max(0.0f, k * dot({m.ankle.x, m.ankle.z}, leftOf(dirOf(m.hips))) - 0.05f);
  } else if (const float ball = dot(b.actDir, leftOf(dirOf(b.facing))); std::fabs(ball) > 0.3f) {
    cost += k * ball > 0.0f ? 150.0f : 0.0f;  // (the leg on the side of the ball)
  }
  return cost;
}

// Where the supporting foot comes down, as far as it can still be changed.
void aimStep(State& s, float hs) {
  if (s.stepping) {
    const Vector2 r = along2(s.aim.way, s.along, s.aim.left, dot({s.aim.ball.x, s.aim.ball.z}, s.aim.left) + s.beside);
    s.at = {s.aim.body.x + r.x * hs, s.aim.body.y + r.y * hs};
    const float to = std::atan2(s.aim.way.y, s.aim.way.x);
    s.yaw = s.aim.hips + std::clamp(wrap(to - s.aim.hips), -0.4f, 0.4f) + (s.plant == 0 ? -0.1f : 0.1f);
  }
}

}  // namespace

// ---------------------------------------------------------------------------

bool kicks(const Body& b) { return b.act == Act::Kick || b.act == Act::GkVolley; }

float struckAt(const Body& b) {
  if (b.actHit >= 0.0f) return b.actHit - kStep;
  if (b.actEta < 0.0f && b.actTime >= b.actDur) return b.actDur;
  return -1.0f;
}

float strikeIn(const Body& b) {
  return b.actEta >= 0.0f ? std::max(0.0f, b.actEta - kStep) : std::max(0.0f, b.actDur - b.actTime);
}

float swingPhase(const Body& b) {
  if (b.act == Act::Tackle) return b.actDur > 0.0f ? std::clamp(2.0f * b.actTime / b.actDur, 0.0f, 2.0f) : 2.0f;
  float hit = struckAt(b);
  if (hit >= 0.0f) {
    float follow = match::hold::kFollow + (b.actHit >= 0.0f ? kStep : 0.0f);
    return std::clamp(1.0f + (b.actTime - hit) / follow, 1.0f, 2.0f);
  }
  if (b.actDur <= 0.0f) return 1.0f;
  return std::min(1.0f, 1.0f - strikeIn(b) / windUp(b));
}

bool woundUp(const Body& b) {
  if (b.act == Act::Tackle) return swingPhase(b) >= 1.0f;
  return struckAt(b) >= 0.0f;
}

KickStyle styleOf(const Body& b, bool rightLeg) {
  const float pw = std::clamp(b.actParam, 0.0f, 1.0f);
  KickStyle s{};
  switch (b.actKick) {
    case KickType::Pass:
    case KickType::Through: s = {0.18f, 0.26f, 1.0f, -0.05f, 0.14f, 0.0f, 7.0f + 5.5f * pw}; break;
    case KickType::Finesse: s = {0.28f, 0.48f, 0.60f, 0.15f, 0.10f, 0.12f, 11.0f + 5.0f * pw}; break;
    case KickType::Cross: s = {0.38f, 0.85f, 0.35f, 0.50f, -0.10f, 0.30f, 12.0f + 6.0f * pw}; break;
    case KickType::Lofted:
    case KickType::Clear:
    case KickType::GoalKick:
    case KickType::Lob: s = {0.38f, 0.90f, 0.25f, 0.50f, -0.10f, 0.08f, 12.0f + 6.0f * pw}; break;
    case KickType::LowShot: s = {0.40f, 0.55f, 0.10f, 0.75f, 0.26f, 0.0f, 13.0f + 6.0f * pw}; break;
    default: s = {0.42f, 0.72f, 0.10f, 0.75f, 0.18f, 0.0f, 13.0f + 6.5f * pw}; break;  // shots, penalties
  }
  const float p = 0.75f + 0.35f * pw;
  s.tuck *= p, s.through *= p;
  if (!b.actShaped) return s;
  // A free kick struck where the kicker chose (Body::actShaped, actContact):
  // the swing follows the point of contact. The inside of the foot wrapped
  // round the side of the ball: the foot turned out, flatter, the swing
  // carried across the body; the outside of it on the other side: the foot
  // turned in, the toes down, the swing out away from the body. Under the
  // ball: the trunk back, the toes up under it, a high follow-through; over
  // it: the trunk over the ball, the laces through it and a low follow-
  // through.
  const float side = rightLeg ? b.actContact.x : -b.actContact.x;  // + the inside of the foot
  const float in = std::clamp(side, 0.0f, 1.0f), out = std::clamp(-side, 0.0f, 1.0f);
  const float under = std::clamp(-b.actContact.y, 0.0f, 1.0f), over = std::clamp(b.actContact.y, 0.0f, 1.0f);
  s.turnOut += (0.55f - s.turnOut) * in + (-0.35f - s.turnOut) * out;
  s.pitch += (0.40f - s.pitch) * 0.9f * in;
  s.pitch = std::clamp(s.pitch - 0.35f * under + 0.08f * over, 0.05f, 0.95f);
  s.across += 0.30f * in - 0.40f * out;
  s.lean += -0.30f * under + 0.15f * over;
  s.through += 0.22f * under - 0.18f * over;
  return s;
}

void begin(State& s, const Body& b, float scale, bool rightFooted, const std::array<FootNow, 2>& feet, float dt) {
  const float hs = std::max(0.5f, scale);
  const bool drawn = dt >= 0.0f;
  // (a free kick or a penalty: always his stronger foot)
  const bool setPiece = b.act == Act::Kick && (b.actShaped || b.actKick == KickType::Penalty);
  float least = 1e30f;
  for (int plant : {rightFooted ? 0 : 1, rightFooted ? 1 : 0}) {
    if (setPiece && (plant == 0) != rightFooted) continue;
    State way;
    way.plant = plant;
    const float cost = option(way, b, hs, rightFooted, feet, std::max(0.0f, dt));
    if (cost < least) least = cost, s = way;
  }
  const FootNow& kf = feet[static_cast<size_t>(1 - s.plant)];
  const FootNow& pf = feet[static_cast<size_t>(s.plant)];
  aimStep(s, hs);

  // the supporting foot
  s.roll = pf.pitch;
  if (s.stepping) {
    s.stepX = {pf.ankle.x, pf.vel.x}, s.stepY = {pf.ankle.y, pf.vel.y}, s.stepZ = {pf.ankle.z, pf.vel.z};
    s.stepTurn = pf.turn;
    s.stepHold = pf.hold, s.stepStands = pf.stands;
    // (clear of the grass on the way)
    s.stepHops = pf.planted;
    s.stepUp = pf.planted ? 0.045f * hs : 0.0f;
    for (float u : {0.25f, 0.5f, 0.75f}) {
      Way y = s.stepY;
      glide(y, kAnkleH * hs, -0.25f, s.stepTime, u * s.stepTime);
      s.stepUp = std::max(s.stepUp, std::min(0.10f * hs, ((kAnkleH + 0.02f) * hs - y.at) / (s.stepHops ? hop(u) : hump(u))));
    }
  } else {
    s.roll.rate = 0.0f;
  }

  // the kicking leg, from how it swings now; in the middle of the wind-up the
  // knee is folded, as much as there is time for, and the foot clear of the
  // grass
  const bool right = s.plant == 0;
  auto from = [&](Vector3 p, Vector3 q) { return Vector3Scale(Vector3Subtract(p, q), 1.0f / hs); };
  s.leg = legOf(from(kf.ankle, kf.hip), from(kf.vel, kf.hipVel), kf.hips);
  s.turn = kf.turn;
  s.pitch = kf.pitch;
  s.hold = kf.hold, s.stands = kf.stands;
  const Vector2 hip = hipThen(s.aim, right ? -1.0f : 1.0f);
  const Vector3 met{s.aim.ankle.x - hip.x, s.aim.ankle.y - kHipY, s.aim.ankle.z - hip.y};
  s.meets = going(s, b, hs, legOf(met, {0.0f, 0.0f, 0.0f}, {s.aim.hips, 0.0f}), s.aim.hips);
  if (!drawn) {
    // (seen for the first time in the middle of it: as if it had begun as such kicks do)
    s.total = std::max(s.total, windUp(b));
    s.leg = Leg{{-0.35f, 0.0f}, {0.72f, 0.0f}, {s.meets.side.at, 0.0f}};
    s.turn = {(right ? 1.0f : -1.0f) * wrap(s.aim.yaw - s.aim.hips), 0.0f}, s.pitch = {0.6f, 0.0f};
    s.hold = s.stands = 0.0f;
    if (s.stepping) s.stepping = false, s.roll = {0.0f, 0.0f};
  }
  const float wanted = b.act == Act::Tackle ? 0.05f : styleOf(b, right).tuck, quick = s.total * s.total;
  for (float u : {0.2f, 0.35f, 0.5f, 0.65f, 0.8f}) {
    Leg g = s.leg;
    glide(g.turn, s.meets.turn.at, s.meets.turn.rate, s.total, u * s.total);
    glide(g.length, s.meets.length.at, s.meets.length.rate, s.total, u * s.total);
    glide(g.side, s.meets.side.at, s.meets.side.rate, s.total, u * s.total);
    const float clear = (kHipY - kAnkleH - 0.03f) / std::max(0.3f, std::cos(g.turn.at) * std::cos(g.side.at));
    s.tuck = std::max(s.tuck, std::min(10.0f * quick, (g.length.at - clear) / hump(u)));
    if (u == 0.5f) s.tuck = std::max(s.tuck, std::min(6.2f * quick, g.length.at - (kLongLeg - wanted)));
  }
  if (!drawn && b.act != Act::None) {
    const float gone = s.total - metIn(b);
    if (gone > 0.0f) {
      glide(s.leg.turn, s.meets.turn.at, s.meets.turn.rate, s.total, gone);
      glide(s.leg.length, s.meets.length.at, s.meets.length.rate, s.total, gone);
      glide(s.leg.side, s.meets.side.at, s.meets.side.rate, s.total, gone);
      glide(s.pitch, s.aim.pitch, 0.0f, s.total, gone);
      s.since = gone;
    }
  }
}

void look(State& s, const Body& b, float scale) {
  const float hs = std::max(0.5f, scale);
  s.aim = meeting(b, hs);
  withLeg(s.aim, b, hs, s.plant == 0);
  // (the foot about to come down: where it does stays put)
  if (s.stepping && metIn(b) - s.early > 0.03f) aimStep(s, hs);
  s.aim.plant = {(s.at.x - s.aim.body.x) / hs, (s.at.y - s.aim.body.y) / hs};
}

Foot landing(const State& s, float scale, Vector3 hip) {
  // (on its heel; behind him, the body low over it, on its toes)
  const float hs = std::max(0.5f, scale), pitch = gait::heelUp(hip, s.at, s.yaw, kLandPitch, hs);
  return {gait::rollAnkle(s.at, s.yaw, pitch, hs), s.yaw, pitch};
}

Foot support(State& s, const Body& b, float scale, float dt, Vector3 hip, float hips, float turnThen) {
  const float hs = std::max(0.5f, scale);
  Foot f;
  if (s.stepping) {
    const float left = metIn(b) - s.early;
    if (left > 1e-4f) {
      const Foot lands = landing(s, hs, {hip.x + b.vel.x * left, hip.y, hip.z + b.vel.y * left});
      const Vector3 down = lands.ankle;
      const float from = left + dt, u = std::clamp(1.0f - left / std::max(0.01f, s.stepTime), 0.0f, 1.0f);
      glide(s.stepX, down.x, 0.0f, from, dt);
      glide(s.stepY, down.y, -0.25f, from, dt);
      glide(s.stepZ, down.z, 0.0f, from, dt);
      glide(s.stepTurn, turnThen, 0.0f, from, dt);
      glide(s.roll, lands.pitch, 0.0f, from, dt);
      f.clear = 0.012f * hump(u);
      f.ankle = {s.stepX.at, std::max(s.stepY.at + s.stepUp * (s.stepHops ? hop(u) : hump(u)), (kAnkleH + f.clear) * hs), s.stepZ.at};
      // (the leg turns at the hip on the way, the foot with it, and points
      // where it has to as it comes down)
      f.keeps = smooth01((u - 0.7f) / 0.3f);
      const float with = hips + (s.plant == 1 ? s.stepTurn.at : -s.stepTurn.at);
      f.yaw = with + f.keeps * wrap(s.yaw - with), f.pitch = s.roll.at;
      f.hold = lerpf(s.stepHold, 1.0f, smooth01(u / 0.7f));
      f.stands = lerpf(s.stepStands, 1.0f, smooth01(u / 0.7f));
      return f;
    }
    s.stepping = false;
    s.roll = {landing(s, hs, hip).pitch, 0.0f};
  }
  // on the grass: flat, or up on its toes once the body is well past it
  const float ahead = ((s.at.x - b.pos.x) * s.aim.way.x + (s.at.y - b.pos.y) * s.aim.way.y) / hs;
  s.roll.at += (std::clamp(1.8f * (-0.14f - ahead), 0.0f, 0.7f) - s.roll.at) * approach(18.0f, dt);
  s.roll.at = gait::heelUp(hip, s.at, s.yaw, s.roll.at, hs);
  f.ankle = gait::rollAnkle(s.at, s.yaw, s.roll.at, hs);
  f.yaw = s.yaw, f.pitch = s.roll.at;
  return f;
}

Foot swing(State& s, const Body& b, float scale, float dt, Vector3 hip, float hips, Vector3 hipThen, float turnThen) {
  const float hs = std::max(0.5f, scale);
  const float left = metIn(b), from = left + dt;
  s.since += dt;
  // (what is thought of the hip then gives way to where it is, going and
  // turning on with him)
  const float sure = smooth01(1.0f - left / 0.05f), turns = wrap(s.aim.facing - b.facing);
  const Vector2 off = along2(dirOf(turns), hip.x - b.pos.x, {-std::sin(turns), std::cos(turns)}, hip.z - b.pos.y);
  const Vector3 h = Vector3Lerp(hipThen, {s.aim.body.x + off.x, hip.y, s.aim.body.y + off.y}, sure);
  const float then = s.aim.hips + sure * wrap(hips + turns - s.aim.hips);
  const Vector3 at{(s.aim.body.x - h.x) / hs + s.aim.ankle.x, s.aim.ankle.y - h.y / hs, (s.aim.body.y - h.z) / hs + s.aim.ankle.z};
  s.meets = going(s, b, hs, legOf(at, {0.0f, 0.0f, 0.0f}, {then, 0.0f}), then);
  glide(s.leg.turn, s.meets.turn.at, s.meets.turn.rate, from, dt, kTurnsMost);
  glide(s.leg.length, s.meets.length.at, s.meets.length.rate, from, dt, kLongMost);
  glide(s.leg.side, s.meets.side.at, s.meets.side.rate, from, dt, kTurnsMost);
  s.turnMeets = turnThen;
  glide(s.turn, turnThen, 0.0f, from, dt);
  glide(s.pitch, s.aim.pitch, 0.0f, from, dt);
  const float u = std::clamp(1.0f - left / std::max(0.01f, s.total), 0.0f, 1.0f);
  Foot f;
  const Vector3 r = ankleOf(s.leg, s.tuck * hump(u), hips);
  // (over the grass all the way: the knee bends for it)
  const float passes = smooth01(s.since / 0.04f) * smooth01(left / 0.04f);
  f.ankle = {hip.x + r.x * hs, over(hip.y + r.y * hs, (kAnkleH + 0.002f + 0.010f * passes) * hs, 0.02f * passes * hs), hip.z + r.z * hs};
  f.yaw = hips + (s.plant == 0 ? s.turn.at : -s.turn.at), f.pitch = s.pitch.at;
  f.keeps = 0.0f;
  // the foot hangs from the shin on the way and is held firm at the ball
  f.hold = std::max(s.hold * (1.0f - smooth01(u / 0.35f)), smooth01((u - 0.5f) / 0.4f));
  f.stands = s.stands * (1.0f - smooth01(u / 0.4f));
  f.clear = 0.004f + 0.008f * smooth01(s.since / 0.03f) * smooth01(left / 0.04f);
  return f;
}

void hit(State& s, const Body& b, float scale, float dt, gait::State& g) {
  const float hs = std::max(0.5f, scale);
  const bool right = s.plant == 0, kick = kicks(b);
  const float ago = kick ? std::max(0.0f, b.actTime - struckAt(b)) : 0.0f;
  s.stepping = false;
  s.struck = true;
  if (const float left = dt - ago; left > 1e-5f) {
    glide(s.leg.turn, s.meets.turn.at, s.meets.turn.rate, left, left, kTurnsMost);
    glide(s.leg.length, s.meets.length.at, s.meets.length.rate, left, left, kLongMost);
    glide(s.leg.side, s.meets.side.at, s.meets.side.rate, left, left, kTurnsMost);
  } else if (dt < 0.0f) {
    s.leg = s.meets;
  }
  s.turn = {s.turnMeets, 0.0f}, s.pitch = {s.aim.pitch, 0.0f};
  s.after = kick ? ago : -1.0f;
  s.since = 0.0f;
  float needs = 0.0f;
  if (kick) {
    const KickStyle k = styleOf(b, right);
    // slowing evenly all the way up in the plane of the kick: as high as such
    // a kick goes, or as far as the leg gets like that in a fifth of a second
    const Vector3 r = ankleOf(s.leg, 0.0f, s.aim.hips);
    const float ahead = dot({r.x, r.z}, s.aim.way), aside = dot({r.x, r.z}, s.aim.left), turn = std::atan2(ahead, -r.y);
    const float rate = std::max(1.0f, (s.speed - dot(b.vel, s.aim.way)) / hs * -r.y / std::max(0.09f, ahead * ahead + r.y * r.y));
    const float high = std::acos(std::clamp((s.aim.ankle.y - r.y - k.through) / kLongLeg, -0.2f, 0.98f));
    const float top = turn + std::clamp(high - turn, 0.05f, 0.5f * rate * 0.20f);
    const float topSide = aside + (right ? 0.3f : -0.3f) * k.across;
    s.top = {s.aim.way.x * kLongLeg * std::sin(top) + s.aim.left.x * topSide, -kLongLeg * std::cos(top),
             s.aim.way.y * kLongLeg * std::sin(top) + s.aim.left.y * topSide};
    s.upIn = std::max(0.05f, 2.0f * (top - turn) / rate);
    s.longIn = s.leg.length.rate > 0.3f ? std::clamp(2.0f * (kLongLeg - s.leg.length.at) / s.leg.length.rate, 0.03f, 0.09f) : 0.08f;
    s.topPitch = 0.2f + 0.55f * k.pitch;
    s.stay = 0.0f;
    needs = s.upIn + std::clamp(std::sqrt(0.033f * std::max(0.0f, top - 0.25f)), 0.10f, 0.20f);
  } else {
    s.stay = std::max(0.0f, kTackleOut * b.actDur - b.actTime);
    s.upIn = s.longIn = 0.0f;
    needs = s.stay + 0.15f;
  }
  gait::Handed feet;
  feet.planted = s.plant;
  feet.at = s.at, feet.yaw = s.yaw, feet.pitch = s.roll.at;
  feet.ankle = {b.pos.x + s.aim.ankle.x * hs, s.aim.ankle.y * hs, b.pos.y + s.aim.ankle.z * hs};
  feet.ankleYaw = s.aim.yaw;
  feet.needs = std::max(0.05f, needs - ago);
  gait::resume(g, b, hs, feet);
}

Foot comeDown(State& s, const Body& b, float scale, float dt, Vector3 hip, float hips, const gait::Plan& g) {
  const float hs = std::max(0.5f, scale);
  const auto k = static_cast<size_t>(1 - s.plant);
  Foot f;
  if (g.planted[k]) {
    s.on = false;
    return {g.ankle[k], g.yaw[k], g.pitch[k], g.hold[k], g.clear[k], g.stands[k]};
  }
  float go = s.after >= 0.0f ? s.after : dt;
  s.after = -1.0f;
  s.since += go;
  const float left = std::max(0.0f, g.landsIn[k]);
  // where it comes down, from the hip then: still on the grass, the body
  // going on over it
  const Vector3 h{hip.x + b.vel.x * left, hip.y, hip.z + b.vel.y * left};
  const Vector3 to = Vector3Scale(Vector3Subtract(g.lands[k], h), 1.0f / hs);
  const Leg down = legOf(to, {-b.vel.x / hs, -0.35f, -b.vel.y / hs}, {hips, 0.0f}), up = legOf(s.top, {0.0f, 0.0f, 0.0f}, {hips, 0.0f});
  if (s.stay > 0.0f) {
    const float t = std::min(go, s.stay);
    s.stay -= t, go -= t;
  }
  auto by = [&](Way& w, float top, float in, float then, float rate) {
    const float t = std::min(go, in), rest = go - t;
    if (t > 0.0f) glide(w, top, 0.0f, in, t);
    if (rest > 0.0f) glide(w, then, rate, left + rest, rest);
  };
  by(s.leg.turn, up.turn.at, s.upIn, down.turn.at, down.turn.rate);
  by(s.leg.side, up.side.at, s.upIn, down.side.at, down.side.rate);
  by(s.leg.length, kLongLeg, s.longIn, down.length.at, down.length.rate);
  by(s.pitch, s.topPitch, s.upIn, g.landPitch[k], 0.0f);
  const float out = s.plant == 0 ? 1.0f : -1.0f;
  if (go > 0.0f) glide(s.turn, std::clamp(out * wrap(g.landYaw[k] - hips), -0.6f, 0.6f), 0.0f, left + go, go);
  s.upIn = std::max(0.0f, s.upIn - go);
  s.longIn = std::max(0.0f, s.longIn - go);
  const Vector3 r = ankleOf(s.leg, 0.0f, hips);
  f.clear = 0.015f * std::min(1.0f, left / 0.04f);  // (coming down onto the grass, not along it)
  const float passes = smooth01(s.since / 0.04f) * std::min(1.0f, left / 0.08f);
  const float toesUp = std::min(0.0f, s.pitch.at), sole = kAnkleH * std::cos(toesUp) - kHeel * std::sin(toesUp);
  f.ankle = {hip.x + r.x * hs, over(hip.y + r.y * hs, (sole + f.clear) * hs, 0.02f * passes * hs), hip.z + r.z * hs};
  const float near = 1.0f - left / 0.12f;
  f.keeps = smooth01(near);
  f.yaw = hips + out * s.turn.at, f.pitch = s.pitch.at;
  f.hold = std::max(1.0f - 0.7f * smooth01(s.since / 0.10f), smooth01(near));
  f.stands = smooth01(near);
  return f;
}

}  // namespace rsf::render::strike
