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
// `x`, no less than `least`: over the last `soft` before it and the first one
// after it, it goes from the one to the other without a corner.
float atLeast(float x, float least, float soft) {
  const float over = x - least;
  return over >= soft ? x : over <= -soft ? least : least + (over + soft) * (over + soft) / (4.0f * soft);
}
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
// (7 degrees of bend walking and at most; 14 as a foot of a run comes down
// or pushes off: what the captured men have, see hipWave; going backwards he
// is lower, the knees never less than some 23 degrees bent)
constexpr float kLegReach = 0.8535f;
constexpr float kRunReach = 0.848f, kBackReach = 0.838f;
constexpr float kToeOut = 0.07f;
// rad/s: the foot rolls over its toes no quicker (running; and sprinting)
constexpr float kRollMost = 14.8f, kRollFast = 20.0f;
constexpr float kRollBack = 2.4f;   // ... and the heel of a foot he has left behind goes down again no quicker
constexpr float kHeelMost = 1.15f;  // rad: and no further, pushing off (sideways less: off the inside of the foot)
// For a leg left behind the pelvis comes down by so much (figure metres;
// walking .. running), and no quicker than this (m/s): beyond it the heel
// comes up as far as the leg needs.
constexpr float kDropsWalk = 0.015f, kDropsRun = 0.0f, kFalls = 0.9f;
constexpr float kLiftsWalk = 18.0f, kLiftsRun = 60.0f;  // m/s^2
constexpr float kDropsBack = 0.05f;  // (going backwards the foot left ahead of him is flat, then on its heel)
constexpr float kBackStep = 0.72f;   // how long a step backwards is, of one onwards
constexpr float kBackLands = 0.6f;   // ... and how much of the way over a foot he goes before he is over it
constexpr float kPivots = 0.65f;    // a foot on the ground turned further than this from the way of the body goes round with it
// standing, a foot this far out of its place (figure metres; a radian of its
// heading counts as so much) takes a short step to it
constexpr float kOutOfPlace = 0.025f, kYawAsFar = 0.08f;
constexpr float kStandHalfW = 0.105f;  // feet apart standing (half the width, from the centre line)
constexpr float kRunHalfW = 0.05f;     // ... and running: each foot comes down nearly under the middle of the body
// a foot leaves the ground going forward at this share of the body's speed
// (walking .. running; it rises steeply, so the toes do not scrape), is over
// its spot a moment before it lands and comes straight down onto it
constexpr float kLiftSpeedWalk = 0.2f, kLiftSpeedRun = 0.35f;
constexpr float kOverSpot = 0.94f;
constexpr float kClearance = 0.012f;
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
// A foot in the air has a weight (Follows): how hard the leg throws it about
// at most (m/s^2: standing, and more for each m/s of his pace; a sprinter's
// takes some 370), how quickly it is back on its way once something took it
// off it (1/s), and how quickly it tips (rad/s).
constexpr float kThrows = 200.0f, kThrowsMore = 24.0f, kBackOnWay = 16.0f, kTips = 22.0f;

// Pitch of a planted foot through its time on the ground (u 0..1; rad, + the
// heel up): walking it lands on the heel, rolls flat and peels off the front
// of the foot at the end; running it lands almost flat and the heel comes up
// earlier, as soon as the body is past it, quickest just before the toes
// leave the ground (the captured men of hipWave, every tenth of it).
float stancePitch(float u, float run) {
  constexpr size_t n = 11;
  constexpr float kWalk[n] = {-0.28f, -0.08f, 0.0f, 0.0f, 0.01f, 0.04f, 0.09f, 0.17f, 0.34f, 0.68f, 1.08f};
  constexpr float kRun[n] = {-0.09f, 0.0f, 0.0f, 0.01f, 0.05f, 0.13f, 0.28f, 0.49f, 0.73f, 0.96f, 1.13f};
  const float x = std::clamp(u, 0.0f, 1.0f) * static_cast<float>(n - 1);
  const size_t k = std::min(static_cast<size_t>(x), n - 2);
  const float t = x - static_cast<float>(k);
  auto at = [&](size_t i) { return lerpf(kWalk[i], kRun[i], run); };
  // (as steep at each of them as from the one before to the one after)
  const float p = at(k), q = at(k + 1), m = 0.5f * (q - at(k > 0 ? k - 1 : 0)) * (k > 0 ? 1.0f : 2.0f), o = 0.5f * (at(std::min(k + 2, n - 1)) - p) * (k + 2 < n ? 1.0f : 2.0f);
  const float t2 = t * t, t3 = t2 * t;
  return (2 * t3 - 3 * t2 + 1) * p + (t3 - 2 * t2 + t) * m + (3 * t2 - 2 * t3) * q + (t3 - t2) * o;
}
// Going backwards the roll is the other way round: the foot comes down on
// the toes and leaves from the heel (`back` 0 forwards .. 1 backwards).
// Going sideways there is no roll from heel to toes: the foot pushes off
// flat (`along` 1 along the length of the foot .. 0 across it).
float stancePitch(float u, float run, float back, float along) {
  return lerpf(stancePitch(u, run), lerpf(0.75f, 0.58f, run) * stancePitch(1.0f - u, run), back) * along;
}
// The leg through its swing, seen from the side (u 0..1): the thigh from
// straight down (degrees, + ahead), the bend of the knee and the foot from
// level (rad, + toes down). Walking (1.4 m/s) and jogging (3.3 m/s) as
// captured (the men of hipWave); sprinting as gait studies have it, which is
// where the captured ones go to with the speed. The heel comes up behind, the
// knee is folded most as it passes under the body, the thigh highest with the
// shin hanging from it, then the leg opens and comes back down onto the
// ground, the toes held up.
struct SwingLeg {
  float u, walkThigh, walkKnee, walkFoot, jogThigh, jogKnee, jogFoot, fastThigh, fastKnee, fastFoot;
};
constexpr SwingLeg kSwing[] = {{0.00f, -1, 46, 1.12f, -25, 14, 1.15f, -28, 36, 1.20f},  {0.12f, 8, 58, 1.13f, -21, 37, 1.30f, -27, 64, 1.40f},
                               {0.26f, 17, 59, 0.90f, -10, 69, 1.22f, -9, 102, 1.35f},   {0.40f, 23, 52, 0.58f, 9, 92, 1.24f, 20, 122, 1.28f},
                               {0.55f, 27, 36, 0.19f, 27, 85, 1.12f, 47, 111, 1.10f},    {0.70f, 26, 14, -0.21f, 30, 52, 0.47f, 63, 82, 0.55f},
                               {0.82f, 25, 3, -0.42f, 26, 22, -0.05f, 60, 52, 0.10f},    {0.92f, 25, 2, -0.42f, 23, 11, -0.21f, 45, 31, -0.10f},
                               {1.00f, 25, 6, -0.28f, 22, 14, -0.09f, 32, 22, -0.05f}};
constexpr float kThigh = 0.42f, kShin = 0.435f;
constexpr float kAnkleBends = 0.66f;  // rad: the shin this far over a flat foot
// The ankle from the hip {ahead, up} (figure metres) at `u`, how it goes
// there (per unit of u), the pitch of the foot and the angle its ankle has for
// it (rad, + toes down); `run` 0 walking .. 1 running, `fast` 0 jogging .. 1
// sprinting.
struct SwingAt {
  Vector2 at, going;
  float pitch, bends;
};
SwingAt swingLeg(float u, float run, float fast) {
  constexpr size_t n = sizeof kSwing / sizeof kSwing[0];
  auto between = [&](float walk, float jog, float sprint) { return lerpf(walk, lerpf(jog, sprint, fast), run); };
  auto key = [&](size_t k) {
    const SwingLeg& at = kSwing[k];
    const float t = between(at.walkThigh, at.jogThigh, at.fastThigh) * DEG2RAD, s = t - between(at.walkKnee, at.jogKnee, at.fastKnee) * DEG2RAD;
    const float foot = between(at.walkFoot, at.jogFoot, at.fastFoot);
    return Vector4{kThigh * std::sin(t) + kShin * std::sin(s), -kThigh * std::cos(t) - kShin * std::cos(s), foot, foot + s};
  };
  auto slope = [&](size_t k) {
    const size_t a = k > 0 ? k - 1 : 0, b = std::min(k + 1, n - 1);
    return Vector4Scale(Vector4Subtract(key(b), key(a)), 1.0f / (kSwing[b].u - kSwing[a].u));
  };
  size_t k = 0;
  while (k + 2 < n && u > kSwing[k + 1].u) ++k;
  const float h = kSwing[k + 1].u - kSwing[k].u, t = std::clamp((u - kSwing[k].u) / h, 0.0f, 1.0f), t2 = t * t, t3 = t2 * t;
  const Vector4 p = key(k), q = key(k + 1), m = slope(k), o = slope(k + 1);
  const float a = 2 * t3 - 3 * t2 + 1, b = (t3 - 2 * t2 + t) * h, c = 3 * t2 - 2 * t3, d = (t3 - t2) * h;
  const float da = (6 * t2 - 6 * t) / h, db = 3 * t2 - 4 * t + 1, dd = 3 * t2 - 2 * t;
  return {{a * p.x + b * m.x + c * q.x + d * o.x, a * p.y + b * m.y + c * q.y + d * o.y},
          {da * p.x + db * m.x - da * q.x + dd * o.x, da * p.y + db * m.y - da * q.y + dd * o.y},
          a * p.z + b * m.z + c * q.z + d * o.z,
          a * p.w + b * m.w + c * q.w + d * o.w};
}
// How the foot of a run leaves the ground (shares of the body's speed: ahead
// and up) and comes down on it (m/s).
constexpr float kLeavesAhead = 0.55f, kLeavesUp = 0.42f, kLandsAhead = 0.15f, kComesDown = 0.6f, kComesDownFast = 0.12f;
// How far ahead of the hips the foot comes down, as a share of the way they
// go while it is on the ground (walking too it stays behind for longer than
// it is ahead: he rolls over it onto his toes).
float landsAhead(float run) { return lerpf(0.35f, 0.23f, run); }
// The hips through a step (`u` 0 a foot lands .. 1 the other one does):
// up and down about their middle, as captured from 24 men walking at 3 and 5
// km/h and running at 8 to 17 km/h (assets/models/motion-CC-BY.txt): next to
// a plain wave. Walking they are highest over the foot; running they sink
// for the first third of the time on the ground, go up all the way to the
// push off the toes and are highest early in the flight. (Beyond those speeds
// it gets smaller, as in sprints.) Walking, as much as they come down for the
// leg to reach the foot put down ahead: `down`. Walking backwards is walking
// the other way round (`back`; `d` the share of a stride a foot is on the
// ground). Figure metres.
struct HipWave {
  float half = 0.0f, top = 0.0f;
  float at(float u) const { return half * std::cos(2.0f * kPi * (u - top)); }
};
HipWave hipWave(float v, float run, float down, float back, float d) {
  static const float walkTop[][2] = {{0.6f, 0.64f}, {0.83f, 0.617f}, {1.39f, 0.562f}, {2.0f, 0.52f}};
  static const float runHalf[][2] = {{2.0f, 0.040f}, {3.4f, 0.040f}, {4.4f, 0.037f}, {6.5f, 0.030f}, {8.0f, 0.026f}, {10.0f, 0.022f}};
  static const float runTop[][2] = {{2.4f, 0.803f}, {3.34f, 0.778f}, {4.4f, 0.741f}, {6.0f, 0.715f}};
  const float walks = table(walkTop, v);
  return {lerpf(std::max(0.002f, 0.5f * down), table(runHalf, v), run), lerpf(lerpf(walks, frac(2.0f * d - 1.0f - walks), back), table(runTop, v), run)};
}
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

// The first frame of somebody, or his body was put somewhere else (positions
// for a restart): he starts afresh, standing there.
bool putThere(const State& s, const match::Body& b, float dt) {
  return !s.init || dist(b.pos, s.lastPos) > std::max(1.0f, 3.0f * std::hypot(b.vel.x, b.vel.y) * dt + 0.5f);
}

// Where something that has a weight is this picture, told to go `way`: its
// speed changes by no more than `most` (m/s^2), and what that leaves out goes
// at `rate` (1/s, critically damped; `upright`: that of the height).
Vector3 follow(Follows& s, Vector3 way, float dt, float most, float rate, float upright) {
  if (dt <= 1e-5f) return {way.x + s.off.x, way.y + s.off.y, way.z + s.off.z};
  const Vector3 goes{(way.x - s.way.x) / dt, (way.y - s.way.y) / dt, (way.z - s.way.z) / dt};
  if (s.seen >= 2) {
    const Vector3 more{goes.x - s.goes.x, goes.y - s.goes.y, goes.z - s.goes.z};
    const float far = std::sqrt(more.x * more.x + more.y * more.y + more.z * more.z), can = most * dt;
    // (a jump of the way is no speed of it: less of that is taken on)
    const float takes = far <= can ? 1.0f : can / far * (far > 3.0f * can ? 0.5f : 1.0f);
    s.goes = {s.goes.x + more.x * takes, s.goes.y + more.y * takes, s.goes.z + more.z * takes};
    s.off = {s.off.x + (s.goes.x - goes.x) * dt, s.off.y + (s.goes.y - goes.y) * dt, s.off.z + (s.goes.z - goes.z) * dt};
  } else {
    s.goes = goes, ++s.seen;
  }
  s.way = way;
  auto back = [dt](float& at, float& v, float w) {
    const float push = (v + w * at) * dt, left = std::exp(-w * dt);
    v = (v - w * push) * left, at = (at + push) * left;
  };
  back(s.off.x, s.offGoes.x, rate), back(s.off.z, s.offGoes.z, rate), back(s.off.y, s.offGoes.y, upright);
  return {way.x + s.off.x, way.y + s.off.y, way.z + s.off.z};
}

}  // namespace

float shapeNext(const State& s, const match::Body& b, float scale, float dt) {
  const float speed = std::hypot(b.vel.x, b.vel.y) / std::max(0.5f, scale);
  if (putThere(s, b, dt)) return speed;
  // (from a walk to a run, and back, it takes him a moment longer)
  const float over = 1.0f + 3.0f * std::max(0.0f, 1.0f - std::fabs(s.shape - 2.3f) / 0.7f);
  const float most = 28.0f / over * dt;
  return std::clamp(speed, s.shape - most, s.shape + most);
}

Vector2 wayNext(const State& s, const match::Body& b, float dt) {
  const float v = std::hypot(b.vel.x, b.vel.y);
  const bool there = putThere(s, b, dt);
  if (v <= 0.05f) return there ? Vector2{std::cos(b.facing), std::sin(b.facing)} : s.way;
  const Vector2 to{b.vel.x / v, b.vel.y / v};
  if (there || !s.stepping) return to;
  // (the less he still moves, the less a change of it says: he sways as he
  // comes to a stop, his step goes on as it was)
  const float turns = std::atan2(s.way.x * to.y - s.way.y * to.x, s.way.x * to.x + s.way.y * to.y), most = (3.0f + 45.0f * v * v) * dt;
  if (std::fabs(turns) <= most) return to;
  const float a = std::copysign(most, turns), c = std::cos(a), sn = std::sin(a);
  return {s.way.x * c - s.way.y * sn, s.way.x * sn + s.way.y * c};
}

float stepLength(float v) {
  static const float k[][2] = {{0.0f, 0.30f}, {0.5f, 0.42f}, {1.0f, 0.58f}, {1.4f, 0.70f}, {2.0f, 0.84f}, {2.5f, 0.98f},
                               {3.5f, 1.20f}, {5.0f, 1.52f}, {6.5f, 1.78f}, {8.0f, 1.98f}, {10.0f, 2.20f}};
  return table(k, v);
}

float duty(float v) {
  static const float k[][2] = {{0.0f, 0.68f}, {1.0f, 0.64f}, {1.6f, 0.61f}, {2.1f, 0.58f}, {2.6f, 0.40f},
                               {3.0f, 0.369f}, {3.5f, 0.339f}, {4.4f, 0.294f}, {5.0f, 0.273f}, {6.5f, 0.239f}, {8.0f, 0.219f},
                               {10.0f, 0.199f}};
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
  const Vector2 goes = wayNext(s, b, dt);
  const float shape = shapeNext(s, b, scale, dt), run = runAmount(shape);
  s.shape = shape;
  const float halfW = lerpf(kStandHalfW, kRunHalfW, run) + opt.width;
  auto side = [](int i) { return i == 0 ? 1.0f : -1.0f; };  // left foot on +left
  auto neutral = [&](int i) { return add(b.pos, scl(left, side(i) * halfW * hs)); };
  auto neutralYaw = [&](int i) { return heading - side(i) * kToeOut; };
  const float standY = -0.008f - opt.crouch;

  if (putThere(s, b, dt)) {
    s = State{};
    s.init = true;
    s.shape = shape;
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

  const std::array<float, 2> pitchWas{s.feet[0].pitchNow, s.feet[1].pitchNow};

  // (a foot on the ground is where it is told; it leaves it as it was going)
  auto rests = [&](Foot& f) {
    Follows& o = f.follows;
    if (dt <= 1e-5f) return;
    const Vector3 &a = f.ankleNow, &was = o.way;
    if (o.seen > 0) o.goes = {(a.x - was.x) / dt, (a.y - was.y) / dt, (a.z - was.z) / dt};
    o.way = a, o.off = o.offGoes = {}, o.seen = std::min(2, o.seen + 1);
  };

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
    float d = duty(shape);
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
      rests(f);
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
    s.level = -1.0f;
    s.lastPos = b.pos;
    s.lastFacing = b.facing;
    s.hips = opt.hips;
    out.pelvis = s.pelvis;
    out.run = run;
    out.speed = shape;
    out.stepping = false;
    return out;
  }

  // Stepping. Strides (two steps) per second and the step that goes with
  // them: never so slow that a foot hangs in the air (short quick steps at a
  // crawl).
  // (going backwards the steps are shorter and quicker)
  const float shorter = opt.stepScale * lerpf(1.0f, kBackStep, s.back);
  // (coming to a stop he finishes his step the way he was going)
  s.way = started && v <= 0.05f ? fwd : goes;
  const Vector2 vdir = s.way;
  // How much of a side-step this is: 1 going straight sideways (a shuffle,
  // the feet must not pass each other), 0 going on at an angle to the facing
  // (running while turned a little towards the ball: the legs swing along
  // the way the body goes, as in any run).
  const float shuffle = smooth01((std::fabs(vdir.x * left.x + vdir.y * left.y) - 0.55f) / 0.35f);
  // stepping sideways the feet cannot pass each other, so the steps are
  // short and quick (a shuffle)
  auto paceAt = [&](float speed) {
    float quick = std::max(0.85f, speed / (2.0f * stepLength(speed) * shorter));
    if (turning) quick = std::max(quick, 0.6f + 0.12f * std::fabs(b.turn));
    return std::min(2.6f, std::max(quick, shuffle * std::fabs(vdir.x * left.x + vdir.y * left.y) * speed / kShuffle));
  };
  const float pace = paceAt(vf);
  float rate = pace;
  // (a foot out of a kick has a way to come before it is down: the stride
  // waits for it)
  for (int i = 0; i < 2; ++i) {
    Foot& f = s.feet[static_cast<size_t>(i)];
    if (!f.planted && f.needs > 1e-3f) rate = std::min(rate, std::max(0.05f, 1.0f - frac(s.phase + (i == 0 ? 0.0f : 0.5f))) / f.needs);
    f.needs = std::max(0.0f, f.needs - dt);
  }
  const float step = vf / (2.0f * pace);
  const float d = duty(shape);
  const float stanceLen = 2.0f * step * d;                        // body travel while a foot is down
  // (a change of way goes over to it: a foot on the ground does not flip)
  rollTowards(s, fwd, started ? 1.0f : approach(16.0f, dt));
  const float back = s.back, along = s.along;
  const float ahead = lerpf(landsAhead(run), kBackLands, back) * stanceLen;  // a foot lands this far ahead of the body
  const float heelMost = kHeelMost * lerpf(0.45f, 1.0f, along);
  const float rollMost = lerpf(kRollMost, kRollFast, std::clamp((shape - 5.2f) / 2.8f, 0.0f, 1.0f));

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
  const float fast = std::clamp((shape * std::min(1.0f, opt.stepScale) - 3.3f) / 5.0f, 0.0f, 1.0f);  // 0 jogging .. 1 sprinting
  const float legReach = lerpf(lerpf(kLegReach, kRunReach, run), kBackReach, back);
  // How far from the hip (figure metres) a foot may come down `t` seconds from
  // now: the leg reaches the grass there from a pelvis no lower than it gets
  // by then, and no lower than a stride has it.
  const float landsLow = standY - kLandsLow - kBrakesLow * std::clamp((slowing - 2.0f) / 5.0f, 0.0f, 1.0f);
  const float landPitch = stancePitch(0.0f, run, back, along), ankleLands = rollAnkle({0.0f, 0.0f}, 0.0f, landPitch, 1.0f).y;
  // How the pelvis is turned and lists at a moment of the stride (`phase`
  // strides): the hips go ahead and back, up and down with it.
  struct Pelvis {
    float turn, list;
  };
  auto pelvisAt = [&](float phase) {
    const float x = 2.0f * kPi * frac(phase), c1 = std::cos(x), s1 = std::sin(x), c3 = std::cos(3.0f * x), s3 = std::sin(3.0f * x);
    auto of = [&](const std::array<float, 4>& k) { return k[0] * c1 + k[1] * s1 + k[2] * c3 + k[3] * s3; };
    return Pelvis{of(opt.turns), of(opt.lists)};
  };
  // Height of the hips: the wave of a step on a level as high as a stride at
  // this speed lets it be, the leg reaching the ground as the foot comes down
  // ahead of him, under him, and behind him on its toes. (Going backwards it
  // comes down behind him on its toes, pointing the way he does not go, and
  // is left on its heel ahead of him.)
  auto ankleAt = [&](float at, float pitch) {
    const Vector3 rolled = rollAnkle({0.0f, 0.0f}, 0.0f, pitch, 1.0f);
    return Vector3{at + rolled.x * (1.0f - 2.0f * back), rolled.y, 0.0f};
  };
  // (a stride at the speed it is shaped for: a knock does not have the hips
  // where a longer one takes them within a picture)
  const float goesOver = shape / paceAt(shape) * d, first = ahead * goesOver / std::max(0.01f, stanceLen);
  const Vector3 lands = ankleAt(first, landPitch), under{0.0f, kAnkleH, 0.0f};
  const Vector3 leaves = ankleAt(first - goesOver, stancePitch(1.0f, run, back, along));
  auto highest = [&](Vector3 ankle) { return ankle.y + std::sqrt(std::max(0.05f, legReach * legReach - ankle.x * ankle.x)) - kHipY; };
  HipWave wave = hipWave(shape * std::min(1.0f, opt.stepScale), run, highest(under) - std::min(highest(lands), highest(leaves)), back, d);
  wave.half *= lerpf(1.0f, opt.bounce * lerpf(1.0f, kBackStep * kBackStep, back), run);  // (short quick steps: a lower flight)
  const float sinks = lerpf(1.0f, opt.sink, 0.5f);  // (a heavy body sinks further into the step)
  auto hipsAt = [&](float u) { const float w = wave.at(u) * (1.0f - 0.5f * shuffle); return w < 0.0f ? w * sinks : w; };
  const float waveNow = hipsAt(frac(2.0f * s.phase)), waveLands = hipsAt(0.0f);
  const float level = std::min({highest(lands) - waveLands, highest(leaves) - hipsAt(2.0f * d), highest(under) - hipsAt(2.0f * d * first / std::max(0.05f, goesOver))}) - opt.crouch;
  if (s.level <= -1.0f) s.level = s.pelvis - waveNow;  // (from however he stood, or an action left him)
  const float hipsNow = s.level + waveNow;
  auto landsWithin = [&](int i, float t) {
    const float low = std::max(landsLow, s.level + waveLands - (stillAbove(std::max(0.0f, t)) + kFalls * dt) / hs);
    const float up = kHipY + side(i) * kHipX * std::sin(pelvisAt(i == 0 ? 0.0f : 0.5f).list - opt.roll) + low - ankleLands;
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
  // metres) on the level the pelvis was last
  auto hipOf = [&](int i, float t) {
    const float turn = pelvisAt(s.phase + rate * t).turn, out = side(i) * kHipX * hs;
    return add(add(b.pos, scl(b.vel, t)), add(scl(left, out * std::cos(turn)), scl(fwd, -out * std::sin(turn))));
  };
  auto hipHigh = [&](int i, float t = 0.0f) { return kHipY + side(i) * kHipX * std::sin(pelvisAt(s.phase + rate * t).list - opt.roll) + hipsNow; };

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
      // (or where it is, if it was still going over to that)
      f.planted = true;
      f.at = add(f.landSet ? f.landAt : landing(i, -psi / rate), {f.follows.off.x, f.follows.off.z});
      f.follows.off = f.follows.offGoes = {};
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
        const float up = std::min(heelMost, f.pitchNow + rollMost * dt) * (1.0f - back);
        const Vector3 now = rollAnkle(f.at, f.yaw, std::max(up, stancePitch(std::min(1.0f, psi / d), run, back, along)), hs);
        const float low = std::min(0.0f, level - lerpf(kDropsWalk, kDropsBack, back) - s.level);
        const float reach = std::hypot(dist(hip, {now.x, now.z}) / hs, hipHigh(i) + low - now.y / hs);
        over = gone.x * vdir.x + gone.y * vdir.y < 0.0f && reach > legReach * 1.002f;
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
          const float roll = rollMost * dt;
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
  float bound = 1.0f;  // highest the level of the pelvis may be for the planted legs
  auto reachTop = [&](int i, Vector3 ankle, float t) {
    float dxz = dist(hipOf(i, t), {ankle.x, ankle.z}) / hs;
    float v2 = legReach * legReach - dxz * dxz;
    return v2 <= 0.0f ? -0.3f : ankle.y / hs + std::sqrt(v2) - (hipHigh(i, t) - hipsNow);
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
      // neither scrapes nor skids. Up and down: off the ground from rest and
      // quickly up, then down onto the spot with a little speed left (it does
      // not hover).
      float sh = std::min(1.0f, sigma / kOverSpot);
      float s2 = sh * sh, s3 = s2 * sh;
      float h01 = 3.0f * s2 - 2.0f * s3, h10 = s3 - 2.0f * s2 + sh;
      float m0 = lerpf(kLiftSpeedWalk, kLiftSpeedRun, run) * shape * hs * swingT * kOverSpot * h10;
      float peak = lerpf(0.45f, 0.32f, run);
      float fall = (sigma - peak) / (1.0f - peak);
      float bump = sigma < peak ? smooth01(sigma / peak) : 1.0f - 2.0f * fall * fall + fall * fall * fall;
      Vector3 a{f.liftAnkle.x + (land.x - f.liftAnkle.x) * h01 + vdir.x * m0, f.liftAnkle.y + (land.y - f.liftAnkle.y) * h01,
                f.liftAnkle.z + (land.z - f.liftAnkle.z) * h01 + vdir.y * m0};
      a.y += swingHeight(shape) * hs * bump;
      // Going on, the leg swings from the hip (kSwing): from how it left the
      // ground to how it comes down on it, the foot where it did and where it
      // does, and going the way the ground does as it lands. (Across the
      // ground alone it got ahead of what the leg reaches, went up along it
      // and came down again; under the body the knee went up over the hip.)
      const Vector3 from{(f.liftAnkle.x - f.liftHip.x) / hs, (f.liftAnkle.y - f.liftHip.y) / hs, (f.liftAnkle.z - f.liftHip.z) / hs};
      const float behind = -(from.x * vdir.x + from.z * vdir.y);  // (not out of a kick, the foot ahead of him)
      const float onward = (1.0f - back) * (1.0f - shuffle) * smooth01((behind - 0.05f) / 0.2f);
      // (turning meanwhile, a run becomes a side-step: the foot goes over from
      // one way of getting there to the other)
      f.swings = f.swings < 0.0f ? onward : f.swings + (onward - f.swings) * approach(9.0f, dt);
      const float swings = f.swings;
      float e = smooth01(sigma / 0.88f);
      f.pitchNow = lerpf(f.liftPitch, landPitch, e);
      if (f.rests) f.pitchNow += kHangs * std::sin(kPi * smooth01(sigma / 0.8f));  // (the heel first)
      if (swings > 0.0f) {
        const Vector2 hipNow = hipOf(i, 0.0f);
        const float hipY = hipHigh(i) * hs;
        // (the hip as it will be then: the pelvis comes down out of a flight)
        const Pelvis turned = pelvisAt(i == 0 ? 0.0f : 0.5f);
        const float out01 = side(i) * kHipX * hs, thenY = kHipY + side(i) * kHipX * std::sin(turned.list - opt.roll) + s.level + waveLands;
        const Vector2 then = add(bodyIn(tRem), add(scl(left, out01 * std::cos(turned.turn)), scl(fwd, -out01 * std::sin(turned.turn))));
        const Vector3 to{(land.x - then.x) / hs, land.y / hs - thenY, (land.z - then.y) / hs};
        const SwingAt here = swingLeg(sigma, run, fast), first = swingLeg(0.0f, run, fast), end = swingLeg(1.0f, run, fast);
        // what is off the typical swing at its two ends: the place and the way it goes
        const float over = shape * swingT;  // the ground gone meanwhile
        const float s01 = smooth01(sigma), u0 = std::min(1.0f, sigma / 0.35f), u1 = std::min(1.0f, (1.0f - sigma) / 0.3f);
        const float g0 = 0.35f * (u0 * (1.0f - u0) * (1.0f - u0)), g1 = -0.3f * (u1 * (1.0f - u1) * (1.0f - u1));
        const Vector2 off0{(kLeavesAhead - 1.0f) * over - first.going.x, kLeavesUp * over - first.going.y};
        const Vector2 off1{(kLandsAhead - 1.0f) * over - end.going.x, -(kComesDown + kComesDownFast * shape) * swingT - end.going.y};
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
        const float pitch = here.pitch + (1.0f - s01) * (f.liftPitch - first.pitch) + s01 * (landPitch - end.pitch);
        f.pitchNow = lerpf(f.pitchNow, pitch, swings);
        out.hangs[k] = lerpf(out.hangs[k], here.bends, swings);
      }
      // the toes, or the heel, clear the ground on the way (by a centimetre or
      // so, as in a real swing), however low the hips are: the knee bends for
      // it; they touch only at the two ends
      if (f.follows.seen >= 2) f.pitchNow = std::clamp(f.pitchNow, pitchWas[k] - kTips * dt, pitchWas[k] + kTips * dt);
      out.clear[k] = kClearance * std::sin(kPi * sigma);
      a.y = atLeast(a.y, rollAnkle({0.0f, 0.0f}, 0.0f, f.pitchNow, hs).y + out.clear[k] * hs, (out.clear[k] + 1e-5f) * hs);
      f.ankleNow = a;
      f.yaw = f.liftYaw + wrap(landYaw - f.liftYaw) * e;
      // the foot hangs from the shin meanwhile (in short steps, at a walk,
      // it stays about level)
      out.hold[k] = 1.0f - lerpf(run, 1.0f, swings) * (1.0f - std::max(1.0f - smooth01(sigma / 0.2f), smooth01((sigma - 0.65f) / 0.25f)));
      out.stands[k] = 1.0f - run * (1.0f - std::max(1.0f - smooth01(sigma / 0.5f), smooth01((sigma - 0.5f) / 0.45f)));
      // the leg reaching for the ground at the end of the swing
      if (sigma > 0.4f) bound = std::min(bound, reachTop(i, land, tRem) - waveLands + stillAbove(tRem) / hs);
    }
    out.ankle[k] = f.ankleNow;
    out.yaw[k] = f.yaw;
    out.pitch[k] = f.pitchNow;
    out.planted[k] = f.planted;
  }

  // A foot the body has left behind is pushed off over its toes: beyond the
  // little the pelvis comes down in any stride, the heel comes up as far as
  // the leg needs to reach the ground from there. (The pelvis coming down for
  // the whole of it fell by a hand in a frame when he set off; and with the
  // heel following the pelvis and the pelvis the heel, the two went up and
  // down in turns from one frame to the next.)
  const float least = std::max(level - lerpf(kDropsWalk, kDropsRun, run), s.level - kFalls * dt / hs) + waveNow;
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
    const float down = behind > 0.0f && f.pitchNow > 0.0f ? lerpf(kRollBack, rollMost, back) : rollMost;
    f.pitchNow = std::clamp(needs, f.pitchNow - down * dt, f.pitchNow + rollMost * dt);
    bound = std::min(bound, reachTop(i, rollAnkle(f.at, f.yaw, f.pitchNow, hs), 0.0f) - waveNow);
  }
  // (a leg that cannot reach does not fold the body: the foot stays short)
  bound = std::max(bound, standY - 0.22f);
  // (the level goes down as far as a leg asks for; up again from however fast
  // it was coming down, no quicker than his legs lift him)
  const float y = std::min(level, bound), was = s.level;
  if (y < was) {
    // (where it is only a stride at his new pace that has it lower, no quicker
    // than a body falls)
    s.level = std::min(bound, std::max(y, was + std::min(0.0f, s.rising - kGravity / hs * dt) * dt));
  } else {
    const float lifts = std::max(s.rising, -kFalls) + lerpf(kLiftsWalk, kLiftsRun, run) * dt;
    s.level = std::min(was + (y - was) * approach(lerpf(14.0f, 40.0f, run), dt), was + lifts * dt);
  }
  if (dt > 1e-5f) s.rising = (s.level - was) / dt;
  s.pelvis = s.level + waveNow;
  for (int i = 0; i < 2; ++i) {
    Foot& f = s.feet[static_cast<size_t>(i)];
    if (!f.planted) continue;
    // (and as far as the shin leans over the foot, the hip being where it is)
    const Vector2 hip = hipOf(i, 0.0f);
    f.pitchNow = heelUp({hip.x, (hipHigh(i) - hipsNow + s.pelvis) * hs, hip.y}, f.at, f.yaw, f.pitchNow, hs);
    f.ankleNow = rollAnkle(f.at, f.yaw, f.pitchNow, hs);
    rests(f);
    out.ankle[static_cast<size_t>(i)] = f.ankleNow;
    out.pitch[static_cast<size_t>(i)] = f.pitchNow;
  }

  // A swinging foot the leg could not reach from where the hip is now (far
  // behind just after it left the ground, far ahead before it lands) goes
  // up onto the reach of the leg, knee a little bent, as a real stride does.
  // (And its own weight keeps it from jumping: something that changes its way
  // at once, a knock or a dead stop, it goes over to, down in time.)
  const float reachW = kLegReach * hs;
  for (int i = 0; i < 2; ++i) {
    Foot& f = s.feet[static_cast<size_t>(i)];
    if (f.planted) continue;
    const auto k = static_cast<size_t>(i);
    // (it is down in time; over the ground it comes down where it got to)
    const Vector3 way = f.ankleNow;
    f.ankleNow = follow(f.follows, way, dt, (kThrows + kThrowsMore * vf) * hs, kBackOnWay, std::max(kBackOnWay, 3.5f / std::max(1e-3f, downIn[k])));
    f.ankleNow.y = std::max(f.ankleNow.y, std::min(way.y, rollAnkle({0.0f, 0.0f}, 0.0f, f.pitchNow, hs).y + out.clear[k] * hs));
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
    float lowest = (hipHigh(i) - hipsNow + s.pelvis) * hs - std::sqrt(reachW * reachW - dxz * dxz);
    f.ankleNow.y = std::max(f.ankleNow.y, lowest);
    out.ankle[static_cast<size_t>(i)] = f.ankleNow;
  }

  s.lastPos = b.pos;
  s.lastFacing = b.facing;
  s.hips = opt.hips;
  out.pelvis = s.pelvis;
  out.run = run;
  out.speed = shape;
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
  s.shape = vf;
  s.stepping = true;
  s.level = -1.0f;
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
  s.shape = std::hypot(b.vel.x, b.vel.y) / hs;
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
