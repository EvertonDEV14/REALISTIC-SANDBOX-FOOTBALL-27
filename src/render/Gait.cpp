#include "render/Gait.hpp"

#include <algorithm>
#include <cmath>

#include "match/MatchPlayer.hpp"

namespace rsf::render::gait {

namespace {

constexpr float kPi = 3.14159265f;

// Piecewise linear table {x, y}.
template <size_t N>
float table(const float (&k)[N][2], float x) {
  if (x <= k[0][0]) return k[0][1];
  for (size_t i = 1; i < N; ++i)
    if (x <= k[i][0]) return k[i - 1][1] + (k[i][1] - k[i - 1][1]) * (x - k[i - 1][0]) / (k[i][0] - k[i - 1][0]);
  return k[N - 1][1];
}

float smooth01(float t) {
  t = std::clamp(t, 0.0f, 1.0f);
  return t * t * (3.0f - 2.0f * t);
}
float lerpf(float a, float b, float t) { return a + (b - a) * t; }
float wrap(float a) { return std::remainder(a, 2.0f * kPi); }
float frac(float x) { return x - std::floor(x); }
Vector2 add(Vector2 a, Vector2 b) { return {a.x + b.x, a.y + b.y}; }
Vector2 scl(Vector2 a, float s) { return {a.x * s, a.y * s}; }
float dist(Vector2 a, Vector2 b) { return std::hypot(a.x - b.x, a.y - b.y); }
float approach(float k, float dt) { return 1.0f - std::exp(-k * dt); }

// Foot of the 1.80 m figure (one rigid piece): ankle 8.1 cm above the sole,
// heel 5.5 cm behind it, tip of the boot 20.5 cm ahead (the heel comes up
// turning on it, so no part of the boot goes into the ground). Hip joints of
// the upright figure and how far a leg reaches from the hip to the ankle with
// the knee almost straight.
constexpr float kAnkleH = 0.081f, kHeel = 0.055f, kToe = 0.205f;
constexpr float kHipX = 0.095f, kHipY = 0.94f;
constexpr float kLegReach = 0.838f;
constexpr float kLandsReach = 0.848f;  // ... putting the foot down at a jog, the knee straighter
constexpr float kToeOut = 0.07f;
constexpr float kRollMost = 14.0f;  // rad/s: the foot rolls over its toes no quicker
constexpr float kHeelMost = 1.1f;   // rad: and no further, pushing off (sideways less: off the inside of the foot)
// For a leg left behind the pelvis comes down by so much (figure metres;
// walking .. running), and no quicker than this (m/s): beyond it the heel
// comes up as far as the leg needs.
constexpr float kDropsWalk = 0.05f, kDropsRun = 0.0f, kFalls = 0.9f;
constexpr float kLiftsWalk = 18.0f, kLiftsRun = 60.0f;  // m/s^2
constexpr float kDropsBack = 0.08f;  // (going backwards the foot left ahead of him is flat, then on its heel)
constexpr float kBackStep = 0.72f;   // how long a step backwards is, of one onwards
constexpr float kPivots = 0.65f;    // a foot on the ground turned further than this from the way of the body goes round with it
// standing, a foot this far out of its place (figure metres; a radian of its
// heading counts as so much) takes a short step to it
constexpr float kOutOfPlace = 0.025f, kYawAsFar = 0.08f;
constexpr float kStandHalfW = 0.105f;  // feet apart standing (half the width, from the centre line)
// a foot leaves the ground going forward at this share of the body's speed
// (walking .. running; it rises steeply, so the toes do not scrape), is over
// its spot a moment before it lands and comes straight down onto it
constexpr float kLiftSpeedWalk = 0.2f, kLiftSpeedRun = 0.35f;
constexpr float kOverSpot = 0.94f;
constexpr float kClearance = 0.025f;
constexpr float kHangs = 0.35f;  // rad: heel up on the way of the first step, off a foot he stood on
// sideways: at most this far per stride for each foot (a shuffle)
constexpr float kShuffle = 0.4f;
// The feet against the acceleration of the body: the force of the legs goes
// from the foot through the body, so the foot is off it by height * a / g.
// This share of it (the rest is in the trunk), and never more than this far
// (the legs reach no further).
constexpr float kPushShare = 0.62f, kPushMax = 0.32f;
// A foot comes down where the leg reaches the grass from a pelvis so far below
// how he stands, and so much further when he brakes hard (figure metres).
constexpr float kLandsLow = 0.10f, kBrakesLow = 0.05f;
constexpr float kGravity = 9.81f;

// Pitch of a planted foot through its time on the ground (u 0..1): walking it
// lands on the heel, rolls flat and peels off the front of the foot; running
// it lands almost flat and the heel comes up earlier.
float stancePitch(float u, float run) {
  // (the heel comes up as soon as the body is past the foot, and is still
  // going up, and quickly, as the toes leave the ground)
  const float off = std::max(0.0f, (u - 0.55f) / 0.45f);
  float walk = u < 0.14f ? lerpf(-0.22f, 0.0f, smooth01(u / 0.14f)) : 0.80f * off * off * (1.6f - 0.6f * off);
  float runP = u < 0.10f ? lerpf(-0.05f, 0.0f, smooth01(u / 0.10f)) : u < 0.25f ? 0.0f : 1.00f * std::pow((u - 0.25f) / 0.75f, 1.4f);
  return lerpf(walk, runP, run);
}
// Going backwards the roll is the other way round: the foot comes down on
// the toes and leaves from the heel (`back` 0 forwards .. 1 backwards).
// Going sideways there is no roll from heel to toes: the foot pushes off
// flat (`along` 1 along the length of the foot .. 0 across it).
float stancePitch(float u, float run, float back, float along) {
  return lerpf(stancePitch(u, run), lerpf(0.75f, 0.58f, run) * stancePitch(1.0f - u, run), back) * along;
}
// The leg of a run through its swing, seen from the side (u 0..1): the thigh
// from straight down (degrees, + ahead) and the bend of the knee, jogging and
// sprinting, as gait studies have them: the heel comes up behind, the knee is
// folded most as it passes under the body, the thigh highest with the shin
// hanging from it, then the leg opens and comes back down onto the ground.
struct SwingLeg {
  float u, jogThigh, jogKnee, fastThigh, fastKnee;
};
constexpr SwingLeg kSwing[] = {{0.00f, -22, 30, -28, 36}, {0.12f, -21, 50, -27, 64},  {0.26f, -10, 78, -9, 102}, {0.40f, 9, 93, 20, 122},
                               {0.55f, 25, 84, 47, 111},  {0.70f, 35, 60, 63, 82},    {0.82f, 37, 36, 60, 52},   {0.92f, 31, 21, 45, 31},
                               {1.00f, 24, 14, 32, 22}};
constexpr float kThigh = 0.42f, kShin = 0.435f;
constexpr float kAnkleBends = 0.66f;  // rad: the shin this far over a flat foot
// The ankle from the hip {ahead, up} (figure metres) at `u`, and how it goes
// there (per unit of u); `fast` 0 jogging .. 1 sprinting.
struct SwingAt {
  Vector2 at, going;
};
SwingAt swingLeg(float u, float fast) {
  constexpr size_t n = sizeof kSwing / sizeof kSwing[0];
  auto ankle = [&](size_t k) {
    const float t = lerpf(kSwing[k].jogThigh, kSwing[k].fastThigh, fast) * DEG2RAD;
    const float s = t - lerpf(kSwing[k].jogKnee, kSwing[k].fastKnee, fast) * DEG2RAD;
    return Vector2{kThigh * std::sin(t) + kShin * std::sin(s), -kThigh * std::cos(t) - kShin * std::cos(s)};
  };
  auto slope = [&](size_t k) {
    const size_t a = k > 0 ? k - 1 : 0, b = std::min(k + 1, n - 1);
    const Vector2 p = ankle(a), q = ankle(b);
    const float d = kSwing[b].u - kSwing[a].u;
    return Vector2{(q.x - p.x) / d, (q.y - p.y) / d};
  };
  size_t k = 0;
  while (k + 2 < n && u > kSwing[k + 1].u) ++k;
  const float h = kSwing[k + 1].u - kSwing[k].u, t = std::clamp((u - kSwing[k].u) / h, 0.0f, 1.0f), t2 = t * t, t3 = t2 * t;
  const Vector2 p = ankle(k), q = ankle(k + 1), m = slope(k), o = slope(k + 1);
  const float a = 2 * t3 - 3 * t2 + 1, b = (t3 - 2 * t2 + t) * h, c = 3 * t2 - 2 * t3, d = (t3 - t2) * h;
  const float da = (6 * t2 - 6 * t) / h, db = 3 * t2 - 4 * t + 1, dd = 3 * t2 - 2 * t;
  return {{a * p.x + b * m.x + c * q.x + d * o.x, a * p.y + b * m.y + c * q.y + d * o.y},
          {da * p.x + db * m.x - da * q.x + dd * o.x, da * p.y + db * m.y - da * q.y + dd * o.y}};
}
// How the foot of a run leaves the ground (shares of the body's speed: ahead
// and up) and comes down on it (m/s).
constexpr float kLeavesAhead = 0.55f, kLeavesUp = 0.42f, kLandsAhead = 0.15f, kComesDown = 0.6f, kComesDownFast = 0.12f;
// How far ahead of the hips the foot comes down, as a share of the way they
// go while it is on the ground (walking too it stays behind for longer than
// it is ahead: he rolls over it onto his toes).
float landsAhead(float run) { return lerpf(0.37f, 0.30f, run); }
// How much higher than where it lands the pelvis may still be this long
// before (s, m): it comes down no quicker than kFalls, more slowly at the end.
float stillAbove(float t) {
  constexpr float kEases = 0.075f;
  return t < kEases ? 0.5f * kFalls / kEases * t * t : kFalls * (t - 0.5f * kEases);
}

// How the feet roll when he goes State::way facing `fwd`, by a share `k` of
// the change from how they do now.
void rollTowards(State& s, Vector2 fwd, float k) {
  const float onward = s.way.x * fwd.x + s.way.y * fwd.y;
  s.back += (smooth01((-onward - 0.2f) / 0.4f) - s.back) * k;
  s.along += (smooth01((std::fabs(onward) - 0.2f) / 0.6f) - s.along) * k;
}

}  // namespace

float stepLength(float v) {
  static const float k[][2] = {{0.0f, 0.30f}, {0.5f, 0.42f}, {1.0f, 0.58f}, {1.4f, 0.70f}, {2.0f, 0.84f}, {2.5f, 0.98f},
                               {3.5f, 1.20f}, {5.0f, 1.52f}, {6.5f, 1.78f}, {8.0f, 1.98f}, {10.0f, 2.20f}};
  return table(k, v);
}

float duty(float v) {
  static const float k[][2] = {{0.0f, 0.68f}, {1.0f, 0.64f}, {1.6f, 0.61f}, {2.1f, 0.58f}, {2.6f, 0.42f},
                               {3.5f, 0.38f}, {5.0f, 0.33f}, {6.5f, 0.29f}, {8.0f, 0.26f}, {10.0f, 0.23f}};
  return table(k, v);
}

float runAmount(float v) { return smooth01((v - 1.9f) / 0.8f); }

float swingHeight(float v) {
  float walk = 0.05f + 0.025f * v;
  float run = std::min(0.40f, 0.06f + 0.045f * v);
  return lerpf(walk, run, runAmount(v));
}

Vector3 rollAnkle(Vector2 at, float yaw, float pitch, float scale) {
  float fwd, up;
  if (pitch >= 0.0f) {  // heel up, turning on the tip of the boot
    fwd = kToe - kToe * std::cos(pitch) + kAnkleH * std::sin(pitch);
    up = kAnkleH * std::cos(pitch) + kToe * std::sin(pitch);
  } else {  // toes up, turning on the heel
    float q = -pitch;
    fwd = -kHeel + kHeel * std::cos(q) - kAnkleH * std::sin(q);
    up = kAnkleH * std::cos(q) + kHeel * std::sin(q);
  }
  return {at.x + std::cos(yaw) * fwd * scale, up * scale, at.y + std::sin(yaw) * fwd * scale};
}

float heelUp(Vector3 hip, Vector2 at, float yaw, float pitch, float scale) {
  for (int pass = 0; pass < 3; ++pass) {
    const Vector3 ankle = rollAnkle(at, yaw, pitch, scale);
    const float ahead = ((hip.x - ankle.x) * std::cos(yaw) + (hip.z - ankle.z) * std::sin(yaw)) / scale;
    const float up = (hip.y - ankle.y) / scale, leg = std::hypot(ahead, up);
    const float knee = (kShin * kShin + leg * leg - kThigh * kThigh) / (2.0f * kShin * std::max(0.1f, leg));
    const float needs = std::min(1.0f, std::atan2(ahead, up) + std::acos(std::clamp(knee, -1.0f, 1.0f)) - kAnkleBends);
    if (needs <= pitch + 1e-3f) break;
    pitch = needs;
  }
  return pitch;
}

Plan update(State& s, const match::Body& b, float scale, float dt, const Options& opt) {
  Plan out;
  const float hs = std::max(0.5f, scale);
  const float heading = b.facing - opt.hips;  // of the hips
  const Vector2 fwd{std::cos(heading), std::sin(heading)};
  const Vector2 left{std::sin(heading), -std::cos(heading)};
  const float v = std::hypot(b.vel.x, b.vel.y);
  const float vf = v / hs;  // the same gait as a 1.80 m player at this speed
  const float run = runAmount(vf);
  const float halfW = lerpf(kStandHalfW, 0.075f, run) + opt.width;
  auto side = [](int i) { return i == 0 ? 1.0f : -1.0f; };  // left foot on +left
  auto neutral = [&](int i) { return add(b.pos, scl(left, side(i) * halfW * hs)); };
  auto neutralYaw = [&](int i) { return heading - side(i) * kToeOut; };
  const float standY = -0.012f - opt.crouch;

  // First frame, or the body jumped (positions for a restart): standing there.
  float jump = dist(b.pos, s.lastPos);
  if (!s.init || jump > std::max(1.0f, 3.0f * v * dt + 0.5f)) {
    s = State{};
    s.init = true;
    s.hips = opt.hips;
    for (int i = 0; i < 2; ++i) {
      Foot& f = s.feet[static_cast<size_t>(i)];
      f.at = neutral(i);
      f.yaw = neutralYaw(i);
      f.ankleNow = rollAnkle(f.at, f.yaw, 0.0f, hs);
    }
    s.lastPos = b.pos;
    s.lastFacing = b.facing;
    s.pelvis = standY;
  }

  const bool turning = std::fabs(b.turn) > 1.2f;
  const bool wantMove = vf > 0.12f || turning;
  auto settled = [&](int i) {
    const Foot& f = s.feet[static_cast<size_t>(i)];
    return f.planted && dist(f.at, neutral(i)) < 0.04f * hs && std::fabs(wrap(f.yaw - neutralYaw(i))) < 0.3f;
  };
  bool started = false;
  if (wantMove && !s.stepping) {
    started = true;
    // the first step: with the foot on the side the body goes or turns to
    // (moving straight on, the right one), which lifts straight away
    float lat = b.vel.x * left.x + b.vel.y * left.y;
    int lead = v > 0.05f && std::fabs(lat) > 0.3f * v ? (lat > 0.0f ? 0 : 1) : (turning ? (b.turn > 0.0f ? 1 : 0) : 1);
    float d = duty(vf);
    for (int i = 0; i < 2; ++i) {
      Foot& f = s.feet[static_cast<size_t>(i)];
      f.shift = 0.0f;
      if (f.planted) continue;
      // (in the air already, on its way to its place: that step goes on as the first one)
      lead = i;
      const Vector2 hip = add(b.pos, scl(left, side(i) * kHipX * hs));
      f.liftAnkle = f.ankleNow;
      f.liftHip = {hip.x, (kHipY + s.pelvis) * hs, hip.y};
      f.liftYaw = f.yaw, f.liftPitch = f.pitchNow, f.air = f.through = 0.0f;
      f.landFixed = f.landSet = f.rests = false;
      f.swings = -1.0f;
    }
    s.phase = std::floor(s.phase) + (lead == 0 ? d : d + 0.5f);
    s.stepping = true;
  } else if (!wantMove && s.stepping && settled(0) && settled(1)) {
    s.stepping = false;
  }

  if (!s.stepping) {
    // Standing: both feet stay where they are on the grass (somebody else
    // moving him takes them along: a figure turned on a stand). The one out
    // of its place the most (he widens his stance, turns a little, or came to
    // a stop with his feet apart) goes there by a short step, then the other.
    const float turned = b.turn == 0.0f ? wrap(b.facing - s.lastFacing) : 0.0f;
    const Vector2 moved = v == 0.0f ? Vector2{b.pos.x - s.lastPos.x, b.pos.y - s.lastPos.y} : Vector2{0.0f, 0.0f};
    auto taken = [&](Vector2 p) {
      const Vector2 r{p.x - s.lastPos.x, p.y - s.lastPos.y};
      const float c = std::cos(turned), sn = std::sin(turned);
      return add(add(s.lastPos, moved), {r.x * c - r.y * sn, r.x * sn + r.y * c});
    };
    std::array<float, 2> off{};
    for (int i = 0; i < 2; ++i) {
      Foot& f = s.feet[static_cast<size_t>(i)];
      if (f.shift >= 1.0f) f.shift = 0.0f;
      f.at = taken(f.at), f.shiftFrom = taken(f.shiftFrom);
      f.yaw += turned, f.shiftYaw += turned;
      off[static_cast<size_t>(i)] = dist(f.at, neutral(i)) / hs + kYawAsFar * std::fabs(wrap(neutralYaw(i) - f.yaw));
    }
    if (s.feet[0].shift <= 0.0f && s.feet[1].shift <= 0.0f) {
      const size_t i = off[1] > off[0] ? 1 : 0;
      if (Foot& f = s.feet[i]; off[i] > kOutOfPlace) f.shift = 1e-3f, f.shiftFar = off[i], f.shiftFrom = f.at, f.shiftYaw = f.yaw;
    }
    for (int i = 0; i < 2; ++i) {
      Foot& f = s.feet[static_cast<size_t>(i)];
      const bool steps = f.shift > 0.0f;
      float up = 0.0f, roll = 0.0f;
      if (steps) {
        f.shift = std::min(1.0f, f.shift + dt / (0.16f + 1.2f * f.shiftFar));
        const float w = smooth01(f.shift);
        const Vector2 to = neutral(i);
        f.at = {lerpf(f.shiftFrom.x, to.x, w), lerpf(f.shiftFrom.y, to.y, w)};
        f.yaw = f.shiftYaw + wrap(neutralYaw(i) - f.shiftYaw) * w;
        up = (0.008f + 0.3f * f.shiftFar) * 4.0f * f.shift * (1.0f - f.shift);
        roll = std::min(0.3f, 4.0f * f.shiftFar) * std::sin(kPi * f.shift);
      }
      // (the foot he stopped on rolls down flat)
      f.pitchNow += (roll - f.pitchNow) * approach(20.0f, dt);
      f.planted = !steps;
      f.ankleNow = rollAnkle(f.at, f.yaw, f.pitchNow, hs);
      f.ankleNow.y += up * hs;
      out.ankle[static_cast<size_t>(i)] = f.ankleNow;
      out.yaw[static_cast<size_t>(i)] = f.yaw;
      out.pitch[static_cast<size_t>(i)] = f.pitchNow;
      out.planted[static_cast<size_t>(i)] = !steps;
      // (the weight goes over to the other one meanwhile)
      out.stance[static_cast<size_t>(i)] = s.feet[static_cast<size_t>(1 - i)].shift > 0.0f ? s.feet[static_cast<size_t>(1 - i)].shift : 0.5f;
      out.swing[static_cast<size_t>(i)] = 1.0f;
      out.hold[static_cast<size_t>(i)] = 1.0f;
      out.clear[static_cast<size_t>(i)] = -1.0f;
    }
    s.pelvis += (standY - s.pelvis) * approach(8.0f, dt);
    s.rising = 0.0f;
    s.lastPos = b.pos;
    s.lastFacing = b.facing;
    s.hips = opt.hips;
    out.pelvis = s.pelvis;
    out.run = run;
    out.speed = vf;
    out.stepping = false;
    return out;
  }

  // Stepping. Strides (two steps) per second and the step that goes with
  // them: never so slow that a foot hangs in the air (short quick steps at a
  // crawl).
  // (going backwards the steps are shorter and quicker)
  float rate = std::max(0.85f, vf / (2.0f * stepLength(vf) * opt.stepScale * lerpf(1.0f, kBackStep, s.back)));
  if (turning) rate = std::max(rate, 0.6f + 0.12f * std::fabs(b.turn));
  // (coming to a stop he finishes his step the way he was going)
  if (v > 0.05f) s.way = Vector2{b.vel.x / v, b.vel.y / v};
  else if (started) s.way = fwd;
  const Vector2 vdir = s.way;
  // How much of a side-step this is: 1 going straight sideways (a shuffle,
  // the feet must not pass each other), 0 going on at an angle to the facing
  // (running while turned a little towards the ball: the legs swing along
  // the way the body goes, as in any run).
  const float shuffle = smooth01((std::fabs(vdir.x * left.x + vdir.y * left.y) - 0.55f) / 0.35f);
  // stepping sideways the feet cannot pass each other, so the steps are
  // short and quick (a shuffle)
  rate = std::max(rate, shuffle * std::fabs(b.vel.x * left.x + b.vel.y * left.y) / hs / kShuffle);
  rate = std::min(rate, 2.6f);
  const float pace = rate;
  // (a foot out of a kick has a way to come before it is down: the stride
  // waits for it)
  for (int i = 0; i < 2; ++i) {
    Foot& f = s.feet[static_cast<size_t>(i)];
    if (!f.planted && f.needs > 1e-3f) rate = std::min(rate, std::max(0.05f, 1.0f - frac(s.phase + (i == 0 ? 0.0f : 0.5f))) / f.needs);
    f.needs = std::max(0.0f, f.needs - dt);
  }
  const float step = vf / (2.0f * pace);
  const float d = duty(vf);
  const float stanceLen = 2.0f * step * d;                        // body travel while a foot is down
  // (a change of way goes over to it: a foot on the ground does not flip)
  rollTowards(s, fwd, started ? 1.0f : approach(16.0f, dt));
  const float back = s.back, along = s.along;
  const float ahead = lerpf(landsAhead(run), 0.5f, back) * stanceLen;  // a foot lands this far ahead of the body
  const float heelMost = kHeelMost * lerpf(0.45f, 1.0f, along);

  const float prevPhase = s.phase;
  s.phase += rate * dt;
  auto psiOf = [&](int i) { return frac(s.phase + (i == 0 ? 0.0f : 0.5f)); };
  // Where foot i lands if it lands `tRem` seconds from now: ahead along the
  // way the body goes, each foot on its own side. Going sideways the feet
  // stand wider by half the sideways travel of a stride: the leading foot
  // steps out further than the other one closes up, so they never pass each
  // other (with the same reach for both they would cross as soon as the body
  // went more than a few centimetres sideways per stride).
  const float sideways = shuffle * std::fabs(vdir.x * left.x + vdir.y * left.y) * vf / pace;  // per stride, figure metres
  // the feet push the way he does not go (Options::accel)
  Vector2 push = scl(opt.accel, -kPushShare * kHipY / kGravity);
  if (float l = std::hypot(push.x, push.y); l > kPushMax) push = scl(push, kPushMax / l);
  // (braking, he will not go past where he comes to a stop)
  const float slowing = v > 0.05f ? -(opt.accel.x * vdir.x + opt.accel.y * vdir.y) : 0.0f;
  auto bodyIn = [&](float t) {
    if (t <= 0.0f) return add(b.pos, scl(b.vel, t));
    const float tb = slowing > 0.5f ? std::min(t, v / slowing) : t;
    return add(b.pos, add(scl(b.vel, tb), scl(opt.accel, 0.5f * tb * tb)));
  };
  const float tilt = kHipX * std::sin(opt.roll);
  const float fast = std::clamp((vf * std::min(1.0f, opt.stepScale) - 3.0f) / 5.0f, 0.0f, 1.0f);  // 0 jogging .. 1 sprinting
  const float legReach = lerpf(kLegReach, lerpf(kLandsReach, kLegReach, fast), run);
  // How far from the hip (figure metres) a foot may come down `t` seconds from
  // now: the leg reaches the grass there from a pelvis no lower than it gets
  // by then, and no lower than a stride has it.
  const float landsLow = standY - kLandsLow - kBrakesLow * std::clamp((slowing - 2.0f) / 5.0f, 0.0f, 1.0f);
  const float landPitch = stancePitch(0.0f, run, back, along), ankleLands = rollAnkle({0.0f, 0.0f}, 0.0f, landPitch, 1.0f).y;
  auto landsWithin = [&](int i, float t) {
    const float low = std::max(landsLow, s.pelvis - (stillAbove(std::max(0.0f, t)) + kFalls * dt) / hs);
    const float up = kHipY - side(i) * tilt + low - ankleLands;
    return std::sqrt(std::max(0.02f, legReach * legReach - up * up));
  };
  auto landing = [&](int i, float tRem) {
    Vector2 then = bodyIn(tRem);
    // (a step as long as the speed he will have by then asks for; braking to
    // a stop the feet come in under him)
    const float vThen = std::max(0.0f, v - slowing * std::max(0.0f, tRem));
    const float reach = ahead * (v > 0.3f ? std::min(1.25f, vThen / v) : 1.0f);
    const float against = slowing > 0.5f ? std::min(1.0f, vThen / 2.5f) : 1.0f;
    float fA = (vdir.x * fwd.x + vdir.y * fwd.y) * reach + against * (push.x * fwd.x + push.y * fwd.y);
    float lat = side(i) * (halfW + 0.25f * sideways) + (vdir.x * left.x + vdir.y * left.y) * reach +
                against * (push.x * left.x + push.y * left.y);
    const float minSep = 0.35f * halfW;
    if (side(i) * lat < minSep) lat = side(i) * minSep;
    const float fromHip = std::hypot(fA, lat - side(i) * kHipX), most = landsWithin(i, tRem);
    if (fromHip > most) {
      fA *= most / fromHip;
      lat = side(i) * kHipX + (lat - side(i) * kHipX) * most / fromHip;
    }
    return add(then, add(scl(fwd, fA * hs), scl(left, lat * hs)));
  };
  // the hips: over the ground `t` seconds from now, and their height (figure
  // metres) as the pelvis was last
  auto hipOf = [&](int i, float t) { return add(add(b.pos, scl(b.vel, t)), scl(left, side(i) * kHipX * hs)); };
  auto hipHigh = [&](int i) { return kHipY - side(i) * tilt + s.pelvis; };

  // Events: a swinging foot lands when its phase wraps; a planted foot lifts
  // at the end of its time on the ground, or earlier when the body has gone
  // so far that the leg cannot reach it any more.
  for (int i = 0; i < 2; ++i) {
    Foot& f = s.feet[static_cast<size_t>(i)];
    float off = i == 0 ? 0.0f : 0.5f;
    bool wrapped = std::floor(s.phase + off) > std::floor(prevPhase + off);
    float psi = psiOf(i);
    if (!f.planted && wrapped) {
      // on the spot it was coming down onto (or, if none was chosen, where it
      // would have landed: between the frames, psi / rate seconds ago)
      f.planted = true;
      f.at = f.landSet ? f.landAt : landing(i, -psi / rate);
      f.yaw = neutralYaw(i);
      continue;
    }
    if (f.planted && !wrapped) {
      // (while a foot out of a kick keeps the stride waiting the body goes on)
      const bool waits = s.feet[static_cast<size_t>(1 - i)].needs > 0.0f;
      bool over = false;
      if (psi > 0.5f * d || waits) {
        // (over his toes, the heel as far up as it gets by now)
        const Vector2 hip = hipOf(i, 0.0f), gone{f.at.x - b.pos.x, f.at.y - b.pos.y};
        const float up = std::min(heelMost, f.pitchNow + kRollMost * dt) * (1.0f - back);
        const Vector3 now = rollAnkle(f.at, f.yaw, std::max(up, stancePitch(std::min(1.0f, psi / d), run, back, along)), hs);
        const float low = std::min(0.0f, standY - lerpf(kDropsWalk, kDropsBack, back) - s.pelvis);
        const float reach = std::hypot(dist(hip, {now.x, now.z}) / hs, hipHigh(i) + low - now.y / hs);
        over = gone.x * vdir.x + gone.y * vdir.y < 0.0f && reach > kLegReach * lerpf(1.01f, 1.0f, run);
      }

      if (psi >= d || over) {
        // (it left between the two frames: at the end of its time on the
        // ground, or, out of the reach of the leg, where it last was. Going
        // off at once, or changing pace, that time ends early: the foot comes
        // off the ground as it stands there, the heel as far up as it gets)
        f.planted = false;
        f.landFixed = f.landSet = false;
        f.swings = -1.0f;
        f.rests = started;
        const float ago = std::min(psi >= d ? psi - d : psi, rate * dt) / rate;
        if (psi >= d && !started) {
          const float roll = kRollMost * dt;
          f.pitchNow = std::clamp(std::max(stancePitch(1.0f, run, back, along), std::min(heelMost, f.pitchNow)), f.pitchNow - roll, f.pitchNow + roll);
          f.ankleNow = rollAnkle(f.at, f.yaw, f.pitchNow, hs);
        }
        const Vector2 hip = hipOf(i, -std::min(ago, dt));
        f.liftHip = {hip.x, hipHigh(i) * hs, hip.y};
        f.through = 0.0f;
        f.air = ago - dt;
        f.liftAnkle = f.ankleNow;
        f.liftYaw = f.yaw;
        f.liftPitch = f.pitchNow;
      }
    }
  }

  // How long until a foot in the air comes down (while the stride waits for
  // the other one it goes on more slowly, after that at its own pace), and how
  // much of its way it has done.
  std::array<float, 2> downIn{};
  for (int i = 0; i < 2; ++i) {
    Foot& f = s.feet[static_cast<size_t>(i)];
    if (f.planted) continue;
    const Foot& o = s.feet[static_cast<size_t>(1 - i)];
    float& t = downIn[static_cast<size_t>(i)];
    const float left = 1.0f - psiOf(i), waits = !o.planted && o.needs > 0.0f && f.needs <= 0.0f ? std::min(left, 1.0f - psiOf(1 - i)) : 0.0f;
    t = waits / rate + (left - waits) / (waits > 0.0f ? pace : rate);
    f.air += dt;
    const float gone = std::min(dt, f.air);
    f.through += (1.0f - f.through) * gone / std::max(1e-5f, gone + t);
  }

  // A foot in the air goes round with the body as he turns (more and more of
  // it: it stood still as it left the ground): the way it has gone since then
  // turns with him.
  if (const float turned = wrap(heading - (s.lastFacing - s.hips)); turned != 0.0f) {
    for (int i = 0; i < 2; ++i) {
      Foot& f = s.feet[static_cast<size_t>(i)];
      if (f.planted) continue;
      const float round = turned * smooth01(f.through / 0.45f);
      const float c = std::cos(round), sn = std::sin(round);
      for (Vector3* p : {&f.liftAnkle, &f.liftHip}) {
        const float x = p->x - s.lastPos.x, z = p->z - s.lastPos.y;
        p->x = s.lastPos.x + x * c - z * sn, p->z = s.lastPos.y + x * sn + z * c;
      }
      f.liftYaw += round;
    }
  }

  // Where the feet are this frame.
  float bound = 1.0f;  // highest the pelvis may be for the planted legs
  auto reachTop = [&](int i, Vector3 ankle, float t) {
    float dxz = dist(hipOf(i, t), {ankle.x, ankle.z}) / hs;
    float v2 = legReach * legReach - dxz * dxz;
    return v2 <= 0.0f ? -0.3f : ankle.y / hs + std::sqrt(v2) - (hipHigh(i) - s.pelvis);
  };
  for (int i = 0; i < 2; ++i) {
    Foot& f = s.feet[static_cast<size_t>(i)];
    auto k = static_cast<size_t>(i);
    float psi = psiOf(i);
    if (f.planted) {
      // a body turning far away from a planted foot turns it with it (a pivot)
      const float rel = wrap(f.yaw - heading), most = kPivots + f.yawOff;
      if (std::fabs(rel) > most) f.yaw = heading + std::copysign(most, rel);
      f.yawOff *= 1.0f - approach(14.0f, dt);
      float u = std::clamp(psi / d, 0.0f, 1.0f);
      f.pitchOff *= 1.0f - approach(14.0f, dt);
      out.stance[k] = u;
      out.swing[k] = 1.0f;
      out.hold[k] = 1.0f;
      out.clear[k] = -1.0f;
      // (how it stands there goes with the height of the pelvis: below)
    } else {
      // (one he stood on is taken off the grass from rest)
      const float done = std::clamp(f.through, 0.0f, 1.0f), sigma = f.rests ? done * done * (2.0f - done) : done, tRem = downIn[k];
      out.swing[k] = sigma;
      const float swingT = std::max(0.05f, f.air + tRem);
      float landYaw = neutralYaw(i);
      // the spot it lands on follows the body until the foot is about to
      // come down, then stays
      if (!f.landFixed) {
        // (a change of pace or of heading moves it; the foot on its way there
        // goes over to the new spot, it does not jump to it)
        const Vector2 spot = landing(i, tRem);
        const float k = f.landSet ? approach(22.0f, dt) : 1.0f;
        f.landAt = add(f.landAt, scl({spot.x - f.landAt.x, spot.y - f.landAt.y}, k));
        f.landSet = true;
      }
      if (sigma >= 0.88f) f.landFixed = true;
      Vector3 land = rollAnkle(f.landAt, landYaw, landPitch, hs);
      if (const Vector2 hip = hipOf(i, tRem); dist(hip, {land.x, land.z}) > landsWithin(i, tRem) * hs) {
        // (he turned or slowed down meanwhile: not where he can no longer reach)
        const float k = 1.0f - landsWithin(i, tRem) * hs / dist(hip, {land.x, land.z});
        f.landAt = add(f.landAt, scl({hip.x - land.x, hip.y - land.z}, k));
        land = rollAnkle(f.landAt, landYaw, landPitch, hs);
      }
      out.landsIn[k] = tRem;
      out.lands[k] = land;
      out.landYaw[k] = landYaw;
      out.landPitch[k] = landPitch;
      // Across the ground a cubic from where it left to where it lands: it
      // leaves going a little forward and lands without moving, so it
      // neither scrapes nor skids. Up and down: quickly off the ground,
      // then down onto the spot with a little speed left (it does not hover).
      float sh = std::min(1.0f, sigma / kOverSpot);
      float s2 = sh * sh, s3 = s2 * sh;
      float h01 = 3.0f * s2 - 2.0f * s3, h10 = s3 - 2.0f * s2 + sh;
      float m0 = lerpf(kLiftSpeedWalk, kLiftSpeedRun, run) * v * swingT * kOverSpot * h10;
      float peak = lerpf(0.45f, 0.32f, run);
      float fall = (sigma - peak) / (1.0f - peak);
      float bump = sigma < peak ? std::sin(0.5f * kPi * sigma / peak) : 1.0f - 2.0f * fall * fall + fall * fall * fall;
      Vector3 a{f.liftAnkle.x + (land.x - f.liftAnkle.x) * h01 + vdir.x * m0, f.liftAnkle.y + (land.y - f.liftAnkle.y) * h01,
                f.liftAnkle.z + (land.z - f.liftAnkle.z) * h01 + vdir.y * m0};
      a.y += swingHeight(vf) * hs * bump;
      // Running, the leg swings from the hip (kSwing): from how it left the
      // ground to how it comes down on it, the foot where it did and where it
      // does, and going the way the ground does as it lands. (Across the
      // ground alone it got ahead of what the leg reaches, went up along it
      // and came down again; under the body the knee went up over the hip.)
      const Vector3 from{(f.liftAnkle.x - f.liftHip.x) / hs, (f.liftAnkle.y - f.liftHip.y) / hs, (f.liftAnkle.z - f.liftHip.z) / hs};
      const float behind = -(from.x * vdir.x + from.z * vdir.y);  // (not out of a kick, the foot ahead of him)
      const float asRun = run * (1.0f - back) * (1.0f - shuffle) * smooth01((behind - 0.05f) / 0.2f);
      // (turning meanwhile, a run becomes a side-step: the foot goes over from
      // one way of getting there to the other)
      f.swings = f.swings < 0.0f ? asRun : f.swings + (asRun - f.swings) * approach(9.0f, dt);
      const float swings = f.swings;
      if (swings > 0.0f) {
        const Vector2 hipNow = hipOf(i, 0.0f), then = add(bodyIn(tRem), scl(left, side(i) * kHipX * hs));
        const float hipY = hipHigh(i) * hs;
        const Vector3 to{(land.x - then.x) / hs, (land.y - hipY) / hs, (land.z - then.y) / hs};
        const SwingAt here = swingLeg(sigma, fast), first = swingLeg(0.0f, fast), end = swingLeg(1.0f, fast);
        // what is off the typical swing at its two ends: the place and the way it goes
        const float over = vf * swingT;  // the ground gone meanwhile
        const float s01 = smooth01(sigma), u0 = std::min(1.0f, sigma / 0.35f), u1 = std::min(1.0f, (1.0f - sigma) / 0.3f);
        const float g0 = 0.35f * (u0 * (1.0f - u0) * (1.0f - u0)), g1 = -0.3f * (u1 * (1.0f - u1) * (1.0f - u1));
        const Vector2 off0{(kLeavesAhead - 1.0f) * over - first.going.x, kLeavesUp * over - first.going.y};
        const Vector2 off1{(kLandsAhead - 1.0f) * over - end.going.x, -(kComesDown + kComesDownFast * vf) * swingT - end.going.y};
        const float ahead01 = lerpf(-behind, to.x * vdir.x + to.z * vdir.y, s01) + here.at.x - (1.0f - s01) * first.at.x - s01 * end.at.x +
                              g0 * off0.x + g1 * off1.x;
        const float up01 = lerpf(from.y, to.y, s01) + here.at.y - (1.0f - s01) * first.at.y - s01 * end.at.y + g0 * off0.y + g1 * off1.y;
        // to the side the leg swings as it hangs, aslant when he leans into a
        // turn: the higher the foot, the nearer under the hip
        auto aslant = [&](Vector3 p) { return (p.z * vdir.x - p.x * vdir.y) / std::max(0.3f, -p.y); };
        const float side01 = lerpf(aslant(from), aslant(to), s01) * std::max(0.0f, -up01);
        const Vector3 legs{hipNow.x + hs * (vdir.x * ahead01 - vdir.y * side01), hipY + hs * up01,
                           hipNow.y + hs * (vdir.y * ahead01 + vdir.x * side01)};
        a = {lerpf(a.x, legs.x, swings), lerpf(a.y, legs.y, swings), lerpf(a.z, legs.z, swings)};
      }
      f.ankleNow = a;
      float e = smooth01(sigma / 0.88f);
      f.pitchNow = lerpf(f.liftPitch, landPitch, e);
      if (f.rests) f.pitchNow += kHangs * std::sin(kPi * smooth01(sigma / 0.8f));  // (the heel first)
      f.yaw = f.liftYaw + wrap(landYaw - f.liftYaw) * e;
      // walking the foot stays about level all through the swing; running
      // the heel comes up behind and the foot hangs from the shin
      out.hold[k] = 1.0f - run * (1.0f - std::max(1.0f - smooth01(sigma / 0.2f), smooth01((sigma - 0.65f) / 0.25f)));
      out.stands[k] = 1.0f - run * (1.0f - std::max(1.0f - smooth01(sigma / 0.5f), smooth01((sigma - 0.5f) / 0.45f)));
      // the toes clear the ground on the way (a couple of centimetres, as a
      // real swing does), the heel and toes touch only at the two ends
      out.clear[k] = kClearance * std::sin(kPi * sigma);
      // the leg reaching for the ground at the end of the swing
      if (sigma > 0.4f) bound = std::min(bound, reachTop(i, land, tRem) + stillAbove(tRem) / hs);
    }
    out.ankle[k] = f.ankleNow;
    out.yaw[k] = f.yaw;
    out.pitch[k] = f.pitchNow;
    out.planted[k] = f.planted;
  }

  // Pelvis height. Walking: as high as the planted legs reach with the knee
  // almost straight (up over the foot, down between two steps). Running: it
  // sinks over the leg that takes the weight, lowest halfway through each
  // contact, and in the flight goes up and down as anything thrown does.
  float runBase = -0.029f - 0.0065f * vf - opt.crouch;
  const float inAir = std::max(0.0f, 0.5f - d) / pace, onGround = d / pace;  // s, of a step
  float runY = runBase;
  int down = -1;
  for (int i = 0; i < 2; ++i)
    if (s.feet[static_cast<size_t>(i)].planted) down = i;
  if (down >= 0) {
    // (he comes down at the speed of the flight and the leg takes it up)
    runY -= opt.sink * 0.5f * kGravity * inAir * onGround / kPi * std::sin(kPi * out.stance[static_cast<size_t>(down)]);
  } else if (d < 0.5f) {
    float next = std::max(psiOf(0), psiOf(1));
    float flight = std::clamp(1.0f - (1.0f - next) / (0.5f - d), 0.0f, 1.0f);
    runY += std::min(0.04f, kGravity * inAir * inAir / 8.0f) * 4.0f * flight * (1.0f - flight);
  }
  // A foot the body has left behind is pushed off over its toes: beyond the
  // little the pelvis comes down in any stride, the heel comes up as far as
  // the leg needs to reach the ground from there. (The pelvis coming down for
  // the whole of it fell by a hand in a frame when he set off; and with the
  // heel following the pelvis and the pelvis the heel, the two went up and
  // down in turns from one frame to the next.)
  const float drops = std::min(standY, lerpf(standY, runY, run)) - lerpf(kDropsWalk, kDropsRun, run);
  const float least = std::max(drops, s.pelvis - kFalls * dt / hs);
  for (int i = 0; i < 2; ++i) {
    Foot& f = s.feet[static_cast<size_t>(i)];
    if (!f.planted) continue;
    const float rolls = stancePitch(out.stance[static_cast<size_t>(i)], run, back, along) + f.pitchOff;
    const float behind = -((f.at.x - b.pos.x) * vdir.x + (f.at.y - b.pos.y) * vdir.y) / hs;
    float needs = rolls;
    if (behind > 0.0f && back < 1.0f) {
      auto reaches = [&](float pitch) { return reachTop(i, rollAnkle(f.at, f.yaw, pitch, hs), 0.0f) >= least; };
      if (!reaches(rolls)) {
        float under = rolls, over = std::max(rolls, heelMost);
        for (int half = 0; half < 9; ++half) {
          const float mid = 0.5f * (under + over);
          (reaches(mid) ? over : under) = mid;
        }
        needs = lerpf(over, rolls, back);
      }
    }
    f.pitchNow = std::clamp(needs, f.pitchNow - kRollMost * dt, f.pitchNow + kRollMost * dt);
    bound = std::min(bound, reachTop(i, rollAnkle(f.at, f.yaw, f.pitchNow, hs), 0.0f));
  }
  // (a leg that cannot reach does not fold the body: the foot stays short)
  bound = std::max(bound, standY - 0.22f);
  float y = std::min(lerpf(std::min(standY, bound), runY, run), bound);
  // (down as far as a leg asks for; up again from however fast it was coming
  // down, no quicker than his legs lift him)
  const float was = s.pelvis;
  if (y < was) {
    s.pelvis = y;
  } else {
    const float lifts = std::max(s.rising, -kFalls) + lerpf(kLiftsWalk, kLiftsRun, run) * dt;
    s.pelvis = std::min(was + (y - was) * approach(lerpf(14.0f, 40.0f, run), dt), was + lifts * dt);
  }
  if (dt > 1e-5f) s.rising = (s.pelvis - was) / dt;
  for (int i = 0; i < 2; ++i) {
    Foot& f = s.feet[static_cast<size_t>(i)];
    if (!f.planted) continue;
    // (and as far as the shin leans over the foot, the hip being where it is)
    const Vector2 hip = hipOf(i, 0.0f);
    f.pitchNow = heelUp({hip.x, hipHigh(i) * hs, hip.y}, f.at, f.yaw, f.pitchNow, hs);
    f.ankleNow = rollAnkle(f.at, f.yaw, f.pitchNow, hs);
    out.ankle[static_cast<size_t>(i)] = f.ankleNow;
    out.pitch[static_cast<size_t>(i)] = f.pitchNow;
  }

  // A swinging foot the leg could not reach from where the hip is now (far
  // behind just after it left the ground, far ahead before it lands) goes
  // up onto the reach of the leg, knee a little bent, as a real stride does.
  const float reachW = kLegReach * hs;
  for (int i = 0; i < 2; ++i) {
    Foot& f = s.feet[static_cast<size_t>(i)];
    if (f.planted) continue;
    Vector2 hip = hipOf(i, 0.0f);
    Vector2 rel{f.ankleNow.x - hip.x, f.ankleNow.z - hip.y};
    float dxz = std::hypot(rel.x, rel.y);
    const float maxXZ = 0.97f * reachW;
    if (dxz > maxXZ) {
      rel = scl(rel, maxXZ / dxz);
      dxz = maxXZ;
      f.ankleNow.x = hip.x + rel.x;
      f.ankleNow.z = hip.y + rel.y;
    }
    float lowest = hipHigh(i) * hs - std::sqrt(reachW * reachW - dxz * dxz);
    f.ankleNow.y = std::max(f.ankleNow.y, lowest);
    out.ankle[static_cast<size_t>(i)] = f.ankleNow;
  }

  s.lastPos = b.pos;
  s.lastFacing = b.facing;
  s.hips = opt.hips;
  out.pelvis = s.pelvis;
  out.run = run;
  out.speed = vf;
  out.stepping = true;
  return out;
}

void resume(State& s, const match::Body& b, float scale, const Handed& feet) {
  const float hs = std::max(0.5f, scale);
  const float v = std::hypot(b.vel.x, b.vel.y);
  const float vf = v / hs;
  const float d = duty(vf);
  const int planted = feet.planted, other = 1 - planted;
  const Vector2 at = feet.at;
  // how far through its time on the ground the planted foot is, from how far
  // the body has gone past it (a foot lands `ahead` of the body and is left
  // behind as the body goes on)
  float psiP = 0.45f * d;
  const float rate = std::max(0.85f, vf / (2.0f * stepLength(vf)));
  if (vf > 0.3f) {
    float stanceLen = 2.0f * (vf / (2.0f * rate)) * d;
    float ahead = landsAhead(runAmount(vf)) * stanceLen;
    float past = ((b.pos.x - at.x) * b.vel.x + (b.pos.y - at.y) * b.vel.y) / v / hs;
    psiP = d * std::clamp((past + ahead) / std::max(0.05f, stanceLen), 0.05f, 0.95f);
  }
  // (the other one is in the air, half a stride on: it needs the time to get
  // to where it comes down)
  psiP = std::max(0.0f, std::min(psiP, 0.5f - feet.needs * rate));
  s.phase = std::floor(s.phase) + (planted == 0 ? psiP : psiP + 0.5f);
  s.init = true;
  s.stepping = true;
  const float heading = b.facing - s.hips;
  const Vector2 fwd{std::cos(heading), std::sin(heading)};
  s.way = v > 0.05f ? Vector2{b.vel.x / v, b.vel.y / v} : fwd;
  rollTowards(s, fwd, 1.0f);
  Foot& p = s.feet[static_cast<size_t>(planted)];
  p = Foot{};
  p.planted = true;
  p.at = at;
  p.yaw = feet.yaw;
  p.pitchNow = feet.pitch;
  p.pitchOff = feet.pitch - stancePitch(std::min(1.0f, psiP / d), runAmount(vf), s.back, s.along);
  p.yawOff = std::max(0.0f, std::fabs(wrap(feet.yaw - heading)) - kPivots);
  p.ankleNow = rollAnkle(at, feet.yaw, feet.pitch, hs);
  Foot& o = s.feet[static_cast<size_t>(other)];
  o = Foot{};
  o.planted = false;
  o.needs = feet.needs;
  o.liftAnkle = feet.ankle;
  const float out = (other == 0 ? 1.0f : -1.0f) * kHipX * hs;
  o.liftHip = {b.pos.x + std::sin(heading) * out, (kHipY + s.pelvis) * hs, b.pos.y - std::cos(heading) * out};
  o.ankleNow = feet.ankle;
  o.liftYaw = feet.ankleYaw;
  o.yaw = feet.ankleYaw;
  s.lastPos = b.pos;
  s.lastFacing = b.facing;
}

Stance stance(Vector2 pos, float facing, float scale) {
  const float hs = std::max(0.5f, scale);
  const Vector2 left{std::sin(facing), -std::cos(facing)};
  Stance out;
  for (int i = 0; i < 2; ++i) {
    float side = i == 0 ? 1.0f : -1.0f;  // left foot on +left
    out.at[static_cast<size_t>(i)] = add(pos, scl(left, side * kStandHalfW * hs));
    out.yaw[static_cast<size_t>(i)] = facing - side * kToeOut;
  }
  return out;
}

void stand(State& s, const match::Body& b, float scale, const Stance& feet) {
  const float hs = std::max(0.5f, scale);
  s.init = true;
  s.stepping = false;
  for (size_t i = 0; i < 2; ++i) {
    Foot& f = s.feet[i];
    f = Foot{};
    f.planted = true;
    f.at = feet.at[i];
    f.yaw = feet.yaw[i];
    f.ankleNow = rollAnkle(f.at, f.yaw, 0.0f, hs);
  }
  s.lastPos = b.pos;
  s.lastFacing = b.facing;
}

}  // namespace rsf::render::gait
