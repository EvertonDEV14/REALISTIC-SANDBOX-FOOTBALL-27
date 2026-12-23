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
constexpr float kToeOut = 0.07f;
constexpr float kStandHalfW = 0.105f;  // feet apart standing (half the width, from the centre line)
// a foot leaves the ground going forward at this share of the body's speed
// (walking .. running; it rises steeply, so the toes do not scrape), is over
// its spot a moment before it lands and comes straight down onto it
constexpr float kLiftSpeedWalk = 0.2f, kLiftSpeedRun = 0.35f;
constexpr float kOverSpot = 0.94f;
constexpr float kClearance = 0.025f;
// sideways: at most this far per stride for each foot (a shuffle)
constexpr float kShuffle = 0.4f;
// The feet against the acceleration of the body: the force of the legs goes
// from the foot through the body, so the foot is off it by height * a / g.
// This share of it (the rest is in the trunk), and never more than this far
// (the legs reach no further).
constexpr float kPushShare = 0.62f, kPushMax = 0.32f;
constexpr float kLandReach = 0.46f;  // furthest a foot is put down from under its hip
constexpr float kGravity = 9.81f;

// Pitch of a planted foot through its time on the ground (u 0..1): walking it
// lands on the heel, rolls flat and peels off the front of the foot; running
// it lands almost flat and the heel comes up earlier.
float stancePitch(float u, float run) {
  float walk = u < 0.14f ? lerpf(-0.22f, 0.0f, smooth01(u / 0.14f)) : u < 0.55f ? 0.0f : 0.62f * smooth01((u - 0.55f) / 0.45f);
  float runP = u < 0.10f ? lerpf(-0.05f, 0.0f, smooth01(u / 0.10f)) : u < 0.30f ? 0.0f : 0.70f * smooth01((u - 0.30f) / 0.70f);
  return lerpf(walk, runP, run);
}
// Going backwards the roll is the other way round: the foot comes down on
// the toes and leaves from the heel (`back` 0 forwards .. 1 backwards).
// Going sideways there is no roll from heel to toes: the foot pushes off
// flat (`along` 1 along the length of the foot .. 0 across it).
float stancePitch(float u, float run, float back, float along) {
  return lerpf(stancePitch(u, run), stancePitch(1.0f - u, run), back) * along;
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

Plan update(State& s, const match::Body& b, float scale, float dt, const Options& opt) {
  Plan out;
  const float hs = std::max(0.5f, scale);
  const Vector2 fwd{std::cos(b.facing), std::sin(b.facing)};
  const Vector2 left{std::sin(b.facing), -std::cos(b.facing)};
  const float v = std::hypot(b.vel.x, b.vel.y);
  const float vf = v / hs;  // the same gait as a 1.80 m player at this speed
  const float run = runAmount(vf);
  const float halfW = lerpf(kStandHalfW, 0.075f, run) + opt.width;
  auto side = [](int i) { return i == 0 ? 1.0f : -1.0f; };  // left foot on +left
  auto neutral = [&](int i) { return add(b.pos, scl(left, side(i) * halfW * hs)); };
  auto neutralYaw = [&](int i) { return b.facing - side(i) * kToeOut; };
  const float standY = -0.012f - opt.crouch;

  // First frame, or the body jumped (positions for a restart): standing there.
  float jump = dist(b.pos, s.lastPos);
  if (!s.init || jump > std::max(1.0f, 3.0f * v * dt + 0.5f)) {
    s = State{};
    s.init = true;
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
    s.phase = std::floor(s.phase) + (lead == 0 ? d : d + 0.5f);
    s.stepping = true;
  } else if (!wantMove && s.stepping && settled(0) && settled(1)) {
    s.stepping = false;
  }

  if (!s.stepping) {
    // Standing: both feet down, carried by the body (a figure turned on a
    // stand, small drifts) and eased back to the stance.
    float k = approach(12.0f, dt);
    for (int i = 0; i < 2; ++i) {
      Foot& f = s.feet[static_cast<size_t>(i)];
      Vector2 rel{f.at.x - s.lastPos.x, f.at.y - s.lastPos.y};
      float c = std::cos(b.facing - s.lastFacing), sn = std::sin(b.facing - s.lastFacing);
      rel = {rel.x * c - rel.y * sn, rel.x * sn + rel.y * c};
      Vector2 want{neutral(i).x - b.pos.x, neutral(i).y - b.pos.y};
      rel = add(rel, scl({want.x - rel.x, want.y - rel.y}, k));
      f.at = add(b.pos, rel);
      float relYaw = wrap(f.yaw - s.lastFacing);
      relYaw += (-side(i) * kToeOut - relYaw) * k;
      f.yaw = b.facing + relYaw;
      f.planted = true;
      f.ankleNow = rollAnkle(f.at, f.yaw, 0.0f, hs);
      f.pitchNow = 0.0f;
      out.ankle[static_cast<size_t>(i)] = f.ankleNow;
      out.yaw[static_cast<size_t>(i)] = f.yaw;
      out.pitch[static_cast<size_t>(i)] = 0.0f;
      out.planted[static_cast<size_t>(i)] = true;
      out.stance[static_cast<size_t>(i)] = 0.5f;
      out.swing[static_cast<size_t>(i)] = 1.0f;
      out.hold[static_cast<size_t>(i)] = 1.0f;
      out.clear[static_cast<size_t>(i)] = -1.0f;
    }
    s.pelvis += (standY - s.pelvis) * approach(8.0f, dt);
    s.lastPos = b.pos;
    s.lastFacing = b.facing;
    out.pelvis = s.pelvis;
    out.run = run;
    out.speed = vf;
    out.stepping = false;
    return out;
  }

  // Stepping. Strides (two steps) per second and the step that goes with
  // them: never so slow that a foot hangs in the air (short quick steps at a
  // crawl).
  float rate = std::max(0.85f, vf / (2.0f * stepLength(vf) * opt.stepScale));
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
  const float step = vf / (2.0f * rate);
  const float d = duty(vf);
  const float stanceLen = 2.0f * step * d;                        // body travel while a foot is down
  const float ahead = lerpf(0.5f, 0.36f, run) * stanceLen;  // a foot lands this far ahead of the body
  // (a change of way goes over to it: a foot on the ground does not flip)
  rollTowards(s, fwd, started ? 1.0f : approach(16.0f, dt));
  const float back = s.back, along = s.along;

  const float prevPhase = s.phase;
  s.phase += rate * dt;
  auto psiOf = [&](int i) { return frac(s.phase + (i == 0 ? 0.0f : 0.5f)); };
  // Where foot i lands if it lands `tRem` seconds from now: ahead along the
  // way the body goes, each foot on its own side. Going sideways the feet
  // stand wider by half the sideways travel of a stride: the leading foot
  // steps out further than the other one closes up, so they never pass each
  // other (with the same reach for both they would cross as soon as the body
  // went more than a few centimetres sideways per stride).
  const float sideways = shuffle * std::fabs(vdir.x * left.x + vdir.y * left.y) * vf / rate;  // per stride, figure metres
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
    const float fromHip = std::hypot(fA, lat - side(i) * kHipX);
    if (fromHip > kLandReach) {
      fA *= kLandReach / fromHip;
      lat = side(i) * kHipX + (lat - side(i) * kHipX) * kLandReach / fromHip;
    }
    return add(then, add(scl(fwd, fA * hs), scl(left, lat * hs)));
  };
  auto hipOf = [&](int i, float t) { return add(add(b.pos, scl(b.vel, t)), scl(left, side(i) * kHipX * hs)); };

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
      bool over = false;
      if (psi > 0.5f * d) {
        Vector2 hip = hipOf(i, 0.0f);
        Vector2 back{f.at.x - b.pos.x, f.at.y - b.pos.y};
        float reach = std::hypot(dist(hip, {f.ankleNow.x, f.ankleNow.z}) / hs, kHipY + s.pelvis - f.ankleNow.y / hs);
        over = back.x * vdir.x + back.y * vdir.y < 0.0f && reach > kLegReach * 1.01f;
      }

      if (psi >= d || over) {
        f.planted = false;
        f.landFixed = f.landSet = false;
        f.liftPhase = std::min(psi, 0.97f);
        f.liftAnkle = f.ankleNow;
        f.liftYaw = f.yaw;
        f.liftPitch = f.pitchNow;
      }
    }
  }

  // Where the feet are this frame.
  float bound = 1.0f;  // highest the pelvis may be for the planted legs
  auto reachTop = [&](int i, Vector3 ankle, float t) {
    float dxz = dist(hipOf(i, t), {ankle.x, ankle.z}) / hs;
    float v2 = kLegReach * kLegReach - dxz * dxz;
    return v2 <= 0.0f ? -0.3f : ankle.y / hs + std::sqrt(v2) - kHipY;
  };
  for (int i = 0; i < 2; ++i) {
    Foot& f = s.feet[static_cast<size_t>(i)];
    auto k = static_cast<size_t>(i);
    float psi = psiOf(i);
    if (f.planted) {
      // a body turning far away from a planted foot turns it with it (a pivot)
      float rel = wrap(f.yaw - b.facing);
      if (std::fabs(rel) > 0.65f) f.yaw = b.facing + std::copysign(0.65f, rel);
      float u = std::clamp(psi / d, 0.0f, 1.0f);
      f.pitchNow = stancePitch(u, run, back, along);
      f.ankleNow = rollAnkle(f.at, f.yaw, f.pitchNow, hs);
      out.stance[k] = u;
      out.swing[k] = 1.0f;
      out.hold[k] = 1.0f;
      out.clear[k] = -1.0f;
      bound = std::min(bound, reachTop(i, f.ankleNow, 0.0f));
    } else {
      float sigma = std::clamp((psi - f.liftPhase) / std::max(0.03f, 1.0f - f.liftPhase), 0.0f, 1.0f);
      out.swing[k] = sigma;
      float tRem = (1.0f - psi) / rate;
      float swingT = std::max(0.05f, (1.0f - f.liftPhase) / rate);
      float landYaw = neutralYaw(i);
      float landPitch = stancePitch(0.0f, run, back, along);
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
      f.ankleNow = a;
      float e = smooth01(sigma / 0.88f);
      f.pitchNow = lerpf(f.liftPitch, landPitch, e);
      f.yaw = f.liftYaw + wrap(landYaw - f.liftYaw) * e;
      // walking the foot stays about level all through the swing; running
      // the heel comes up behind and the foot hangs from the shin
      out.hold[k] = 1.0f - run * (1.0f - std::max(1.0f - smooth01(sigma / 0.2f), smooth01((sigma - 0.65f) / 0.25f)));
      // the toes clear the ground on the way (a couple of centimetres, as a
      // real swing does), the heel and toes touch only at the two ends
      out.clear[k] = kClearance * std::sin(kPi * sigma);
      // the leg reaching for the ground at the end of the swing
      if (sigma > 0.6f) bound = std::min(bound, reachTop(i, land, tRem) + 0.15f * (1.0f - smooth01((sigma - 0.6f) / 0.4f)));
    }
    out.ankle[k] = f.ankleNow;
    out.yaw[k] = f.yaw;
    out.pitch[k] = f.pitchNow;
    out.planted[k] = f.planted;
  }

  // Pelvis height. Walking: as high as the planted legs reach with the knee
  // almost straight (up over the foot, down between two steps). Running:
  // lowest halfway through each contact, highest in the flight.
  // (a leg that cannot reach does not fold the body: the foot stays short)
  bound = std::max(bound, standY - 0.22f);
  float walkY = std::min(standY, bound);
  float runBase = -0.035f - 0.004f * vf - opt.crouch;
  float runY = runBase;
  int down = -1;
  for (int i = 0; i < 2; ++i)
    if (s.feet[static_cast<size_t>(i)].planted) down = i;
  if (down >= 0) {
    runY -= opt.sink * std::sin(kPi * out.stance[static_cast<size_t>(down)]);
  } else if (d < 0.5f) {
    float next = std::max(psiOf(0), psiOf(1));
    float flight = std::clamp(1.0f - (1.0f - next) / (0.5f - d), 0.0f, 1.0f);
    runY += (0.015f + 0.003f * vf) * std::sin(kPi * flight);
  }
  float y = std::min(lerpf(walkY, runY, run), bound);
  s.pelvis = y < s.pelvis ? y : s.pelvis + (y - s.pelvis) * approach(14.0f, dt);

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
    float lowest = (kHipY + s.pelvis) * hs - std::sqrt(reachW * reachW - dxz * dxz);
    f.ankleNow.y = std::max(f.ankleNow.y, lowest);
    out.ankle[static_cast<size_t>(i)] = f.ankleNow;
  }

  s.lastPos = b.pos;
  s.lastFacing = b.facing;
  out.pelvis = s.pelvis;
  out.run = run;
  out.speed = vf;
  out.stepping = true;
  return out;
}

void resume(State& s, const match::Body& b, float scale, int planted, Vector2 at, float yaw, Vector3 ankle, float ankleYaw) {
  const float hs = std::max(0.5f, scale);
  const float v = std::hypot(b.vel.x, b.vel.y);
  const float vf = v / hs;
  const float d = duty(vf);
  int other = 1 - planted;
  // how far through its time on the ground the planted foot is, from how far
  // the body has gone past it (a foot lands `ahead` of the body and is left
  // behind as the body goes on)
  float psiP = 0.45f * d;
  if (vf > 0.3f) {
    float rate = std::max(0.85f, vf / (2.0f * stepLength(vf)));
    float stanceLen = 2.0f * (vf / (2.0f * rate)) * d;
    float ahead = lerpf(0.5f, 0.36f, runAmount(vf)) * stanceLen;
    float past = ((b.pos.x - at.x) * b.vel.x + (b.pos.y - at.y) * b.vel.y) / v / hs;
    psiP = d * std::clamp((past + ahead) / std::max(0.05f, stanceLen), 0.05f, 0.95f);
  }
  float psiO = psiP + 0.5f;  // past its time on the ground (duty < 0.9): in the air
  s.phase = std::floor(s.phase) + (planted == 0 ? psiP : psiP + 0.5f);
  s.init = true;
  s.stepping = true;
  const Vector2 fwd{std::cos(b.facing), std::sin(b.facing)};
  s.way = v > 0.05f ? Vector2{b.vel.x / v, b.vel.y / v} : fwd;
  rollTowards(s, fwd, 1.0f);
  Foot& p = s.feet[static_cast<size_t>(planted)];
  p = Foot{};
  p.planted = true;
  p.at = at;
  p.yaw = yaw;
  p.ankleNow = rollAnkle(at, yaw, 0.0f, hs);
  Foot& o = s.feet[static_cast<size_t>(other)];
  o = Foot{};
  o.planted = false;
  o.liftAnkle = ankle;
  o.ankleNow = ankle;
  o.liftYaw = ankleYaw;
  o.yaw = ankleYaw;
  o.liftPhase = std::min(psiO, 0.97f);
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
