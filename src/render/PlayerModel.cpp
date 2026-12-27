#include "render/PlayerModel.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <type_traits>

#include "core/Paths.hpp"
#include "match/BallHold.hpp"
#include "match/Clash.hpp"
#include "match/Hug.hpp"
#include "match/MatchTypes.hpp"
#include "render/Gfx.hpp"
#include "render/Motion.hpp"
#include "rlgl.h"

namespace rsf::render {

using match::Act;
using match::Body;

namespace {

// ---------------------------------------------------------------------------
// Rest skeleton (metres, 1.80 m tall, facing +Z, left side = +X)
// ---------------------------------------------------------------------------
const Vector3 kJ[kBoneCount] = {
    {0.0f, 0.97f, 0.0f},      // pelvis
    {0.0f, 1.02f, 0.0f},      // spine
    {0.0f, 1.49f, 0.0f},      // head (neck base)
    {0.19f, 1.43f, 0.0f},     // upper arm L (shoulder)
    {0.205f, 1.155f, 0.0f},   // forearm L (elbow)
    {-0.19f, 1.43f, 0.0f},    // upper arm R
    {-0.205f, 1.155f, 0.0f},  // forearm R
    {0.095f, 0.94f, 0.0f},    // thigh L (hip)
    {0.10f, 0.52f, 0.0f},     // shin L (knee)
    {0.10f, 0.085f, 0.0f},    // foot L (ankle)
    {-0.095f, 0.94f, 0.0f},   // thigh R
    {-0.10f, 0.52f, 0.0f},    // shin R
    {-0.10f, 0.085f, 0.0f},   // foot R
};
// The middle between the eyes.
const Vector3 kEyes{0.0f, 1.673f, 0.11f};

Vector3 lerp3(Vector3 a, Vector3 b, float t) { return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t}; }

// Column-vector product a*b (b applied first).
Matrix mul(const Matrix& a, const Matrix& b) { return MatrixMultiply(b, a); }
Matrix T(Vector3 v) { return MatrixTranslate(v.x, v.y, v.z); }
Matrix R(float x, float y, float z) { return mul(mul(MatrixRotateY(y), MatrixRotateX(x)), MatrixRotateZ(z)); }
Vector3 origin(const Matrix& m) { return {m.m12, m.m13, m.m14}; }
// Direction from a bone's frame to figure space, and back.
Vector3 dirOut(const Matrix& m, Vector3 v) {
  return {m.m0 * v.x + m.m4 * v.y + m.m8 * v.z, m.m1 * v.x + m.m5 * v.y + m.m9 * v.z, m.m2 * v.x + m.m6 * v.y + m.m10 * v.z};
}
Vector3 dirIn(const Matrix& m, Vector3 v) {
  return {m.m0 * v.x + m.m1 * v.y + m.m2 * v.z, m.m4 * v.x + m.m5 * v.y + m.m6 * v.z, m.m8 * v.x + m.m9 * v.y + m.m10 * v.z};
}
// The figure's frame in the world (figure units to metres): the body where
// it is on what it stands on, turned to its facing.
Matrix figureModel(Vector2 pos, float floorY, float facing, float hs) {
  return mul(mul(MatrixTranslate(pos.x, floorY, pos.y), MatrixRotateY(PI * 0.5f - facing)), MatrixScale(hs, hs, hs));
}

// ---------------------------------------------------------------------------
// Pose model
// ---------------------------------------------------------------------------
struct Angles {
  Vector3 body{0, 0, 0};    // x pitch forward, y yaw, z roll towards the left (+X)
  Vector3 offset{0, 0, 0};  // pelvis translation
  Vector3 pelvis{0, 0, 0};
  Vector3 spine{0, 0, 0};
  Vector3 head{0, 0, 0};
  Vector3 shL{0, 0, 0.1f}, shR{0, 0, 0.1f};  // x flexion (forward/up), y twist, z abduction (outwards)
  float elL = 0.2f, elR = 0.2f;
  Vector3 hipL{0, 0, 0}, hipR{0, 0, 0};  // x flexion (forward), y twist, z abduction
  float knL = 0.05f, knR = 0.05f;
  float anL = 0.0f, anR = 0.0f;
  float arL = 0.0f, arR = 0.0f;  // ankle roll (sole kept flat on the ground), + outer edge up
  float clamp = 1.0f;  // feet kept on the ground
  // Where the legs put the feet when they are solved to them (walking,
  // kicks): ankle (world), heading (world), pitch (+ toes down), how firmly
  // the pitch is held, how high a swinging sole stays (< 0 for a planted
  // foot) and how much the leg stands over the foot (the knee and the heading
  // go by it), see solveLeg. `ik` 1: the legs are solved to these
  // (blending two such poses blends the feet, not the angles, so a foot on
  // the grass in both stays where it is); 0: the angles above are the legs.
  struct Foot {
    Vector3 ankle{0, 0, 0};
    float yaw = 0.0f, pitch = 0.0f, hold = 1.0f, clear = -1.0f, stands = 1.0f;
    float keeps = 1.0f;  // the foot points that way (1), or its leg is only turned at the hip by as much (0)
    // How far the ankle goes over from there (figure space): solveLeg finds it
    // for a planted foot whose ankle does not turn as far as asked, and one
    // that has just left the grass still hangs by some of it.
    Vector3 over{0, 0, 0};
    float hangs = 0.2f;  // the ankle of a foot that is not held (rad, + toes down)
  };
  Foot footL, footR;
  float ik = 0.0f;
  // the shin turned about its own length (+ the toes outwards): a knee bent
  // deep lets it, one nearly straight does not
  float tuL = 0.0f, tuR = 0.0f;
  // legs reached to their ends (reachLegs): how much each foot is put flat on
  // the grass, standing on it (0..1)
  float flatL = 0.0f, flatR = 0.0f;
};
static_assert(sizeof(Angles) <= sizeof(AnimState::last), "AnimState buffers too small");
static_assert(std::is_trivially_copyable_v<Angles>, "Angles is copied as raw floats");

Angles blend(const Angles& a, const Angles& b, float t) {
  auto l = [t](float x, float y) { return x + (y - x) * t; };
  auto v = [t](Vector3 x, Vector3 y) { return lerp3(x, y, t); };
  Angles r;
  r.body = v(a.body, b.body);
  r.offset = v(a.offset, b.offset);
  r.pelvis = v(a.pelvis, b.pelvis);
  r.spine = v(a.spine, b.spine);
  r.head = v(a.head, b.head);
  r.shL = v(a.shL, b.shL);
  r.shR = v(a.shR, b.shR);
  r.elL = l(a.elL, b.elL);
  r.elR = l(a.elR, b.elR);
  r.hipL = v(a.hipL, b.hipL);
  r.hipR = v(a.hipR, b.hipR);
  r.knL = l(a.knL, b.knL);
  r.knR = l(a.knR, b.knR);
  r.anL = l(a.anL, b.anL);
  r.anR = l(a.anR, b.anR);
  r.arL = l(a.arL, b.arL);
  r.arR = l(a.arR, b.arR);
  r.clamp = l(a.clamp, b.clamp);
  // the feet of the poses whose legs are solved to them
  auto foot = [&](const Angles::Foot& x, const Angles::Foot& y) {
    if (a.ik <= 0.0f) return y;
    if (b.ik <= 0.0f) return x;
    Angles::Foot f;
    f.ankle = v(x.ankle, y.ankle);
    f.yaw = x.yaw + std::remainder(y.yaw - x.yaw, 2.0f * PI) * t;
    f.pitch = l(x.pitch, y.pitch);
    f.hold = l(x.hold, y.hold);
    f.clear = t < 0.5f ? x.clear : y.clear;
    f.stands = l(x.stands, y.stands);
    f.keeps = l(x.keeps, y.keeps);
    f.over = v(x.over, y.over);
    f.hangs = l(x.hangs, y.hangs);
    return f;
  };
  r.footL = foot(a.footL, b.footL);
  r.footR = foot(a.footR, b.footR);
  r.ik = l(a.ik, b.ik);
  r.tuL = l(a.tuL, b.tuL);
  r.tuR = l(a.tuR, b.tuR);
  r.flatL = l(a.flatL, b.flatL);
  r.flatR = l(a.flatR, b.flatR);
  return r;
}

// A pose kept from a moment ago as it would have gone on: what it had of the
// gait moves with it (the gait alone `then` and `now`; `arms` of it in the
// trunk and the arms, `legs` in the pelvis and the legs), what it had of an
// action stays.
void goesOn(Angles& p, const Angles& then, const Angles& now, float arms, float legs) {
  auto l = [](float& x, float a, float b, float k) { x += (b - a) * k; };
  auto v = [&](Vector3& x, Vector3 a, Vector3 b, float k) { l(x.x, a.x, b.x, k), l(x.y, a.y, b.y, k), l(x.z, a.z, b.z, k); };
  v(p.body, then.body, now.body, legs);
  v(p.offset, then.offset, now.offset, legs);
  v(p.pelvis, then.pelvis, now.pelvis, legs);
  v(p.spine, then.spine, now.spine, arms);
  v(p.head, then.head, now.head, arms);
  v(p.shL, then.shL, now.shL, arms);
  v(p.shR, then.shR, now.shR, arms);
  l(p.elL, then.elL, now.elL, arms);
  l(p.elR, then.elR, now.elR, arms);
  if (legs <= 0.0f || p.ik <= 0.0f || then.ik <= 0.0f || now.ik <= 0.0f) return;
  auto foot = [&](Angles::Foot& x, const Angles::Foot& a, const Angles::Foot& b) {
    v(x.ankle, a.ankle, b.ankle, legs);
    x.yaw += std::remainder(b.yaw - a.yaw, 2.0f * PI) * legs;
    l(x.pitch, a.pitch, b.pitch, legs);
    l(x.hold, a.hold, b.hold, legs);
    l(x.stands, a.stands, b.stands, legs);
    l(x.keeps, a.keeps, b.keeps, legs);
    v(x.over, a.over, b.over, legs);
    l(x.hangs, a.hangs, b.hangs, legs);
    l(x.clear, a.clear, b.clear, legs);
  };
  foot(p.footL, then.footL, now.footL);
  foot(p.footR, then.footR, now.footR);
}

float smooth01(float t) {
  t = std::clamp(t, 0.0f, 1.0f);
  return t * t * (3 - 2 * t);
}
// Piecewise keyframes over t (0..1) with eased segments.
float keys(float t, std::initializer_list<std::pair<float, float>> k) {
  auto it = k.begin();
  if (t <= it->first) return it->second;
  auto prev = *it;
  for (++it; it != k.end(); ++it) {
    if (t <= it->first) {
      float u = (t - prev.first) / std::max(1e-4f, it->first - prev.first);
      return prev.second + (it->second - prev.second) * smooth01(u);
    }
    prev = *it;
  }
  return prev.second;
}

// How far down a falling or getting-up body is (0 upright .. 1 on the ground),
// t = 0..1 through the action.
float downWeight(Act act, float t) {
  return act == Act::Fall ? keys(t, {{0.0f, 0.0f}, {0.35f, 1.0f}, {1.0f, 1.0f}})
                          : keys(t, {{0.0f, 1.0f}, {0.5f, 0.6f}, {1.0f, 0.0f}});
}

float approach(float k, float dt) { return 1.0f - std::exp(-k * dt); }

// Pelvis frame of a pose (figure space, before the ground shift).
Matrix pelvisMatrix(const Angles& a) {
  Matrix body = mul(mul(MatrixRotateY(a.body.y), MatrixRotateX(a.body.x)), MatrixRotateZ(-a.body.z));
  return mul(mul(T(Vector3Add(kJ[kPelvis], a.offset)), body), R(a.pelvis.x, a.pelvis.y, a.pelvis.z));
}

// The joint of the hip of a pose (figure space, before the ground shift).
Vector3 hipOf(const Angles& a, bool left) {
  return Vector3Transform(Vector3Subtract(kJ[left ? kThighL : kThighR], kJ[kPelvis]), pelvisMatrix(a));
}

float wrapPi(float x) { return std::remainder(x, 2.0f * PI); }

// Leg of the pose that puts the ankle on `ankle` (figure space, before the
// ground shift), the foot turned by `yaw` (figure space, + towards the
// left side) and pitched by `pitch` (+ toes down), for the pelvis of `a`.
// `hold` (0..1) is how firmly the pitch is kept: 1 for a foot on or near the
// ground, 0 for one in the middle of its swing, which hangs from the shin
// (its ankle at `hangs`: a little pointed, or as a stride has it). A
// foot in the air keeps its sole `clear` above the ground (figure metres; < 0
// for none) by turning at the ankle, toes up or heel up. `stands` (0..1) is
// how much the leg stands over the foot: at 1 the knee points the way the
// foot does and goes as far out over it as it takes, at 0 the leg hangs from
// the hip. `keeps` (0..1) is how much the leg turns at the hip until the foot
// points that way, however it hangs; at 0 it is turned by as much as the way
// is off the pelvis' and the foot goes with it. A point out of reach is
// approached with the leg stretched towards it. The right leg is solved as
// the mirror image of the left one.
constexpr float kBootEdge = 0.045f;  // centre of the sole to its edge (boot mesh 0.047 wide each side)

struct LegSolution {
  float hx = 0.0f, ty = 0.0f, hz = 0.0f, kn = 0.0f, an = 0.0f, ar = 0.0f;
  float tu = 0.0f;  // turn of the shin about its length
  float wantAn = 0.0f;  // ankle angle of the pitch asked for (an is it within the ankle's range)
  Matrix shin{};        // the shin (figure space; mirrored for the right leg)
};

// How a leg takes its foot to the side. With the knee nearly straight the
// thigh goes out (or in) from the hip and the foot with it. The more the knee
// is bent the less that carries the foot, and with the heel up behind him, in
// the middle of the swing of a run, hardly at all: there the thigh stays where
// it is, pointing ahead, and turns about its own length, which swings the shin
// out under it. (Asked of the hip alone, the thigh went out level to the side
// and, the foot going past the hip, from ahead of him to behind him in one
// frame.)
struct LegSpread {
  float out = 0.0f;   // abduction of the thigh (rad, + outwards)
  float turn = 0.0f;  // turn of the thigh about its length (rad, + the shin inwards)
  Vector3 ankle{};    // the ankle from the hip after both, the thigh not yet flexed
};

// For the ankle at `at` from the hip with the thigh hanging down (the knee
// bent by `kn`) to come `aside` to the outside (metres). `down` (0..1): he
// stands on it, the knee over the foot however far out that is (a squat).
LegSpread spreadLeg(Vector3 at, float kn, float aside, float down) {
  constexpr float kFree = 1.45f, kTurn = 0.85f;  // rad
  const float mostOut = 0.40f + 0.55f * down, mostIn = 0.22f + 0.38f * down;  // well bent
  auto outFor = [&](float x) {  // the abduction that takes {x, at.y} there
    return wrapPi(-std::acos(std::clamp(aside / std::max(1e-4f, std::hypot(x, at.y)), -1.0f, 1.0f)) - std::atan2(at.y, x));
  };
  LegSpread s;
  s.ankle = at;
  const float bent = smooth01((kn - 0.9f) / 0.9f), wanted = outFor(at.x);
  s.out = std::clamp(wanted, -(kFree + (mostIn - kFree) * bent), kFree + (mostOut - kFree) * bent);
  const float shin = std::hypot(at.x, at.z);
  if (s.out != wanted && shin > 1e-3f) {
    const float x = (aside + at.y * std::sin(s.out)) / std::cos(s.out);  // what the turn has to bring
    const float reach = shin * std::sin(kTurn);
    s.turn = std::atan2(at.z, at.x) + std::acos(std::clamp(x, -reach, reach) / shin);
    const float c = std::cos(s.turn), sn = std::sin(s.turn);
    s.ankle = {at.x * c + at.z * sn, at.y, -at.x * sn + at.z * c};
    if (std::fabs(x) > reach) s.out = outFor(s.ankle.x);
  } else {
    s.out = wanted;
  }
  const float c = std::cos(s.out), sn = std::sin(s.out);
  s.ankle = {s.ankle.x * c - s.ankle.y * sn, s.ankle.x * sn + s.ankle.y * c, s.ankle.z};
  return s;
}

// A turn of the hip as the pose has it, {x flexion, y twist, z abduction}
// (left leg), the twist less than a quarter turn; `twist` when the thigh is
// level and any will do.
Vector3 hipAngles(const Matrix& m, float twist) {
  const Vector3 ahead = dirOut(m, {0.0f, 0.0f, 1.0f});
  float y = std::hypot(ahead.x, ahead.z) > 1e-4f ? std::atan2(ahead.x, ahead.z) : twist;
  if (y > 0.5f * PI) y -= PI;
  if (y < -0.5f * PI) y += PI;
  const float x = std::atan2(ahead.y, ahead.x * std::sin(y) + ahead.z * std::cos(y));
  const Vector3 side = dirOut(mul(mul(MatrixRotateX(x), MatrixRotateY(-y)), m), {1.0f, 0.0f, 0.0f});
  return {x, y, std::atan2(side.y, side.x)};
}

LegSolution solveLegOnce(const Angles& a, bool left, Vector3 ankle, float yaw, float pitch, float hold, float clear, float stands,
                         float keeps = 1.0f, float hangs = 0.2f) {
  Matrix P = pelvisMatrix(a);
  int thigh = left ? kThighL : kThighR;
  Vector3 hip = Vector3Transform(Vector3Subtract(kJ[thigh], kJ[kPelvis]), P);
  Vector3 d0 = dirIn(P, Vector3Subtract(ankle, hip));
  Vector3 ahead = dirOut(P, {0.0f, 0.0f, 1.0f});
  float rel = wrapPi(yaw - std::atan2(ahead.x, ahead.z));
  // the right leg is worked out as the mirror image of a left one
  Matrix mp = P;
  float want = yaw;
  if (!left) {
    d0.x = -d0.x;
    rel = -rel;
    want = -yaw;
    mp.m4 = -mp.m4, mp.m8 = -mp.m8, mp.m1 = -mp.m1, mp.m2 = -mp.m2;
  }
  // knee from the hip-ankle distance (thigh 0.005,-0.42,0 and shin 0,-0.435,0)
  float d2 = Vector3LengthSqr(d0);
  float kn = std::acos(std::clamp((d2 - 0.36565f) / 0.3654f, std::cos(2.5f), std::cos(0.02f)));
  float ax = 0.005f, ay = -0.42f - 0.435f * std::cos(kn), az = -0.435f * std::sin(kn);
  float len = std::sqrt(ax * ax + ay * ay + az * az), dl = std::sqrt(d2);
  // The twist about the pelvis' vertical is the last rotation of the hip;
  // the abduction (first) and a leaning pelvis turn the foot a little as the
  // leg swings, so for a foot near the ground the twist is corrected until
  // the foot points the way asked (seen from above).
  //
  //
  // With the knee well bent (`bent`), though, a twist of the hip swings the
  // knee in and out more than it turns the foot, or turns it the other way:
  // there the foot turns with the shin, about its length, as far as a bent
  // knee lets it, and the hip does what is left. Down on his haunches, the
  // feet ahead of the hips (`deep`), the knee stays over the line from the hip
  // to the foot.
  const float asks = keeps * smooth01((hold - 0.3f) / 0.4f);  // (how much the foot has a heading to keep)
  const float bent = asks * smooth01((kn - 1.0f) / 0.7f);
  const float deep = bent * smooth01((d0.z / std::max(1e-4f, dl) - 0.45f) / 0.35f);
  const float shinTurn = 0.6f * bent;
  const float over = std::atan2(d0.x, std::max(1e-3f, d0.z));
  float ty = std::clamp(rel, -0.6f, 0.6f);
  ty += (std::clamp(over, -0.6f, 0.6f) - ty) * deep;
  const float tyLow = std::max(-0.6f, ty - 1.2f + 0.8f * bent), tyHigh = std::min(0.6f, ty + 1.2f - 0.8f * bent);
  const int passes = bent > 0.0f ? 5 : 3;
  float hx = 0.0f, hz = 0.0f, an = 0.0f, ar = 0.0f;
  LegSolution out, best;
  float bestErr = 1e9f, lastTy = 0.0f, lastHead = 0.0f;
  for (int it = 0;; ++it) {
    float c = std::cos(-ty), sn = std::sin(-ty);
    Vector3 d{d0.x * c + d0.z * sn, d0.y, -d0.x * sn + d0.z * c};
    if (dl > 1e-4f) d = Vector3Scale(d, len / dl);
    // to the side first (about the forward axis), then flexion (about the side axis)
    const LegSpread spread = spreadLeg({ax, ay, az}, kn, d.x, stands);
    hz = spread.out;
    hx = wrapPi(std::atan2(spread.ankle.z, spread.ankle.y) - std::atan2(d.z, d.y));
    Matrix legRot = mul(mul(MatrixRotateY(ty), MatrixRotateX(-hx)), MatrixRotateZ(hz));
    float twist = ty;
    if (spread.turn != 0.0f) {
      legRot = mul(legRot, MatrixRotateY(spread.turn));
      const Vector3 h = hipAngles(legRot, ty);
      hx = h.x, twist = h.y, hz = h.z;
    }
    // ankle: the foot pitched as asked, whatever the angle of the shin; the
    // shin turned about its length as far as it may be for the heading
    const Matrix bentShin = mul(mul(mp, legRot), MatrixRotateX(kn));
    float turned = 0.0f, head = 0.0f;
    for (int pass = 0;; ++pass) {
      Matrix shin = turned != 0.0f ? mul(bentShin, MatrixRotateY(turned)) : bentShin;
      Vector3 u = dirOut(shin, {0.0f, 1.0f, 0.0f}), w = dirOut(shin, {0.0f, 0.0f, 1.0f});
      float rr = std::max(1e-3f, std::hypot(u.y, w.y));
      out.wantAn = std::atan2(w.y, u.y) + std::asin(std::clamp(std::sin(pitch) / rr, -1.0f, 1.0f));
      out.shin = shin;
      float held = std::clamp(out.wantAn, -0.7f, 1.2f);
      an = hangs + (held - hangs) * hold;
      if (clear >= 0.0f) {
        // A point of the sole `z` ahead of the ankle is so high for an ankle
        // angle: ankle.y + far * cos(angle - lowest); it is off the grass as
        // far as `free` from that. The tip of the boot goes up to there, then
        // the heel does.
        auto off = [&](float z, bool up) {
          const float py = -0.081f, across = u.y * py + w.y * z, along = w.y * py - u.y * z;
          const float highest = std::atan2(along, across), share = (clear - ankle.y) / std::max(1e-3f, std::hypot(across, along));
          const float free = std::acos(std::clamp(share, -1.0f, 1.0f));
          if (std::fabs(wrapPi(an - highest)) <= free) return;
          float by = up ? an - (highest + free) : highest - free - an;
          by -= 2.0f * PI * std::floor(by / (2.0f * PI));
          an = std::clamp(up ? an - by : an + by, -0.7f, 1.2f);
        };
        off(0.205f, true);
        off(-0.055f, false);
      }
      // roll of the foot about its length: the sole level from side to side
      Matrix pitched = mul(shin, MatrixRotateX(an));
      // (the more it points down, up on its toes and off them, the less: it
      // goes the way the leg leans)
      Vector3 fx = dirOut(pitched, {1.0f, 0.0f, 0.0f}), fy = dirOut(pitched, {0.0f, 1.0f, 0.0f});
      const Vector3 foot = dirOut(pitched, {0.0f, 0.0f, 1.0f});
      const float level = std::hypot(foot.x, foot.z);
      ar = hold * std::clamp(smooth01((level - 0.2f) / 0.5f) * std::atan2(-fx.y, fy.y), -0.5f, 0.5f);
      out.hx = hx, out.ty = twist, out.hz = hz, out.kn = kn, out.an = an, out.ar = ar, out.tu = turned;
      // heading of the foot seen from above (only for one the leg stands over
      // and not so steep that it has none; up on its toes at the end of a step
      // of a run, the heel some 50 degrees up, it has: the toes stay where they
      // are). In the air, or steeper, it points by as much less the way asked
      // and by as much more where the leg takes it: let go of all at once, the
      // knee would swing over to another place in a frame. (It is how far the
      // foot is turned about the vertical, by its length and by the line
      // across its toes. By its length alone, a steep foot under a leg leaning
      // a little to the side pointed a right angle away from where the toes
      // are, and the knee went after it.)
      const Vector3 toes = Vector3Add(Vector3Scale(fx, std::cos(ar)), Vector3Scale(fy, std::sin(ar)));
      head = std::atan2(foot.x - toes.z, foot.z + toes.x);
      if (it == 0 && pass == 0) {
        const float kept = asks * smooth01((level - 0.2f) / 0.15f);
        if (kept <= 0.0f) return out;
        want = head + wrapPi(want - head) * kept;
      }
      if (pass == 3 || shinTurn <= 0.0f) break;
      const float to = std::clamp(turned + wrapPi(want - head), -shinTurn, shinTurn);
      if (std::fabs(to - turned) < 0.002f) break;
      turned = to;
    }
    float err = wrapPi(want - head);
    // (each pass has the angles of its own twist: the one that turns the
    // foot closest to the heading asked for is kept)
    if (std::fabs(err) <= bestErr) best = out, bestErr = std::fabs(err);
    if (it == passes || std::fabs(err) < 0.002f) break;
    // A leg below the hip turns the foot about as much as the twist; one
    // folded up in front of the body (the hip flexed past a right angle,
    // getting up from the ground) turns it less, or the other way. After
    // the first pass the step goes by how much the last one turned it,
    // damped where that was little (a large twist, the knee thrown out, for
    // a small turn of the foot). The first step of a bent leg is a short one,
    // to see that.
    float slope = it == 0 ? 1.0f - 2.2f * deep : wrapPi(head - lastHead) / (ty - lastTy);
    float step = 1.25f * err * slope / (slope * slope + 0.25f);
    if (it == 0) step = std::clamp(step, -1.2f + 1.14f * bent, 1.2f - 1.14f * bent);
    float next = std::clamp(ty + step, tyLow, tyHigh);
    if (next == ty) break;
    lastTy = ty, lastHead = head;
    ty = next;
  }
  return best;
}

// Points of the sole from the ankle (bind space of the left foot): the
// corners of the heel and of the toe box and the tip of the toes.
constexpr Vector3 kSole[] = {{kBootEdge, -0.081f, -0.055f}, {-kBootEdge, -0.081f, -0.055f}, {kBootEdge, -0.081f, 0.17f},
                             {-kBootEdge, -0.081f, 0.17f}, {0.0f, -0.081f, 0.205f}};

// The foot pitched by the ankle angle `an` from the shin and rolled level.
Matrix levelFoot(const Matrix& shin, float an) {
  Matrix pitched = mul(shin, MatrixRotateX(an));
  Vector3 fx = dirOut(pitched, {1.0f, 0.0f, 0.0f}), fy = dirOut(pitched, {0.0f, 1.0f, 0.0f});
  return mul(pitched, MatrixRotateZ(std::atan2(-fx.y, fy.y)));
}

void solveLeg(Angles& a, bool left, Vector3 ankle, float yaw, float pitch, float hold = 1.0f, float clear = -1.0f, float stands = 1.0f,
              float keeps = 1.0f, Vector3 over = {}, float hangs = 0.2f) {
  const bool planted = hold >= 0.999f && clear < 0.0f && keeps >= 0.999f;
  if (planted) over = {};
  else ankle = Vector3Add(ankle, over);
  LegSolution leg = solveLegOnce(a, left, ankle, yaw, pitch, hold, clear, stands, keeps, hangs);
  // A planted foot the ankle cannot turn as far as asked (a leg spread far
  // to the side, whose ankle turns the sole out only so far; a heel put down
  // with the shin already well forward; a deep lunge) stands on what touches
  // the grass, as a real one does: on its edge, on its heel, on its toes. It
  // turns about that point, which stays where the plan has it on the grass,
  // not about the ankle, which would push the point into the ground or lift
  // it, and slide the sole: the ankle goes over by as much. (Up on its toes
  // that is where they are with the foot pointing the way asked, whichever
  // way it does.)
  const float toes = smooth01((pitch - 0.35f) / 0.35f), way = left ? yaw : -yaw;
  for (int k = 0; planted && k < 4; ++k) {
    Matrix plan = levelFoot(leg.shin, leg.wantAn), now = mul(mul(leg.shin, MatrixRotateX(leg.an)), MatrixRotateZ(leg.ar));
    float ground = 1e9f;
    for (Vector3 c : kSole) ground = std::min(ground, dirOut(plan, c).y);
    // the point lowest as the foot is: on the grass, where the plan has it
    Vector3 move{};
    float lowest = 1e9f;
    for (Vector3 c : kSole) {
      Vector3 q = dirOut(now, c);
      if (q.y >= lowest) continue;
      lowest = q.y;
      Vector3 p = dirOut(plan, c);
      const float on = c.z * std::cos(pitch) + c.y * std::sin(pitch);
      p.x += (on * std::sin(way) + c.x * std::cos(way) - p.x) * toes;
      p.z += (on * std::cos(way) - c.x * std::sin(way) - p.z) * toes;
      move = {p.x - q.x, ground - q.y, p.z - q.z};
    }
    if (!left) move.x = -move.x;
    if (Vector3Distance(move, over) < 1e-4f) break;
    over = move;
    leg = solveLegOnce(a, left, Vector3Add(ankle, over), yaw, pitch, hold, clear, stands);
  }
  // ... and one in the air whose ankle does not turn the toes up as far as it
  // takes to clear the grass (the shin well over it) goes that much higher:
  // the knee bends for it.
  float up = 0.0f;
  for (int k = 0; k < 3 && clear >= 0.0f; ++k) {
    const Matrix now = mul(mul(leg.shin, MatrixRotateX(leg.an)), MatrixRotateZ(leg.ar));
    float low = 1e9f;
    for (Vector3 c : kSole) low = std::min(low, dirOut(now, c).y);
    const float lacks = clear - (ankle.y + up + low);
    if (lacks < 2e-4f) break;
    up += lacks;
    leg = solveLegOnce(a, left, {ankle.x, ankle.y + up, ankle.z}, yaw, pitch, hold, clear, stands, keeps, hangs);
  }
  (left ? a.hipL : a.hipR) = {leg.hx, leg.ty, leg.hz};
  (left ? a.knL : a.knR) = leg.kn;
  (left ? a.anL : a.anR) = leg.an;
  (left ? a.arL : a.arR) = leg.ar;
  (left ? a.tuL : a.tuR) = leg.tu;
  (left ? a.footL : a.footR).over = over;
}

// World point -> figure space of the body (x left, y up, z forward, metres
// of the 1.80 m figure).
Vector3 toFigure(const Body& b, float hs, Vector3 w) {
  float dx = w.x - b.pos.x, dz = w.z - b.pos.y;
  float c = std::cos(b.facing), sn = std::sin(b.facing);
  return {(dx * sn - dz * c) / hs, w.y / hs, (dx * c + dz * sn) / hs};
}

// Both legs solved to the feet of the pose (Angles::footL / footR).
void solveLegs(const Body& b, float hs, Angles& a) {
  auto figYaw = [&](float worldYaw) { return wrapPi(b.facing - worldYaw); };
  const Angles::Foot& l = a.footL;
  const Angles::Foot& r = a.footR;
  solveLeg(a, true, toFigure(b, hs, l.ankle), figYaw(l.yaw), l.pitch, l.hold, l.clear, l.stands, l.keeps, l.over, l.hangs);
  solveLeg(a, false, toFigure(b, hs, r.ankle), figYaw(r.yaw), r.pitch, r.hold, r.clear, r.stands, r.keeps, r.over, r.hangs);
}

// The legs `a.ik` of the way from the angles of the pose to the feet of
// the pose, solved from its pelvis.
void mixSolvedLegs(const Body& b, float hs, Angles& a) {
  Angles solved = a;
  solveLegs(b, hs, solved);
  float k = std::clamp(a.ik, 0.0f, 1.0f);
  a.hipL = lerp3(a.hipL, solved.hipL, k), a.hipR = lerp3(a.hipR, solved.hipR, k);
  a.knL += (solved.knL - a.knL) * k, a.knR += (solved.knR - a.knR) * k;
  a.anL += (solved.anL - a.anL) * k, a.anR += (solved.anR - a.anR) * k;
  a.arL += (solved.arL - a.arL) * k, a.arR += (solved.arR - a.arR) * k;
  a.tuL += (solved.tuL - a.tuL) * k, a.tuR += (solved.tuR - a.tuR) * k;
  a.footL.over = solved.footL.over, a.footR.over = solved.footR.over;
  a.clamp *= 1.0f - k;
}

// The knees of a pose, from the ones drawn last. With the hip and the foot
// where they are, a leg is free to point its knee more to one side or to the
// other, turning about the line between the two, and the way that suits the
// foot best may be another one from a picture to the next (a foot let go of,
// a leg folded up that turns over it). The knee goes over there like a limb
// with its weight; the hip and the foot stay where they are, and the shin
// turns about its length for the foot to go on pointing as it does. (Over a
// foot on the ground it stays behind no further than the ankle gives way with
// the sole flat on the grass.)
void steadyKnees(float dt, AnimState& s, Angles& a) {
  constexpr float kMost = 160.0f;     // m/s^2, at the knee
  constexpr float kSettles = 28.0f;   // 1/s: how fast it gets there
  constexpr float kFootGoes = 0.5f;   // rad: how far the shin turns for the foot
  constexpr float kThere = 0.002f;    // rad
  for (size_t i = 0; i < 2; ++i) {
    // (the right leg as the mirror image of a left one)
    Vector3& hip = i == 0 ? a.hipL : a.hipR;
    const float kn = i == 0 ? a.knL : a.knR;
    float &an = i == 0 ? a.anL : a.anR, &ar = i == 0 ? a.arL : a.arR, &tu = i == 0 ? a.tuL : a.tuR;
    AnimState::Knee& knee = s.knee[i];
    const Matrix thigh = mul(mul(MatrixRotateY(hip.y), MatrixRotateX(-hip.x)), MatrixRotateZ(hip.z));
    const Matrix shin = mul(thigh, MatrixRotateX(kn));
    const Vector3 at = dirOut(thigh, {0.005f, -0.42f, 0.0f}), ankle = Vector3Add(at, dirOut(shin, {0.0f, -0.435f, 0.0f}));
    const Vector3 line = Vector3Normalize(ankle);
    // (which way it points about the line, from straight ahead)
    Vector3 ahead = Vector3CrossProduct(line, {1.0f, 0.0f, 0.0f});
    const float flat = Vector3Length(ahead);
    if (flat < 0.2f) {
      knee.known = false;
      continue;
    }
    ahead = Vector3Scale(ahead, 1.0f / flat);
    const Vector3 across = Vector3CrossProduct(line, ahead);
    const Vector3 out = Vector3Subtract(at, Vector3Scale(line, Vector3DotProduct(at, line)));
    const float want = std::atan2(Vector3DotProduct(out, across), Vector3DotProduct(out, ahead));
    if (!knee.known) {
      knee = {want, 0.0f, want, true};
      continue;
    }
    if (dt < 1e-5f) continue;
    const float most = kMost * dt * dt / std::max(0.02f, Vector3Length(out));
    const float goesOn = knee.at + knee.rate * dt;
    float now = want;
    if (std::fabs(wrapPi(knee.at - knee.want)) > kThere || std::fabs(wrapPi(want - goesOn)) > most) {
      // (critically damped towards the way asked for, which goes on turning;
      // taken as soon as it was within reach, it went past it)
      const float asked = std::clamp(wrapPi(want - knee.want) / dt, -12.0f, 12.0f);
      const float off = wrapPi(knee.at - want + asked * dt), rate = knee.rate - asked, x = kSettles * dt;
      const float left = (off + (rate + kSettles * off) * dt) / (1.0f + x + 0.48f * x * x + 0.235f * x * x * x);
      now = goesOn + std::clamp(wrapPi(want + left - goesOn), -most, most);
    }
    // the leg with the knee so far over from where the pose has it, and
    // whether shin and ankle turn as far as the foot asks of them then
    const Matrix foot = mul(mul(mul(shin, MatrixRotateY(tu)), MatrixRotateX(an)), MatrixRotateZ(ar));
    struct Swung {
      Vector3 hip;
      float tu, an, ar;
      bool holds;
    };
    auto swung = [&](float over) {
      const Matrix turned = mul(MatrixRotate(line, over), thigh);
      Swung l{hipAngles(turned, hip.y), tu, an, ar, true};
      Matrix rest = mul(MatrixTranspose(mul(turned, MatrixRotateX(kn))), foot);
      auto within = [&](float to, float low, float high) {
        l.holds = l.holds && to > low - kThere && to < high + kThere;
        return std::clamp(to, low, high);
      };
      const Vector3 toes = dirOut(rest, {0.0f, 0.0f, 1.0f});
      if (std::hypot(toes.x, toes.z) > 0.1f) l.tu = within(std::atan2(toes.x, toes.z), tu - kFootGoes, tu + kFootGoes);
      rest = mul(MatrixRotateY(-l.tu), rest);
      const Vector3 z = dirOut(rest, {0.0f, 0.0f, 1.0f}), y = dirOut(rest, {0.0f, 1.0f, 0.0f});
      l.an = within(std::atan2(-z.y, z.z), -0.7f, 1.2f);
      l.ar = within(std::atan2(-y.x, std::hypot(y.y, y.z)), -0.5f, 0.5f);
      return l;
    };
    float over = wrapPi(now - want);
    if (std::fabs(over) >= 1e-4f) {
      Swung l = swung(over);
      const Angles::Foot& on = i == 0 ? a.footL : a.footR;
      if (!l.holds && a.ik >= 1.0f && on.hold >= 0.999f && on.clear < 0.0f) {
        float good = 0.0f, bad = over;
        for (int half = 0; half < 8; ++half) {
          const float mid = 0.5f * (good + bad);
          (swung(mid).holds ? good : bad) = mid;
        }
        over = good, now = want + over, l = swung(over);
      }
      hip = l.hip, tu = l.tu, an = l.an, ar = l.ar;
    }
    knee.rate = wrapPi(now - knee.at) / dt;
    knee.at = wrapPi(now);
    knee.want = want;
  }
}

// How the body speeds up, brakes and turns (AnimState::accel), from one pose
// to the next. A jump of the velocity is not the work of his legs: a contact
// (he gives way to it: stagger), or a body put somewhere else.
void feelAccel(const Body& b, float dt, AnimState& s) {
  if (dt > 1e-4f) {
    Vector2 now{(b.vel.x - s.lastVel.x) / dt, (b.vel.y - s.lastVel.y) / dt};
    const float size = std::hypot(now.x, now.y);
    if (!s.velKnown || size > 40.0f || b.hitAge < dt + 1.5f * match::kDt) now = s.velKnown ? s.accel : Vector2{0.0f, 0.0f};
    else if (size > 11.0f) now = {now.x * 11.0f / size, now.y * 11.0f / size};
    const float k = approach(9.0f, dt);
    s.accel = {s.accel.x + (now.x - s.accel.x) * k, s.accel.y + (now.y - s.accel.y) * k};
  }
  s.turning += (std::min(12.0f, std::fabs(b.turn)) - s.turning) * approach(14.0f, dt);
  s.lastVel = b.vel;
  s.velKnown = true;
}

// A contact taken on his feet (stagger): the trunk swings over the legs. A
// push up on his body carries the chest the way it went; low on the legs it
// holds them back and the chest goes on the way he was running. The trunk
// swings back like a spring with little damping (once past upright, slightly):
// the exact motion of one, whatever the frame rate.
constexpr float kSwayRate = 6.5f;      // rad/s
constexpr float kSwayDamping = 0.5f;   // of the critical
constexpr float kSwayMax = 0.62f;      // rad
void feelContact(const Body& b, float dt, AnimState& s) {
  const bool fresh = s.init && b.hitAge < s.contactAge && b.hitAge < 0.12f;
  s.contactAge = b.hitAge;
  const bool upright = b.act != Act::Fall && b.act != Act::GetUp && b.act != Act::Slide && b.act != Act::GkDive;
  if (!upright) {
    s.sway = s.swayVel = Vector2{0.0f, 0.0f};
    return;
  }
  if (fresh) {
    const float speed = std::hypot(b.vel.x, b.vel.y);
    const float high = std::clamp((b.hitHeight - 0.2f) / 0.45f, 0.0f, 1.0f);
    const float low = std::clamp((0.45f - b.hitHeight) / 0.35f, 0.0f, 1.0f);
    const float along = speed > 0.1f ? 5.2f * low * b.stumble * std::min(1.0f, speed / 5.5f) / speed : 0.0f;
    s.swayVel = {s.swayVel.x + 1.35f * high * b.hitPush.x + along * b.vel.x, s.swayVel.y + 1.35f * high * b.hitPush.y + along * b.vel.y};
  }
  if (dt <= 0.0f) return;
  const float wd = kSwayRate * std::sqrt(1.0f - kSwayDamping * kSwayDamping);
  const float e = std::exp(-kSwayDamping * kSwayRate * dt), c = std::cos(wd * dt), sn = std::sin(wd * dt);
  auto swing = [&](float& x, float& v) {
    const float k = (v + kSwayDamping * kSwayRate * x) / wd;
    const float nx = e * (x * c + k * sn);
    v = e * (v * c - (kSwayDamping * v + kSwayRate * x) * kSwayRate / wd * sn);
    x = nx;
  };
  swing(s.sway.x, s.swayVel.x);
  swing(s.sway.y, s.swayVel.y);
  const float far = std::hypot(s.sway.x, s.sway.y);
  if (far > kSwayMax) s.sway = {s.sway.x * kSwayMax / far, s.sway.y * kSwayMax / far};
}

// His own way of moving, from the figure's seed: nobody runs quite like
// another. How wide apart his feet come down and how high he holds his chin;
// the rest he has from the captured people (motion::wayOf), or, without
// them, small differences in how hard the arms swing, how bent they are and
// how far out the elbows go, how much the trunk leans and turns.
constexpr float kHipsMost = 0.6f;    // rad: the hips turned this far from the chest running
constexpr float kTwistMost = 0.75f;  // ... and with the shoulders turned the other way, to look
struct Manner {
  float swing, elbow, out, lean, twist, width, chin;
};
Manner mannerOf(uint32_t seed) {
  auto r = [&](uint32_t k) { return 2.0f * gfx::hash01(seed * 2654435761u + 97u * k) - 1.0f; };
  return {1.0f + 0.2f * r(1), 0.24f * r(2), 0.055f * r(3), 0.035f * r(4), 1.0f + 0.28f * r(5), 0.011f * r(6), 0.03f * r(7)};
}

// The body above the legs by the formulas of the game, for want of the
// captured movement: `swing` + the left leg ahead of the right one.
motion::Upper typicalUpper(const Manner& own, float speed, float run, float swing) {
  motion::Upper u;
  u.pelvis.y = -0.14f * swing * (1.0f - 0.4f * run);
  u.spine = {0.03f + 0.016f * speed + own.lean, 0.26f * swing * (0.6f + 0.4f * run) * own.twist, 0.0f};
  // (running the elbow goes further behind him than ahead: the hands come up
  // to the chest at a jog, to the chin in a sprint)
  const float quick = std::clamp((speed - 2.5f) / 6.5f, 0.0f, 1.0f), ahead = Lerp(0.35f, 0.95f, quick), behind = Lerp(0.60f, 0.95f, quick);
  const float middle = Lerp(0.05f, 0.5f * (ahead - behind), run), far = Lerp(0.3f + 0.078f * speed, 0.5f * (ahead + behind), run) * own.swing;
  const float out = 0.10f + 0.05f * run + 0.06f * std::clamp(speed / 8.0f, 0.0f, 1.0f) + own.out * run;
  u.shL = {middle - far * swing, 0.0f, out}, u.shR = {middle + far * swing, 0.0f, out};
  const float bent = 0.22f + (1.15f + own.elbow) * run;
  u.elL = bent + 0.35f * run * std::max(0.0f, -swing), u.elR = bent + 0.35f * run * std::max(0.0f, swing);
  return u;
}

Vector3 fromFigure(const Body& b, float hs, Vector3 f);

// Walking, running, turning and standing. The feet come from the gait
// (planted in the world while on the ground); the legs are solved to them
// and the pelvis, the trunk and the arms move with the stride, as those of
// captured people do (render/Motion.hpp).
void locomotion(const Body& b, const FigureStyle& st, float time, float dt, AnimState& s, Angles& a) {
  Vector2 fwd{std::cos(b.facing), std::sin(b.facing)};
  float speed = std::hypot(b.vel.x, b.vel.y);
  float cf = speed > 0.05f ? (b.vel.x * fwd.x + b.vel.y * fwd.y) / speed : 1.0f;
  float hs = st.heightScale;
  // keeper ready stance when standing still or shuffling sideways (running
  // forwards or backwards he straightens up)
  float keeper = 0.0f;
  if (st.role == FigureRole::Keeper && st.readyStance && !b.holdingBall && b.act != Act::PlaceBall)
    keeper = 0.85f * (1.0f - std::clamp(speed * std::fabs(cf) / 2.5f, 0.0f, 1.0f)) * (1.0f - std::clamp((speed - 3.0f) / 1.5f, 0.0f, 1.0f));
  if (s.gait.init) keeper = s.guard + (keeper - s.guard) * approach(9.0f, dt);
  s.guard = keeper;
  // The lean of the whole body against the way it speeds up, brakes or
  // turns (+ ahead, + to his left), as the force of the legs asks for: upright
  // he would fall over backwards driving off, forwards braking, outwards in a
  // turn.
  const float aAhead = s.accel.x * fwd.x + s.accel.y * fwd.y, aLeft = s.accel.x * fwd.y - s.accel.y * fwd.x;
  const float leanAhead = std::atan(aAhead / 9.81f), leanLeft = std::atan(aLeft / 9.81f);
  const float drive = std::max(0.0f, leanAhead), brake = std::max(0.0f, -leanAhead);
  // Off his stride after a contact (feelContact): how far the chest is ahead
  // of the legs and to his left, and how much of his balance it takes.
  const float swayAhead = s.sway.x * fwd.x + s.sway.y * fwd.y, swayLeft = s.sway.x * fwd.y - s.sway.y * fwd.x;
  const float shaken = std::clamp(std::hypot(s.sway.x, s.sway.y) / 0.35f, 0.0f, 1.0f);
  // Shoulder to shoulder with an opponent (Body::jostle), out of breath.
  const float leaning = std::clamp(std::fabs(b.jostle) / 0.085f, 0.0f, 1.0f);
  const float spent = std::clamp(b.tired, 0.0f, 1.0f);
  const Manner own = mannerOf(st.seed);
  gait::Options opt;
  // (the feet go after the chest, to get under it again)
  opt.accel = {s.accel.x - 5.5f * s.sway.x, s.accel.y - 5.5f * s.sway.y};
  opt.width = 0.07f * keeper + 0.04f * shaken + 0.03f * leaning + own.width;
  // (a hard brake or cut is made with the hips low, and so is a quick turn:
  // the knees bent, the legs free to go round)
  opt.crouch = 0.13f * keeper + (b.hasBall ? 0.02f : 0.0f) + 0.07f * brake + 0.05f * std::fabs(leanLeft) +
               0.035f * std::clamp((s.turning - 1.5f) / 5.0f, 0.0f, 1.0f) + 0.06f * shaken + 0.03f * leaning;
  opt.sink = std::clamp(0.4f + 0.6f * b.mass / 75.0f, 0.8f, 1.25f);
  opt.stepScale = (b.hasBall ? 0.88f : 1.0f) * std::clamp(b.stepScale, 0.4f, 1.0f) * (1.0f - 0.22f * shaken);
  // Running turned to the play the hips go with the legs, the way he runs,
  // and the chest stays on it: nobody runs with the legs going aslant under
  // the hips. Going back they are turned to the line he goes along as well;
  // stepping sideways he is square to the play. (+ to his left)
  const Vector2 goesTo = gait::wayNext(s.gait, b, dt);
  const float off = speed > 0.05f || s.gait.stepping ? wrapPi(b.facing - std::atan2(goesTo.y, goesTo.x)) : 0.0f;
  {
    const float line = off > 0.5f * PI ? off - PI : off < -0.5f * PI ? off + PI : off;
    const float most = std::min(std::fabs(line), kHipsMost * (0.5f * PI - std::fabs(line)) / (0.5f * PI - kHipsMost));
    const float want = std::copysign(most, line) * smooth01((speed - 0.4f) / 0.9f);
    opt.hips = s.gait.init ? s.gait.hips + (want - s.gait.hips) * approach(9.0f, dt) : want;
  }
  const float hips = opt.hips;
  const float intoTurn = 0.66f * leanLeft;
  opt.roll = intoTurn + 0.42f * swayLeft + b.jostle;  // (a.body.z, in the end)
  // His stride above the legs at this pace, the way he goes (cos(off - hips):
  // stepping sideways the hips and the arms hardly turn). The arms go over
  // from a walk to a run, and back, in a moment.
  const float pace = gait::shapeNext(s.gait, b, hs, dt), onward = std::cos(off - hips);
  {
    const float runs = smooth01((pace - 1.9f) / 0.5f);
    s.carriage = s.gait.init ? s.carriage + (runs - s.carriage) * approach(9.0f, dt) : runs;
  }
  const motion::Way way = motion::wayOf(st.seed);
  const motion::Stride stride = motion::strideOf(way, pace, s.carriage, onward, gait::duty(pace));
  opt.stepScale *= Lerp(way.walkTime, way.runTime, gait::runAmount(pace));
  opt.bounce = way.bounce;
  opt.turns = stride.turns(), opt.lists = stride.lists();
  for (auto* sway : {&opt.turns, &opt.lists})
    for (float& k : *sway) k *= std::clamp(pace / 0.6f, 0.0f, 1.0f);
  const bool known = s.gait.init;
  gait::Plan g = gait::update(s.gait, b, hs, dt, opt);
  s.plan = g;
  float run = g.run;
  float moving = g.stepping ? std::clamp(g.speed / 0.6f, 0.0f, 1.0f) : 0.0f;
  // (the hips go with the legs from the first step; the trunk and the arms
  // that hung take the stride up, and let it go again, in the time of a step)
  if (known) {
    constexpr float kTakesUp = 13.0f;  // rad/s, critically damped
    const float over = s.stride - moving, push = (s.strideVel + kTakesUp * over) * dt, left = std::exp(-kTakesUp * dt);
    s.strideVel = (s.strideVel - kTakesUp * push) * left, s.stride = moving + (over + push) * left;
  } else {
    s.stride = moving, s.strideVel = 0.0f;
  }
  const float strides = s.stride;
  motion::Upper u;
  if (motion::ready()) {
    u = stride.at(s.gait.phase);
  } else {
    // + the left leg ahead of the right one: the left foot lands at whole
    // strides, the right one half a stride later
    u = typicalUpper(own, pace * hs, run, onward * std::cos(2.0f * PI * s.gait.phase));
  }

  // Pelvis: its height from the gait, turning and listing with the legs.
  a.offset.y = g.pelvis;
  a.offset.x = u.side * moving * std::cos(hips);
  a.offset.z = -u.side * moving * std::sin(hips);
  a.pelvis = {u.pelvis.x * moving, hips + u.pelvis.y * moving, u.pelvis.z * moving};
  // Trunk: the way he carries it, the whole body into the lean (driving off
  // the chest goes ahead too; braking he sits back, the trunk curled over the
  // hips), the shoulders turning against the hips, the head held up, looking
  // ahead and level whatever the trunk does. (With the ball in his hands in
  // front of his chest he does not throw the trunk ahead, over it, and walks
  // more upright behind it.)
  const float upright = b.holdingBall ? smooth01((match::hold::path(b, st.role == FigureRole::Keeper, hs).local.y - 0.45f) / 0.55f) : 0.0f;
  const float goes = drive * (1.0f - 0.85f * upright);
  a.body.x = 0.55f * goes - 0.34f * brake;
  a.spine.x = Lerp(0.03f, u.spine.x, strides) * (1.0f - 0.5f * upright) + 0.22f * goes + 0.16f * brake + 0.07f * spent * strides;
  a.spine.y = -hips + u.spine.y * strides;
  a.body.z = intoTurn;
  a.spine.z = u.spine.z * strides + 0.22f * a.body.z;  // (+ to his right: the chest a little less into the turn)
  a.head.x = -0.85f * (a.pelvis.x + a.spine.x) - 0.7f * a.body.x + own.chin + 0.07f * spent;
  a.head.y = -0.85f * (a.spine.y + a.pelvis.y);
  a.head.z = 0.5f * a.body.z - 0.85f * (u.spine.z * strides + u.pelvis.z * moving);
  // Arms: swinging against the legs; short of breath they hang lower and
  // swing less; a keeper ready for the shot has them ready (below).
  {
    const float swings = strides * (1.0f - 0.8f * keeper), lower = 0.3f * spent * run;
    auto arm = [&](Vector3& sh, float& el, Vector3 of, float bent) {
      sh = {Lerp(0.02f, of.x * (1.0f - 0.12f * spent), swings), of.y * swings, Lerp(0.10f, of.z, swings)};
      el = Lerp(0.22f, bent - lower, swings);
    };
    arm(a.shL, a.elL, u.shL, u.elL);
    arm(a.shR, a.elR, u.shR, u.elR);
  }
  // braking and cutting the arms go out for the balance, the one outside the
  // turn the most
  const float poise = std::clamp((std::hypot(aAhead < 0.0f ? aAhead : 0.0f, aLeft) - 1.5f) / 6.0f, 0.0f, 1.0f);
  const float outer = std::clamp(aLeft / 6.0f, -1.0f, 1.0f);  // + the right arm
  a.shL.z += poise * (0.24f + 0.24f * std::max(0.0f, -outer));
  a.shR.z += poise * (0.24f + 0.24f * std::max(0.0f, outer));
  // Off his stride: the chest over the legs the way the contact sent it, the
  // head held back up, the arms thrown out for the balance (more on the side
  // he goes to, and ahead of him pitching forward).
  if (shaken > 0.0f) {
    a.body.x += 0.42f * swayAhead;
    a.spine.x += 0.62f * swayAhead;
    a.head.x -= 0.62f * swayAhead;
    a.body.z += 0.42f * swayLeft;
    a.spine.z -= 0.5f * swayLeft;
    a.head.z += 0.6f * swayLeft;
    const float ahead = std::clamp(swayAhead / 0.35f, 0.0f, 1.0f), toLeft = std::clamp(swayLeft / 0.35f, -1.0f, 1.0f);
    a.shL.z += shaken * (0.5f + 0.4f * std::max(0.0f, toLeft));
    a.shR.z += shaken * (0.5f + 0.4f * std::max(0.0f, -toLeft));
    a.shL.x += 0.45f * ahead;
    a.shR.x += 0.45f * ahead;
    a.elL += (0.45f - a.elL) * 0.6f * shaken;
    a.elR += (0.45f - a.elR) * 0.6f * shaken;
  }
  // Shoulder to shoulder: the trunk against the other's, the near arm bent
  // between the two of them, the far one out for the balance.
  if (leaning > 0.0f) {
    const bool left = b.jostle > 0.0f;
    a.body.z += b.jostle;
    a.head.z += 0.6f * b.jostle;
    Vector3 &nearArm = left ? a.shL : a.shR, &farArm = left ? a.shR : a.shL;
    float& nearElbow = left ? a.elL : a.elR;
    nearArm.x += (0.35f - nearArm.x) * 0.75f * leaning;
    nearArm.z += (0.16f - nearArm.z) * 0.75f * leaning;
    nearElbow += (1.75f - nearElbow) * 0.75f * leaning;
    farArm.z += 0.38f * leaning;
  }
  // Standing: breathing (harder and quicker short of breath) and the weight
  // going from one foot to the other.
  float idle = 1.0f - moving;
  s.breath += dt * 3.1f * spent;
  const float br = std::sin(time * 1.7f + s.idlePhase + s.breath);
  if (idle > 0.0f || spent > 0.0f) {
    a.spine.x += (0.02f * idle + 0.045f * spent * (0.35f + 0.65f * idle)) * br;
    a.shL.z += (0.03f + 0.035f * spent) * br * idle;
    a.shR.z += (0.03f + 0.035f * spent) * br * idle;
  }
  if (idle > 0.0f) {
    a.spine.x += 0.06f * spent * idle;
    float shift = std::sin(time * 0.6f + s.idlePhase * 1.7f) * idle;
    a.pelvis.z += 0.03f * shift;
    a.offset.x += 0.012f * shift;
  }
  // Keeper ready stance: hips flexed, leaning in, hands out (the gait lowers
  // the pelvis and widens the feet).
  if (keeper > 0.0f) {
    a.pelvis.x += 0.25f * keeper;
    a.spine.x += 0.12f * keeper;
    a.head.x -= 0.3f * keeper;
    a.shL.z += 0.42f * keeper;
    a.shR.z += 0.42f * keeper;
    a.shL.x += 0.3f * keeper;
    a.shR.x += 0.3f * keeper;
    a.elL += 0.5f * keeper;
    a.elR += 0.5f * keeper;
  }
  if (b.hasBall) {
    // arms out to keep the balance on the ball
    a.shL.z += 0.12f + 0.16f * moving;
    a.shR.z += 0.12f + 0.16f * moving;
  }
  // Legs on the feet of the gait. In the air a leg turns at the hip, from how
  // far it was turned out as the foot left the grass to how far it is as it
  // comes down, and the foot goes with it: only near the two ends does it
  // point where the gait has it (held to a heading all the way, a leg folded
  // up would throw its knee about for it).
  a.footL = {g.ankle[0], g.yaw[0], g.pitch[0], g.hold[0], g.clear[0], g.stands[0]};
  a.footR = {g.ankle[1], g.yaw[1], g.pitch[1], g.hold[1], g.clear[1], g.stands[1]};
  const Matrix hip = pelvisMatrix(a);
  const Vector3 front = dirOut(hip, {0.0f, 0.0f, 1.0f});
  const float facesTo = b.facing - std::atan2(front.x, front.z);
  for (size_t i = 0; i < 2; ++i) {
    const bool air = g.stepping && !g.planted[i];
    if (air && !s.inAir[i]) {
      Angles last;
      std::memcpy(static_cast<void*>(&last), s.last.data(), sizeof(Angles));
      s.liftTurn[i] = s.drawn[0].turn[i];
      s.liftOver[i] = (i == 0 ? last.footL : last.footR).over;
    }
    s.inAir[i] = air;
    if (!air) continue;
    Angles::Foot& f = i == 0 ? a.footL : a.footR;
    const float u = g.swing[i], out = i == 0 ? -1.0f : 1.0f;
    const float then = std::clamp(out * wrapPi(g.landYaw[i] - facesTo), -0.6f, 0.6f);
    const float with = facesTo + out * (s.liftTurn[i] + (then - s.liftTurn[i]) * smooth01(u));
    f.hangs = g.hangs[i];
    f.keeps = std::max(1.0f - smooth01(u / 0.2f), smooth01((u - 0.75f) / 0.25f));
    f.yaw = with + f.keeps * wrapPi(f.yaw - with);
    f.over = Vector3Scale(s.liftOver[i], 1.0f - smooth01(u / 0.5f));
    // (he turned over that foot, or leans a long way: on its way it comes in
    // to where the leg goes with ease, not further out from the hip nor
    // further across than so much of how far down it is)
    constexpr float kOut = 0.50f, kAcross = 0.30f, kSoft = 0.12f;
    const Vector3 at = Vector3Transform(Vector3Subtract(kJ[i == 0 ? kThighL : kThighR], kJ[kPelvis]), hip);
    Vector3 leg = dirIn(hip, Vector3Subtract(toFigure(b, hs, f.ankle), at));
    const float down = std::max(0.2f, -leg.y), aside = -out * leg.x / down;
    const float over = aside > 0.0f ? aside - kOut : -kAcross - aside;
    if (over > 0.0f) {
      const float back = (over - kSoft * std::tanh(over / kSoft)) * smooth01(u / 0.5f) * (1.0f - smooth01((u - 0.6f) / 0.4f));
      leg.x -= (leg.x > 0.0f ? back : -back) * down;
      const Vector3 in = fromFigure(b, hs, Vector3Add(at, dirOut(hip, leg)));
      f.ankle = {in.x, f.ankle.y, in.z};  // (as high as it was)
      s.plan.ankle[i] = s.gait.feet[i].ankleNow = f.ankle;
    }
  }
  a.ik = 1.0f;
  solveLegs(b, hs, a);
  a.clamp = 0.0f;
}

// ---------------------------------------------------------------------------
// Kicks and standing tackles: one foot carries the body, put down where the
// ball will be and kept there on the grass; the other leg swings along a
// path of the body, solved like the legs of the gait. Once the ball is
// struck (or the tackle is in) the gait goes on from those two feet.
// ---------------------------------------------------------------------------
// World point of a point of figure space of the body (the inverse of toFigure).
Vector3 fromFigure(const Body& b, float hs, Vector3 f) {
  float c = std::cos(b.facing), sn = std::sin(b.facing);
  return {b.pos.x + (f.x * sn + f.z * c) * hs, f.y * hs, b.pos.y + (-f.x * c + f.z * sn) * hs};
}

using strike::strikeIn;
using strike::struckAt;
using strike::swingPhase;
using strike::woundUp;

// The feet as the last picture had them, and how they move: a kick or a
// tackle goes on from there. (Nothing drawn before: as he stands.)
std::array<strike::FootNow, 2> feetNow(const Body& b, float hs, bool first, const AnimState& s) {
  std::array<strike::FootNow, 2> out;
  if (first) {
    const gait::Stance st = gait::stance(b.pos, b.facing, hs);
    for (size_t i = 0; i < 2; ++i) {
      out[i].at = st.at[i];
      out[i].ankle = gait::rollAnkle(st.at[i], st.yaw[i], 0.0f, hs);
      out[i].hip = fromFigure(b, hs, kJ[i == 0 ? kThighL : kThighR]);
      out[i].hips.at = b.facing;
      out[i].yaw.at = st.yaw[i];
      out[i].planted = true;
    }
    return out;
  }
  const AnimState::Drawn &now = s.drawn[0], &was = s.drawn[1];
  auto place = [&](const AnimState::Drawn& d, int bone) {
    Body x = s.body;
    x.pos = d.pos, x.facing = d.facing;
    return fromFigure(x, hs, origin(d.bones[static_cast<size_t>(bone)]));
  };
  const float per = now.dt > 1e-5f ? 1.0f / now.dt : 0.0f;
  auto hipsOf = [](const AnimState::Drawn& d) {
    const Vector3 f = dirOut(d.bones[kPelvis], {0.0f, 0.0f, 1.0f});
    return d.facing - std::atan2(f.x, f.z);
  };
  Angles last;
  std::memcpy(static_cast<void*>(&last), s.last.data(), sizeof(Angles));
  for (size_t i = 0; i < 2; ++i) {
    strike::FootNow& f = out[i];
    const int foot = i == 0 ? kFootL : kFootR, thigh = i == 0 ? kThighL : kThighR;
    f.ankle = place(now, foot), f.hip = place(now, thigh);
    f.vel = Vector3Scale(Vector3Subtract(f.ankle, place(was, foot)), per);
    f.hipVel = Vector3Scale(Vector3Subtract(f.hip, place(was, thigh)), per);
    if (per <= 0.0f) f.vel = f.hipVel = {b.vel.x, 0.0f, b.vel.y};
    auto way = [&](float at, float before) { return strike::Way{at, std::clamp(wrapPi(at - before) * per, -20.0f, 20.0f)}; };
    f.hips = way(hipsOf(now), hipsOf(was));
    f.turn = way(now.turn[i], was.turn[i]);
    f.yaw = way(now.yaw[i], was.yaw[i]);
    f.pitch = way(now.pitch[i], was.pitch[i]);
    const Angles::Foot& l = i == 0 ? last.footL : last.footR;
    if (last.ik > 0.0f) f.hold = l.hold, f.stands = l.stands;
    // (on the grass, where the gait has it)
    const gait::Foot& g = s.gait.feet[i];
    if (s.gait.init && g.planted && g.shift <= 0.0f && Vector3Distance(f.ankle, g.ankleNow) < 0.02f) {
      f.planted = true;
      f.at = g.at;
      f.yaw = {g.yaw, 0.0f};
      f.pitch = {g.pitchNow, 0.0f};
      f.vel = {0.0f, 0.0f, 0.0f};
    }
  }
  return out;
}

// The pelvis (its offset) as the ball is met, the trunk as `then` has it:
// behind the ball, low enough for the leg that carries him to reach its foot,
// the other one going through the ball with the knee a little bent.
Vector3 pelvisAtBall(Angles then, const strike::State& k) {
  const Vector2 f{std::cos(k.aim.facing), std::sin(k.aim.facing)};
  auto figure = [&](Vector3 p) { return Vector3{p.x * f.y - p.z * f.x, p.y, p.x * f.x + p.z * f.y}; };
  const std::array<Vector3, 2> foot{figure({k.aim.plant.x, 0.081f, k.aim.plant.y}), figure(k.aim.ankle)};  // that carries him, that kicks
  then.offset = {0.0f, -0.05f, -0.05f};
  for (int pass = 0; pass < 12; ++pass) {
    for (size_t i : {size_t{1}, size_t{0}}) {
      const bool left = (i == 0) == (k.plant == 0);
      const Vector3 hip = Vector3Transform(Vector3Subtract(kJ[left ? kThighL : kThighR], kJ[kPelvis]), pelvisMatrix(then));
      const Vector3 leg = Vector3Subtract(foot[i], hip);
      const float l = std::max(0.1f, Vector3Length(leg)), least = i == 0 ? 0.72f : 0.755f, most = i == 0 ? 0.835f : 0.82f;
      const float off = l > most ? l - most : l < least ? l - least : 0.0f;
      then.offset = Vector3Add(then.offset, Vector3Scale(leg, 0.6f * off / l));
    }
    then.offset = {std::clamp(then.offset.x, -0.14f, 0.14f), std::clamp(then.offset.y, -0.17f, 0.0f), std::clamp(then.offset.z, -0.16f, 0.22f)};
  }
  return then.offset;
}

// The trunk, the hips and the arms of a kick at phase `ph` (0..1 the wind-up,
// 1..2 the follow-through), from `a` as he runs or stands: the arm on the
// other side out for balance, the trunk over the ball (or back for a lofted
// ball), the hip of the kicking leg back first and then on round with it.
void kickTrunk(const Body& b, const strike::State& k, float ph, Angles& a) {
  const bool right = k.plant == 0;
  const strike::KickStyle s = strike::styleOf(b, right);
  const float side = right ? -1.0f : 1.0f;  // figure x of the kicking leg
  // (there is hardly the time to throw the arms out for a quick pass)
  const float size = std::clamp(k.total / 0.24f, 0.55f, 1.0f);
  const Vector3 offset = a.offset;
  const float hips = a.pelvis.y, square = wrapPi(k.aim.facing - k.aim.hips);
  a.pelvis.y = ph <= 1.0f ? hips + (square - hips) * smooth01(ph) + side * 0.22f * size * std::sin(PI * smooth01(ph))
                          : square + (hips - square) * smooth01((ph - 1.0f) / 0.9f) - side * 0.25f * size * std::sin(PI * std::min(1.0f, ph - 1.0f));
  a.body.z = -side * (0.06f + 0.10f * std::clamp(s.pitch / 0.75f, 0.0f, 1.0f)) * keys(ph, {{0.0f, 0.0f}, {1.0f, 1.0f}, {2.0f, 0.2f}});
  a.spine.x = keys(ph, {{0.0f, 0.06f}, {0.6f, -0.02f + 0.5f * s.lean}, {1.0f, s.lean}, {1.4f, s.lean + 0.06f}, {2.0f, 0.08f}});
  a.spine.y = -0.7f * a.pelvis.y - side * size * keys(ph, {{0.0f, 0.0f}, {0.6f, 0.15f}, {1.0f, 0.0f}, {1.4f, -0.12f}, {2.0f, 0.0f}});
  a.spine.z = 0.5f * a.body.z;
  a.head.x = -0.5f * a.spine.x + 0.15f;  // eyes on the ball
  a.head.y = -0.6f * (a.spine.y + a.pelvis.y);
  a.head.z = 0.5f * a.body.z;
  const Vector3 far{keys(ph, {{0.0f, 0.2f}, {0.6f, 0.45f}, {1.0f, 0.25f}, {1.5f, -0.1f}, {2.0f, 0.1f}}), 0.0f,
                    0.2f + size * keys(ph, {{0.0f, 0.1f}, {0.7f, 0.9f}, {1.0f, 1.0f}, {1.5f, 0.75f}, {2.0f, 0.25f}})};
  const Vector3 near{size * keys(ph, {{0.0f, 0.0f}, {0.6f, -0.45f}, {1.0f, -0.1f}, {1.5f, 0.35f}, {2.0f, 0.1f}}), 0.0f,
                     0.2f + size * keys(ph, {{0.0f, 0.0f}, {0.6f, 0.25f}, {1.0f, 0.2f}, {2.0f, 0.05f}})};
  (right ? a.shL : a.shR) = far;
  (right ? a.shR : a.shL) = near;
  a.elL = a.elR = 0.5f;
  a.offset = offset;
}

// ... and of a standing tackle: down on the supporting leg, over to the foot
// stretched out low to the ball, and back.
void tackleTrunk(float ph, Angles& a) {
  const float in = keys(ph, {{0.0f, 0.0f}, {0.7f, 1.0f}, {1.3f, 1.0f}, {2.0f, 0.2f}});
  a.pelvis.y *= 1.0f - in;
  a.spine.x = 0.1f + 0.3f * in;
  a.spine.y *= 1.0f - in;
  a.head.x = -0.2f * in;
  a.shL = {0.3f, 0.0f, 0.35f + 0.4f * in};
  a.shR = a.shL;
  a.elL = a.elR = 0.5f;
}

// The body of a kick or a standing tackle as the ball is met, from `run` as
// he runs or stands.
Angles atBall(const Body& b, const strike::State& k, const Angles& run) {
  Angles a = run;
  if (b.act == Act::Tackle) tackleTrunk(0.7f, a);
  else kickTrunk(b, k, 1.0f, a);
  a.offset = pelvisAtBall(a, k);
  return a;
}

// A kick or a standing tackle but for the legs (strikeLegs). Returns its
// weight: it comes over the run in a tenth of a second, and goes over into it
// again as the foot comes down.
float strikePose(const Body& b, float hs, const AnimState& s, Angles& a) {
  const strike::State& k = s.strike;
  const float ph = std::max(0.0f, swingPhase(b));
  const bool tackle = b.act == Act::Tackle;
  const Vector3 run = a.offset, met = atBall(b, k, a).offset;
  if (tackle) tackleTrunk(ph, a);
  else kickTrunk(b, k, ph, a);
  const float there = tackle ? smooth01(ph / 0.7f) * (1.0f - smooth01((ph - 1.3f) / 0.7f))
                             : smooth01(ph) * (1.0f - smooth01((ph - 1.0f) / 0.9f));
  a.offset = lerp3(run, met, there);
  if (!k.on) mixSolvedLegs(b, hs, a);  // (both feet with the gait again)
  return k.struck ? 1.0f - smooth01((ph - 1.3f) / 0.68f) : smooth01(k.since / std::clamp(0.8f * k.total, 0.04f, 0.11f));
}

// The legs of a kick or a standing tackle, for the body `a` has by now: the
// feet where strike has them (`run`: as he runs or stands).
constexpr float kRisesAgain = 9.0f;  // 1/s
void strikeLegs(const Body& b, const FigureStyle& st, float dt, const Angles& run, AnimState& s, Angles& a) {
  strike::State& k = s.strike;
  const float hs = st.heightScale;
  const int pf = k.plant, of = 1 - pf;
  auto put = [](const strike::Foot& f) { return Angles::Foot{f.ankle, f.yaw, f.pitch, f.hold, f.clear, f.stands, f.keeps}; };
  const Vector3 front = dirOut(pelvisMatrix(a), {0.0f, 0.0f, 1.0f});
  const float hips = b.facing - std::atan2(front.x, front.z);
  // The body as the ball is met, and how far a leg is turned out at the hip
  // then for its foot to be there and to point as it has to.
  const Angles met = k.struck ? a : atBall(b, k, run);
  auto turnedOut = [&](int leg, const strike::Foot& f, Vector2 at) {
    Body then = b;
    then.pos = at, then.facing = k.aim.facing;
    return solveLegOnce(met, leg == 0, toFigure(then, hs, f.ankle), wrapPi(then.facing - f.yaw), f.pitch, 1.0f, -1.0f, leg == pf ? 1.0f : 0.0f).ty;
  };
  // (struck, the gait has the foot that carries him)
  Angles::Foot plant = pf == 0 ? a.footL : a.footR;
  if (!k.struck) {
    const Vector3 hip = fromFigure(b, hs, hipOf(a, pf == 0));
    float turn = 0.0f;
    if (k.stepping) {
      const Vector2 at{k.aim.body.x - b.vel.x * k.early, k.aim.body.y - b.vel.y * k.early};
      turn = turnedOut(pf, strike::landing(k, hs, {hip.x + at.x - b.pos.x, hip.y, hip.z + at.y - b.pos.y}), at);
    }
    plant = put(strike::support(k, b, hs, dt, hip, hips, turn));
  }
  // the body comes down onto the foot it puts down: the pelvis low enough
  // for that leg to reach it
  {
    constexpr float kReach = 0.84f, kEase = 0.02f;
    const Vector3 foot = toFigure(b, hs, plant.ankle), hip = hipOf(a, pf == 0);
    const float aside = std::hypot(foot.x - hip.x, foot.z - hip.z);
    const float over = hip.y - (aside < kReach ? foot.y + std::sqrt(kReach * kReach - aside * aside) : 0.0f);
    const float down = over <= -kEase ? 0.0f : over >= kEase ? over : (over + kEase) * (over + kEase) / (4.0f * kEase);
    s.sunk = std::max(std::min(down, 0.25f), s.sunk * (1.0f - approach(kRisesAgain, dt)));
    a.offset.y -= s.sunk;
  }
  const Vector3 hip = fromFigure(b, hs, hipOf(a, of == 0));
  strike::Foot kick;
  if (k.struck) {
    kick = strike::comeDown(k, b, hs, dt, hip, hips, s.plan);
    // (the gait has that foot where it is: it comes down on its spot)
    if (gait::Foot& f = s.gait.feet[static_cast<size_t>(of)]; !f.planted) f.ankleNow = kick.ankle, f.pitchNow = kick.pitch, f.follows = {};
  } else {
    Body then = b;
    then.pos = k.aim.body, then.facing = k.aim.facing;
    const strike::Foot ball{{k.aim.body.x + k.aim.ankle.x * hs, k.aim.ankle.y * hs, k.aim.body.y + k.aim.ankle.z * hs}, k.aim.yaw, k.aim.pitch};
    kick = strike::swing(k, b, hs, dt, hip, hips, fromFigure(then, hs, hipOf(met, of == 0)), turnedOut(of, ball, k.aim.body));
  }
  a.footL = pf == 0 ? plant : put(kick);
  a.footR = pf == 0 ? put(kick) : plant;
  a.ik = 1.0f;
  solveLegs(b, hs, a);
  a.clamp = 0.0f;
}

// Ankle of a leg of the pose (figure space, before the ground shift) and the
// pitch of its foot (+ toes down).
Vector3 ankleOf(const Angles& a, bool left, float& pitch, float* yaw = nullptr) {
  int thigh = left ? kThighL : kThighR, shin = left ? kShinL : kShinR, foot = left ? kFootL : kFootR;
  Vector3 h = left ? a.hipL : Vector3{-a.hipR.x, -a.hipR.y, -a.hipR.z};
  Matrix W = mul(mul(pelvisMatrix(a), T(Vector3Subtract(kJ[thigh], kJ[kPelvis]))),
                 mul(mul(MatrixRotateY(h.y), MatrixRotateX(left ? -h.x : h.x)), MatrixRotateZ(h.z)));
  W = mul(mul(W, T(Vector3Subtract(kJ[shin], kJ[thigh]))), mul(MatrixRotateX(left ? a.knL : a.knR), MatrixRotateY(left ? a.tuL : -a.tuR)));
  W = mul(W, T(Vector3Subtract(kJ[foot], kJ[shin])));
  Vector3 toes = dirOut(mul(W, MatrixRotateX(left ? a.anL : a.anR)), {0.0f, 0.0f, 1.0f});
  pitch = std::asin(std::clamp(-toes.y, -1.0f, 1.0f));
  if (yaw) *yaw = std::atan2(toes.x, toes.z);
  return Vector3Transform({0.0f, 0.0f, 0.0f}, W);
}

// How far the soles of feet put on the ground go into it (the sole points
// forward() puts at y = 0 are this far above the bottom of the boot).
constexpr float kSoleSink = 0.004f;

// Rest skeleton to the model: what takes a point of the bind space of the
// model to the frame of the bone that holds it (its joint at the origin, the
// axes those of the pose).
const std::array<Matrix, figure::kMeshBones>& intoBones() {
  static const std::array<Matrix, figure::kMeshBones> in = [] {
    std::array<Matrix, figure::kMeshBones> m;
    const figure::Asset* a = figure::asset();
    for (size_t b = 0; b < m.size(); ++b)
      m[b] = a ? mul(MatrixTranspose(a->bones[b].frame), T(Vector3Negate(a->bones[b].pivot))) : MatrixIdentity();
    return m;
  }();
  return in;
}

// The points of a figure that can touch the ground (figure::Touch), and which
// of them are on his arms from the elbow down, on his legs from the knee and
// on what he sits and lies on.
struct Ground {
  const figure::Touch* touch = nullptr;
  std::array<std::vector<size_t>, 2> arm, leg;  // left, right
  std::vector<size_t> trunk;                    // the head, the trunk, the seat and the thighs: what he sits and lies on
  std::vector<size_t> knees;                    // from the knees to the feet: what he kneels on
  std::array<std::vector<size_t>, 2> armPatches;  // the patches that only the bones of an arm hold (armMesh)
};

// The bones of an arm from the elbow down.
bool fromTheElbow(int bone, int side) {
  const int fingers = side == 0 ? figure::kThumb1L : figure::kThumb1R;
  return bone == (side == 0 ? kForearmL : kForearmR) || bone == figure::kElbowHalfL + side || bone == figure::kHandL + side ||
         (bone >= fingers && bone < fingers + 6);
}

const Ground& groundOf(figure::Outfit outfit) {
  static const std::array<Ground, figure::kOutfits> all = [] {
    std::array<Ground, figure::kOutfits> g;
    for (size_t o = 0; o < g.size(); ++o) {
      g[o].touch = &figure::touchOf(static_cast<figure::Outfit>(o));
      const figure::Touch& t = *g[o].touch;
      for (size_t k = 0; k < t.at.size(); ++k) {
        float body = 0.0f;
        for (size_t c = 0; c < 4; ++c)
          for (int b : {static_cast<int>(kPelvis), static_cast<int>(kSpine), static_cast<int>(kHead), static_cast<int>(kThighL), static_cast<int>(kThighR),
                        static_cast<int>(figure::kLapL), static_cast<int>(figure::kLapR), static_cast<int>(figure::kSeatL), static_cast<int>(figure::kSeatR)})
            body += t.bone[k][c] == b ? t.weight[k][c] : 0.0f;
        if (body > 0.75f) g[o].trunk.push_back(k);
        float knee = 0.0f;
        for (size_t c = 0; c < 4; ++c)
          for (int b : {static_cast<int>(kShinL), static_cast<int>(kShinR), static_cast<int>(figure::kKneeHalfL), static_cast<int>(figure::kKneeHalfR)})
            knee += t.bone[k][c] == b ? t.weight[k][c] : 0.0f;
        if (knee > 0.55f) g[o].knees.push_back(k);
        for (int side = 0; side < 2; ++side) {
          const int thigh = side == 0 ? kThighL : kThighR, shin = thigh + 1, foot = thigh + 2, knee = figure::kKneeHalfL + side;
          bool arm = true, leg = true, thighOnly = true;
          for (size_t c = 0; c < 4; ++c) {
            if (t.weight[k][c] <= 0.0f) continue;
            const int b = t.bone[k][c];
            arm = arm && fromTheElbow(b, side);
            leg = leg && (b == thigh || b == knee || b == shin || b == foot);
            thighOnly = thighOnly && b == thigh;
          }
          if (arm) g[o].arm[static_cast<size_t>(side)].push_back(k);
          // (what of the thigh alone lies under the hip goes with the trunk)
          if (leg && !thighOnly) g[o].leg[static_cast<size_t>(side)].push_back(k);
        }
      }
      for (size_t i = 0; i < t.patches.size(); ++i)
        for (int side = 0; side < 2; ++side) {
          auto ofArm = [&](int b) { return b == (side == 0 ? kUpperArmL : kUpperArmR) || fromTheElbow(b, side); };
          if (std::all_of(t.patches[i].bones.begin(), t.patches[i].bones.end(), ofArm)) g[o].armPatches[static_cast<size_t>(side)].push_back(i);
        }
    }
    return g;
  }();
  return all[static_cast<size_t>(outfit)];
}

// Those points where they are on one person (bind space).
struct TouchPoints {
  const Ground* ground;
  const std::vector<Vector3>* at;
  const std::vector<figure::Ball>* balls;  // round the patches of them
};
TouchPoints touchPoints(const FigureStyle& st) {
  const Ground& g = groundOf(st.outfit);
  const bool own = st.mesh && st.mesh->mold.touch.size() == g.touch->at.size();
  return {&g, own ? &st.mesh->mold.touch : &g.touch->at, own ? &st.mesh->mold.balls : &g.touch->balls};
}

using MeshBones = std::array<Matrix, figure::kMeshBones>;

// Where one of them meets the grass (loose cloth: pressed as far as it goes).
Vector3 touchPoint(const TouchPoints& t, size_t k, const MeshBones& M) {
  const auto& bone = t.ground->touch->bone[k];
  const auto& weight = t.ground->touch->weight[k];
  const Vector3 p = (*t.at)[k];
  Vector3 out{};
  for (size_t c = 0; c < 4; ++c)
    if (weight[c] > 0.0f) out = Vector3Add(out, Vector3Scale(Vector3Transform(p, M[bone[c]]), weight[c]));
  out.y += t.ground->touch->gives[k];
  return out;
}

// How far the points of a patch can be from where a bone takes the middle of
// it (no body is stretched by as much: boneScale).
float ballReach(const figure::Ball& b) { return 1.15f * b.radius + 0.001f; }

// How low the lowest point of him is in the grass (0: nothing of him is in
// it). Of somebody on his feet only those come near it.
float lowestInGrass(const TouchPoints& t, const MeshBones& M) {
  float lowest = 0.0f;
  for (size_t i = 0; i < t.balls->size(); ++i) {
    const figure::Touch::Patch& patch = t.ground->touch->patches[i];
    const figure::Ball& ball = (*t.balls)[i];
    const float reach = ballReach(ball);
    if (std::none_of(patch.bones.begin(), patch.bones.end(), [&](uint8_t b) { return Vector3Transform(ball.middle, M[b]).y < reach; })) continue;
    for (size_t k : patch.points) lowest = std::min(lowest, touchPoint(t, k, M).y);
  }
  return lowest;
}

// If a patch is all on one side of a box (`to` takes things to the frame of
// it): no point of it is in there.
struct Box {
  Vector3 middle, half;
};
bool clearOf(const TouchPoints& t, size_t patch, const MeshBones& M, const Matrix& to, const Box& box) {
  const auto& [middle, half] = box;
  const figure::Ball& ball = (*t.balls)[patch];
  const float reach = ballReach(ball);
  unsigned sides = 63;
  for (uint8_t b : t.ground->touch->patches[patch].bones) {
    const Vector3 c = Vector3Subtract(Vector3Transform(Vector3Transform(ball.middle, M[b]), to), middle);
    unsigned s = 0;
    s |= c.x > half.x + reach ? 1u : c.x < -half.x - reach ? 2u : 0u;
    s |= c.y > half.y + reach ? 4u : c.y < -half.y - reach ? 8u : 0u;
    s |= c.z > half.z + reach ? 16u : c.z < -half.z - reach ? 32u : 0u;
    sides &= s;
  }
  return sides != 0;
}

// The points of the hull of the left foot, from its ankle (the frame of the
// foot; the right foot is its mirror image).
const std::vector<Vector3>& footHull() {
  static const std::vector<Vector3> pts = [] {
    std::vector<Vector3> v;
    const figure::Touch& t = figure::touchOf(figure::Outfit::Player);
    for (size_t k = 0; k < t.at.size(); ++k)
      if (t.bone[k][0] == kFootL && t.weight[k][0] > 0.995f) v.push_back(Vector3Transform(t.at[k], intoBones()[kFootL]));
    return v;
  }();
  return pts;
}

// Legs between two poses when one of them has its legs by their angles
// (lying, sliding, diving, getting up). Blending the angles of a leg standing
// on the grass with those of one under a pelvis going down to the ground
// puts the foot deep into the grass halfway (and solving the leg part of the
// way to a foot left on the grass, deeper still). Instead each ankle goes
// straight from where the one pose has it to where the other has it, and the
// leg reaches it from the pelvis in between, the hip turned and the foot
// angled in between the two poses: at either end that is the pose itself.
struct LegEnds {
  std::array<Vector3, 2> ankle{};  // figure space, before the ground shift
  std::array<float, 2> knee{};     // the way it points (kneeTurn)
  std::array<float, 2> flat{};     // 0..1: the foot put flat on the grass (one that stands on it)
};

// The way the knee of a leg points, as its turn about the line from the hip to
// the ankle (rad, + outwards), from where a leg hanging straight down with the
// knee ahead has it once it is swung to that line by the shortest way. Wherever
// the foot goes, it goes on evenly. The three angles of the hip do not: a leg
// well bent has quite another set of them for a foot a little further to the
// side, and halfway between two sets the knee is somewhere else again.
//
// The frame of that line in the thigh's own, for a knee bent by `kn`: -y along
// it from the hip to the ankle, z to the side the knee is on.
Matrix legLine(float kn) {
  const Vector3 y = Vector3Normalize({-0.005f, 0.42f + 0.435f * std::cos(kn), 0.435f * std::sin(kn)});
  const Vector3 x = Vector3Normalize(Vector3Subtract({1.0f, 0.0f, 0.0f}, Vector3Scale(y, y.x)));
  const Vector3 z = Vector3CrossProduct(x, y);
  return Matrix{x.x, y.x, z.x, 0.0f, x.y, y.y, z.y, 0.0f, x.z, y.z, z.z, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
}

// The shortest turn from straight down to `way` (unit).
Matrix swungTo(Vector3 way) {
  const float across = std::hypot(way.x, way.z);
  if (across < 1e-6f) return MatrixIdentity();
  return MatrixRotate({-way.z / across, 0.0f, way.x / across}, std::atan2(across, -way.y));
}

// (of a hip as the pose has it, the left one or the mirror image of the right)
float kneeTurn(Vector3 hip, float kn) {
  const Matrix line = mul(mul(mul(MatrixRotateY(hip.y), MatrixRotateX(-hip.x)), MatrixRotateZ(hip.z)), legLine(kn));
  const Matrix turned = mul(MatrixTranspose(swungTo(dirOut(line, {0.0f, -1.0f, 0.0f}))), line);
  const Vector3 z = dirOut(turned, {0.0f, 0.0f, 1.0f});
  return std::atan2(z.x, z.z);
}

// The leg from the pelvis of `a` to an ankle (figure space, before the ground
// shift; one out of reach is approached with the leg stretched towards it), the
// knee pointing as `knee` has it.
LegSolution legTo(const Angles& a, bool left, Vector3 ankle, float knee) {
  Matrix P = pelvisMatrix(a);
  Vector3 d = dirIn(P, Vector3Subtract(ankle, hipOf(a, left)));
  if (!left) {
    d.x = -d.x;
    P.m4 = -P.m4, P.m8 = -P.m8, P.m1 = -P.m1, P.m2 = -P.m2;
  }
  LegSolution leg;
  leg.kn = std::acos(std::clamp((Vector3LengthSqr(d) - 0.36565f) / 0.3654f, std::cos(2.5f), std::cos(0.02f)));
  const float far = Vector3Length(d);
  const Matrix swung = swungTo(far > 1e-4f ? Vector3Scale(d, 1.0f / far) : Vector3{0.0f, -1.0f, 0.0f});
  const Matrix thigh = mul(mul(swung, MatrixRotateY(knee)), MatrixTranspose(legLine(leg.kn)));
  const Vector3 hip = hipAngles(thigh, 0.0f);
  leg.hx = hip.x, leg.ty = hip.y, leg.hz = hip.z;
  leg.shin = mul(mul(P, thigh), MatrixRotateX(leg.kn));
  return leg;
}

LegEnds legEnds(const Angles& a) {
  LegEnds e;
  for (int i = 0; i < 2; ++i) {
    float pitch = 0.0f;
    e.ankle[static_cast<size_t>(i)] = ankleOf(a, i == 0, pitch);
    e.knee[static_cast<size_t>(i)] = i == 0 ? kneeTurn(a.hipL, a.knL) : kneeTurn(a.hipR, a.knR);
    e.flat[static_cast<size_t>(i)] = i == 0 ? a.flatL : a.flatR;
  }
  return e;
}

LegEnds lerpEnds(const LegEnds& x, const LegEnds& y, float t) {
  LegEnds e;
  for (size_t i = 0; i < 2; ++i) {
    e.ankle[i] = lerp3(x.ankle[i], y.ankle[i], t);
    e.knee[i] = x.knee[i] + wrapPi(y.knee[i] - x.knee[i]) * t;
    e.flat[i] = x.flat[i] + (y.flat[i] - x.flat[i]) * t;
  }
  return e;
}

// Hip and knee of each leg of `a`, from its pelvis, put on the ankles of `e`.
// The ankle angles stay those of `a` (or go to the ones that put the sole
// flat on the grass, as much as `e` asks), unless the sole would go into the
// grass: then the foot turns at the ankle, toes or heel up, as far as the
// ankle goes; and what still goes in (the edge of a foot rolled over further
// than the ankle turns, the toes of one pointed down as far as it goes) puts
// the ankle that much higher: the foot stands on that edge, on those toes.
void reachLegs(Angles& a, const LegEnds& e) {
  for (size_t i = 0; i < 2; ++i) {
    bool left = i == 0;
    Vector3 ankle = e.ankle[i];
    // (the shin stays turned about its length as the pose has it)
    const Matrix turned = MatrixRotateY(left ? a.tuL : a.tuR);
    LegSolution leg = legTo(a, left, ankle, e.knee[i]);
    leg.shin = mul(leg.shin, turned);
    float an = left ? a.anL : a.anR, ar = left ? a.arL : a.arR;
    if (e.flat[i] > 0.0f) {
      float flatAn = std::clamp(std::atan2(dirOut(leg.shin, {0.0f, 0.0f, 1.0f}).y, dirOut(leg.shin, {0.0f, 1.0f, 0.0f}).y), -0.7f, 1.2f);
      Matrix pitched = mul(leg.shin, MatrixRotateX(flatAn));
      Vector3 fx = dirOut(pitched, {1.0f, 0.0f, 0.0f}), fy = dirOut(pitched, {0.0f, 1.0f, 0.0f});
      an += (flatAn - an) * e.flat[i];
      ar += (std::clamp(std::atan2(-fx.y, fy.y), -0.5f, 0.5f) - ar) * e.flat[i];
    }
    // height over the grass of a point of the sole (kSole) for an ankle angle
    auto sole = [&](float ang, Vector3 c) {
      return ankle.y + dirOut(mul(mul(leg.shin, MatrixRotateX(ang)), MatrixRotateZ(ar)), c).y;
    };
    // (turned the way that brings the point up: the toes by bending the foot
    // up when he stands over it, by stretching it when the shin lies along the
    // grass behind the knee)
    const Vector3 tip = kSole[4], heel{0.0f, -0.081f, -0.055f};
    for (const Vector3& c : {tip, heel}) {
      const float way = sole(an + 0.03f, c) > sole(an - 0.03f, c) ? 0.06f : -0.06f;
      for (int k = 0; k < 16 && sole(an, c) < -kSoleSink; ++k) {
        const float to = std::clamp(an + way, -0.7f, 1.2f);
        if (sole(to, c) <= sole(an, c)) break;
        an = to;
      }
    }
    // (all of the boot: on its side, or under a kneeling leg, it is not the
    // sole that touches)
    for (int k = 0; k < 3; ++k) {
      Matrix foot = mul(mul(leg.shin, MatrixRotateX(an)), MatrixRotateZ(ar));
      float lowest = 1e9f;
      for (Vector3 c : footHull()) lowest = std::min(lowest, ankle.y + dirOut(foot, c).y);
      if (lowest >= -kSoleSink - 1e-4f) break;
      ankle.y += -kSoleSink - lowest;
      leg = legTo(a, left, ankle, e.knee[i]);
      leg.shin = mul(leg.shin, turned);
    }
    (left ? a.hipL : a.hipR) = {leg.hx, leg.ty, leg.hz};
    (left ? a.knL : a.knR) = leg.kn;
    (left ? a.anL : a.anR) = an;
    (left ? a.arL : a.arR) = ar;
    (left ? a.flatL : a.flatR) = e.flat[i];
  }
}

// Slide tackle on the grass: sitting back on the hip of the leg tucked
// under (its knee up, the foot flat on the grass), the leading leg
// stretched out along the ground to the ball, the arm on its side back on
// the grass, the other one forward. `right`: the right leg leads.
void slidePose(Angles& a, bool right, float z) {
  // (the whole body: nothing of the running it came from goes on in it)
  a.body = {-1.0f, 0.0f, 0.0f};
  a.offset = {0.0f, -0.86f, z};
  a.pelvis = {0.0f, 0.0f, 0.0f};
  a.clamp = 0.0f;
  (right ? a.hipR : a.hipL) = {0.6f, 0.0f, 0.1f};
  (right ? a.knR : a.knL) = 0.05f;
  (right ? a.anR : a.anL) = 0.3f;
  (right ? a.hipL : a.hipR) = {1.1f, 0.0f, 0.15f};
  (right ? a.knL : a.knR) = 1.3f;
  (right ? a.anL : a.anR) = -0.6f;
  a.arL = a.arR = 0.0f;
  (right ? a.shR : a.shL) = {-1.5f, 0.0f, 0.5f};
  (right ? a.shL : a.shR) = {0.9f, 0.0f, 0.5f};
  (right ? a.elR : a.elL) = 0.3f;
  (right ? a.elL : a.elR) = 0.6f;
  a.spine = {0.35f, 0.0f, 0.0f};
  a.head = {0.5f, 0.0f, 0.0f};
}

// Where the pelvis is along the body (figure metres, + ahead of the body
// centre of the match) through a slide tackle and getting up from it. It
// slides on with the body, falling behind it as the slide runs out, so as to
// come to rest sitting behind the feet, which come down where the body comes
// to rest; it never goes back (the body has gone on more than it falls
// behind).
float slidePelvisZ(const Body& b, const AnimState& s) {
  float rest = std::hypot(s.slideRest.x - b.pos.x, s.slideRest.y - b.pos.y);
  float x = std::clamp(1.0f - rest / std::max(1.0f, s.slideRun), 0.0f, 1.0f);
  return 0.1f - 0.5f * x * x * x * x;
}

// The feet on the grass where a player getting up from a slide stands up
// (the legs are solved to them), and how far ahead of the body that is
// (figure metres).
float feetAfterSlide(const Body& b, float hs, const AnimState& s, Angles& a) {
  gait::Stance f = gait::stance(s.slideRest, b.facing, hs);
  Angles::Foot* feet[2] = {&a.footL, &a.footR};
  for (size_t i = 0; i < 2; ++i) {
    Angles::Foot& o = *feet[i];
    o.ankle = gait::rollAnkle(f.at[i], f.yaw[i], 0.0f, hs);
    o.yaw = f.yaw[i];
    o.pitch = 0.0f;
    o.hold = 1.0f;
    o.clear = -1.0f;
    o.stands = 1.0f;
  }
  return toFigure(b, hs, {s.slideRest.x, 0.0f, s.slideRest.y}).z;
}

void settle(Angles& a, const FigureStyle& st, bool onKnees = false);  // (below, with the ground poses)

// Sitting at the end of a slide, ready to get up: the knees up, the feet
// flat on the grass where he will stand up, the hands on the grass beside
// the hips and a little behind them.
void sitAfterSlide(const Body& b, const FigureStyle& st, const AnimState& s, Angles& a) {
  feetAfterSlide(b, st.heightScale, s, a);
  a.body = {-0.55f, 0.0f, 0.0f};
  a.offset = {0.0f, -0.85f, slidePelvisZ(b, s)};
  a.pelvis = {0.0f, 0.0f, 0.0f};
  a.clamp = 0.0f;
  a.spine = {0.3f, 0.0f, 0.0f};
  a.head = {0.3f, 0.0f, 0.0f};
  a.shL = a.shR = {-0.2f, 0.0f, 0.3f};
  a.elL = a.elR = 0.05f;
  settle(a, st);
}

// Crouching over the feet halfway up from a slide (the trunk forward over
// them, the arms forward for the balance).
void crouchAfterSlide(const Body& b, const FigureStyle& st, const AnimState& s, Angles& a) {
  float ahead = feetAfterSlide(b, st.heightScale, s, a);
  a.body = {0.55f, 0.0f, 0.0f};
  a.offset = {0.0f, -0.52f, ahead - 0.12f};
  a.pelvis = {0.0f, 0.0f, 0.0f};
  a.clamp = 0.0f;
  a.spine = {0.15f, 0.0f, 0.0f};
  a.head = {-0.35f, 0.0f, 0.0f};
  a.shL = a.shR = {0.7f, 0.0f, 0.3f};
  a.elL = a.elR = 0.5f;
}

// ---------------------------------------------------------------------------
// Skeleton
// ---------------------------------------------------------------------------
// World matrices of the bones for a set of angles, and the vertical shift
// that puts the soles on the ground.
struct Skeleton {
  std::array<Matrix, kBoneCount> W{};
  float lift = 0.0f;
};

// Where a bone hangs from the one before it, for the lengths of a person.
Vector3 boneOffset(int bone, int parent, const Lengths& len) {
  Vector3 off = Vector3Subtract(kJ[bone], kJ[parent]);
  if (bone == kUpperArmL || bone == kUpperArmR) off.x *= len.shoulders;
  if (parent == kSpine) off.y *= len.trunk;
  if (parent == kUpperArmL || parent == kUpperArmR) off.y *= len.arms;
  return off;
}

Matrix upperArmRot(const Angles& a, bool left) {
  return left ? mul(mul(MatrixRotateY(a.shL.y), MatrixRotateX(-a.shL.x)), MatrixRotateZ(a.shL.z))
              : mul(mul(MatrixRotateY(-a.shR.y), MatrixRotateX(-a.shR.x)), MatrixRotateZ(-a.shR.z));
}

void forward(const Angles& a, const Lengths& len, Skeleton& sk) {
  auto& W = sk.W;
  W[kPelvis] = pelvisMatrix(a);
  auto child = [&](int bone, int parent, const Matrix& rot) { W[bone] = mul(mul(W[parent], T(boneOffset(bone, parent, len))), rot); };
  child(kSpine, kPelvis, R(a.spine.x, a.spine.y, a.spine.z));
  child(kHead, kSpine, R(a.head.x, a.head.y, a.head.z));
  child(kUpperArmL, kSpine, upperArmRot(a, true));
  child(kForearmL, kUpperArmL, MatrixRotateX(-a.elL));
  child(kUpperArmR, kSpine, upperArmRot(a, false));
  child(kForearmR, kUpperArmR, MatrixRotateX(-a.elR));
  child(kThighL, kPelvis, mul(mul(MatrixRotateY(a.hipL.y), MatrixRotateX(-a.hipL.x)), MatrixRotateZ(a.hipL.z)));
  child(kShinL, kThighL, mul(MatrixRotateX(a.knL), MatrixRotateY(a.tuL)));
  child(kFootL, kShinL, mul(MatrixRotateX(a.anL), MatrixRotateZ(a.arL)));
  child(kThighR, kPelvis, mul(mul(MatrixRotateY(-a.hipR.y), MatrixRotateX(-a.hipR.x)), MatrixRotateZ(-a.hipR.z)));
  child(kShinR, kThighR, mul(MatrixRotateX(a.knR), MatrixRotateY(-a.tuR)));
  child(kFootR, kShinR, mul(MatrixRotateX(a.anR), MatrixRotateZ(-a.arR)));
  // Feet on the ground: the lowest sole point touches y = 0.
  sk.lift = 0.0f;
  if (a.clamp > 0.0f) {
    float minY = 1e9f;
    for (int f : {kFootL, kFootR}) {
      float x = kJ[f].x;
      Matrix skin = mul(W[f], T(Vector3Negate(kJ[f])));
      for (Vector3 p : {Vector3{x, 0.004f, -0.055f}, Vector3{x, 0.004f, 0.205f}}) minY = std::min(minY, Vector3Transform(p, skin).y);
    }
    sk.lift = -minY * a.clamp;
  }
}

// Arm geometry: elbow below the shoulder, wrist and centre of the hand (the
// point the hands are put on: wrist + 6 cm) below the elbow.
constexpr float kUpperArm = 0.275f, kForearm = 0.27f, kHandCentre = 0.06f;
Vector3 elbowOffset(bool left, const Lengths& len) { return {left ? 0.015f : -0.015f, -kUpperArm * len.arms, 0.0f}; }
Vector3 wristOffset(bool left, const Lengths& len) { return {left ? 0.005f : -0.005f, -kForearm * len.arms, 0.0f}; }
Vector3 handOffset(bool left, const Lengths& len) { return {left ? 0.005f : -0.005f, -kForearm * len.arms - kHandCentre, 0.0f}; }

// ---------------------------------------------------------------------------
// The bones of the model
// ---------------------------------------------------------------------------
// How a bone stretches what it holds to the lengths of the person.
Matrix boneScale(int bone, const Lengths& len) {
  switch (bone) {
    case kSpine: return MatrixScale(1.0f + 0.6f * (len.shoulders - 1.0f), len.trunk, 1.0f);
    case kHead: return MatrixScale(len.head, len.head, len.head);
    case kUpperArmL:
    case kForearmL:
    case kUpperArmR:
    case kForearmR: return MatrixScale(1.0f, len.arms, 1.0f);
    default: return MatrixIdentity();
  }
}

// What a joint between two bones that share its bend holds: turned part of
// the way (half) from the one to the other, about the joint (`at`, figure space).
Matrix halfway(const Matrix& a, const Matrix& b, Vector3 pivot, Vector3 at, float part = 0.5f) {
  const Matrix r = QuaternionToMatrix(QuaternionSlerp(QuaternionFromMatrix(a), QuaternionFromMatrix(b), part));
  return mul(T(at), mul(r, T(Vector3Negate(pivot))));
}

Matrix turnedAbout(Vector3 pivot, Vector3 axis, float angle) {
  return mul(T(pivot), mul(MatrixRotate(axis, angle), T(Vector3Negate(pivot))));
}

// The leg, the forearm with the hand, and the whole body of the model (bind
// space to figure space) for the bones of a pose.
void legMesh(const std::array<Matrix, kBoneCount>& W, int side, MeshBones& M) {
  const auto& in = intoBones();
  const size_t thigh = side == 0 ? kThighL : kThighR, shin = thigh + 1, foot = thigh + 2;
  for (size_t b : {thigh, shin, foot}) M[b] = mul(W[b], in[b]);
  const size_t knee = static_cast<size_t>(figure::kKneeHalfL + side);
  if (const figure::Asset* a = figure::asset()) M[knee] = halfway(M[thigh], M[shin], a->bones[knee].pivot, origin(W[shin]));
}

void armMesh(const std::array<Matrix, kBoneCount>& W, const Lengths& len, int side, const HandShape& h, MeshBones& M) {
  const figure::Asset* a = figure::asset();
  if (!a) return;
  const auto& in = intoBones();
  const bool left = side == 0;
  const size_t upper = left ? kUpperArmL : kUpperArmR, fore = left ? kForearmL : kForearmR;
  const size_t hand = static_cast<size_t>(figure::kHandL + side), elbow = static_cast<size_t>(figure::kElbowHalfL + side);
  // (half of a turn of the hand about its length is the forearm's)
  const float twist = std::atan2(h.wrist.y, h.wrist.w);
  const Matrix bare = mul(W[upper], in[upper]), turned = mul(mul(W[fore], MatrixRotateY(twist)), in[fore]);
  M[upper] = mul(mul(W[upper], boneScale(static_cast<int>(upper), len)), in[upper]);
  M[fore] = mul(mul(mul(W[fore], MatrixRotateY(twist)), boneScale(static_cast<int>(fore), len)), in[fore]);
  M[elbow] = halfway(bare, turned, a->bones[elbow].pivot, origin(W[fore]));
  M[hand] = mul(mul(mul(W[fore], T(wristOffset(left, len))), QuaternionToMatrix(h.wrist)), in[hand]);
  const float bend[3][2] = {{h.thumb1, h.thumb2}, {h.index1, h.index2}, {h.fingers1, h.fingers2}};
  const size_t first = static_cast<size_t>(left ? figure::kThumb1L : figure::kThumb1R);
  for (size_t f = 0; f < 3; ++f) {
    const size_t f1 = first + 2 * f, f2 = f1 + 1;
    M[f1] = mul(M[hand], turnedAbout(a->bones[f1].pivot, a->bones[f1].curl, bend[f][0]));
    M[f2] = mul(M[f1], turnedAbout(a->bones[f2].pivot, a->bones[f2].curl, bend[f][1]));
  }
}

// The lower edge of the shirt: what of it hangs in front of a thigh lies on it
// once the leg comes up, folded where the thigh meets the belly, and slides
// along it (sewn to the leg or to the body it would be cut through by the
// shorts); so does what hangs over the seat when the leg goes back. With both
// hips bent it rides up at the back: he does not sit on it.
void hemMesh(const std::array<Matrix, kBoneCount>& W, const Lengths& len, const figure::Asset& a, MeshBones& M) {
  const Vector3 down{0.0f, -1.0f, 0.0f};
  std::array<Vector3, 2> leg{};
  std::array<float, 2> up{};
  for (size_t i = 0; i < 2; ++i) {
    leg[i] = dirIn(W[kPelvis], dirOut(W[i == 0 ? kThighL : kThighR], down));
    up[i] = std::atan2(leg[i].z, -leg[i].y);
  }
  const float ride = 0.045f * smooth01(std::min(up[0], up[1]) / 0.8f);
  for (size_t i = 0; i < 2; ++i) {
    const Matrix hip = mul(W[kPelvis], T(boneOffset(i == 0 ? kThighL : kThighR, kPelvis, len)));
    const float r = std::sqrt(std::max(0.0f, 1.0f - leg[i].x * leg[i].x));
    for (bool front : {true, false}) {
      const float turn = std::max(0.0f, front ? up[i] : -up[i]), sign = front ? 1.0f : -1.0f;
      const Matrix along = QuaternionToMatrix(QuaternionFromVector3ToVector3(down, {leg[i].x, -std::cos(turn) * r, sign * std::sin(turn) * r}));
      // (the cloth folds a little under its own surface, and lies closer to
      // the leg than it hung)
      const float fold = front ? len.lap - 0.045f : len.seat - 0.030f;
      const Vector3 slid{0.0f, (front ? 0.0f : ride) - 2.0f * fold * std::tan(0.5f * std::min(turn, 1.0f)), -sign * 0.008f * smooth01(turn / 0.5f)};
      const size_t bone = static_cast<size_t>(front ? figure::kLapL : figure::kSeatL) + i;
      M[bone] = mul(mul(hip, along), T(Vector3Subtract(slid, a.bones[bone].pivot)));
    }
  }
}

void bodyMesh(const std::array<Matrix, kBoneCount>& W, const Lengths& len, const std::array<HandShape, 2>& hands, MeshBones& M) {
  const auto& in = intoBones();
  for (size_t b : {kPelvis, kSpine, kHead}) M[b] = mul(mul(W[b], boneScale(static_cast<int>(b), len)), in[b]);
  const figure::Asset* a = figure::asset();
  if (a) hemMesh(W, len, *a, M);
  for (int side = 0; side < 2; ++side) {
    legMesh(W, side, M);
    armMesh(W, len, side, hands[static_cast<size_t>(side)], M);
    if (!a) continue;
    // the shoulder: as the arm is raised over it, it comes up towards the ear
    // (and turns little: the arm turns in it)
    const size_t upper = side == 0 ? kUpperArmL : kUpperArmR, shoulder = static_cast<size_t>(figure::kShoulderHalfL + side);
    const Vector3 hangs = dirIn(W[kSpine], dirOut(W[upper], {0.0f, -1.0f, 0.0f}));
    const float up = std::acos(std::clamp(-hangs.y, -1.0f, 1.0f)) * RAD2DEG, u = smooth01((up - 50.0f) / 110.0f);
    const Vector3 at = Vector3Add(origin(W[upper]), dirOut(W[kSpine], {0.0f, 0.12f * u, 0.0f}));
    M[shoulder] = halfway(mul(W[kSpine], in[kSpine]), mul(W[upper], in[upper]), a->bones[shoulder].pivot, at, 0.5f - 0.38f * u);
  }
}

// Side of a dive: +1 / -1 (towards the left / right of the body), 0 for the
// forward smother.
float diveSide(const Body& b) {
  Vector2 left{std::sin(b.facing), -std::cos(b.facing)};
  Vector2 fwd{std::cos(b.facing), std::sin(b.facing)};
  float lat = b.actDir.x * left.x + b.actDir.y * left.y;
  float ahead = b.actDir.x * fwd.x + b.actDir.y * fwd.y;
  if (std::fabs(lat) < 0.25f && ahead > 0.0f) return 0.0f;
  return lat >= 0.0f ? 1.0f : -1.0f;
}

// ---------------------------------------------------------------------------
// Sitting, lying and kneeling
// ---------------------------------------------------------------------------
// These poses are made for the skeleton, and a body rests on the grass by its
// own shape: the pelvis goes down (or up) to where what he sits and lies on
// touches it, or, kneeling, his knees and shins.
void settle(Angles& a, const FigureStyle& st, bool onKnees) {
  static thread_local MeshBones M;
  const TouchPoints pts = touchPoints(st);
  Skeleton sk;
  forward(a, st.len, sk);
  bodyMesh(sk.W, st.len, {}, M);
  float low = 1e9f;
  for (size_t k : pts.ground->trunk) low = std::min(low, touchPoint(pts, k, M).y);
  if (onKnees)
    for (size_t k : pts.ground->knees) low = std::min(low, touchPoint(pts, k, M).y);
  a.offset.y -= std::clamp(low + sk.lift + kSoleSink, -0.2f, 0.2f);
}

// The same, and the feet onto the grass where the angles of the legs would
// have them in it (`flat`: he has them flat on it).
void layDown(Angles& a, const FigureStyle& st, bool flat = false, bool onKnees = false) {
  settle(a, st, onKnees);
  LegEnds e = legEnds(a);
  if (flat)
    for (size_t i = 0; i < 2; ++i) e.ankle[i].y = kJ[kFootL].y - kSoleSink, e.flat[i] = 1.0f;
  reachLegs(a, e);
}

// The least height of the ankle of a foot pitched by `pitch` (+ toes down)
// that is not in the grass.
float ankleOver(float pitch) {
  float low = 0.0f;
  for (Vector3 c : footHull()) low = std::min(low, c.y * std::cos(pitch) - c.z * std::sin(pitch));
  return -low - kSoleSink;
}

// ---------------------------------------------------------------------------
// Goalkeeper dive to the side
// ---------------------------------------------------------------------------
// The match reaches the ball with the hands at match::dive::hands: towards
// the dive from the body centre, as high as the dive goes. The keeper pushes
// off the foot on the side of the dive, which stays planted while the body
// goes over it, the other leg swinging across; in the air the body is
// stretched out along a line to the hands, rolled over onto its side by as
// much as the ball is low (nearly flat for one on the grass, still fairly
// upright for one under the bar), the arms over the head and the hands
// together where the match has them. Then it comes down onto its side on the
// grass (later from higher) and lies there, the arms stretched out beyond
// the head, until the keeper gets up from it.

// Direction of the dive (figure space, horizontal, unit).
Vector3 diveDirection(const Body& b) {
  float c = std::cos(b.facing), sn = std::sin(b.facing);
  Vector3 d{b.actDir.x * sn - b.actDir.y * c, 0.0f, b.actDir.x * c + b.actDir.y * sn};
  float l = std::hypot(d.x, d.z);
  return l > 1e-4f ? Vector3Scale(d, 1.0f / l) : Vector3{1.0f, 0.0f, 0.0f};
}

// When the body starts to come down, and when it is on the grass (s into
// the dive): later and slower from higher up.
float diveLandStart(float up) { return 0.42f + 0.12f * up; }
float diveLanded(float up) { return diveLandStart(up) + 0.2f + 0.22f * up; }

// max(x, 0), the corner rounded over `over` to each side of it.
float easedOver(float x, float over) {
  return x <= -over ? 0.0f : x >= over ? x : (x + over) * (x + over) / (4.0f * over);
}

// How much the hands are where the match has them: from the push-off until
// the body comes down.
float diveHandsWeight(float t, float up) {
  return smooth01(t / 0.20f) * (1.0f - smooth01((t - diveLandStart(up)) / 0.16f));
}

// What a diving keeper reaches for (figure space): the hands of the match,
// which come out of the middle of his body; before they are well out of it
// (kHandsOut), the place they are going to. The match stops them dead at full
// stretch: his own slow down to it.
constexpr float kHandsOut = 0.17f;  // s into the dive
Vector3 diveReach(const Body& b, float hs) {
  Body out = b;
  out.actTime = std::max(b.actTime, kHandsOut);
  out.actTime -= easedOver(out.actTime - match::dive::kArmTime, 0.045f);
  return toFigure(b, hs, match::dive::hands(out));
}

// The moment of the dive the arms are reaching for: until the hands are out,
// how they will be then; from there on with the body.
float diveAims(float t) { return kHandsOut + easedOver(t - kHandsOut, 0.05f); }

// Middle of the two hands of a pose (figure space, before the ground shift).
Vector3 handsMid(const Angles& a, const Lengths& len) {
  Skeleton sk;
  forward(a, len, sk);
  return Vector3Scale(Vector3Add(Vector3Transform(handOffset(true, len), sk.W[kForearmL]),
                                 Vector3Transform(handOffset(false, len), sk.W[kForearmR])),
                      0.5f);
}

// The body from the pelvis to the hands over the head, rolled over by `roll`
// (0: upright) towards the dive `d` (towards the side `side`), and put where
// the middle of the hands is on `hands`. A pelvis that would be less than
// `floor` over the grass is rolled further over instead. (Hands lower than
// 0.3 over the grass are put there: on its side the body is that high at the
// shoulders, the one below resting on the grass; the arms reach the rest of
// the way down.)
void stretchOut(Angles& a, Vector3 d, float side, float roll, Vector3 hands, float floor, const Lengths& len) {
  hands.y = std::max(hands.y, 0.3f);
  a.pelvis = {0.0f, 0.0f, 0.0f};
  a.spine = {0.0f, 0.0f, 0.08f * side};  // the chest a little up from the side the body goes over to
  a.head = {-0.1f, 0.0f, -0.3f * side};  // looking at the ball
  a.shL = a.shR = {2.85f, 0.0f, -0.15f};
  a.elL = a.elR = 0.1f;
  a.clamp = 0.0f;
  for (int it = 0; it < 4; ++it) {
    a.body = {roll * d.z, 0.0f, roll * d.x};
    a.offset = {0.0f, 0.0f, 0.0f};
    Vector3 v = Vector3Subtract(handsMid(a, len), kJ[kPelvis]);  // from the pelvis to the hands
    a.offset = Vector3Subtract(hands, Vector3Add(kJ[kPelvis], v));
    if (kJ[kPelvis].y + a.offset.y >= floor - 1e-3f) break;
    // (v turns with the roll, in the plane of d and the vertical: rolled on
    // until it is no higher than the hands over the floor)
    float along = Vector3DotProduct(v, d), far = std::hypot(along, v.y);
    roll += std::acos(std::clamp((hands.y - floor) / far, -0.35f, 1.0f)) - std::atan2(along, v.y);
  }
}

// In the air, stretched out to the hands of the match at full stretch: the
// leg that pushed off straight on in line with the body, the other one bent.
void diveFly(const Body& b, const FigureStyle& st, float side, float up, Angles& a) {
  Vector3 d = diveDirection(b);
  float hs = st.heightScale;
  Vector3 hands = Vector3Add(Vector3Scale(d, match::dive::kArm / hs), Vector3{0.0f, (0.25f + 1.9f * up) / hs, 0.0f});
  // (the pelvis comes down no faster than it falls: into a dive along the
  // grass the trunk goes down towards the hands ahead of it)
  const float floor = 0.5f - 0.3f * smooth01((b.actTime - 0.2f) / 0.22f);
  stretchOut(a, d, side, 1.5f + (0.7f - 1.5f) * up, hands, floor, st.len);
  bool left = side > 0.0f;  // the leg that pushed off (below)
  // (from a body level with the grass or going down head first, the legs hang
  // down behind it towards the grass instead of going up in line with it)
  const float over = kJ[kPelvis].y + a.offset.y - 0.15f;
  const float hang = std::max(0.0f, std::hypot(a.body.x, a.body.z) - 0.5f * PI + std::asin(std::clamp(over / 0.85f, 0.0f, 0.5f)));
  (left ? a.hipL : a.hipR) = {0.1f, 0.0f, hang - 0.15f};
  (left ? a.knL : a.knR) = 0.2f;
  (left ? a.anL : a.anR) = 0.5f;
  (left ? a.hipR : a.hipL) = {0.6f, 0.0f, 0.1f - hang};
  (left ? a.knR : a.knL) = 0.9f;
  (left ? a.anR : a.anL) = 0.3f;
  a.arL = a.arR = 0.0f;
}

// Lying on the side the dive went to (as the dive leaves the keeper, and as
// he gets up from it): the body along the grass, the hands beyond the head
// as far out as the match had them; the leg below straight along the grass,
// the other one bent over it, down onto the grass in front of it.
void diveLie(const Body& b, const FigureStyle& st, float side, Angles& a) {
  Vector3 d = diveDirection(b);
  Vector3 hands = Vector3Add(Vector3Scale(d, match::dive::kArm / st.heightScale), Vector3{0.0f, 0.26f, 0.0f});
  stretchOut(a, d, side, 1.5f, hands, 0.2f, st.len);
  bool left = side > 0.0f;  // the leg below
  (left ? a.hipL : a.hipR) = {0.1f, 0.0f, 0.04f};
  (left ? a.knL : a.knR) = 0.15f;
  (left ? a.anL : a.anR) = 0.4f;
  (left ? a.hipR : a.hipL) = {0.8f, 0.0f, -0.45f};
  (left ? a.knR : a.knL) = 1.1f;
  (left ? a.anR : a.anL) = 0.3f;
  a.arL = a.arR = 0.0f;
}

// The dive to the side `side` (+1 / -1). `a` comes in as the standing pose.
void divePose(const Body& b, const FigureStyle& st, const AnimState& s, float side, Angles& a) {
  float t = b.actTime, hs = st.heightScale;
  float up = std::clamp(b.actParam, 0.0f, 1.0f);
  Angles fly = a, lie = a;
  diveFly(b, st, side, up, fly);
  diveLie(b, st, side, lie);
  // off the push into the air (stretching out as the hands of the match go
  // out, which are there after kArmTime: the arms need not fold up on the way
  // for a body ahead of them), then down onto the grass
  float k = smooth01(t / (1.1f * match::dive::kArmTime));
  float land = smooth01((t - diveLandStart(up)) / (diveLanded(up) - diveLandStart(up)));
  LegEnds ends = lerpEnds(legEnds(fly), legEnds(lie), land);
  for (size_t i = 0; i < 2; ++i) {
    const float stand = s.diveFeetSet ? s.diveKnees[i] : i == 0 ? kneeTurn(a.hipL, a.knL) : kneeTurn(a.hipR, a.knR);
    ends.knee[i] = stand + wrapPi(ends.knee[i] - stand) * k;
  }
  Angles p = blend(blend(a, fly, k), lie, land);
  if (t < 0.16f) p.offset.y -= 0.05f * std::sin(PI * t / 0.16f);  // down a little first, to push
  // The foot on the side of the dive stays where it was while the body goes
  // over it, pushing (not for long into a dive along the grass: that leg
  // gives way and the body falls onto its side), then goes along with the
  // body; the other one swings across from where it was.
  size_t push = side > 0.0f ? 0 : 1, swing = 1 - push;
  if (s.diveFeetSet) {
    float off = smooth01((t - (0.08f + 0.13f * up)) / 0.12f), lift = smooth01(t / 0.25f);
    // (each from its own hip, which is not yet where the body stretched out
    // has it: never further from it than the leg is long. One left behind on
    // the grass comes up off it as the leg gets straight)
    constexpr float kNear = 0.78f, kLeg = 0.85f;
    for (size_t i = 0; i < 2; ++i) {
      const Vector3 hip = hipOf(p, i == 0), there = lerp3(hipOf(fly, i == 0), hipOf(lie, i == 0), land);
      Vector3 stood = Vector3Subtract(toFigure(b, hs, s.diveFeet[i]), hip);
      const Vector3 flown = Vector3Subtract(ends.ankle[i], there);
      const float far = Vector3Length(stood);
      if (far > kNear) stood = Vector3Scale(stood, (kLeg - (kLeg - kNear) * std::exp((kNear - far) / (kLeg - kNear))) / far);
      ends.ankle[i] = Vector3Add(hip, lerp3(stood, flown, i == push ? off : lift));
    }
    // (flat on the grass while they are on it, on an edge or the toes past
    // what the ankle turns)
    ends.flat[push] = 1.0f - off;
    ends.flat[swing] = 1.0f - smooth01(t / 0.12f);
  }
  reachLegs(p, ends);
  a = p;
}

// Forward smother onto a ball in front: the body goes forward and down onto
// the grass face down, the arms out over the head to the ball. `a` comes in
// as the standing pose. The feet stay where they are on the grass while the
// body goes forward over them, then come off it, the legs out behind.
void smotherPose(const Body& b, const FigureStyle& st, const AnimState& s, Angles& a) {
  float t = b.actDur > 0.0f ? std::clamp(b.actTime / b.actDur, 0.0f, 1.0f) : 0.0f;
  float roll = keys(t, {{0.0f, 0.0f}, {0.25f, 1.0f}, {1.0f, 1.0f}});
  Angles down = a;
  down.pelvis = down.spine = {0.0f, 0.0f, 0.0f};
  down.body = {1.35f, 0.0f, 0.0f};
  down.offset = {0.0f, -0.75f, 0.25f};
  down.shL = down.shR = {2.9f, 0.0f, 0.2f};  // (along the grass, face down)
  down.elL = down.elR = 0.15f;
  down.hipL = {0.2f, 0.0f, 0.15f};
  down.hipR = {0.35f, 0.0f, 0.1f};
  down.knL = 0.35f;
  down.knR = 0.6f;
  down.clamp = 0.0f;
  layDown(down, st);
  LegEnds ends = lerpEnds(legEnds(a), legEnds(down), roll);
  Angles p = blend(a, down, roll);
  if (s.diveFeetSet) {
    float off = smooth01((b.actTime - 0.06f) / 0.14f);
    for (size_t i = 0; i < 2; ++i) {
      ends.ankle[i] = lerp3(toFigure(b, st.heightScale, s.diveFeet[i]), ends.ankle[i], off);
      ends.flat[i] = 1.0f - off;
    }
  }
  reachLegs(p, ends);
  a = p;
}

// Face down on the grass, as a fall leaves him (the legs by their angles).
void lyingFaceDown(Angles& a) {
  a.pelvis = a.spine = {0.0f, 0.0f, 0.0f};
  a.body.x = 1.42f;
  a.offset = {0.0f, -0.80f, -0.25f};
  a.clamp = 0.0f;
  a.shL = {2.4f, 0.0f, 0.5f};
  a.shR = {2.4f, 0.0f, 0.5f};
  a.elL = a.elR = 0.7f;
  a.hipL = {-0.15f, 0.0f, 0.12f};
  a.hipR = {-0.05f, 0.0f, 0.08f};
  a.knL = 0.5f;
  a.knR = 0.8f;
  a.anL = a.anR = 0.6f;
  a.head = {-0.6f, 0.0f, 0.0f};
}

// Kneeling upright on both knees, the shins flat on the grass behind them,
// the body leaning `lean` (+ forward, - back): the knee slide, the knees after
// a chance missed. The thighs keep the shins level whatever the lean.
void kneelPose(Angles& a, float lean) {
  a.body = {lean, 0.0f, 0.0f};
  // (knee joints about 7 cm over the grass, the thighs 0.42 m long)
  a.offset = {0.0f, -0.455f, 0.0f};
  a.pelvis = {0.0f, 0.0f, 0.0f};
  a.hipL = {0.0f, 0.0f, 0.10f};
  a.hipR = {0.0f, 0.0f, 0.10f};
  a.knL = a.knR = 0.5f * PI - lean;
  a.anL = a.anR = 0.95f;  // the tops of the feet towards the grass
  a.arL = a.arR = 0.0f;
  a.clamp = 0.0f;
  a.ik = 0.0f;
}

// Up from a fall (render/Ragdoll), the poses on the way. On the back: the
// trunk pitched back onto the grass, the legs along it, a little bent, the
// arms by the sides, the head up to look along the body.
void lyingFaceUp(Angles& a) {
  a.body = {-1.42f, 0.0f, 0.0f};
  a.offset = {0.0f, -0.80f, -0.45f};
  a.pelvis = {0.0f, 0.0f, 0.0f};
  a.spine = {0.0f, 0.0f, 0.0f};
  a.clamp = 0.0f;
  a.ik = 0.0f;
  a.shL = a.shR = {0.25f, 0.0f, 0.5f};
  a.elL = a.elR = 0.3f;
  a.hipL = {0.20f, 0.0f, 0.12f};
  a.hipR = {0.08f, 0.0f, 0.10f};
  a.knL = 0.5f;
  a.knR = 0.25f;
  a.anL = a.anR = 0.3f;
  a.arL = a.arR = 0.0f;
  a.head = {0.4f, 0.0f, 0.0f};
}

// Sitting up on the grass where he lay: leaning back on the hands behind
// him, the knees up and the feet flat in front, where he will stand (the
// pelvis joint 0.12 over the grass: the thighs 45 degrees up, the shins down
// to the soles, the arms straight to the grass behind).
void sittingUp(Angles& a) {
  a.body = {-0.30f, 0.0f, 0.0f};
  a.offset = {0.0f, -0.85f, -0.50f};
  a.pelvis = {0.0f, 0.0f, 0.0f};
  a.spine = {0.15f, 0.0f, 0.0f};
  a.clamp = 0.0f;
  a.ik = 0.0f;
  a.hipL = {2.06f, 0.0f, 0.15f};
  a.hipR = {2.06f, 0.0f, 0.15f};
  a.knL = a.knR = 1.56f;
  a.anL = a.anR = 0.80f;
  a.arL = a.arR = 0.0f;
  a.shL = a.shR = {-0.6f, 0.0f, 0.25f};
  a.elL = a.elR = 0.1f;
  a.head = {0.15f, 0.0f, 0.0f};
}

// On the hands and knees: the trunk level, the thighs straight down onto the
// knees, the shins along the grass behind, the arms straight down onto it.
void handsAndKnees(Angles& a) {
  a.body = {1.35f, 0.0f, 0.0f};
  a.offset = {0.0f, -0.45f, -0.25f};
  a.pelvis = {0.0f, 0.0f, 0.0f};
  a.spine = {0.0f, 0.0f, 0.0f};
  a.clamp = 0.0f;
  a.ik = 0.0f;
  a.hipL = {1.35f, 0.0f, 0.10f};
  a.hipR = {1.35f, 0.0f, 0.10f};
  a.knL = a.knR = 0.5f * PI;
  a.anL = a.anR = 0.95f;
  a.arL = a.arR = 0.0f;
  a.shL = a.shR = {1.35f, 0.0f, 0.15f};
  a.elL = a.elR = 0.1f;
  a.head = {-0.9f, 0.0f, 0.0f};
}

// Crouched over the feet on the way up: the trunk forward over them, the
// thighs a little under level, the shins back to the flat feet, the arms
// forward for the balance.
void squatUp(Angles& a) {
  a.body = {0.55f, 0.0f, 0.0f};
  a.offset = {0.0f, -0.235f, -0.15f};
  a.pelvis = {0.0f, 0.0f, 0.0f};
  a.spine = {0.0f, 0.0f, 0.0f};
  a.clamp = 0.0f;
  a.ik = 0.0f;
  a.hipL = {1.6f, 0.0f, 0.12f};
  a.hipR = {1.6f, 0.0f, 0.12f};
  a.knL = a.knR = 1.36f;
  a.anL = a.anR = -0.305f;
  a.arL = a.arR = 0.0f;
  a.shL = a.shR = {0.7f, 0.0f, 0.2f};
  a.elL = a.elR = 0.5f;
  a.head = {-0.2f, 0.0f, 0.0f};
}

// Face down with the hands on the grass beside the chest, the elbows up,
// ready to push the body up (the legs as lyingFaceDown has them). The hands
// are put on the grass by getUpHands; these angles are the way there.
void pushUpReady(Angles& a) {
  lyingFaceDown(a);
  a.shL = a.shR = {-0.9f, 0.0f, 0.6f};
  a.elL = a.elR = 2.3f;
  a.head.x = -0.45f;
}

// The pose the get-up starts from, lying on the front or the back (the
// physics of the fall arranges the body that way before it, Ragdoll::kSettle).
Angles lyingToGetUp(bool onBack, const FigureStyle& st) {
  Angles a;
  if (onBack) lyingFaceUp(a);
  else pushUpReady(a);
  layDown(a, st);
  return a;
}

// Up from where a fall left him (the physics of it, render/Ragdoll): from
// the front pushed up onto the hands and knees, a foot at a time forward
// under the body; from the back sitting up, the heels drawn in, the hands
// pushing off the grass behind; then crouched over the feet and up. The
// lying pose starts where the body lay (turned and moved onto it), which
// fades on the way up: UpKeys has the poses so placed, and when the body
// reaches each (of the get-up's time).
struct UpKeys {
  Angles lie, mid, low;
};
constexpr float kUpMid = 0.42f, kUpLow = 0.72f;

struct UpFrom {
  bool onBack = false;
  float yaw = 0.0f;     // the lying body turned about the vertical (rad)
  Vector3 shift{};      // and moved (figure space)
};
UpFrom upFrom(const AnimState& s) { return {s.upOnBack, s.upYaw, s.upShift}; }

UpKeys upKeys(const UpFrom& u, const FigureStyle& st) {
  UpKeys k;
  k.lie = lyingToGetUp(u.onBack, st);
  if (u.onBack) {
    sittingUp(k.mid);
    layDown(k.mid, st, true);
  } else {
    handsAndKnees(k.mid);
    layDown(k.mid, st, false, true);
  }
  squatUp(k.low);
  k.lie.body.y += u.yaw;
  k.lie.offset = Vector3Add(k.lie.offset, u.shift);
  k.mid.body.y += 0.4f * u.yaw;
  k.mid.offset = Vector3Add(k.mid.offset, Vector3Scale(u.shift, 0.4f));
  return k;
}

// A point (figure space) seen from the pelvis of a pose as if the pose were
// not turned about the vertical, and back.
Vector3 pelvisAt(const Angles& a) { return Vector3Add(kJ[kPelvis], a.offset); }
Vector3 unturned(const Angles& a, Vector3 p) {
  Vector3 d = Vector3Subtract(p, pelvisAt(a));
  float c = std::cos(a.body.y), sn = std::sin(a.body.y);
  return {d.x * c - d.z * sn, d.y, d.x * sn + d.z * c};
}
Vector3 turnedWith(const Angles& a, Vector3 r) {
  float c = std::cos(a.body.y), sn = std::sin(a.body.y);
  return Vector3Add(pelvisAt(a), {r.x * c + r.z * sn, r.y, -r.x * sn + r.z * c});
}

float getUpFromFall(const FigureStyle& st, const AnimState& s, float t, Angles& a) {
  const UpKeys k = upKeys(upFrom(s), st);
  const float u1 = smooth01(t / kUpMid), u2 = smooth01((t - kUpMid) / (kUpLow - kUpMid));
  a = t < kUpMid ? blend(k.lie, k.mid, u1) : blend(k.mid, k.low, u2);
  // (from lying to kneeling, or to sitting, he never leaves the grass, nor
  // goes into it on the way)
  if (t < kUpMid) settle(a, st, !s.upOnBack);
  // The legs by where the feet go: the angles of two poses blended would
  // sweep a foot through the grass on its way from behind the knees to under
  // the body. Coming up onto the knees (onto the seat) the feet are drawn
  // along the grass with the body; then from the knees a foot at a time is
  // brought forward under the body, the right one first, lifted over the
  // grass; sitting, the feet stay where they are as the body rises over them.
  LegEnds e;
  for (size_t i = 0; i < 2; ++i) {
    const bool left = i == 0;
    float p = 0.0f;
    const Vector3 lie = ankleOf(k.lie, left, p), mid = ankleOf(k.mid, left, p), low = ankleOf(k.low, left, p);
    if (t < kUpMid) {
      e.ankle[i] = turnedWith(a, lerp3(unturned(k.lie, lie), unturned(k.mid, mid), u1));
      e.flat[i] = s.upOnBack ? u1 : 0.0f;
    } else if (s.upOnBack) {
      e.ankle[i] = lerp3(mid, low, u2);
      e.flat[i] = 1.0f;
    } else {
      const float v = smooth01((t - kUpMid - (left ? 0.06f : 0.0f)) / 0.26f);
      // (across the grass as the turning pelvis sees it: from where the foot
      // is to under the body, it comes in behind the hip; straight across
      // the ground, with the body turning, it would pass by the side of the
      // hip, where the bent leg can only follow by throwing the knee round)
      e.ankle[i] = turnedWith(a, lerp3(unturned(a, mid), unturned(k.low, low), v));
      e.ankle[i].y = mid.y + (low.y - mid.y) * v + 0.13f * std::sin(PI * v);
      e.flat[i] = v;
      // (the foot turns at the ankle as it steps, not before: still behind
      // the knee it keeps its toes on the grass)
      (left ? a.anL : a.anR) = (left ? k.mid.anL : k.mid.anR) + ((left ? k.low.anL : k.low.anR) - (left ? k.mid.anL : k.mid.anR)) * v;
      (left ? a.arL : a.arR) = (left ? k.mid.arL : k.mid.arR) + ((left ? k.low.arL : k.low.arR) - (left ? k.mid.arL : k.mid.arR)) * v;
    }
    auto knee = [left](const Angles& p) { return left ? kneeTurn(p.hipL, p.knL) : kneeTurn(p.hipR, p.knR); };
    const float from = knee(t < kUpMid ? k.lie : k.mid), to = knee(t < kUpMid ? k.mid : k.low);
    e.knee[i] = from + wrapPi(to - from) * (t < kUpMid ? u1 : u2);
  }
  reachLegs(a, e);
  return keys(t, {{0.0f, 1.0f}, {kUpLow, 1.0f}, {1.0f, 0.0f}});
}

void trophyPose(const Body& b, const FigureStyle& st, Angles& a);  // (with the hands, below)

// The figure of whoever he is with (AnimState::mate) in figure units of his
// own, how tall that one is against him, and his chest (as the model has it)
// there. on: somebody is.
struct Other {
  bool on = false;
  float size = 1.0f;
  Matrix where{}, chest{};
};
// `lean`: of that one's trunk, when he has not been posed yet.
Other otherOne(const Body& b, const FigureStyle& st, const AnimState& s, float lean) {
  Other o;
  const AnimState::Mate& m = s.mate;
  if (!m.body || !m.style) return o;
  const float hs = std::max(0.3f, st.heightScale), his = std::max(0.3f, m.style->heightScale);
  o.on = true;
  o.size = his / hs;
  o.where = mul(MatrixInvert(figureModel(b.pos, b.floorY, b.facing, hs)), figureModel(m.body->pos, m.body->floorY, m.body->facing, his));
  o.chest = mul(o.where, m.pose ? m.pose->mesh[kSpine] : mul(mul(T(kJ[kSpine]), R(lean, 0.0f, -0.05f)), T(Vector3Negate(kJ[kSpine]))));
  return o;
}

// Whoever he has in his arms (match::Gesture::Hug, AnimState::mate), as he
// has him: in figure units of his own.
struct Embraced {
  bool on = false;
  float near = 0.0f;  // 0 (still coming) .. 1 (his arms are round him)
  float size = 1.0f;  // of that one against his own
  float lean = 0.0f;  // how far each leans in for the chests to meet (rad)
  Matrix chest{};     // the chest of the figure of that one (as the model has it) in his own space
};
Embraced embraced(const Body& b, const FigureStyle& st, const AnimState& s) {
  Embraced e;
  const Other o = otherOne(b, st, s, 0.0f);
  if (!o.on) return e;
  const float gap = o.where.m14, aside = std::fabs(o.where.m12);  // (in front of him, and to a side)
  if (gap < 0.1f || gap > match::hug::kReach || aside > 0.45f) return e;
  e.on = true;
  // (coming nearer, and turning to him)
  e.near = smooth01((match::hug::kReach - gap) / (match::hug::kReach - 0.52f)) * smooth01((0.45f - aside) / 0.25f);
  e.size = o.size;
  // (a chest comes this much nearer for each radian of it)
  constexpr float kNearer = 0.26f;
  e.lean = e.near * std::asin(std::clamp((gap - st.len.chest - e.size * s.mate.style->len.chest - 0.005f) / (2.0f * kNearer), 0.0f, 0.30f));
  // (his chest as he had it a moment ago; not posed yet: leaning like this one)
  e.chest = s.mate.pose ? o.chest : otherOne(b, st, s, e.lean).chest;
  return e;
}

// His hands on somebody in front of him (match/Clash.hpp): that one's chest;
// none when he is out of reach.
Other squaredUp(const Body& b, const FigureStyle& st, const AnimState& s) {
  Other o = otherOne(b, st, s, 0.0f);
  o.on = o.on && o.where.m14 > 0.15f && o.where.m14 < 1.25f && std::fabs(o.where.m12) < 0.6f;
  return o;
}

// Gestures of the ceremonies of a stoppage (match::Gesture): celebrations,
// reactions to a card, to a goal conceded, to a chance missed. Gestures of
// the arms leave the legs to the gait (they are made walking or running too);
// those on the grass (knees, sitting) give the legs by their angles; the
// crouch and the jump keep the feet of the gait. Where the hands go onto the
// body (hips, head), together (clapping) or round a teammate, the arms are
// solved to it (gestureHands); the angles here are the way there.
float gesturePose(const Body& b, const FigureStyle& st, const AnimState& s, float t, float ik0, Angles& a) {
  using match::Gesture;
  const Gesture g = match::gestureOf(b.actParam);
  const float sec = b.actTime;
  const float in = keys(t, {{0.0f, 0.0f}, {0.12f, 1.0f}, {0.88f, 1.0f}, {1.0f, 0.0f}});
  switch (g) {
    case Gesture::ArmsOpen:  // the aeroplane, running to the corner
      a.ik = ik0;
      a.shL = a.shR = {0.3f, 0.0f, 1.42f};
      a.elL = a.elR = 0.12f;
      a.spine.x -= 0.08f;
      a.head.x -= 0.12f;
      return in;
    case Gesture::ArmsUp: {  // both fists up, pumping
      a.ik = ik0;
      float pump = 0.5f + 0.5f * std::sin(sec * 2.0f * PI * 1.6f);
      // (actSpeed 0..1: people close on both sides, the arms straight up)
      const float close = std::clamp(b.actSpeed, 0.0f, 1.0f);
      a.shL = a.shR = {2.75f, 0.0f, 0.42f - 0.32f * close};
      a.elL = 0.2f + 0.55f * pump;
      a.elR = 0.2f + 0.55f * (1.0f - pump);
      if (close > 0.0f && in > 1e-3f) {
        // (and on the way there the hands past his own shoulders, the elbows
        // bent: not over whoever stands in front)
        const float fold = close * 1.9f * std::sin(PI * in) / in;
        a.elL += fold;
        a.elR += fold;
      }
      a.spine.x = std::min(a.spine.x, 0.0f) - 0.12f;
      a.head.x = -0.32f;
      return in;
    }
    case Gesture::Point:  // the arm on the teammate's side (solved along the line to him)
      a.ik = ik0;
      a.head.x = -0.05f;
      return in;
    case Gesture::Hug: {
      // arms round the teammate (gestureHands), leaning in until their
      // chests meet, the head to his left beside that one's; until somebody
      // is there, the arms open for him
      a.ik = ik0;
      const Embraced e = embraced(b, st, s);
      a.shL = a.shR = {1.05f, 0.0f, 0.85f};
      a.elL = a.elR = 0.55f;
      a.head.x = -0.05f;
      if (!e.on) return in;
      // (someone much shorter turns his cheek to that one's chest)
      const float small = e.near * std::clamp((e.size - 1.0f) / 0.22f, 0.0f, 1.0f), lean = e.lean * (1.0f - 0.15f * small);
      a.pelvis = {0.45f * lean, 0.0f, 0.0f};
      a.spine = {0.55f * lean, 0.0f, -0.05f * e.near};
      a.offset.z -= 0.04f * std::sin(lean);
      a.head = {-0.05f * (1.0f - e.near) - 0.55f * lean - 0.12f * small, 0.22f * e.near + 0.60f * small, -0.10f * e.near};
      return in;
    }
    case Gesture::Applaud:
      a.ik = ik0;
      a.shL = a.shR = {1.1f, 0.0f, 0.2f};
      a.elL = a.elR = 1.7f;
      return in;
    case Gesture::HandsOnHips:
      a.ik = ik0;
      a.shL = a.shR = {-0.15f, 0.0f, 0.7f};
      a.elL = a.elR = 1.85f;
      a.head.x += 0.12f;
      return in;
    case Gesture::HandsOnHead:
      a.ik = ik0;
      a.shL = a.shR = {2.3f, 0.0f, 1.0f};
      a.elL = a.elR = 2.3f;
      a.spine.x -= 0.06f;
      a.head.x = 0.05f;
      return in;
    case Gesture::LookUp:  // head back to the sky, hands behind it
      a.ik = ik0;
      a.shL = a.shR = {2.4f, 0.0f, 1.1f};
      a.elL = a.elR = 2.4f;
      a.spine.x -= 0.12f;
      a.head.x = -0.55f;
      return in;
    case Gesture::Protest: {  // arms out, palms up, at the referee
      a.ik = ik0;
      float beat = 0.5f + 0.5f * std::sin(sec * 2.0f * PI * 1.3f);
      a.shL = {0.65f + 0.3f * beat, 0.0f, 0.55f};
      a.shR = {0.65f + 0.3f * (1.0f - beat), 0.0f, 0.55f};
      a.elL = a.elR = 0.85f;
      a.spine.x += 0.06f;
      a.head.x = -0.08f;
      return in;
    }
    case Gesture::Plead: {  // hands together in front of the chest, pumped at the referee
      a.ik = ik0;
      const float pump = 0.5f + 0.5f * std::sin(sec * 2.0f * PI * 1.4f);
      a.shL = a.shR = {1.15f + 0.15f * pump, 0.0f, 0.18f};
      a.elL = a.elR = 1.5f;
      a.spine.x += 0.08f + 0.05f * pump;
      a.head.x = -0.12f;
      return in;
    }
    case Gesture::WaveOff: {  // the right hand up in front waving side to side, the head shaking
      a.ik = ik0;
      const float wave = std::sin(sec * 2.0f * PI * 2.1f);
      a.shR = {1.3f, 0.0f, 0.3f + 0.38f * wave};
      a.elR = 1.15f;
      a.shL = {0.12f, 0.0f, 0.14f};
      a.elL = 0.35f;
      a.head.y += 0.22f * std::sin(sec * 2.0f * PI * 1.5f);
      a.head.x = -0.04f;
      return in;
    }
    case Gesture::RaiseArm: {  // one arm straight up, the hand open (the arm on actDir's side, as Point)
      a.ik = ik0;
      const float lat = b.actDir.x * std::sin(b.facing) - b.actDir.y * std::cos(b.facing);
      const Vector3 up{2.85f, 0.0f, 0.2f};
      if (lat >= 0.0f) {
        a.shL = up;
        a.elL = 0.1f;
      } else {
        a.shR = up;
        a.elR = 0.1f;
      }
      a.head.x = -0.08f;
      return in;
    }
    case Gesture::HeadDown: {
      // Shoulders down, looking at the grass, the arms hanging. On the way
      // somewhere he walks as somebody dejected does: the captured walk of
      // one (render/Motion.hpp), who acted it: three quarters of the way to it.
      a.ik = ik0;
      a.shL = a.shR = {0.02f, 0.0f, 0.07f};
      a.elL = a.elR = 0.15f;
      a.spine.x += 0.16f;
      a.head.x = 0.6f;
      if (motion::ready() && s.plan.stepping) {
        const float k = 0.75f * std::clamp(s.plan.speed / 0.6f, 0.0f, 1.0f) * (1.0f - s.plan.run);
        const motion::Upper u = motion::dejected().at(s.gait.phase);
        a.pelvis.x += (u.pelvis.x - a.pelvis.x) * k, a.pelvis.z += (u.pelvis.z - a.pelvis.z) * k;
        a.spine.x += (u.spine.x - a.spine.x) * k, a.spine.z += (u.spine.z - a.spine.z) * k;
        a.head = lerp3(a.head, u.head, k);
        a.shL = lerp3(a.shL, u.shL, k), a.shR = lerp3(a.shR, u.shR, k);
        a.elL += (u.elL - a.elL) * k, a.elR += (u.elR - a.elR) * k;
      }
      return in;
    }
    case Gesture::FaceOff:
    case Gesture::Shove:
    case Gesture::Grab:
    case Gesture::HoldBack: {
      // Two of them at each other, or one held back by a teammate: the chest
      // and the chin at him, the eyes on his; the hands on him are solved to
      // his chest as he has it (gestureHands).
      a.ik = ik0;
      const Other o = squaredUp(b, st, s);
      const float to = o.on ? std::clamp(std::atan2(o.where.m12, o.where.m14), -0.6f, 0.6f) : 0.0f;
      float lean = 0.10f, into = 0.22f, away = 0.30f;  // (s: into it, and out of it)
      switch (g) {
        case Gesture::FaceOff: {
          // the arms low and out, the palms to him: what? (or, actSpeed 1, a
          // finger at his chest, the other hand a fist; held back, nobody in
          // reach: the chest at him, the arms thrown back, out of the way of
          // whoever gets hold of him)
          const float beat = std::sin(sec * 2.0f * PI * 0.85f);
          lean = 0.12f + 0.03f * beat;
          a.shL = a.shR = {-0.12f + 0.10f * beat, 0.0f, 0.52f + 0.08f * beat};
          a.elL = a.elR = 0.75f;
          if (b.actSpeed > 0.5f) a.shL = {-0.22f, 0.0f, 0.34f}, a.elL = 0.6f, a.shR = {0.35f, 0.0f, 0.25f}, a.elR = 2.0f;
          if (!s.mate.body) lean += 0.04f, a.shL = a.shR = {-0.50f + 0.10f * beat, 0.0f, 0.44f + 0.06f * beat}, a.elL = a.elR = 0.55f;
          a.head.y = 0.05f * std::sin(sec * 2.0f * PI * 0.6f);
          a.head.z = 0.07f * beat;
          break;
        }
        case Gesture::Shove: {
          // drawn back, into his chest, the arms driven out after him
          using namespace match::clash;
          into = 0.10f, away = 0.26f;
          lean = keys(sec, {{0.0f, 0.08f}, {0.10f, -0.03f}, {kShoveHit, 0.17f}, {kShoveOut, 0.27f}, {0.64f, 0.12f}, {kShove, 0.06f}});
          a.shL.x = a.shR.x = keys(sec, {{0.0f, 0.35f}, {kShoveOut, 0.75f}, {kShove, 0.35f}});
          a.shL.z = a.shR.z = 0.18f;
          a.elL = a.elR = keys(sec, {{0.0f, 2.0f}, {kShoveOut, 1.45f}, {kShove, 0.9f}});
          break;
        }
        case Gesture::Grab: {
          // his shirt in both hands: pulling and pushing, one gives as the
          // other comes, and the two of them turning with it
          const float way = b.actSpeed > 0.5f ? 1.0f : -1.0f;
          lean = 0.20f + 0.08f * way * match::clash::tug(sec);
          a.pelvis.y = 0.10f * std::sin(sec * 2.9f);
          a.spine.y = 0.10f * std::sin(sec * 2.9f + 0.5f);
          a.spine.z = 0.05f * std::sin(sec * 2.3f);
          a.shL = a.shR = {0.55f, 0.0f, b.actSpeed > 0.5f ? 0.60f : 0.20f};
          a.elL = a.elR = 1.9f;
          break;
        }
        default:
          // both palms on the chest of a teammate, his weight into it
          lean = 0.18f + 0.03f * std::sin(sec * 2.0f * PI * 1.1f);
          a.shL = a.shR = {0.55f, 0.0f, 0.25f};
          a.elL = a.elR = 1.9f;
          a.head.y = 0.06f * std::sin(sec * 2.0f * PI * 0.7f);
          break;
      }
      a.pelvis.x += 0.45f * lean;
      a.spine.x = 0.55f * lean;
      a.offset.z -= 0.04f * std::sin(lean);
      // (up or down to the eyes of somebody taller or shorter)
      float up = 0.0f;
      if (const AnimState::Mate& m = s.mate; m.body && m.style)
        up = std::atan(1.63f * (m.style->heightScale - st.heightScale) / std::max(0.45f, match::dist(m.body->pos, b.pos)));
      a.head.x = -0.05f - 0.9f * lean - std::clamp(0.8f * up, -0.4f, 0.4f);
      a.head.y += to - 0.8f * (a.pelvis.y + a.spine.y);
      return smooth01(sec / into) * smooth01((b.actDur - sec) / away);
    }
    case Gesture::Part: {  // between two of them: the arms out to either side, looking at one and at the other
      a.ik = ik0;
      const float beat = std::sin(sec * 2.0f * PI * 1.2f);
      a.shL = {0.28f, 0.0f, 1.26f + 0.05f * beat};
      a.shR = {0.28f, 0.0f, 1.26f - 0.05f * beat};
      a.elL = 0.30f + 0.12f * beat;
      a.elR = 0.30f - 0.12f * beat;
      a.head.y = 0.75f * std::sin(sec * 2.0f * PI * 0.55f + 0.6f);
      a.head.x = -0.03f;
      return smooth01(sec / 0.30f) * smooth01((b.actDur - sec) / 0.35f);
    }
    case Gesture::Calm:  // hands out in front, palms down: easy, easy
      a.ik = ik0;
      a.shL = a.shR = {1.0f, 0.0f, 0.25f};
      a.elL = a.elR = 0.6f;
      return in;
    case Gesture::Crouch: {  // down on the heels, hands on the head (the feet stay)
      a.offset.y -= 0.42f;
      a.offset.z -= 0.1f;
      a.pelvis.x += 0.35f;
      a.spine.x = 0.45f;
      a.head.x = 0.35f;
      a.shL = a.shR = {2.3f, 0.0f, 1.0f};
      a.elL = a.elR = 2.3f;
      a.clamp = 0.0f;
      a.ik = 1.0f;
      mixSolvedLegs(b, st.heightScale, a);
      return keys(t, {{0.0f, 0.0f}, {0.18f, 1.0f}, {0.85f, 1.0f}, {1.0f, 0.0f}});
    }
    case Gesture::Jump: {
      // a crouch, up off both feet with a fist to the sky, down again. In a
      // row (a chant): actSpeed > 0, one every so many seconds, the arms kept
      // up all along (the right one, the left one with actDir.x < 0, both
      // with actDir.y > 0.5)
      const bool chant = b.actSpeed > 0.0f;
      const float u = chant ? std::fmod(sec, b.actSpeed) / b.actSpeed : t;
      float up = u < 0.25f || u > 0.75f ? 0.0f : 0.42f * std::sin(PI * (u - 0.25f) / 0.5f);
      float dip = u < 0.25f ? std::sin(PI * u / 0.25f) : u > 0.75f ? std::sin(PI * (u - 0.75f) / 0.25f) : 0.0f;
      if (chant) dip = u < 0.25f || u > 0.75f ? std::sin(PI * (u < 0.25f ? u + 0.25f : u - 0.75f) / 0.5f) : 0.0f;
      float air = std::clamp(up / 0.15f, 0.0f, 1.0f);
      a.offset.y += up - 0.12f * dip;
      a.clamp = 0.0f;
      a.hipL.x = a.hipR.x = 0.6f;
      a.hipL.z = a.hipR.z = 0.06f;
      a.knL = a.knR = 1.1f;
      a.anL = a.anR = 0.5f;
      a.arL = a.arR = 0.0f;
      a.footL.ankle.y += up * st.heightScale;
      a.footR.ankle.y += up * st.heightScale;
      a.ik = 1.0f - smooth01(air);
      a.shR = {2.9f, 0.0f, 0.3f};
      a.elR = 0.25f;
      a.shL = {0.9f + 0.6f * air, 0.0f, 0.6f};
      a.elL = 0.9f;
      a.spine.x = -0.1f * air;
      a.head.x = -0.3f;
      if (chant) {
        // (the other fist at the chest: there are people either side)
        a.shR = {2.9f, 0.0f, 0.12f};
        a.shL = {0.75f + 0.3f * air, 0.0f, 0.1f};
        a.elL = 1.75f;
        if (b.actDir.y > 0.5f) {
          a.shL = {2.75f, 0.0f, 0.12f};
          a.elL = 0.3f;
        } else if (b.actDir.x < 0.0f) {
          std::swap(a.shL, a.shR);
          std::swap(a.elL, a.elR);
        }
      }
      if (a.ik > 0.0f) mixSolvedLegs(b, st.heightScale, a);
      if (chant) return std::min(smooth01(sec / 0.12f), smooth01((b.actDur - sec) / 0.12f));
      return keys(t, {{0.0f, 0.0f}, {0.08f, 1.0f}, {0.92f, 1.0f}, {1.0f, 0.0f}});
    }
    case Gesture::KneeSlide:  // on the knees, chest out, head back, arms wide
      kneelPose(a, -0.12f);
      a.spine = {-0.3f, 0.0f, 0.0f};
      a.head = {-0.45f, 0.0f, 0.0f};
      a.shL = a.shR = {1.0f, 0.0f, 1.25f};
      a.elL = a.elR = 0.25f;
      return keys(t, {{0.0f, 0.0f}, {0.1f, 1.0f}, {0.88f, 1.0f}, {1.0f, 0.0f}});
    case Gesture::KneelHead:  // on the knees, bent forward, hands on the head
      kneelPose(a, 0.15f);
      a.spine = {0.45f, 0.0f, 0.0f};
      a.head = {0.5f, 0.0f, 0.0f};
      a.shL = a.shR = {2.3f, 0.0f, 1.0f};
      a.elL = a.elR = 2.3f;
      return keys(t, {{0.0f, 0.0f}, {0.14f, 1.0f}, {0.86f, 1.0f}, {1.0f, 0.0f}});
    case Gesture::Despair: {
      // the chance of the match gone (item 13.1): he sinks to his knees,
      // falls forward face down on the grass and stays there, then comes
      // back up onto his knees with his hands on his head, and stands
      Angles kneel = a, lie = a;
      kneelPose(kneel, 0.15f);
      kneel.spine = {0.45f, 0.0f, 0.0f};
      kneel.head = {0.5f, 0.0f, 0.0f};
      kneel.shL = kneel.shR = {2.3f, 0.0f, 1.0f};
      kneel.elL = kneel.elR = 2.3f;
      // flat out: the belly and the legs down on the grass, the forehead
      // buried in the arms folded round the head (elbows and forearms on it)
      lie.body = {1.54f, 0.0f, 0.0f};
      lie.offset = {0.0f, -0.852f, -0.25f};
      lie.pelvis = {0.0f, 0.0f, 0.0f};
      lie.spine = {0.0f, 0.0f, 0.0f};
      lie.head = {-0.2f, 0.0f, 0.0f};
      lie.shL = {2.51f, 1.76f, -0.46f};
      lie.elL = 1.99f;
      lie.shR = {2.53f, 1.67f, -0.41f};
      lie.elR = 1.80f;
      lie.hipL = {0.11f, 0.0f, 0.13f};
      lie.hipR = {0.11f, 0.0f, 0.09f};
      lie.knL = lie.knR = 0.13f;
      lie.anL = lie.anR = 1.0f;
      lie.arL = lie.arR = 0.0f;
      lie.clamp = 0.0f;
      lie.ik = 0.0f;
      layDown(kneel, st, false, true);
      layDown(lie, st);
      float down = smooth01(keys(t, {{0.0f, 0.0f}, {0.10f, 0.0f}, {0.24f, 1.0f}, {0.60f, 1.0f}, {0.74f, 0.0f}, {1.0f, 0.0f}}));
      a = blend(kneel, lie, down);
      return keys(t, {{0.0f, 0.0f}, {0.08f, 1.0f}, {0.94f, 1.0f}, {1.0f, 0.0f}});
    }
    case Gesture::BadgeKiss: {
      // the crest of the shirt pulled up to the lips with both hands and
      // kissed, the head bowed to it; then a fist to the stands, the other
      // hand beating on the crest, the chin up (the hands: gestureHands)
      a.ik = ik0;
      const float kiss = keys(t, {{0.0f, 0.0f}, {0.14f, 1.0f}, {0.52f, 1.0f}, {0.64f, 0.0f}, {1.0f, 0.0f}});
      a.shL = {1.2f + 1.55f * (1.0f - kiss), 0.0f, 0.35f + 0.1f * (1.0f - kiss)};
      a.elL = 1.9f - 1.6f * (1.0f - kiss);
      a.shR = {1.2f, 0.0f, 0.35f};
      a.elR = 1.9f;
      a.head.x = 0.42f * kiss - 0.22f * (1.0f - kiss) * smooth01((t - 0.5f) / 0.15f);
      a.head.y = 0.12f * kiss;  // to the crest's side (his left)
      a.spine.x += 0.06f * kiss;
      return in;
    }
    case Gesture::CupEar: {
      // a hand cupped behind the ear on the side of the stands, the face
      // turned away so the ear is to them, the other arm out, beckoning:
      // let me hear you
      a.ik = ik0;
      const float lat = b.actDir.x * std::sin(b.facing) - b.actDir.y * std::cos(b.facing);
      const float sx = lat >= 0.0f ? 1.0f : -1.0f;  // + the left hand
      const float beckon = 0.5f + 0.5f * std::sin(sec * 2.0f * PI * 1.1f);
      Vector3& cup = sx > 0.0f ? a.shL : a.shR;
      Vector3& free = sx > 0.0f ? a.shR : a.shL;
      cup = {2.3f, 0.0f, 1.2f};
      free = {0.85f, 0.0f, 0.95f};
      (sx > 0.0f ? a.elL : a.elR) = 2.2f;
      (sx > 0.0f ? a.elR : a.elL) = 0.45f + 0.5f * beckon;
      a.head.y = -sx * 0.32f;
      a.head.x = 0.05f;
      a.spine.x += 0.1f;
      a.spine.z += sx * 0.06f;
      return in;
    }
    case Gesture::Shush: {
      // a finger on the lips to the stands (the right hand: gestureHands),
      // chin up, leaning towards them, the other arm out a little
      a.ik = ik0;
      a.shR = {2.0f, 0.0f, 0.5f};
      a.elR = 2.3f;
      a.shL = {0.35f, 0.0f, 0.55f};
      a.elL = 0.3f;
      a.head.x = -0.1f;
      a.spine.x += 0.1f;
      return in;
    }
    case Gesture::SkyPoint: {
      // the fingers kissed, then both arms straight up to the sky, the head
      // back looking up after them
      a.ik = ik0;
      const float up = smooth01((t - 0.18f) / 0.14f);
      a.shL = {0.3f + 2.68f * up, 0.0f, 0.2f + 0.1f * up};
      a.shR = {0.3f + 2.68f * up, 0.0f, 0.2f + 0.1f * up};
      a.elL = a.elR = 0.05f + 0.25f * (1.0f - up);
      a.head.x = -0.1f - 0.48f * up;
      a.spine.x -= 0.1f * up;
      return in;
    }
    case Gesture::Trophy:  // as long as the ceremony needs, the hands going to it first
      a.ik = ik0;
      trophyPose(b, st, a);
      // (soon: the hands' way starts from where they hung, and it is what
      // keeps them clear of what the trophy stands on)
      return smooth01(sec / 0.24f);
    case Gesture::Medal:  // the head bowed for the medal, the arms at the sides
      a.ik = ik0;
      a.spine.x += 0.12f;
      a.head.x = 0.45f;
      a.shL = a.shR = {0.05f, 0.0f, 0.1f};
      a.elL = a.elR = 0.2f;
      return keys(t, {{0.0f, 0.0f}, {0.3f, 1.0f}, {0.72f, 1.0f}, {1.0f, 0.0f}});
    case Gesture::Present: {
      // both hands up in front at head height, as over the head of the one
      // in front, then down again
      a.ik = ik0;
      const float up = keys(t, {{0.0f, 0.0f}, {0.35f, 1.0f}, {0.65f, 1.0f}, {1.0f, 0.0f}});
      a.shL = a.shR = {0.45f + 1.3f * up, 0.0f, 0.24f};
      a.elL = a.elR = 0.95f - 0.45f * up;
      a.head.x = 0.12f;
      return keys(t, {{0.0f, 0.0f}, {0.15f, 1.0f}, {0.85f, 1.0f}, {1.0f, 0.0f}});
    }
    case Gesture::Anticipate: {
      // crouched, the hands on the knees (gestureHands), bouncing a little,
      // looking up at the captain: about to jump with the trophy
      const float bounce = 0.5f + 0.5f * std::sin(sec * 2.0f * PI * 1.8f);
      a.offset.y -= 0.2f + 0.05f * bounce;
      a.offset.z -= 0.04f;
      a.pelvis.x += 0.28f;
      a.spine.x = 0.36f;
      a.head.x = -0.28f;
      a.shL = a.shR = {0.75f, 0.0f, 0.22f};
      a.elL = a.elR = 0.3f;
      a.clamp = 0.0f;
      a.ik = 1.0f;
      mixSolvedLegs(b, st.heightScale, a);
      return std::clamp(sec / 0.4f, 0.0f, 1.0f);
    }
    case Gesture::Winded: {
      // bent over, the hands on the knees (gestureHands), the legs nearly
      // straight, the head hanging, the back going up and down as he breathes
      const float up = std::sin(sec * 2.0f * PI * 0.75f);
      a.offset.y -= 0.10f;
      a.offset.z -= 0.13f;
      a.pelvis = {a.pelvis.x + 0.62f, 0.0f, 0.0f};
      a.spine = {0.46f - 0.045f * up, 0.0f, 0.0f};
      a.head = {-0.30f + 0.05f * up, 0.0f, 0.0f};
      a.shL = a.shR = {0.95f, 0.0f, 0.2f};
      a.elL = a.elR = 0.4f;
      a.clamp = 0.0f;
      a.ik = 1.0f;
      mixSolvedLegs(b, st.heightScale, a);
      const float left = b.actDur - sec;
      return std::clamp(std::min(sec / 0.55f, left / 0.45f), 0.0f, 1.0f);
    }
    case Gesture::PhotoKneel: {
      // the front row of the photo: down on one knee (the right one; the left
      // one with actDir.x < 0), upright, the other foot flat in front, a hand
      // on the raised knee and the other on the thigh (gestureHands)
      const bool leftDown = b.actDir.x < 0.0f;
      kneelPose(a, 0.0f);
      (leftDown ? a.hipR : a.hipL) = {1.63f, 0.0f, 0.17f};
      (leftDown ? a.knR : a.knL) = 1.63f;
      (leftDown ? a.anR : a.anL) = 0.0f;
      a.spine = {0.05f, leftDown ? 0.05f : -0.05f, 0.0f};
      a.head = {-0.05f, 0.0f, 0.0f};
      a.shL = a.shR = {0.45f, 0.0f, 0.22f};
      a.elL = a.elR = 0.7f;
      return std::clamp(sec / 0.5f, 0.0f, 1.0f);
    }
    case Gesture::Sit: {
      // on the grass, leaning back, knees up and the feet flat in front, the
      // hands behind on the grass
      a.body = {-0.35f, 0.0f, 0.0f};
      a.offset = {0.0f, -0.85f, 0.05f};
      a.pelvis = {0.0f, 0.0f, 0.0f};
      a.hipL = {1.85f, 0.0f, 0.2f};
      a.hipR = {1.85f, 0.0f, 0.14f};
      a.knL = 1.27f;
      a.knR = 1.4f;
      a.anL = a.anR = 0.9f;
      a.arL = a.arR = 0.0f;
      a.spine = {0.15f, 0.0f, 0.0f};
      a.head = {0.2f, 0.0f, 0.0f};
      a.shL = a.shR = {-0.25f, 0.0f, 0.35f};
      a.elL = a.elR = 0.08f;
      a.clamp = 0.0f;
      a.ik = 0.0f;
      layDown(a, st, true);
      return keys(t, {{0.0f, 0.0f}, {0.15f, 1.0f}, {0.85f, 1.0f}, {1.0f, 0.0f}});
    }
    default: break;
  }
  return 0.0f;
}

// Pose of the current action written over `a`. Returns its weight (0..1).
float actionPose(const Body& b, const FigureStyle& st, const AnimState& s, Angles& a) {
  const float ik0 = a.ik;  // the gait's (a gesture of the arms leaves the legs to it)
  a.ik = 0.0f;  // the legs as the action's angles say (the kicks solve theirs)
  float t = b.actDur > 0.0f ? std::clamp(b.actTime / b.actDur, 0.0f, 1.0f) : 0.0f;
  // throws and kicks from the hands go on past the release (follow-through)
  float tf = b.actDur > 0.0f ? std::max(0.0f, b.actTime / b.actDur) : 0.0f;
  Vector2 left{std::sin(b.facing), -std::cos(b.facing)};
  float lat = b.actDir.x * left.x + b.actDir.y * left.y;
  switch (b.act) {
    case Act::Kick: a.ik = ik0; return strikePose(b, st.heightScale, s, a);
    case Act::Header: {
      // A short crouch, up so as to be highest when the head meets the ball
      // (as high as the ball needs), the back arched and snapped forward
      // through it, arms up and out for the balance (and the room) in the
      // air, down again in the follow-through.
      float ph = swingPhase(b);
      float jump = 0.06f + 0.40f * std::clamp(b.actParam, 0.0f, 1.0f);
      float r = (1.0f - ph) / 0.75f, f = ph - 1.0f;
      float up = ph < 0.25f ? 0.0f : ph <= 1.0f ? jump * (1.0f - r * r) : jump * (1.0f - f * f);
      float crouch = ph < 0.25f ? std::sin(PI * ph / 0.25f) : 0.0f;
      float air = std::clamp(up / 0.25f, 0.0f, 1.0f);  // (a little hop hardly tucks the legs)
      a.offset = {0.0f, up - 0.07f * crouch, 0.0f};
      a.clamp = 0.0f;
      // in the air the legs tuck up; on the grass (the crouch, the landing)
      // they stand on the feet of the gait, which stay where they are
      a.hipL.x = a.hipR.x = 0.5f;
      a.hipL.z = a.hipR.z = 0.06f;
      a.knL = a.knR = 0.85f;
      a.anL = a.anR = 0.45f;
      a.arL = a.arR = 0.0f;
      a.shL = {0.8f + 0.5f * air, 0.0f, 0.55f + 0.2f * air};
      a.shR = a.shL;
      a.elL = a.elR = 0.9f;
      // (the back arched while going up, then snapped forward, the head with
      // it, still going through the ball when it meets it and stopping in
      // the follow-through: fast, not instant)
      a.spine.x = keys(ph, {{0.0f, 0.1f}, {0.25f, 0.16f}, {0.65f, -0.22f}, {1.25f, 0.32f}, {2.0f, 0.06f}});
      a.head.x = keys(ph, {{0.0f, 0.0f}, {0.65f, -0.25f}, {1.25f, 0.3f}, {2.0f, 0.0f}});
      // (the feet of the gait go up with the body, off the grass without
      // scraping it, and from there to where the tuck has them: over it all
      // the way, whichever leg was behind)
      const float tucks = smooth01(air), hs = st.heightScale;
      for (bool of : {true, false}) {
        Angles::Foot& f = of ? a.footL : a.footR;
        float pitch = 0.0f;
        const Vector3 at = fromFigure(b, hs, ankleOf(a, of, pitch));
        f.ankle.y += up * hs;
        f.ankle = lerp3(f.ankle, at, tucks);
        f.pitch = Lerp(f.pitch, pitch, tucks);
        f.yaw += wrapPi(b.facing - f.yaw) * tucks;
        f.stands *= 1.0f - tucks;
        if (up > 0.0f) f.hold = Lerp(f.hold, 1.0f, tucks), f.clear = std::max(f.clear, 0.01f * tucks);
      }
      a.ik = 1.0f;
      mixSolvedLegs(b, hs, a);
      return smooth01(ph / 0.12f);
    }
    case Act::Tackle: a.ik = ik0; return strikePose(b, st.heightScale, s, a);
    case Act::Slide: {
      slidePose(a, lat < 0.0f, slidePelvisZ(b, s));
      layDown(a, st);
      // once the tackle is done the legs come in under the body, the feet
      // onto the grass where he will stand up, and the trunk comes up
      float g = smooth01((t - 0.55f) / 0.45f);
      if (g > 0.0f) {
        // (the feet go over the grass from where the slide has them: the
        // legs are solved to them all the way, so they neither sink into
        // the grass nor lift the body off it)
        float hs = st.heightScale, pitchL = 0.0f, pitchR = 0.0f;
        Vector3 fromL = fromFigure(b, hs, ankleOf(a, true, pitchL));
        Vector3 fromR = fromFigure(b, hs, ankleOf(a, false, pitchR));
        Angles sit = a;
        sitAfterSlide(b, st, s, sit);
        a = blend(a, sit, g);
        a.footL = sit.footL, a.footR = sit.footR;
        a.footL.ankle = lerp3(fromL, sit.footL.ankle, g);
        a.footR.ankle = lerp3(fromR, sit.footR.ankle, g);
        a.footL.pitch = pitchL * (1.0f - g);
        a.footR.pitch = pitchR * (1.0f - g);
        a.footL.ankle.y = std::max(a.footL.ankle.y, b.floorY + ankleOver(a.footL.pitch) * hs);
        a.footR.ankle.y = std::max(a.footR.ankle.y, b.floorY + ankleOver(a.footR.pitch) * hs);
        a.ik = 1.0f;
        mixSolvedLegs(b, hs, a);
      }
      return keys(t, {{0.0f, 0.0f}, {0.15f, 1.0f}, {1.0f, 1.0f}});
    }
    case Act::Fall:
    case Act::GetUp: {
      float w = downWeight(b.act, t);
      if (b.act == Act::GetUp && s.upSlide) {
        // Up from sitting after a slide, on the feet already on the grass:
        // the trunk comes forward over them, the hands push off the grass
        // and the hips rise into a crouch over the feet; from there he
        // stands up (the standing pose takes over).
        Angles sit = a, up = a;
        sitAfterSlide(b, st, s, sit);
        crouchAfterSlide(b, st, s, up);
        a = blend(sit, up, smooth01(t / 0.4f));
        a.offset.z = sit.offset.z + (up.offset.z - sit.offset.z) * smooth01(t / 0.32f);
        a.offset.y = sit.offset.y + (up.offset.y - sit.offset.y) * smooth01((t - 0.06f) / 0.34f);
        a.ik = 1.0f;
        mixSolvedLegs(b, st.heightScale, a);
        return keys(t, {{0.0f, 1.0f}, {0.4f, 1.0f}, {1.0f, 0.0f}});
      }
      if (b.act == Act::GetUp && s.upFromRag) return getUpFromFall(st, s, t, a);
      if (b.act == Act::GetUp && s.upSide != 0.0f) {
        // Up from lying on the side where the dive left the keeper: the body
        // rolls back up over the hips, the knees coming in under it halfway,
        // the one he lies on the furthest; the other one stays off the ball he
        // has at his chest.
        diveLie(b, st, s.upSide, a);
        const float kneel = std::sin(PI * t), over = b.holdingBall ? 0.6f : 0.8f;
        const bool onLeft = s.upSide > 0.0f;
        (onLeft ? a.hipL : a.hipR).x += 1.1f * kneel;
        (onLeft ? a.hipR : a.hipL).x += over * kneel;
        (onLeft ? a.knL : a.knR) += 1.5f * kneel;
        (onLeft ? a.knR : a.knL) += (over + 0.3f) * kneel;
        a.spine.x = 0.35f * kneel;
        return 1.0f - smooth01(t);
      }
      lyingFaceDown(a);
      layDown(a, st);
      return w;
    }
    case Act::ThrowIn: {
      // Both hands carry the ball (match/BallHold: up in front of the face,
      // behind the head, over it and released in front of the forehead); the
      // back arches with the wind-up and comes forward with the throw. The
      // arm angles below only show while the hands take or leave the ball.
      a.spine.x = keys(tf, {{0.0f, 0.0f}, {0.30f, -0.12f}, {0.50f, -0.24f}, {0.62f, -0.28f}, {0.85f, 0.0f}, {1.0f, 0.22f},
                            {1.49f, 0.30f}});
      a.head.x = keys(tf, {{0.0f, 0.0f}, {0.62f, 0.14f}, {1.0f, -0.08f}, {1.49f, -0.05f}});
      a.shL = {keys(tf, {{0.0f, 0.35f}, {0.50f, 2.6f}, {0.62f, 2.9f}, {1.0f, 2.1f}, {1.49f, 1.35f}}), 0.0f, 0.2f};
      a.shR = a.shL;
      a.elL = a.elR = keys(tf, {{0.0f, 1.9f}, {0.50f, 0.8f}, {0.62f, 1.7f}, {1.0f, 0.5f}, {1.49f, 0.3f}});
      // Both feet stay on the grass where they are (as the laws want them):
      // the knees give a little with the wind-up and straighten through the
      // throw.
      a.offset.y -= keys(tf, {{0.0f, 0.0f}, {0.62f, 0.03f}, {1.0f, 0.01f}, {1.49f, 0.0f}});
      a.ik = 1.0f;
      mixSolvedLegs(b, st.heightScale, a);
      return 1.0f;
    }
    case Act::GkDive: {
      float side = diveSide(b);  // 0: forward smother
      if (side == 0.0f) smotherPose(b, st, s, a);
      else divePose(b, st, s, side, a);
      return 1.0f;
    }
    case Act::GkCatch: {
      float high = std::clamp(b.actParam, 0.0f, 1.0f);
      a.shL = {1.35f + 1.3f * high, 0.0f, 0.18f};
      a.shR = a.shL;
      a.elL = a.elR = 0.55f;
      a.spine.x = 0.15f - 0.25f * high;
      a.offset.y = 0.25f * high * std::sin(PI * t);
      a.clamp = high > 0.5f ? 0.0f : 1.0f;
      return keys(t, {{0.0f, 0.0f}, {0.2f, 1.0f}, {0.85f, 1.0f}, {1.0f, 0.0f}});
    }
    case Act::GkThrow: {
      // Overarm: the right hand takes the ball back behind the shoulder (the
      // trunk turns away) and throws it over the top, the left arm points
      // the way. The right arm follows the ball (match/BallHold).
      a.spine.x = keys(tf, {{0.0f, 0.0f}, {0.55f, -0.15f}, {1.0f, 0.30f}, {1.49f, 0.35f}});
      a.spine.y = keys(tf, {{0.0f, 0.0f}, {0.55f, -0.45f}, {1.0f, 0.25f}, {1.49f, 0.30f}});
      a.pelvis.y = 0.4f * a.spine.y;
      a.shL = {keys(tf, {{0.0f, 0.4f}, {0.3f, 1.3f}, {0.6f, 1.45f}, {1.0f, 0.9f}, {1.49f, 0.55f}}), 0.0f, 0.3f};
      a.elL = 0.25f;
      a.shR = {keys(tf, {{0.0f, 0.4f}, {0.55f, 1.9f}, {1.0f, 2.3f}, {1.49f, 1.0f}}), 0.0f, 0.7f};
      a.elR = keys(tf, {{0.0f, 1.9f}, {0.55f, 1.6f}, {1.0f, 0.4f}, {1.49f, 0.3f}});
      // the feet stay where they are on the grass (the keeper has stopped to
      // throw): the knees give a little in the wind-up
      a.offset.y -= keys(tf, {{0.0f, 0.0f}, {0.55f, 0.03f}, {1.0f, 0.015f}, {1.49f, 0.0f}});
      a.ik = 1.0f;
      mixSolvedLegs(b, st.heightScale, a);
      return 1.0f;
    }
    case Act::GkVolley:
      // The ball held out, dropped (match/BallHold) and kicked as it falls.
      // Until the leg swings he goes on as he was, the hands on it.
      if (swingPhase(b) <= 0.0f) break;
      a.ik = ik0;
      return strikePose(b, st.heightScale, s, a);
    // (the referee's: the arms alone, walking or running too)
    case Act::Signal: {
      a.ik = ik0;
      if (std::fabs(lat) > 0.35f) {  // point with the arm on that side
        (lat > 0 ? a.shL : a.shR) = {0.2f, 0.0f, 1.55f};
        (lat > 0 ? a.elL : a.elR) = 0.05f;
      } else {  // both arms forward
        a.shL = {1.5f, 0.0f, 0.2f};
        a.shR = {1.5f, 0.0f, 0.2f};
        a.elL = a.elR = 0.05f;
      }
      return keys(t, {{0.0f, 0.0f}, {0.15f, 1.0f}, {0.85f, 1.0f}, {1.0f, 0.0f}});
    }
    case Act::Card: {
      // the arm straight up and a little forward, towards the player the
      // card is shown to; the head up to him, not to the sky
      a.ik = ik0;
      a.shR = {2.88f, 0.0f, 0.1f};
      a.elR = 0.04f;
      a.head.x = -0.06f;
      a.spine.x -= 0.03f;
      return keys(t, {{0.0f, 0.0f}, {0.12f, 1.0f}, {0.9f, 1.0f}, {1.0f, 0.0f}});
    }
    case Act::Whistle: {
      a.ik = ik0;
      a.shR = {0.95f, 0.0f, -0.1f};
      a.elR = 2.15f;
      return keys(t, {{0.0f, 0.0f}, {0.15f, 1.0f}, {0.85f, 1.0f}, {1.0f, 0.0f}});
    }
    case Act::Celebrate:
    case Act::React: return gesturePose(b, st, s, t, ik0, a);
    default: break;
  }
  // the ball held at the chest (the hands are put on it in computePose), the
  // arms hanging to one that is still low, or that goes down to the grass and
  // until he has straightened up from putting it there
  const match::hold::Point ball = match::hold::path(b, st.role == FigureRole::Keeper, st.heightScale);
  if ((b.holdingBall && ball.inHands) || b.act == Act::PlaceBall) {
    a.ik = ik0;
    const float low = 1.0f - smooth01((ball.local.y - 0.45f) / 0.55f);
    const Vector3 held = lerp3({0.35f, 0.0f, 0.25f}, {0.60f, 0.0f, 0.12f}, low);
    // (they come to it from how they swung as he walked up)
    const float comes = b.act == Act::None ? smooth01(b.holdTime / 0.30f) : 1.0f, elbow = Lerp(1.9f, 0.4f, low);
    a.shL = lerp3(a.shL, held, comes), a.shR = lerp3(a.shR, held, comes);
    a.elL = Lerp(a.elL, elbow, comes), a.elR = Lerp(a.elR, elbow, comes);
    const float down = match::hold::kPlaceRelease;
    return b.act == Act::PlaceBall ? 1.0f - smooth01((t - down) / (1.0f - down)) : 1.0f;
  }
  return 0.0f;
}

// ---------------------------------------------------------------------------
// The ball in the hands
// ---------------------------------------------------------------------------
// Shoulder to hand with the elbow bent by an angle of this cosine: the two
// lengths of the arm, squared, and the product that goes with the cosine.
struct ArmReach {
  float squares, product;
  explicit ArmReach(const Lengths& len, float beyond = kHandCentre) {
    const float up = kUpperArm * len.arms, down = kForearm * len.arms + beyond;
    squares = 0.0004f + up * up + down * down;
    product = 2.0f * up * down;
  }
  float at(float cosine) const { return std::sqrt(squares + product * cosine); }
};
float armMax(const Lengths& len) { return ArmReach(len).at(1.0f); }  // the arm straight
constexpr float kElbowMax = 2.6f;
constexpr float kPalm = 0.030f;  // centre of the hand to the palm

// Upper arm rotation (relative to the chest) and elbow bend that put the
// hand of one arm on `target` (figure space before the ground shift), the
// elbow turned towards `pole` (chest frame). A point out of reach is
// approached as close as the arm goes. What goes there is the point of the
// line of the forearm `beyond` the wrist: the centre of the hand, or with 0
// the wrist itself.
void solveArm(const Skeleton& sk, bool left, const Lengths& len, Vector3 target, Vector3 pole, Matrix& rot, float& elbow,
              float beyond = kHandCentre) {
  const Matrix& chest = sk.W[kSpine];
  Vector3 shoulder = Vector3Transform(boneOffset(left ? kUpperArmL : kUpperArmR, kSpine, len), chest);
  Vector3 d = dirIn(chest, Vector3Subtract(target, shoulder));
  float dl = Vector3Length(d);
  Vector3 dn = dl > 1e-5f ? Vector3Scale(d, 1.0f / dl) : Vector3{0.0f, -1.0f, 0.0f};
  const ArmReach arm(len, beyond);
  dl = std::clamp(dl, arm.at(std::cos(kElbowMax)), arm.at(1.0f) * 0.999f);
  elbow = std::acos(std::clamp((dl * dl - arm.squares) / arm.product, std::cos(kElbowMax), 1.0f));
  Vector3 e = elbowOffset(left, len);
  const float down = kForearm * len.arms + beyond;
  Vector3 h{left ? 0.02f : -0.02f, e.y - down * std::cos(elbow), down * std::sin(elbow)};
  Vector3 hn = Vector3Normalize(h);
  Vector3 en = Vector3Normalize(Vector3Subtract(e, Vector3Scale(hn, Vector3DotProduct(e, hn))));
  Vector3 pn = Vector3Subtract(pole, Vector3Scale(dn, Vector3DotProduct(pole, dn)));
  if (Vector3Length(pn) < 1e-4f) pn = std::fabs(dn.y) < 0.9f ? Vector3{0.0f, -1.0f, 0.0f} : Vector3{0.0f, 0.0f, 1.0f};
  pn = Vector3Normalize(Vector3Subtract(pn, Vector3Scale(dn, Vector3DotProduct(pn, dn))));
  // the rotation takes (h, elbow side, normal) of the arm onto (d, pole side, normal)
  const Vector3 from[3] = {hn, en, Vector3CrossProduct(hn, en)};
  const Vector3 to[3] = {dn, pn, Vector3CrossProduct(dn, pn)};
  float q[3][3] = {};
  for (int k = 0; k < 3; ++k) {
    const float fa[3] = {from[k].x, from[k].y, from[k].z}, ta[3] = {to[k].x, to[k].y, to[k].z};
    for (int r = 0; r < 3; ++r)
      for (int c = 0; c < 3; ++c) q[r][c] += ta[r] * fa[c];
  }
  rot = MatrixIdentity();
  rot.m0 = q[0][0], rot.m4 = q[0][1], rot.m8 = q[0][2];
  rot.m1 = q[1][0], rot.m5 = q[1][1], rot.m9 = q[1][2];
  rot.m2 = q[2][0], rot.m6 = q[2][1], rot.m10 = q[2][2];
}

// Elbow pole (chest frame): down and out with the ball in front of the
// chest, forward and out above the head. For the overarm throw (`oneHand`
// 0..1), `t` through it: out to the side with the ball over the shoulder,
// going ahead of the hand over the top.
Vector3 armPole(bool left, Vector3 shoulderToTarget, float oneHand, float t) {
  float side = left ? 1.0f : -1.0f;
  float up = smooth01((shoulderToTarget.y + 0.15f) / 0.45f);
  const Vector3 both = lerp3(Vector3{side * 0.6f, -1.0f, -0.3f}, Vector3{side * 0.75f, 0.15f, 0.65f}, up);
  if (oneHand <= 0.0f) return both;
  const Vector3 over{side * 0.9f, keys(t, {{0.62f, -0.55f}, {0.85f, -0.1f}, {1.0f, -0.1f}, {1.49f, -0.9f}}),
                     keys(t, {{0.62f, -0.05f}, {0.85f, 0.4f}, {1.0f, 0.3f}, {1.49f, -0.2f}})};
  return lerp3(Vector3Normalize(both), Vector3Normalize(over), oneHand);
}

// ---------------------------------------------------------------------------
// The hands
// ---------------------------------------------------------------------------
HandShape fingers(float fingers1, float fingers2, float index1, float index2, float thumb1, float thumb2) {  // degrees
  HandShape h;
  h.fingers1 = fingers1 * DEG2RAD, h.fingers2 = fingers2 * DEG2RAD;
  h.index1 = index1 * DEG2RAD, h.index2 = index2 * DEG2RAD;
  h.thumb1 = thumb1 * DEG2RAD, h.thumb2 = thumb2 * DEG2RAD;
  return h;
}
const HandShape kRelaxedHand = fingers(25, 30, 18, 22, 8, 10), kRunningHand = fingers(40, 48, 33, 40, 14, 18),
                kOpenHand = fingers(8, 10, 5, 8, 0, 2), kFlatHand = fingers(3, 3, 3, 3, 0, 0), kFist = fingers(80, 95, 78, 95, 25, 40),
                kPointing = fingers(80, 95, 4, 4, 30, 35), kGrip = fingers(68, 78, 62, 74, 20, 32), kPinch = fingers(52, 62, 25, 88, -5, 30),
                kBallHand = fingers(20, 24, 17, 20, 4, 6), kCupped = fingers(18, 24, 14, 20, 6, 10),
                kRestingHand = fingers(8, 12, 6, 10, 2, 4), kPressing = fingers(-7, 3, -6, 2, -4, 0), kHeadHand = fingers(18, 16, 22, 30, -14, -8), kNapeHand = fingers(5, 12, 22, 15, 5, 0);

// The wrist bent (rad): `flex` the palm towards the forearm (< 0: the back of
// the hand), `side` towards the thumb, `turn` the palm to the back (the arm
// hanging: the thumb to the body).
Quaternion wrist(bool left, float flex, float side, float turn) {
  const float s = left ? 1.0f : -1.0f;
  return QuaternionFromMatrix(mul(mul(MatrixRotateY(-s * turn), MatrixRotateZ(-s * flex)), MatrixRotateX(-side)));
}

HandShape mix(const HandShape& a, const HandShape& b, float t) {
  auto l = [t](float x, float y) { return x + (y - x) * t; };
  HandShape h;
  h.thumb1 = l(a.thumb1, b.thumb1), h.thumb2 = l(a.thumb2, b.thumb2);
  h.index1 = l(a.index1, b.index1), h.index2 = l(a.index2, b.index2);
  h.fingers1 = l(a.fingers1, b.fingers1), h.fingers2 = l(a.fingers2, b.fingers2);
  h.wrist = QuaternionSlerp(a.wrist, b.wrist, t);
  return h;
}

// The flat left hand as it lies on something (its frame: from the wrist, the
// fingers along -y, the thumb towards +z; the right one mirrors it): the way
// out of the palm, along the fingers, how high over it the wrist is, and the
// middle of the palm from there.
constexpr Vector3 kPalmOut{-0.927f, 0.204f, -0.315f}, kFingersAlong{-0.193f, -0.979f, -0.066f};
constexpr float kWristOver = 0.031f, kPalmAlong = 0.09f;

// The wrist (in the frame of the forearm `fore`) that lays the hand flat on
// the grass, the fingers to `ahead` (level; figure space) as far as a wrist
// goes.
Quaternion layHand(const Matrix& fore, bool left, Vector3 ahead) {
  const float m = left ? 1.0f : -1.0f;
  const Vector3 out{m * kPalmOut.x, kPalmOut.y, kPalmOut.z}, along{m * kFingersAlong.x, kFingersAlong.y, kFingersAlong.z};
  const Vector3 side = Vector3CrossProduct(out, along), down{0.0f, -1.0f, 0.0f}, over = Vector3CrossProduct(down, ahead);
  // (the axes of the palm onto those on the grass)
  const Vector3 from[3] = {out, along, side}, to[3] = {down, ahead, over};
  float q[3][3] = {};
  for (int k = 0; k < 3; ++k) {
    const Vector3 t = dirIn(fore, to[k]);
    const float fa[3] = {from[k].x, from[k].y, from[k].z}, ta[3] = {t.x, t.y, t.z};
    for (int r = 0; r < 3; ++r)
      for (int c = 0; c < 3; ++c) q[r][c] += ta[r] * fa[c];
  }
  Matrix r = MatrixIdentity();
  r.m0 = q[0][0], r.m4 = q[0][1], r.m8 = q[0][2];
  r.m1 = q[1][0], r.m5 = q[1][1], r.m9 = q[1][2];
  r.m2 = q[2][0], r.m6 = q[2][1], r.m10 = q[2][2];
  return QuaternionFromMatrix(r);
}

// How far a wrist is bent and turned (rad): the turn about the forearm, and
// the bend from its line.
void bendOf(Quaternion q, float& turn, float& bend) {
  turn = 2.0f * std::atan2(q.y, q.w);
  if (turn > PI) turn -= 2.0f * PI;
  if (turn < -PI) turn += 2.0f * PI;
  bend = 2.0f * std::asin(std::clamp(std::hypot(q.x, q.z), 0.0f, 1.0f));
}

// No further than a wrist goes.
Quaternion withinWrist(Quaternion q) {
  float turn = 0.0f, bend = 0.0f;
  bendOf(q, turn, bend);
  const float over = std::max(std::fabs(turn) / 1.45f, bend / 1.5f);
  return over > 1.0f ? QuaternionSlerp(Quaternion{0.0f, 0.0f, 0.0f, 1.0f}, q, 1.0f / over) : q;
}

// Laid on the grass the way that is easiest for it, the fingers near `ahead`,
// and no further than a wrist goes.
Quaternion restHand(const Matrix& fore, bool left, Vector3 ahead) {
  Quaternion best{0.0f, 0.0f, 0.0f, 1.0f};
  float least = 1e9f;
  for (int k = -8; k <= 8; ++k) {
    const float a = 0.2f * static_cast<float>(k);
    const Vector3 d{ahead.x * std::cos(a) + ahead.z * std::sin(a), 0.0f, ahead.z * std::cos(a) - ahead.x * std::sin(a)};
    const Quaternion q = layHand(fore, left, d);
    float turn = 0.0f, bend = 0.0f;
    bendOf(q, turn, bend);
    const float cost = std::pow(turn / 1.2f, 2.0f) + std::pow(bend / 1.2f, 2.0f) + 0.35f * a * a;
    if (cost < least) least = cost, best = q;
  }
  return withinWrist(best);
}

// Lowest point of a forearm and its hand (and where it is).
constexpr float kHandSink = 0.004f;
float lowestOfArm(const std::array<Matrix, kBoneCount>& W, const Lengths& len, int side, const HandShape& h, const TouchPoints& pts,
                  Vector3* where = nullptr) {
  static thread_local MeshBones M;
  armMesh(W, len, side, h, M);
  Vector3 at{0.0f, 1e9f, 0.0f};
  for (size_t k : pts.ground->arm[static_cast<size_t>(side)]) {
    const Vector3 p = touchPoint(pts, k, M);
    if (p.y < at.y) at = p;
  }
  if (where) *where = at;
  return at.y;
}

// A hand that comes down to the grass lies on it, open, the palm down, as far
// as the wrist goes and as much as it is there (`weight`: of the pose). It
// opens onto the grass, not into it: only as far as it has the room.
void handsOnGrass(const Skeleton& sk, const Lengths& len, const TouchPoints& pts, float weight, std::array<HandShape, 2>& hands) {
  if (weight <= 0.0f) return;
  for (int i = 0; i < 2; ++i) {
    const bool left = i == 0;
    const Matrix& fore = sk.W[left ? kForearmL : kForearmR];
    const float height = Vector3Transform(handOffset(left, len), fore).y + sk.lift;
    const float on = weight * (1.0f - smooth01((height - 0.07f) / 0.12f));
    if (on <= 0.0f) continue;
    Vector3 ahead = dirOut(fore, {0.0f, -1.0f, 0.0f});
    ahead.y = 0.0f;
    if (Vector3Length(ahead) < 0.25f) {
      // (an arm straight down: the fingers out to the side and back)
      ahead = dirOut(sk.W[kSpine], {left ? 1.0f : -1.0f, 0.0f, -0.6f});
      ahead.y = 0.0f;
    }
    HandShape flat = kRestingHand;
    flat.wrist = restHand(fore, left, Vector3Normalize(ahead));
    // (the most of the way at which nothing of the hand is in the grass; if
    // it is in it all the way, where it is least)
    HandShape& hand = hands[static_cast<size_t>(i)];
    const HandShape was = hand;
    auto over = [&](float f) { return lowestOfArm(sk.W, len, i, mix(was, flat, f), pts) + sk.lift + kHandSink; };
    float best = on, room = over(on);
    constexpr int kSteps = 6;
    for (int k = kSteps - 1; k >= 0 && room < 0.0f; --k) {
      const float f = on * static_cast<float>(k) / kSteps, o = over(f);
      if (o <= room) continue;
      best = f, room = o;
      if (room < 0.0f) continue;
      float a = f, b = on * static_cast<float>(k + 1) / kSteps;  // (between the two it touches the grass)
      for (int it = 0; it < 5; ++it) {
        const float m = 0.5f * (a + b);
        (over(m) >= 0.0f ? a : b) = m;
      }
      best = a;
    }
    hand = mix(was, flat, best);
  }
}

// Getting up from a fall (getUpFromFall) the hands push the body up off the
// grass: face down beside the chest, then under the shoulders on the hands
// and knees; on the back by the hips, then behind them sitting up. Each
// pose's place for them is worked out from its shoulders; between two the
// hand goes from the one to the other along the grass, and it comes off it
// as the body rises over the feet. The arms are solved to there, the hand
// laid flat on the grass (raised until nothing of it is in it), blended in
// over the angles of the pose. `hands`: how they are held.
void getUpHands(const UpFrom& u, float t, const FigureStyle& st, Skeleton& sk, std::array<HandShape, 2>& hands) {
  const Lengths& len = st.len;
  const TouchPoints pts = touchPoints(st);
  const float off = u.onBack ? kUpMid : kUpMid + 0.04f;
  const float wh = 1.0f - smooth01((t - off) / 0.2f);
  if (wh <= 0.0f) return;
  const UpKeys k = upKeys(u, st);
  Skeleton kl, km;
  forward(k.lie, len, kl);
  forward(k.mid, len, km);
  auto level = [](Vector3 v) {
    v.y = 0.0f;
    float l = Vector3Length(v);
    return l > 1e-4f ? Vector3Scale(v, 1.0f / l) : Vector3{0.0f, 0.0f, 0.0f};
  };
  // on the grass by the shoulders of a pose: `side` out, `back` towards the
  // feet, `behind` towards the back of the chest (level, metres)
  auto place = [&](const Skeleton& K, bool left, float side, float back, float behind) {
    Vector3 sh = origin(K.W[left ? kUpperArmL : kUpperArmR]);
    Vector3 out = level(dirOut(K.W[kSpine], {left ? 1.0f : -1.0f, 0.0f, 0.0f}));
    Vector3 head = level(dirOut(K.W[kSpine], {0.0f, 1.0f, 0.0f}));
    Vector3 front = level(dirOut(K.W[kSpine], {0.0f, 0.0f, 1.0f}));
    Vector3 p = Vector3Add(sh, Vector3Add(Vector3Scale(out, side), Vector3Add(Vector3Scale(head, -back), Vector3Scale(front, -behind))));
    p.y = 0.0f;
    return p;
  };
  const float u1 = smooth01(t / kUpMid), reach = 0.96f * ArmReach(len, 0.0f).at(1.0f);
  for (int i = 0; i < 2; ++i) {
    const bool left = i == 0;
    const int upper = left ? kUpperArmL : kUpperArmR, fore = left ? kForearmL : kForearmR;
    Vector3 from = u.onBack ? place(kl, left, 0.10f, 0.50f, 0.0f) : place(kl, left, 0.08f, 0.10f, 0.0f);
    Vector3 to = u.onBack ? place(km, left, 0.06f, 0.0f, 0.12f) : place(km, left, 0.03f, 0.0f, 0.0f);
    const Vector3 palm = lerp3(from, to, u1);
    const float side = left ? 1.0f : -1.0f;
    const Vector3 pole = u.onBack ? Vector3{side * 0.5f, 0.0f, -1.0f} : Vector3{side * 0.6f, -0.6f, -0.8f};
    // the fingers: face down past the head and a little out; on the back out to the side
    const Vector3 head = level(dirOut(sk.W[kSpine], {0.0f, u.onBack ? -0.35f : 1.0f, u.onBack ? 0.35f : 0.0f}));
    const Vector3 out = level(dirOut(sk.W[kSpine], {side, 0.0f, 0.0f}));
    const Vector3 ahead = level(Vector3Add(head, Vector3Scale(out, u.onBack ? 1.0f : 0.3f)));
    // (the body risen out of the arm's reach: the hand comes up off the
    // grass with it, the arm never locked straight)
    const Vector3 shoulder = origin(mul(sk.W[kSpine], T(boneOffset(upper, kSpine, len))));
    Vector3 target = Vector3Add(Vector3Subtract(palm, Vector3Scale(ahead, kPalmAlong)), {0.0f, kWristOver, 0.0f});
    HandShape hand = kFlatHand;
    std::array<Matrix, kBoneCount> W = sk.W;
    Matrix rot = MatrixIdentity();
    float bend = 0.0f;
    for (int it = 0; it < 3; ++it) {
      const Vector3 r = Vector3Subtract(target, shoulder);
      const float rl = Vector3Length(r);
      if (rl > reach) target = Vector3Add(shoulder, Vector3Scale(r, reach / rl));
      solveArm(sk, left, len, target, pole, rot, bend, 0.0f);
      W[upper] = mul(mul(sk.W[kSpine], T(boneOffset(upper, kSpine, len))), rot);
      W[fore] = mul(mul(W[upper], T(elbowOffset(left, len))), MatrixRotateX(-bend));
      hand.wrist = restHand(W[fore], left, ahead);
      const float low = lowestOfArm(W, len, i, hand, pts);
      if (low >= -kHandSink) break;
      target.y += -kHandSink - low;
    }
    // (blended over the arm the pose has now)
    Matrix base = mul(MatrixInvert(mul(sk.W[kSpine], T(boneOffset(upper, kSpine, len)))), sk.W[upper]);
    Quaternion q = QuaternionSlerp(QuaternionFromMatrix(base), QuaternionFromMatrix(rot), wh);
    Vector3 e0 = dirOut(sk.W[upper], {0.0f, 1.0f, 0.0f}), e1 = dirOut(sk.W[fore], {0.0f, 1.0f, 0.0f});
    float el0 = std::acos(std::clamp(Vector3DotProduct(e0, e1), -1.0f, 1.0f));
    float el = el0 + (bend - el0) * wh;
    sk.W[upper] = mul(mul(sk.W[kSpine], T(boneOffset(upper, kSpine, len))), QuaternionToMatrix(q));
    sk.W[fore] = mul(mul(sk.W[upper], T(elbowOffset(left, len))), MatrixRotateX(-el));
    hands[static_cast<size_t>(i)] = mix(hands[static_cast<size_t>(i)], hand, wh);
  }
}

// Taking over from the fall, the bones turn from how they lay to the pose,
// and between two places on the grass a hand would swing through the ground:
// it goes straight from the one to the other instead (`from`, `to`: the bones
// before and after, `t` of the way), the elbow kept the way it points. But not
// where that way goes by the shoulder, nearer than an arm folds: it would be
// flung round there in a frame or two, and turning it takes the hand round.
void handsStraight(const std::array<Matrix, kBoneCount>& from, const std::array<Matrix, kBoneCount>& to, float t, const Lengths& len, Skeleton& sk) {
  for (const bool left : {true, false}) {
    const int upper = left ? kUpperArmL : kUpperArmR, fore = left ? kForearmL : kForearmR;
    const Vector3 hand = handOffset(left, len), joined = origin(sk.W[upper]);
    const Vector3 pole = dirIn(sk.W[kSpine], Vector3Add(Vector3Subtract(origin(sk.W[fore]), joined), dirOut(sk.W[upper], {0.0f, 0.0f, -0.1f})));
    const Matrix shoulder = mul(sk.W[kSpine], T(boneOffset(upper, kSpine, len))), elbow = T(elbowOffset(left, len));
    const Matrix arm = mul(MatrixInvert(shoulder), sk.W[upper]), joint = mul(MatrixInvert(mul(sk.W[upper], elbow)), sk.W[fore]);
    Matrix was = MatrixIdentity(), rot = MatrixIdentity();
    float bent = 0.0f, bend = 0.0f;
    const Vector3 turned = Vector3Transform(hand, sk.W[fore]);
    const Vector3 was0 = Vector3Transform(hand, from[static_cast<size_t>(fore)]), to0 = Vector3Transform(hand, to[static_cast<size_t>(fore)]);
    const Vector3 a = Vector3Subtract(was0, origin(from[static_cast<size_t>(upper)])), way = Vector3Subtract(Vector3Subtract(to0, origin(to[static_cast<size_t>(upper)])), a);
    const float by = std::clamp(-Vector3DotProduct(a, way) / std::max(1e-6f, Vector3LengthSqr(way)), 0.0f, 1.0f);
    const float past = Vector3Length(Vector3Add(a, Vector3Scale(way, by)));
    solveArm(sk, left, len, turned, pole, was, bent);
    solveArm(sk, left, len, lerp3(turned, lerp3(was0, to0, t), smooth01((past - 0.17f) / 0.12f)), pole, rot, bend);
    sk.W[upper] = mul(mul(shoulder, mul(rot, MatrixTranspose(was))), arm);
    sk.W[fore] = mul(mul(mul(sk.W[upper], elbow), MatrixRotateX(bent - bend)), joint);
  }
}

// Getting up from a fall, the way a hand goes to its place can change over
// from one side of the shoulder to the other, and the elbow's with it: the arm
// goes after them no quicker than kArmTurns, at the shoulder and at the elbow.
// (`was`: how they were turned the frame before; `set` false: nothing yet.)
constexpr float kArmTurns = 14.0f;  // rad/s
void steadyArms(Skeleton& sk, const Lengths& len, float dt, std::array<std::array<Quaternion, 2>, 2>& was, bool& set) {
  auto after = [&](Quaternion from, Quaternion to) {
    const float dot = std::fabs(from.x * to.x + from.y * to.y + from.z * to.z + from.w * to.w);
    const float turn = 2.0f * std::acos(std::min(1.0f, dot)), most = kArmTurns * dt;
    return turn <= most ? to : QuaternionSlerp(from, to, most / turn);
  };
  for (const bool left : {true, false}) {
    const int upper = left ? kUpperArmL : kUpperArmR, fore = left ? kForearmL : kForearmR;
    std::array<Quaternion, 2>& w = was[left ? 0 : 1];
    const Matrix shoulder = mul(sk.W[kSpine], T(boneOffset(upper, kSpine, len))), elbow = T(elbowOffset(left, len));
    std::array<Quaternion, 2> now{QuaternionFromMatrix(mul(MatrixInvert(shoulder), sk.W[upper])),
                                  QuaternionFromMatrix(mul(MatrixInvert(mul(sk.W[upper], elbow)), sk.W[fore]))};
    if (set) {
      for (size_t k = 0; k < 2; ++k) now[k] = after(w[k], now[k]);
      sk.W[upper] = mul(shoulder, QuaternionToMatrix(now[0]));
      sk.W[fore] = mul(mul(sk.W[upper], elbow), QuaternionToMatrix(now[1]));
    }
    w = now;
  }
  set = true;
}

// The way out of a cross-section of his body, a little squarer than an
// ellipse, for a point that is (x, z) from the middle of it: straight away
// from there (none: it is not inside). Less and less of it from `deepest` (a
// share of the way out) inwards: in the middle one way is as good as another,
// and going through it a hand would be sent now ahead of him and now behind.
Vector3 outOfSection(float x, float z, float side, float deep, float deepest) {
  const float across = std::fabs(x) / side, ahead = std::fabs(z) / deep;
  if (across >= 1.0f || ahead >= 1.0f) return {};
  constexpr float kSquare = 2.3f;
  const float far = std::pow(std::pow(across, kSquare) + std::pow(ahead, kSquare), 1.0f / kSquare);
  return far >= 1.0f || far < 1e-3f ? Vector3{} : Vector3Scale({x, 0.0f, z}, (1.0f / far - 1.0f) * smooth01(2.0f * far / deepest - 1.0f));
}

// ... of his trunk (shirt, shorts at the hips and whoever is in them), for a
// point of the chest's frame, `round` wider than he is.
Vector3 outOfTheTrunk(const Lengths& len, Vector3 p, float round) {
  const float y = p.y / len.trunk;
  const float there = smooth01((y + 0.26f) / 0.08f) * smooth01((0.47f - y) / 0.07f);
  if (there <= 0.0f) return {};
  // (from the hips by the waist to the ribs, as wide as the figures are)
  const float hips = 1.0f - smooth01((y + 0.03f) / 0.08f), ribs = smooth01((y - 0.12f) / 0.15f);
  const float side = len.waist + 0.004f * hips + 0.022f * ribs - 0.010f * (1.0f - hips) * (1.0f - ribs) + round;
  const float deep = (p.z >= 0.0f ? len.chest + 0.008f * (1.0f - ribs) : 0.088f + 0.026f * std::max(hips, ribs)) + round;
  return Vector3Scale(outOfSection(p.x, p.z, side, deep, 0.4f), there);
}
// (nothing outside of this box is inside of him)
Box trunkBox(const Lengths& len, float round) {
  return {{0.0f, 0.105f * len.trunk, 0.0f}, {len.waist + 0.026f + round, 0.365f * len.trunk, std::max(len.chest + 0.008f, 0.114f) + round}};
}

// ... and of the legs of his shorts, for a point of the frame of the thigh of
// that side (the left one; the right one is its mirror image).
Vector3 outOfTheShorts(Vector3 p) {
  const float there = smooth01((-0.02f - p.y) / 0.05f) * smooth01((p.y + 0.35f) / 0.05f);
  if (there <= 0.0f) return {};
  constexpr float kBetween = 0.0975f;  // from the thigh to the middle of him
  return Vector3Scale(outOfSection(p.x + kBetween, p.z - 0.045f, kBetween + 0.097f + 0.012f * std::clamp(-p.y / 0.25f, 0.0f, 1.0f), 0.115f, 0.7f), there);
}
// (... `m` -1: of the right thigh)
Box shortsBox(float m) { return {{-0.0975f * m, -0.185f, 0.045f}, {0.2065f, 0.165f, 0.115f}}; }

// The arms swing as those of the person they were captured from, on a body of
// his own: where a hand or a forearm would go through his shirt or his shorts
// the arm opens at the shoulder and goes round him. (`share` of it: 0 when his
// arms are busy with something else; `walks` 0: running the hands are carried
// too high for the shorts. `was`: the turn each arm had the frame before; it
// goes over to the new one no quicker than somebody moves an arm.)
void armsRoundHim(Skeleton& sk, const Lengths& len, const TouchPoints& pts, const std::array<HandShape, 2>& hands, float share, float walks, float dt, bool first,
                  std::array<Vector3, 2>& was) {
  constexpr float kQuickest = 8.0f;  // rad/s
  constexpr float kApart = 0.003f;   // m between the arm and him
  const Matrix inwards = MatrixInvert(sk.W[kSpine]);
  const Box trunk = trunkBox(len, kApart);
  static thread_local MeshBones M;
  // each patch of an arm: nowhere near his trunk, nor near his shorts
  static thread_local std::vector<std::array<bool, 2>> clear;
  clear.assign(pts.balls->size(), {false, walks <= 0.0f});
  for (const bool left : {true, false}) {
    const int upper = left ? kUpperArmL : kUpperArmR, fore = left ? kForearmL : kForearmR, thigh = left ? kThighL : kThighR;
    const size_t side = left ? 0 : 1;
    const float m = left ? 1.0f : -1.0f;
    const Vector3 hand = handOffset(left, len), joined = origin(sk.W[upper]);
    const Matrix arm = sk.W[upper], forearm = sk.W[fore];
    auto turned = [&](Quaternion q) {
      const Matrix about = mul(mul(T(joined), QuaternionToMatrix(q)), T(Vector3Negate(joined)));
      sk.W[upper] = mul(about, arm), sk.W[fore] = mul(about, forearm);
    };
    auto turnBy = [](Vector3 by) {
      const float angle = Vector3Length(by);
      return angle < 1e-6f ? Quaternion{0.0f, 0.0f, 0.0f, 1.0f} : QuaternionFromAxisAngle(Vector3Scale(by, 1.0f / angle), angle);
    };
    // (he goes over to the turn he needs now, in the chest's frame)
    auto goesOver = [&](Vector3 needs) {
      Vector3& now = was[side];
      const Vector3 more = Vector3Subtract(needs, now);
      const float most = kQuickest * dt, far = Vector3Length(more);
      now = first || far <= most ? needs : Vector3Add(now, Vector3Scale(more, most / far));
      const bool any = share > 0.0f && Vector3LengthSqr(now) > 1e-9f;
      turned(any ? turnBy(Vector3Scale(dirOut(sk.W[kSpine], now), share)) : Quaternion{0.0f, 0.0f, 0.0f, 1.0f});
    };
    // (the elbow, the forearm and the hand are often nowhere near him)
    auto near = [&](float along, float round) {
      const Vector3 p = Vector3Transform(Vector3Transform(Vector3Scale(hand, along), sk.W[fore]), inwards);
      return std::fabs(p.x) < len.waist + 0.03f + round && std::fabs(p.z) < len.chest + 0.03f + round && p.y > -0.42f - round && p.y < 0.47f + round;
    };
    if (share <= 0.0f || (!near(0.0f, 0.05f) && !near(0.5f, 0.06f) && !near(1.0f, 0.12f))) {
      goesOver({});
      continue;
    }
    const Matrix toThigh = MatrixInvert(sk.W[thigh]);
    const Box shortsOf = shortsBox(m);
    // The turn at the shoulder that takes the arm, from the elbow down, out of
    // him: what the deepest of it needs, the others less and less.
    auto way = [&] {
      armMesh(sk.W, len, static_cast<int>(side), hands[side], M);
      for (size_t i : pts.ground->armPatches[side]) clear[i] = {clearOf(pts, i, M, inwards, trunk), walks <= 0.0f || clearOf(pts, i, M, toThigh, shortsOf)};
      Vector3 by{};
      float sum = 0.0f;
      for (size_t k : pts.ground->arm[side]) {
        const auto [ofTrunk, ofShorts] = clear[pts.ground->touch->patch[k]];
        if (ofTrunk && ofShorts) continue;
        const Vector3 p = touchPoint(pts, k, M);
        Vector3 out = ofTrunk ? Vector3{} : dirOut(sk.W[kSpine], outOfTheTrunk(len, Vector3Transform(p, inwards), kApart));
        if (!ofShorts) {
          Vector3 q = Vector3Transform(p, toThigh);
          q.x *= m;
          Vector3 shorts = Vector3Scale(outOfTheShorts(q), walks);
          shorts.x *= m;
          if (Vector3LengthSqr(shorts) > Vector3LengthSqr(out)) out = dirOut(sk.W[thigh], shorts);
        }
        const float d = Vector3LengthSqr(out);
        if (d <= 0.0f) continue;
        const Vector3 r = Vector3Subtract(p, joined);
        by = Vector3Add(by, Vector3Scale(Vector3CrossProduct(r, out), d * d / Vector3LengthSqr(r))), sum += d * d;
      }
      return sum > 0.0f ? Vector3Scale(by, 1.0f / sum) : by;
    };
    Vector3 by = way();
    Quaternion all{0.0f, 0.0f, 0.0f, 1.0f};
    for (int it = 0; it < 4 && Vector3LengthSqr(by) > 1e-5f; ++it) {
      all = QuaternionNormalize(QuaternionMultiply(turnBy(by), all));
      turned(all);
      by = way();
    }
    if (all.w < 0.0f) all = {-all.x, -all.y, -all.z, -all.w};
    const float half = Vector3Length({all.x, all.y, all.z});
    goesOver(half < 1e-6f ? Vector3{} : dirIn(sk.W[kSpine], Vector3Scale({all.x, all.y, all.z}, 2.0f * std::atan2(half, all.w) / half)));
  }
}

// An arm of a body falling, lying or getting up that comes into the grass (its
// forearm or hand) goes over it, the elbow kept the way it points. Where what
// is in the grass lies out from the shoulder, the arm is turned up there as
// it is: with only the hand raised, an almost straight arm would fold at the
// elbow and its fingers dip the deeper, and one folded all it can, lying on
// its elbow, would not come up at all. Under the shoulder the hand comes up
// and the elbow folds. Only the difference that makes is put on the arm as it
// is (one from the physics of a fall is turned at the elbow as well as bent):
// with little of it in the grass it moves little, so that it never jumps from
// one frame to the next.
// (`holding`: the hands stay on the ball they have: fingers in the grass
// beside a ball that lies on it go a little up its side; a forearm in it is
// swung round the line from the shoulder to the hand, the way the elbow is
// off it already, and the hand only goes up with it if that is not enough.
// `round`: which way each elbow went the frame before, 0 not in the grass:
// right under that line it would go now one way and now the other)
void armsOverGrass(Skeleton& sk, const Lengths& len, const TouchPoints& pts, const std::array<HandShape, 2>& hands, bool holding, std::array<float, 2>& round) {
  for (int i = 0; i < 2; ++i) {
    const bool left = i == 0;
    const int upper = left ? kUpperArmL : kUpperArmR, fore = left ? kForearmL : kForearmR;
    const HandShape& hand = hands[static_cast<size_t>(i)];
    Vector3 at{};
    float& way = round[static_cast<size_t>(i)];
    // (nobody's forearm and hand are as long as that: an elbow further up
    // than it has nothing of them in the grass)
    constexpr float kLongest = 0.65f;
    float low = origin(sk.W[fore]).y > kLongest ? 0.0f : lowestOfArm(sk.W, len, i, hand, pts, &at);
    if (low >= -kHandSink) {
      way = 0.0f;
      continue;
    }
    Vector3 target = Vector3Transform(handOffset(left, len), sk.W[fore]);
    // (with a little of the way its hinge opens to: a straight arm's elbow
    // points nowhere)
    const Vector3 joined = origin(sk.W[upper]), back = dirOut(sk.W[upper], {0.0f, 0.0f, -0.1f});
    const Vector3 pole = dirIn(sk.W[kSpine], Vector3Add(Vector3Subtract(origin(sk.W[fore]), joined), back));
    const Matrix shoulder = mul(sk.W[kSpine], T(boneOffset(upper, kSpine, len))), elbow = T(elbowOffset(left, len));
    const Matrix arm = mul(MatrixInvert(shoulder), sk.W[upper]), joint = mul(MatrixInvert(mul(sk.W[upper], elbow)), sk.W[fore]);
    Matrix rot0 = MatrixIdentity();
    float bend0 = 0.0f;
    solveArm(sk, left, len, target, pole, rot0, bend0);
    const float target0 = target.y;
    Matrix swing = MatrixIdentity();  // the whole arm about the shoulder
    auto put = [&](Vector3 towards) {
      Matrix rot = MatrixIdentity();
      float bend = 0.0f;
      solveArm(sk, left, len, target, towards, rot, bend);
      sk.W[upper] = mul(swing, mul(mul(shoulder, mul(rot, MatrixTranspose(rot0))), arm));
      sk.W[fore] = mul(mul(mul(sk.W[upper], elbow), MatrixRotateX(bend0 - bend)), joint);
      low = lowestOfArm(sk.W, len, i, hand, pts, &at);
    };
    Vector3 to = pole;
    if (holding) {
      constexpr float kUpTheBall = 0.03f, kElbowRound = 2.4f;
      for (int it = 0; it < 4 && low < -kHandSink; ++it) {
        const Vector3 hold = Vector3Transform(handOffset(left, len), sk.W[fore]);
        if (Vector3DotProduct(Vector3Subtract(at, hold), Vector3Subtract(hold, origin(sk.W[fore]))) < -0.03f * Vector3Distance(hold, origin(sk.W[fore]))) break;
        const float by = std::min(-kHandSink - low, target0 + kUpTheBall - target.y);
        if (by < 1e-4f) break;
        target.y += by;
        put(to);
      }
      if (low < -kHandSink - 3e-4f) {
        // the least the elbow has to go round for it (the most it goes,
        // where that is not enough)
        const Vector3 line = Vector3Normalize(dirIn(sk.W[kSpine], Vector3Subtract(target, joined)));
        const Vector3 side = Vector3Normalize(Vector3Subtract(pole, Vector3Scale(line, Vector3DotProduct(pole, line))));
        const Vector3 across = Vector3CrossProduct(line, side);
        if (way == 0.0f) way = Vector3DotProduct(across, dirIn(sk.W[kSpine], {0.0f, 1.0f, 0.0f})) >= 0.0f ? 1.0f : -1.0f;
        auto turned = [&](float by) { put(to = Vector3Add(Vector3Scale(side, std::cos(by)), Vector3Scale(across, way * std::sin(by)))); };
        float under = 0.0f, over = 0.0f;
        while (low < -kHandSink && over < kElbowRound) under = over, turned(over = std::min(kElbowRound, over + 0.4f));
        if (low >= -kHandSink) {
          for (int half = 0; half < 7; ++half) {
            const float by = 0.5f * (under + over);
            turned(by);
            (low < -kHandSink ? under : over) = by;
          }
          turned(over);
        }
      }
    }
    for (int it = 0; it < 8 && low < -kHandSink - 3e-4f; ++it) {
      const float need = -kHandSink - low;
      const Vector3 r = Vector3Subtract(at, joined);
      const float out = std::hypot(r.x, r.z), rl = std::max(Vector3Length(r), 1e-3f);
      const float turn = holding ? 0.0f : smooth01((out / rl - 0.35f) / 0.35f);
      const Matrix swung = swing;
      const float height = target.y;
      auto raise = [&](float part) {
        // (about the level line across it: `need` higher there)
        if (turn > 0.0f) {
          const Matrix up = MatrixRotate({-r.z / out, 0.0f, r.x / out}, part * turn * need / std::max(out, 0.1f));
          swing = mul(mul(mul(T(joined), up), T(Vector3Negate(joined))), swung);
        }
        target.y = height + part * (1.0f - turn) * need;
        put(to);
      };
      raise(1.0f);
      // (no higher than the grass asks: how far too far it went would change
      // from one frame to the next)
      if (low > -kHandSink + 1e-3f) {
        float under = 0.0f, over = 1.0f;
        for (int half = 0; half < 7; ++half) {
          const float part = 0.5f * (under + over);
          raise(part);
          (low < -kHandSink ? under : over) = part;
        }
        raise(over);
      }
    }
  }
}

// A leg the take-over from a fall brings into the grass (the knee, the shin,
// the boot) goes over it: the whole leg turned up at the hip by as much as
// its lowest point is in the grass (the rest of the body is not lifted for it).
void legsOverGrass(Skeleton& sk, const TouchPoints& pts) {
  static thread_local MeshBones M;
  for (int side = 0; side < 2; ++side) {
    const int bones[3] = {side == 0 ? kThighL : kThighR, side == 0 ? kShinL : kShinR, side == 0 ? kFootL : kFootR};
    auto lowest = [&](Vector3& at) {
      legMesh(sk.W, side, M);
      float low = 1e9f;
      for (size_t k : pts.ground->leg[static_cast<size_t>(side)]) {
        const Vector3 p = touchPoint(pts, k, M);
        if (p.y < low) low = p.y, at = p;
      }
      return low;
    };
    Vector3 at{};
    float low = lowest(at);
    for (int it = 0; it < 3 && low < -kSoleSink; ++it) {
      const Vector3 hip = origin(sk.W[bones[0]]);
      const Vector3 r = Vector3Subtract(at, hip);
      const Vector3 axis = Vector3CrossProduct(r, {0.0f, 1.0f, 0.0f});
      const float al = Vector3Length(axis);
      if (al < 1e-4f) break;
      // (turning about r x up raises the point by the angle times |r x up|;
      // one right under the hip is not raised so)
      const float ang = (-kSoleSink - low) / std::max(al, 0.12f);
      const Matrix turn = mul(mul(T(hip), MatrixRotate(Vector3Scale(axis, 1.0f / al), ang)), T(Vector3Negate(hip)));
      for (int b : bones) sk.W[b] = mul(turn, sk.W[b]);
      low = lowest(at);
    }
  }
}

// Where the hands of a gesture go (match::Gesture; figure space before the
// ground shift): onto the hips, onto the head or behind it, together in
// front of the chest (clapping), round a teammate, out in front palms down,
// or along the line to a teammate (pointing). Arms not listed go by the
// angles of the pose. What goes to the target is the middle of the hand, or
// a part of it with the whole hand `turned` for it.
struct GestureHands {
  std::array<bool, 2> on{};          // 0 left, 1 right
  std::array<Vector3, 2> target{};
  std::array<Vector3, 2> pole{};     // chest frame
  std::array<bool, 2> placed{};
  std::array<Vector3, 2> part{};     // the part of the hand (its frame)
  std::array<Matrix, 2> turned{};    // the frame of the hand (figure space)
  float weight = 1.0f;               // on their way there (still coming to whoever they go round)
};

// A part of the left hand (its frame: from the wrist, the fingers along -y,
// the thumb towards +z; the right one mirrors it) that touches something:
// where it is, a direction of the hand there, and another across it (made
// square to the first).
struct HandPart {
  Vector3 at, along, across;
};
// the straight index finger (kPointing), its side to the thumb and its pad;
// the whistle between thumb and index (kPinch)
const HandPart kIndexSide{{-0.050f, -0.156f, 0.052f}, {-0.42f, -0.90f, 0.13f}, {-0.476f, 0.340f, 0.813f}},
    kIndexPad{{-0.060f, -0.168f, 0.047f}, {-0.42f, -0.90f, 0.13f}, {-0.907f, 0.423f, 0.0f}},
    kWhistleEnd{Vector3Add({-kWhistleGrip.x, kWhistleGrip.y, kWhistleGrip.z},
                           Vector3Scale(Vector3Normalize({-kWhistleOut.x, kWhistleOut.y, kWhistleOut.z}), kWhistleReach)),
                {-kWhistleOut.x, kWhistleOut.y, kWhistleOut.z}, kFingersAlong},
    // the palm round the side of a head up to its top (kHeadHand), and across
    // the back of it (kNapeHand)
    kSkullPalm{{-0.0309f, -0.0769f, -0.0117f}, {-0.159f, -0.969f, -0.189f}, {-0.981f, 0.176f, -0.079f}},
    kNapePalm{{-0.0290f, -0.0915f, -0.0098f}, {-0.007f, -1.000f, 0.026f}, {-0.997f, 0.005f, -0.079f}};
// the front of a fist (kFist), pressed on something
const HandPart kKnuckles{{-0.030f, -0.105f, 0.0f}, kFingersAlong, kPalmOut};
// the flat hand (kFlatHand) this far from the wrist, as it lies on something
HandPart palmAt(float from) {
  return {Vector3Add(Vector3Scale(kPalmOut, kWristOver), Vector3Scale(kFingersAlong, from)), kFingersAlong, kPalmOut};
}

// The frame of three directions square to each other, from the first two.
Matrix frameOf(Vector3 along, Vector3 across) {
  const Vector3 x = Vector3Normalize(along), y = Vector3Normalize(Vector3Subtract(across, Vector3Scale(x, Vector3DotProduct(across, x)))),
                z = Vector3CrossProduct(x, y);
  Matrix m = MatrixIdentity();
  m.m0 = x.x, m.m1 = x.y, m.m2 = x.z;
  m.m4 = y.x, m.m5 = y.y, m.m6 = y.z;
  m.m8 = z.x, m.m9 = z.y, m.m10 = z.z;
  return m;
}

Vector3 figurePoint(Vector3 local) { return {local.z, local.y, local.x}; }

// How far overhead the hands with the trophy are: 0 in front of him .. 1.
float overhead(float handsY) { return smooth01((handsY - 1.42f) / 0.45f); }

// The trophy between the hands of whoever holds it (match::Gesture::Trophy).
// Where the hands are goes by the ceremony (Body::holdFrom the middle between
// them, actDir.x half the width between them), and the body goes with them:
// the knees give under it (actSpeed), the trunk leans as far forward as the
// arms need, the head bows until the lips are on it (actDir.y: kKissLips);
// with it overhead he stands tall, the chest out. The legs stay with the gait.
void trophyPose(const Body& b, const FigureStyle& st, Angles& a) {
  const float hs = std::max(0.3f, st.heightScale), half = std::clamp(b.actDir.x, 0.03f, 0.4f) / hs;
  const Vector3 mid = figurePoint(b.holdFrom);
  const float bow = std::clamp(b.actDir.y, 0.0f, 1.0f), give = std::clamp(b.actSpeed, 0.0f, 1.0f);
  const float over = overhead(mid.y) * (1.0f - bow);  // (kissing a tall one his hands are high as well)
  a.shL = a.shR = {0.95f + 2.0f * over, 0.0f, 0.32f - 0.12f * over};
  a.elL = a.elR = 1.55f - 1.3f * over;
  a.spine.x += (0.06f - a.spine.x) * bow;
  a.spine.x += (-0.10f - a.spine.x) * over;
  a.head.x = 0.1f + 0.14f * bow - 0.25f * over;
  a.offset.y -= 0.17f * give;
  a.offset.z -= 0.05f * give;
  a.pelvis.x += 0.14f * give;
  // over it as far as both hands need to reach it with the elbows a little
  // bent (less and less of it on the way overhead, where the arms are straight)
  const float reach = (0.93f + 0.1f * over) * armMax(st.len);
  auto leanOver = [](Angles& x, float lean) {
    x.pelvis.x += 0.45f * lean;
    x.spine.x += 0.55f * lean;
    x.offset.z -= 0.16f * std::sin(lean);  // (the hips go back as the chest goes forward)
    x.offset.y -= 0.03f * lean;
  };
  auto beyond = [&](float lean) {
    Angles x = a;
    leanOver(x, lean);
    Skeleton sk;
    forward(x, st.len, sk);
    float worst = -1.0f;
    for (bool left : {true, false}) {
      Vector3 shoulder = origin(sk.W[left ? kUpperArmL : kUpperArmR]);
      shoulder.y += sk.lift;
      worst = std::max(worst, Vector3Distance(Vector3{mid.x + (left ? half : -half), mid.y, mid.z}, shoulder) - reach);
    }
    return worst;
  };
  // (no more than it takes, and rather the arms a little straighter than a
  // deep bow: handles as high as his face come no nearer once the shoulders
  // go down more than forward)
  if (over < 1.0f && beyond(0.0f) > 0.0f) {
    auto strain = [&](float lean) {
      const float bent = lean / 0.5f, far = std::max(0.0f, beyond(lean)) / 0.02f;
      return bent * bent + far * far;
    };
    float lo = 0.0f, hi = 1.0f;
    for (int i = 0; i < 16; ++i) {
      const float x = lo + (hi - lo) / 3.0f, y = hi - (hi - lo) / 3.0f;
      strain(x) < strain(y) ? hi = y : lo = x;
    }
    leanOver(a, 0.5f * (lo + hi));
  }
  if (a.ik > 0.0f) mixSolvedLegs(b, hs, a);
}

GestureHands gestureHands(const Body& b, const FigureStyle& st, const AnimState& s, const Skeleton& sk) {
  using match::Gesture;
  GestureHands h;
  if (b.act != Act::Celebrate && b.act != Act::React && b.act != Act::Whistle) return h;
  const auto& W = sk.W;
  const Lengths& len = st.len;
  const float hs = st.heightScale;
  // A part of a hand brought to `to` with its directions turned to `along`
  // and `across` in a frame, a bone's or another person's (as for the left
  // hand, and the pole too: the right mirrors them).
  auto placeIn = [&](size_t i, const HandPart& p, Vector3 to, const Matrix& frame, Vector3 along, Vector3 across, Vector3 pole) {
    const float sx = i == 0 ? 1.0f : -1.0f;
    auto side = [sx](Vector3 v) { return Vector3{sx * v.x, v.y, v.z}; };
    h.on[i] = h.placed[i] = true;
    h.target[i] = to, h.pole[i] = side(pole), h.part[i] = side(p.at);
    h.turned[i] = mul(frameOf(dirOut(frame, side(along)), dirOut(frame, side(across))),
                      MatrixTranspose(frameOf(side(p.along), side(p.across))));
  };
  auto place = [&](size_t i, const HandPart& p, Vector3 to, int bone, Vector3 along, Vector3 across, Vector3 pole) {
    placeIn(i, p, to, W[bone], along, across, pole);
  };
  // (by his mouth)
  const Matrix head = mul(W[kHead], boneScale(kHead, len));
  auto byLips = [&](Vector3 off) { return Vector3Transform(Vector3Add(Vector3Subtract(len.lips, kJ[kHead]), off), head); };
  if (b.act == Act::Whistle) {
    place(1, kWhistleEnd, byLips({0.0f, 0.0f, 0.001f}), kHead, {0.0f, 0.12f, -1.0f}, {-0.77f, 0.64f, 0.0f}, {0.6f, -0.8f, 0.3f});
    return h;
  }
  // the palms on his head, the fingers along it towards `along`; how far the
  // hollow of each stays off it (the right hand may lie over the left)
  auto onHead = [&](const figure::Rest& r, const HandPart& palm, Vector3 along, Vector3 pole, float left, float right) {
    const Vector3 fingers = Vector3Subtract(along, Vector3Scale(r.out, Vector3DotProduct(along, r.out)));
    for (size_t i = 0; i < 2; ++i) {
      Vector3 to = Vector3Add(r.at, Vector3Scale(r.out, i == 0 ? left : right));
      if (i == 1) to.x = -to.x;
      place(i, palm, Vector3Transform(Vector3Subtract(to, kJ[kHead]), head), kHead, fingers, Vector3Negate(r.out), pole);
    }
  };
  auto at = [&](int bone, Vector3 p) { return Vector3Transform(p, W[bone]); };
  auto both = [&](Vector3 local, int bone, Vector3 pole) {
    for (size_t i = 0; i < 2; ++i) {
      float sx = i == 0 ? 1.0f : -1.0f;
      h.on[i] = true;
      h.target[i] = at(bone, Vector3{sx * local.x, local.y, local.z});
      h.pole[i] = Vector3{sx * pole.x, pole.y, pole.z};
    }
  };
  switch (match::gestureOf(b.actParam)) {
    case Gesture::HandsOnHips: both({len.waist + 0.035f, 0.07f, 0.0f}, kPelvis, {1.0f, 0.0f, -0.6f}); break;
    case Gesture::HandsOnHead:
    case Gesture::Crouch:
    case Gesture::KneelHead: onHead(len.headTop, kSkullPalm, {-0.35f, 0.80f, -0.50f}, {1.0f, 0.1f, 0.5f}, 0.008f, 0.008f); break;
    case Gesture::LookUp: onHead(len.headBack, kNapePalm, {-0.90f, 0.20f, -0.30f}, {1.0f, 0.3f, 0.1f}, 0.005f, 0.035f); break;
    case Gesture::Applaud: {
      // the fingers of the right hand on the palm of the left in front of
      // the breastbone; actSpeed 0..1: higher, up to over the head
      const float open = 0.5f + 0.5f * std::cos(b.actTime * 2.0f * PI * 2.6f), high = std::clamp(b.actSpeed, 0.0f, 1.0f);
      const Vector3 meet = lerp3(Vector3{0.0f, 0.27f, 0.37f}, Vector3{0.0f, 0.86f, 0.12f}, high);
      const Vector3 pole = lerp3(Vector3{0.5f, -1.0f, -0.1f}, Vector3{1.0f, 0.0f, 0.35f}, high);
      // (the way out of the left palm: to the right, and up in front of him)
      const Vector3 out = Vector3Normalize(lerp3(Vector3{-1.0f, 0.45f, 0.10f}, Vector3{-1.0f, 0.0f, 0.0f}, high));
      for (size_t i = 0; i < 2; ++i) {
        const float sx = i == 0 ? 1.0f : -1.0f;
        const Vector3 along = lerp3(i == 0 ? Vector3{0.10f, 0.45f, 0.90f} : Vector3{-0.25f, 0.85f, 0.45f}, Vector3{0.0f, 1.0f, i == 0 ? 0.30f : -0.05f}, high);
        // (they meet a little nearer than each lies on something flat)
        const Vector3 apart = Vector3Scale(out, sx * (0.0075f - 0.0015f * high - (0.09f + 0.03f * high) * open));
        place(i, palmAt(i == 0 ? 0.08f : 0.13f), at(kSpine, Vector3Add(meet, apart)), kSpine, along, {out.x, sx * out.y, sx * out.z}, pole);
      }
      break;
    }
    case Gesture::Hug: {
      // The palms on his back: the right arm over his left shoulder, the left
      // one round him under his right arm, and so does he (both over the
      // shoulders of someone much shorter, whose arms go round his waist).
      const Embraced e = embraced(b, st, s);
      if (!e.on) break;
      h.weight = e.near;
      const bool tall = e.size < match::hug::kShorter, small = e.size > 1.0f / match::hug::kShorter;
      // (where on his back from the rest there, the fingers along it, and the
      // way the elbow points: as measured on people of many sizes)
      struct Way {
        Vector2 off;
        Vector3 along, pole;
      };
      constexpr Way kOver{{0.0f, 0.0f}, {0.858f, -0.514f, 0.0f}, {0.682f, 0.516f, 0.036f}};
      constexpr Way kUnder{{0.0f, 0.0f}, {0.998f, -0.060f, 0.0f}, {0.767f, 0.022f, 1.059f}};
      constexpr Way kBothOver{{-0.053f, -0.047f}, {0.651f, -0.759f, 0.0f}, {0.339f, 0.386f, 0.448f}};
      constexpr Way kBothUnder{{0.052f, 0.052f}, {0.978f, -0.207f, 0.0f}, {0.899f, -0.099f, 0.381f}};
      const Lengths& his = s.mate.style->len;
      for (size_t i = 0; i < 2; ++i) {
        const bool over = tall || (i == 1 && !small);
        const figure::Rest& r = over ? his.backHigh : his.backLow;
        const Way& way = tall ? kBothOver : small ? kBothUnder : over ? kOver : kUnder;
        // (a pat now and then)
        const float pat = over ? 0.018f * std::max(0.0f, std::sin(b.actTime * 2.0f * PI * 2.2f)) * smooth01(std::sin(b.actTime * 2.1f)) : 0.0f;
        Vector3 to = Vector3Add(r.at, Vector3Scale(r.out, 0.004f + pat));
        to.x += way.off.x, to.y += way.off.y;
        if (small) to.y += i == 0 ? 0.045f : -0.045f;  // (one hand above the other)
        if (i == 0) to.x = -to.x;
        to = Vector3Transform(to, e.chest);
        to.y -= sk.lift;
        placeIn(i, palmAt(kPalmAlong), to, e.chest, way.along, {r.out.x, -r.out.y, -r.out.z}, way.pole);
      }
      break;
    }
    case Gesture::FaceOff:
    case Gesture::Shove:
    case Gesture::Grab:
    case Gesture::HoldBack: {
      // On the chest of the one in front of him (his left hand on the right
      // side of it).
      const Gesture g = match::gestureOf(b.actParam);
      const bool rival = b.actSpeed > 0.5f;
      const Other e = squaredUp(b, st, s);
      if (!e.on || (g == Gesture::FaceOff && !rival)) break;
      const auto& front = s.mate.style->len.front;
      // a place on it `off` it, for the left hand (1: for the right one)
      auto on = [&](size_t i, const figure::Rest& r, float off) {
        Vector3 to = Vector3Add(r.at, Vector3Scale(r.out, off));
        if (i == 0) to.x = -to.x;
        to = Vector3Transform(to, e.chest);
        to.y -= sk.lift;
        return to;
      };
      auto into = [](const figure::Rest& r) { return Vector3{r.out.x, -r.out.y, -r.out.z}; };
      // The hands go to him from in front of his own chest (`own`, in the
      // frame of it, for the left one) and come back there before the gesture
      // ends: never through him on their way up or down. `from`, `till`: s.
      auto way = [&](size_t i, Vector3 own, Vector3 to, float from, float till) {
        if (i == 1) own.x = -own.x;
        const float go = smooth01((b.actTime - from) / (till - from)) * smooth01((b.actDur - b.actTime - 0.20f) / 0.28f);
        return lerp3(at(kSpine, own), to, go);
      };
      if (g == Gesture::FaceOff) {
        // the finger of his right hand, again and again
        const float u = std::fmod(b.actTime + 0.25f, 0.62f) / 0.62f;
        // (from the pad of the finger, whose tip is beyond it)
        const float off = 0.032f + 0.10f * (1.0f - keys(u, {{0.0f, 0.0f}, {0.30f, 1.0f}, {0.48f, 1.0f}, {1.0f, 0.0f}}));
        // (from below: this near, the hand held level would have the wrist
        // at his own shoulder)
        const figure::Rest& r = front[figure::kFrontJab];
        placeIn(1, kIndexPad, way(1, {0.17f, 0.27f, 0.34f}, on(1, r, off), 0.08f, 0.40f), e.chest, {0.25f, 0.75f, -1.0f}, {0.0f, -1.0f, -0.75f},
                {0.7f, -1.0f, -0.2f});
        break;
      }
      if (g == Gesture::Grab) {
        // by the collar with the elbows out, or by the ribs from below them
        // (the taller one over the arms of the other, who takes him lower)
        const bool over = e.size < 0.96f || (rival && e.size < 1.04f);
        figure::Rest r = front[over ? figure::kFrontCollar : figure::kFrontShirt];
        if (!over) r.at = lerp3(r.at, front[figure::kFrontWaist].at, std::clamp((e.size - 1.0f) / 0.20f, 0.0f, 1.0f));
        const Vector3 own = over ? Vector3{0.16f, 0.36f, 0.26f} : Vector3{0.12f, 0.16f, 0.26f};
        for (size_t i = 0; i < 2; ++i)
          placeIn(i, kKnuckles, way(i, own, on(i, r, 0.012f), 0.06f, 0.32f), e.chest, into(r),
                  over ? Vector3{0.55f, -0.85f, 0.0f} : Vector3{0.95f, -0.20f, 0.0f}, over ? Vector3{1.0f, 0.10f, -0.1f} : Vector3{0.45f, -1.0f, -0.2f});
        break;
      }
      // the palms, the fingers up (out to the sides on somebody much shorter:
      // the forearms come down to him, and a wrist bends only so far)
      const figure::Rest& r = front[figure::kFrontPalm];
      const Vector3 fingersTo = lerp3({-0.30f, 0.95f, 0.0f}, {-0.98f, 0.12f, 0.0f}, std::clamp((1.0f - e.size) / 0.15f, 0.0f, 1.0f));
      if (g == Gesture::HoldBack) {
        for (size_t i = 0; i < 2; ++i)
          placeIn(i, palmAt(kPalmAlong), way(i, {0.14f, 0.26f, 0.22f}, on(i, r, 0.006f), 0.08f, 0.36f), e.chest, fingersTo, into(r), {0.8f, -0.8f, -0.1f});
        break;
      }
      // the shove: onto his chest, and after him as far as the arms go
      const float go = smooth01((b.actTime - 0.06f) / (match::clash::kShoveHit - 0.06f));
      h.weight = 1.0f - smooth01((b.actTime - 0.50f) / 0.24f);
      for (size_t i = 0; i < 2; ++i) {
        const Vector3 drawn = at(kSpine, {i == 0 ? 0.15f : -0.15f, 0.28f, 0.21f});
        placeIn(i, palmAt(kPalmAlong), lerp3(drawn, on(i, r, 0.006f), go), e.chest, fingersTo, into(r), {0.8f, -1.0f, -0.3f});
      }
      break;
    }
    case Gesture::Calm: {
      float bob = 0.04f * std::sin(b.actTime * 2.0f * PI * 1.2f);
      both({0.17f, 0.17f + bob, 0.46f}, kSpine, {1.0f, -0.5f, -0.2f});
      break;
    }
    case Gesture::Plead: {  // palm to palm in front of the chest, pushed out and back
      const float pump = 0.5f + 0.5f * std::sin(b.actTime * 2.0f * PI * 1.4f);
      for (size_t i = 0; i < 2; ++i)
        place(i, palmAt(kPalmAlong), at(kSpine, {i == 0 ? 0.001f : -0.001f, 0.33f + 0.03f * pump, 0.32f + 0.08f * pump}), kSpine,
              {0.0f, 0.80f, 0.60f}, {-1.0f, 0.0f, 0.0f}, {0.8f, -0.6f, -0.2f});
      break;
    }
    case Gesture::BadgeKiss: {
      // both hands pull the crest (left of the chest) up to the lips, then
      // the right hand beats on it (the left fist up to the stands: angles)
      const float t = b.actDur > 0.0f ? b.actTime / b.actDur : 0.0f;
      if (t < 0.58f) {
        h.on = {true, true};
        h.target[0] = at(kSpine, Vector3{0.08f, 0.44f, 0.2f});
        h.target[1] = at(kSpine, Vector3{0.0f, 0.45f, 0.21f});
        h.pole[0] = {1.0f, -0.7f, -0.1f};
        h.pole[1] = {-1.0f, -0.7f, -0.1f};
      } else {
        const float beat = 0.5f + 0.5f * std::cos(b.actTime * 2.0f * PI * 2.2f);
        h.on[1] = true;
        h.target[1] = at(kSpine, Vector3{0.08f, 0.31f, 0.16f + 0.05f * beat});
        h.pole[1] = {-1.0f, -0.4f, 0.2f};
      }
      break;
    }
    case Gesture::CupEar: {
      // the hand behind the ear on the stands' side (as the pose turns it)
      const float lat = b.actDir.x * std::sin(b.facing) - b.actDir.y * std::cos(b.facing);
      const size_t i = lat >= 0.0f ? 0 : 1;
      const float sx = i == 0 ? 1.0f : -1.0f;
      h.on[i] = true;
      h.target[i] = at(kHead, Vector3{sx * 0.13f, 0.16f, -0.02f});
      h.pole[i] = {sx * 1.0f, 0.05f, 0.25f};
      break;
    }
    case Gesture::Shush:
      // the right hand upright in front of the chin, the finger on the lips
      place(1, kIndexSide, byLips({0.0f, 0.001f, 0.005f}), kHead, {-0.05f, 0.96f, 0.23f}, {0.17f, 0.0f, -0.98f}, {0.6f, -1.0f, 0.2f});
      break;
    case Gesture::SkyPoint:
      // first the finger kissed
      if (b.actDur > 0.0f && b.actTime < 0.2f * b.actDur)
        place(1, kIndexPad, byLips({0.0f, 0.0f, 0.003f}), kHead, {-0.62f, 0.76f, 0.18f}, {0.0f, 0.1f, -1.0f}, {0.8f, -0.8f, 0.1f});
      break;
    case Gesture::Trophy: {
      // on the trophy, either side of it: the elbows down in front of the
      // chest (the palms facing each other), forward and out overhead
      const Vector3 mid = figurePoint(b.holdFrom);
      const float half = std::clamp(b.actDir.x, 0.03f, 0.4f) / std::max(0.3f, hs), over = overhead(mid.y);
      // (well below the shoulders, by the base of a trophy standing on
      // something, or reaching far out over what it stands on: the elbows
      // out at the sides, over it, not down into it)
      const float out = std::max(smooth01((1.31f - mid.y) / 0.2f), smooth01((mid.z - 0.42f) / 0.14f));
      // (on their way up from where they hung: close to the body, the elbows
      // behind it, not swinging out against what stands in front)
      const float back = smooth01((0.34f - mid.z) / 0.14f);
      for (size_t i = 0; i < 2; ++i) {
        const float sx = i == 0 ? 1.0f : -1.0f;
        h.on[i] = true;
        h.target[i] = {mid.x + sx * half, mid.y - sk.lift, mid.z};
        const Vector3 aside = lerp3(Vector3{sx, 0.15f, -0.1f}, Vector3{sx * 0.45f, -0.25f, -1.0f}, back);
        h.pole[i] = lerp3(lerp3(Vector3{sx * 0.6f, -1.0f, -0.25f}, aside, out), Vector3{sx * 0.7f, 0.0f, 0.8f}, over);
      }
      break;
    }
    case Gesture::Anticipate:  // on the knees, just above them
      h.on = {true, true};
      h.target[0] = at(kShinL, Vector3{0.0f, 0.03f, 0.1f});
      h.target[1] = at(kShinR, Vector3{0.0f, 0.03f, 0.1f});
      h.pole[0] = {1.0f, 0.0f, -0.4f};
      h.pole[1] = {-1.0f, 0.0f, -0.4f};
      break;
    case Gesture::Winded:  // on the thighs, just above the knees, the elbows out
      h.on = {true, true};
      h.target[0] = at(kThighL, Vector3{0.0f, -0.33f, 0.095f});
      h.target[1] = at(kThighR, Vector3{0.0f, -0.33f, 0.095f});
      h.pole[0] = {1.0f, 0.1f, -0.5f};
      h.pole[1] = {-1.0f, 0.1f, -0.5f};
      break;
    case Gesture::PhotoKneel: {
      // one on the raised knee, the other on the thigh he kneels on
      const bool leftDown = b.actDir.x < 0.0f;
      const Vector3 knee{0.0f, -0.35f, 0.088f}, thigh{0.0f, -0.21f, len.lap + 0.012f};
      h.on = {true, true};
      h.target[0] = at(kThighL, leftDown ? thigh : knee);
      h.target[1] = at(kThighR, leftDown ? knee : thigh);
      h.pole[0] = {1.0f, -0.3f, -0.5f};
      h.pole[1] = {-1.0f, -0.3f, -0.5f};
      break;
    }
    case Gesture::Point: {
      // (actDir in the world; the figure's left is +x, its front +z)
      float lat = b.actDir.x * std::sin(b.facing) - b.actDir.y * std::cos(b.facing);
      float ahead = b.actDir.x * std::cos(b.facing) + b.actDir.y * std::sin(b.facing);
      size_t i = lat >= 0.0f ? 0 : 1;  // the arm on his side
      float sx = i == 0 ? 1.0f : -1.0f;
      Vector3 dir = Vector3Normalize(Vector3{lat, 0.35f, std::max(ahead, -0.2f)});
      Vector3 shoulder = at(kSpine, boneOffset(i == 0 ? kUpperArmL : kUpperArmR, kSpine, len));
      h.on[i] = true;
      h.target[i] = Vector3Add(shoulder, Vector3Scale(dir, 0.7f));
      h.pole[i] = Vector3{sx, -0.4f, -0.3f};
      break;
    }
    default: break;
  }
  return h;
}

// Elbow pole (chest frame) of the arms stretched out in a dive to the side `side`
// (0: forward, face down): in front of the face, a little away from the grass
// (out to the side would be down into it for the arm below, the body lying on
// that side); face down it is out to its own side.
Vector3 divePole(float side, bool left) {
  if (side == 0.0f) return {left ? 0.8f : -0.8f, 0.1f, -0.4f};
  return {-side * 0.3f, 0.1f, 1.0f};
}

// An upper arm's turn in the chest's frame as the way it points, told by the
// turn that takes it there from straight ahead (its axis, square to the way
// ahead, by its angle), and its roll about itself from there: 0 for an elbow
// that bends the forearm up in front of him from the arm hanging, or back over
// the head from the arm held up.
struct ArmWay {
  Vector2 turn{};
  float roll = 0.0f;
};

Quaternion armAhead(Vector2 turn) {
  const float angle = Vector2Length(turn);
  const Quaternion ahead = QuaternionFromAxisAngle({1.0f, 0.0f, 0.0f}, -0.5f * PI);
  if (angle < 1e-6f) return ahead;
  return QuaternionMultiply(QuaternionFromAxisAngle({turn.x / angle, turn.y / angle, 0.0f}, angle), ahead);
}

ArmWay armWay(Quaternion q) {
  const Vector3 d = Vector3RotateByQuaternion({0.0f, -1.0f, 0.0f}, q);
  const float across = std::hypot(d.x, d.y), angle = std::atan2(across, d.z);
  ArmWay w;
  w.turn = across > 1e-6f ? Vector2{-d.y * angle / across, d.x * angle / across} : Vector2{0.0f, angle};
  const Quaternion r = QuaternionMultiply(QuaternionInvert(armAhead(w.turn)), q);
  w.roll = match::wrapAngle(2.0f * std::atan2(r.y, r.w));
  return w;
}

// From one turn of an upper arm to another by the part `t` of the way, swung
// round in front of him. (The shortest turn between an arm that hangs and one
// held up over the head goes up behind him as well as in front, out to the
// side or across the chest, whichever is a little shorter that instant.)
Quaternion swingArm(Quaternion from, Quaternion to, float t) {
  const ArmWay a = armWay(from), b = armWay(to);
  const float roll = a.roll + match::wrapAngle(b.roll - a.roll) * t;
  return QuaternionMultiply(armAhead(Vector2Lerp(a.turn, b.turn, t)), QuaternionFromAxisAngle({0.0f, 1.0f, 0.0f}, roll));
}

// What the hands do with the ball this frame (figure space: x left, y up,
// z forward, metres of the 1.80 m figure, ground at y = 0).
struct HandsPlan {
  bool active = false;     // the hands follow `point`
  bool ball = false;       // the ball is at `point` (in the hands, or dropped for a kick)
  float oneHand = 0.0f;    // 0..1: gone over onto the right hand alone, the left one off it
  bool fromDive = false;   // `point` comes from the stretched arms (dive)
  bool fromChest = false;  // `point` stays in front of the chest (body not upright)
  bool fromDiveBall = false;  // getting up from a dive: starts where the dive held it
  bool dive = false;          // diving: the hands reach for where the match has them
  float down = 0.0f;          // on the ground: `point` goes to the stretched hands
  float t = 0.0f;             // 0..1 through the action
  Vector3 point{};
  Vector3 palm{0.0f, 1.0f, 0.0f};  // one hand: from the hand to the ball
  float reach = 1.0f;              // 0..1 hands going down to a ball that waits low
};

HandsPlan handsPlan(const Body& b, const FigureStyle& st, const AnimState& s) {
  HandsPlan h;
  if (b.act == Act::GkDive && !b.holdingBall) {
    // diving for the ball: the hands go where the match has them, from the
    // push-off until the body comes down
    h.active = h.dive = true;
    h.point = diveReach(b, st.heightScale);
    h.reach = diveHandsWeight(b.actTime, std::clamp(b.actParam, 0.0f, 1.0f));
    return h;
  }
  if (b.act == Act::PlaceBall) {
    // putting the ball down: the hands take it to the grass (the body bends
    // down as far as they need, see crouchFor), let it go and come back up
    // with the body straightening as they do
    match::hold::Point p = match::hold::path(b, st.role == FigureRole::Keeper, st.heightScale);
    float t = b.actDur > 0.0f ? std::clamp(b.actTime / b.actDur, 0.0f, 1.0f) : 1.0f;
    h.point = figurePoint(p.local);
    h.ball = b.holdingBall;
    h.active = true;
    h.reach = t < match::hold::kPlaceRelease ? 1.0f : 1.0f - smooth01((t - match::hold::kPlaceRelease) / (1.0f - match::hold::kPlaceRelease));
    return h;
  }
  bool released = !b.holdingBall && (b.act == Act::ThrowIn || b.act == Act::GkThrow) && b.actTime >= b.actDur;
  if (!b.holdingBall && !released) return h;
  if (b.holdingBall && b.act == Act::GkDive) {
    h.active = h.ball = h.fromDive = true;
    return h;
  }
  if (b.holdingBall && (b.act == Act::Fall || b.act == Act::GetUp)) {
    // On the ground the ball is held out between the hands; it comes to the
    // chest as the body comes up (from where the dive held it, after a dive).
    h.t = b.actDur > 0.0f ? std::clamp(b.actTime / b.actDur, 0.0f, 1.0f) : 1.0f;
    h.active = h.ball = h.fromChest = true;
    h.down = downWeight(b.act, h.t);
    // lying on the side the chest is free: the ball comes to it straight away
    if (b.act == Act::GetUp && s.upSide != 0.0f) h.down = 1.0f - smooth01(h.t / 0.45f);
    h.fromDiveBall = b.act == Act::GetUp && s.diveBallSet;
    return h;
  }
  if (b.holdingBall && (b.act == Act::Slide || b.act == Act::Tackle || b.act == Act::Header || b.act == Act::Kick)) {
    h.active = h.ball = h.fromChest = true;
    return h;
  }
  match::hold::Point p = match::hold::path(b, st.role == FigureRole::Keeper, st.heightScale);
  h.point = figurePoint(p.local);
  h.ball = b.holdingBall;
  h.active = p.inHands || released;
  h.oneHand = p.oneHand;
  h.reach = p.reach;
  if (h.oneHand > 0.0f) {
    // the ball sits on the palm: under it while carried back, behind it in the throw
    h.t = b.actDur > 0.0f ? b.actTime / b.actDur : 1.0f;
    const Vector3 n{keys(h.t, {{0.30f, 0.0f}, {0.62f, 0.55f}, {1.0f, 0.85f}}), keys(h.t, {{0.30f, 1.0f}, {0.62f, 0.8f}, {1.0f, 0.45f}}), 0.0f};
    h.palm = Vector3Normalize(figurePoint(n));
  }
  return h;
}

// Where each hand goes (figure space, ground at y = 0): on the two sides of
// the ball, a little behind and below its centre; for the one-hand throw the
// right one rolls round it from there until it is under/behind it.
void handTargets(const HandsPlan& plan, const Skeleton& sk, float heightScale, Vector3& left, Vector3& right) {
  float rb = match::kBallRadius / heightScale;
  const Matrix& chest = sk.W[kSpine];
  Vector3 ax = Vector3Normalize(dirOut(chest, {1.0f, 0.0f, 0.0f}));
  Vector3 ay = Vector3Normalize(dirOut(chest, {0.0f, 1.0f, 0.0f}));
  Vector3 az = Vector3Normalize(dirOut(chest, {0.0f, 0.0f, 1.0f}));
  Vector3 base = Vector3Subtract(plan.point, Vector3Add(Vector3Scale(ay, 0.018f), Vector3Scale(az, 0.022f)));
  left = Vector3Add(base, Vector3Scale(ax, rb + kPalm));
  right = Vector3Subtract(base, Vector3Scale(ax, rb + kPalm));
  if (plan.oneHand > 0.0f) {
    const Vector3 beside = Vector3Subtract(plan.point, right);
    const float l = Vector3Length(beside);
    const Quaternion round = QuaternionFromVector3ToVector3(Vector3Scale(beside, 1.0f / l), plan.palm);
    const Vector3 way = Vector3RotateByQuaternion(beside, QuaternionSlerp(QuaternionIdentity(), round, plan.oneHand));
    right = Vector3Subtract(plan.point, Vector3Scale(way, Lerp(l, rb + kPalm * 0.9f, plan.oneHand) / l));
  }
}

// The body of somebody bending down to a low ball: the hips low and back over
// the heels, the back forward (c = 1 puts the hands on a ball on the ground
// about 0.4 m in front of the feet). On the move (`walks` 0..1) he bends more
// at the hips and less at the knees: one leg has to go past the other.
void stoop(Angles& a, float c, float walks) {
  a.offset.y -= (0.40f - 0.20f * walks) * (1.0f - std::cos(1.85f * c));
  a.offset.z -= (0.16f + 0.06f * walks) * std::sin(std::min(0.5f * PI, 1.6f * c));
  a.pelvis.x += (0.6f + 0.4f * walks) * c;
  a.spine.x += 0.85f * c;
  a.head.x -= (0.55f + 0.2f * walks) * c;
}

// ... on the feet he stands (or walks) on, which stay where they are: the
// knees bend over them. A foot on its way through the air (`air`, null for
// one on the grass) hangs from its leg as it did, turned out as far.
void crouch(Angles& a, float c, float walks, const std::array<const Angles::Foot*, 2>& air) {
  std::array<Vector3, 2> ankle;
  std::array<float, 2> yaw, pitch;
  for (size_t i = 0; i < 2; ++i) ankle[i] = ankleOf(a, i == 0, pitch[i], &yaw[i]);
  stoop(a, c, walks);
  const Vector3 front = dirOut(pelvisMatrix(a), {0.0f, 0.0f, 1.0f});
  const std::array<float, 2> twist{a.hipL.y, -a.hipR.y};
  // (no lower than his legs fold, the calf against the thigh: also the one he
  // takes through under him, when he bends down on the move)
  constexpr float kFolded = 0.37f;  // hip to ankle, a knee bent by 130 degrees
  for (int pass = 0;; ++pass) {
    float up = 0.0f;
    for (size_t i = 0; i < 2; ++i) {
      const bool left = i == 0;
      if (!air[i]) {
        solveLeg(a, left, ankle[i], yaw[i], pitch[i]);
      } else {
        const Angles::Foot& f = *air[i];
        const float with = std::atan2(front.x, front.z) + twist[i];
        solveLeg(a, left, ankle[i], with + f.keeps * wrapPi(yaw[i] - with), pitch[i], f.hold, f.clear, f.stands, f.keeps, {}, f.hangs);
      }
      float at = 0.0f;
      const Vector3 foot = ankleOf(a, left, at);
      const Vector3 hip = Vector3Transform(Vector3Subtract(kJ[left ? kThighL : kThighR], kJ[kPelvis]), pelvisMatrix(a));
      const float aside = std::hypot(hip.x - foot.x, hip.z - foot.z);
      if (aside < kFolded) up = std::max(up, foot.y + std::sqrt(kFolded * kFolded - aside * aside) - hip.y);
    }
    if (up < 1e-3f || pass == 3) break;
    a.offset.y += up;
  }
}

// How far the hands of the plan are beyond a comfortable reach (< 0: within),
// the body `lift` higher than the angles have it.
float reachExcess(const Angles& a, const HandsPlan& plan, const Lengths& len, float heightScale, float lift) {
  Skeleton sk;
  forward(a, len, sk);
  Vector3 tl, tr;
  handTargets(plan, sk, heightScale, tl, tr);
  float worst = -1.0f;
  for (bool left : {true, false}) {
    if (left && plan.oneHand > 0.5f) continue;
    Vector3 sh = origin(sk.W[left ? kUpperArmL : kUpperArmR]);
    sh.y += lift;
    worst = std::max(worst, Vector3Distance(left ? tl : tr, sh) - armMax(len) * 0.93f);
  }
  return worst;
}

// Least crouch (0..1) that brings a low ball within reach of the hands (the
// one that comes nearest when none does). Bending further takes the shoulders
// past a ball at the height of the waist, so it is looked for from standing
// up. The first and the last of it are eased, on the length the arms have left
// over: he starts and ends the bend without a jolt.
float crouchFor(const Angles& a, const HandsPlan& plan, const Lengths& len, float heightScale, float walks) {
  // (the feet stay where they are, and with them the ground)
  Angles still = a;
  float lift = 0.0f;
  if (a.clamp > 0.0f) {
    Skeleton sk;
    forward(a, len, sk);
    lift = sk.lift;
    still.clamp = 0.0f;
  }
  auto excess = [&](float c) {
    Angles x = still;
    if (c > 0.0f) stoop(x, c, walks);
    return reachExcess(x, plan, len, heightScale, lift);
  };
  constexpr int kSteps = 8;
  constexpr float kStep = 1.0f / kSteps, kEased = 0.07f;
  float least = excess(0.0f), at = 0.0f;
  if (least <= 0.0f) return 0.0f;
  float reaches = -1.0f;
  for (int i = 1; i <= kSteps && reaches < 0.0f; ++i) {
    const float c = static_cast<float>(i) * kStep, e = excess(c);
    if (e < least) least = e, at = c;
    if (e <= 0.0f) reaches = c;
    else if (e > least + 0.05f) break;  // (going away from it)
  }
  float c = 0.0f;
  if (reaches >= 0.0f) {
    float lo = reaches - kStep, hi = reaches;
    for (int i = 0; i < 6; ++i) (excess(0.5f * (lo + hi)) > 0.0f ? lo : hi) = 0.5f * (lo + hi);
    c = hi;
  } else {
    if (at <= 0.0f) return 0.0f;  // bending would not help (a ball above the shoulders)
    float lo = at - kStep, hi = std::min(1.0f, at + kStep);
    for (int i = 0; i < 8; ++i) {
      const float third = (hi - lo) / 3.0f;
      if (excess(lo + third) < excess(hi - third)) hi -= third;
      else lo += third;
    }
    c = 0.5f * (lo + hi);
  }
  return c * (1.0f - std::exp(-c / kEased));
}

void writeRows(Vector4* dst, const Matrix& m) {
  dst[0] = {m.m0, m.m4, m.m8, m.m12};
  dst[1] = {m.m1, m.m5, m.m9, m.m13};
  dst[2] = {m.m2, m.m6, m.m10, m.m14};
}

Vector4 v4(Rgb c) { return {c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, 1.0f}; }
Vector3 v3(Rgb c) { return {c.r / 255.0f, c.g / 255.0f, c.b / 255.0f}; }

uint32_t hashKey(const std::string& s) {
  uint32_t h = 2166136261u;
  for (unsigned char c : s) h = (h ^ c) * 16777619u;
  return gfx::hash32(h);
}

// A rigid frame part of the way to another (the turn slerped, the origin
// moved along).
Matrix rigidBlend(const Matrix& a, const Matrix& b, float t) {
  Matrix m = QuaternionToMatrix(QuaternionSlerp(QuaternionFromMatrix(a), QuaternionFromMatrix(b), t));
  m.m12 = a.m12 + (b.m12 - a.m12) * t;
  m.m13 = a.m13 + (b.m13 - a.m13) * t;
  m.m14 = a.m14 + (b.m14 - a.m14) * t;
  return m;
}

// A direction of the world in the frame of a figure facing `facing` (figure
// units).
Vector3 intoFigure(float facing, float hs, Vector2 world) {
  Vector2 fwd{std::cos(facing), std::sin(facing)}, left{std::sin(facing), -std::cos(facing)};
  return {(world.x * left.x + world.y * left.y) / hs, 0.0f, (world.x * fwd.x + world.y * fwd.y) / hs};
}

constexpr float kRagBlend = 0.3f;  // s: the get-up takes over from the fallen body
constexpr float kFallAgain = 0.25f;  // s: a fall no older than this is one the contact has just begun
constexpr float kLimbFastest = 30.0f;  // m/s against the body: no limb is that fast
constexpr float kSameMoment = 0.004f;  // s: two poses closer than this are the same

// The bones from where the fall left them (`from`, figure space) to those of
// the pose (`to`) by `t`: the pelvis moved and turned between the two, and
// each bone turned at its joint from the one's angle to the other's, the
// skeleton held together on the way. (Each bone moved on its own between
// the two would cut across: an arm brought down from over the head to the
// side would swing its hand through the grass rather than over it.)
// `began`, `turn`: where each bone's turn came from and where it led the frame
// before (nothing yet: `set` false). The fall and the pose move on meanwhile:
// a turn that grows past half a turn goes on the way round it began, where the
// shorter way would throw an arm over to the other side from one frame to the
// next.
void blendSkeleton(const std::array<Matrix, kBoneCount>& from, std::array<Matrix, kBoneCount>& to, float t,
                   std::array<Quaternion, kBoneCount>& began, std::array<Quaternion, kBoneCount>& turn, bool& set) {
  static constexpr std::array<int, kBoneCount> kParent{-1,      kPelvis, kSpine,  kSpine, kUpperArmL, kSpine, kUpperArmR,
                                                       kPelvis, kThighL, kShinL, kPelvis, kThighR,    kShinR};
  auto dot4 = [](Quaternion a, Quaternion b) { return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w; };
  auto between = [&](size_t k, const Matrix& a, const Matrix& b) {
    Quaternion qa = QuaternionFromMatrix(a), qb = QuaternionFromMatrix(b);
    if (set && dot4(qa, began[k]) < 0.0f) qa = {-qa.x, -qa.y, -qa.z, -qa.w};
    if (dot4(qb, set ? turn[k] : qa) < 0.0f) qb = {-qb.x, -qb.y, -qb.z, -qb.w};
    began[k] = qa, turn[k] = qb;
    // (slerped the way they are given, the long way round as well; not so
    // far round that the way there is lost)
    float half = std::acos(std::clamp(dot4(qa, qb), -1.0f, 1.0f));
    if (half > 2.9f) qb = {-qb.x, -qb.y, -qb.z, -qb.w}, half = PI - half;
    const float s = std::sin(half);
    float wa = 1.0f - t, wb = t;
    if (s > 1e-3f) wa = std::sin((1.0f - t) * half) / s, wb = std::sin(t * half) / s;
    Matrix m = QuaternionToMatrix(QuaternionNormalize({qa.x * wa + qb.x * wb, qa.y * wa + qb.y * wb, qa.z * wa + qb.z * wb, qa.w * wa + qb.w * wb}));
    m.m12 = a.m12 + (b.m12 - a.m12) * t;
    m.m13 = a.m13 + (b.m13 - a.m13) * t;
    m.m14 = a.m14 + (b.m14 - a.m14) * t;
    return m;
  };
  std::array<Matrix, kBoneCount> out;
  for (int i = 0; i < kBoneCount; ++i) {
    const size_t k = static_cast<size_t>(i);
    const int p = kParent[k];
    if (p < 0) {
      out[k] = between(k, from[k], to[k]);
      continue;
    }
    const size_t q = static_cast<size_t>(p);
    out[k] = mul(out[q], between(k, mul(MatrixInvert(from[q]), from[k]), mul(MatrixInvert(to[q]), to[k])));
  }
  set = true;
  to = out;
}

// How a leg lies about a body that gets up from a fall: the way it points
// (from the hip to the ankle) round his side, from straight down (0) by out
// to the side (a quarter of a turn) to up past his head (half a turn), and how
// high; how the whole leg is rolled about that line, counted the same way
// (the front of the thigh down with his front, towards the head, up); and
// what is left of its turn.
struct LegWay {
  float round = 0.0f, high = 0.0f, roll = 0.0f;
  Quaternion rest{0.0f, 0.0f, 0.0f, 1.0f};
};

// Between a quarter of a turn across the other leg and three quarters: never
// taken through the other one.
float roundTheSide(float a) {
  while (a <= -0.5f * PI) a += 2.0f * PI;
  while (a > 1.5f * PI) a -= 2.0f * PI;
  return a;
}

Matrix legFrame(const UpFrom& u, bool left, float round, float high) {
  const float side = left ? 1.0f : -1.0f, head = u.onBack ? -1.0f : 1.0f;
  const float c = std::cos(round), s = std::sin(round);
  const Vector3 x{c, 0.0f, side * head * s};
  const Vector3 y{-side * std::cos(high) * s, -std::sin(high), head * std::cos(high) * c};
  const Vector3 z = Vector3CrossProduct(x, y);
  Matrix m = MatrixIdentity();
  m.m0 = x.x, m.m1 = x.y, m.m2 = x.z;
  m.m4 = y.x, m.m5 = y.y, m.m6 = y.z;
  m.m8 = z.x, m.m9 = z.y, m.m10 = z.z;
  return mul(MatrixRotateY(u.yaw), m);
}

LegWay legWay(const std::array<Matrix, kBoneCount>& W, const UpFrom& u, bool left) {
  const Matrix& thigh = W[left ? kThighL : kThighR];
  const Vector3 to = Vector3Subtract(origin(W[left ? kFootL : kFootR]), origin(thigh));
  const Vector3 d = Vector3Normalize(Vector3Transform(to, MatrixRotateY(-u.yaw)));
  LegWay w;
  w.high = std::asin(std::clamp(d.y, -1.0f, 1.0f));
  w.round = roundTheSide(std::atan2(left ? d.x : -d.x, u.onBack ? d.z : -d.z));
  Matrix turn = thigh;
  turn.m12 = turn.m13 = turn.m14 = 0.0f;
  const Quaternion q = QuaternionFromMatrix(mul(MatrixTranspose(legFrame(u, left, w.round, w.high)), turn));
  const float roll = 2.0f * std::atan2(q.y, q.w);
  w.rest = QuaternionMultiply(q, {0.0f, -std::sin(0.5f * roll), 0.0f, std::cos(0.5f * roll)});
  w.roll = roundTheSide(left ? roll : -roll);
  return w;
}

constexpr float kLegRound = 1.2f;       // rad: farther round than this it goes its own way
constexpr float kLegRoundSpeed = 8.0f;  // rad/s, at its fastest
constexpr float kLegRoundMost = 0.52f;  // s

// How long each leg takes round his side from where the fall left it
// (AnimState::legRound).
void legsRound(const std::array<Matrix, kBoneCount>& from, const FigureStyle& st, AnimState& s) {
  Skeleton lie;
  forward(upKeys(upFrom(s), st).lie, st.len, lie);
  for (size_t i = 0; i < 2; ++i) {
    const LegWay a = legWay(from, upFrom(s), i == 0), b = legWay(lie.W, upFrom(s), i == 0);
    const float far = std::fabs(a.round - b.round);
    s.legFrom[i] = {a.round, a.roll};
    s.legRound[i] = far < kLegRound ? 0.0f : std::clamp(1.5f * std::max(far, std::fabs(a.roll - b.roll)) / kLegRoundSpeed, kRagBlend, kLegRoundMost);
  }
}

// That leg `t` of its way there: swept round his side over the grass. (Turned
// at the hip from the one's angles to the other's, with the pelvis turning
// too, it would go straight across: under him, through the grass.) The rest
// of the skeleton, the hips with it, is where it is by then. `was`: the turns
// the fall had it at the frame before (AnimState::legFrom): it goes on from
// there, never the other way round from one frame to the next.
void sweepLeg(const std::array<Matrix, kBoneCount>& from, const std::array<Matrix, kBoneCount>& pose, std::array<Matrix, kBoneCount>& to,
              const UpFrom& u, bool left, float t, Vector2& was) {
  const int thigh = left ? kThighL : kThighR, shin = left ? kShinL : kShinR, foot = left ? kFootL : kFootR;
  LegWay a = legWay(from, u, left);
  const LegWay b = legWay(pose, u, left);
  a.round = was.x + wrapPi(a.round - was.x), a.roll = was.y + wrapPi(a.roll - was.y);
  was = {a.round, a.roll};
  auto part = [&](float p, float q) { return p + (q - p) * t; };
  const float roll = 0.5f * (left ? 1.0f : -1.0f) * part(a.roll, b.roll);
  const Quaternion turn = QuaternionMultiply(QuaternionSlerp(a.rest, b.rest, t), {0.0f, std::sin(roll), 0.0f, std::cos(roll)});
  const Vector3 hip = origin(to[static_cast<size_t>(thigh)]);
  to[static_cast<size_t>(thigh)] = mul(T(hip), mul(legFrame(u, left, part(a.round, b.round), part(a.high, b.high)), QuaternionToMatrix(turn)));
  for (const auto& [bone, on] : {std::pair{shin, thigh}, std::pair{foot, shin}}) {
    const size_t k = static_cast<size_t>(bone), p = static_cast<size_t>(on);
    to[k] = mul(to[p], rigidBlend(mul(MatrixInvert(from[p]), from[k]), mul(MatrixInvert(pose[p]), pose[k]), t));
  }
}

// The spheres of a fall on his own body: each goes with the flesh around it,
// from the usual body to his (a belly, a broad back, thick thighs).
ragdoll::Flesh fleshOf(const FigureStyle& st) {
  constexpr float kNear = 0.03f;  // m: how far from the surface of a sphere what it covers may be
  ragdoll::Flesh flesh = ragdoll::usualFlesh();
  const figure::Touch& t = figure::touchOf(st.outfit);
  if (!st.mesh || st.mesh->mold.touch.size() != t.at.size()) return flesh;
  std::vector<std::pair<Vector3, Vector3>> near;  // the usual point (rest skeleton) and how far his is from it
  for (size_t b = 0; b < flesh.size(); ++b) {
    const Matrix& in = intoBones()[b];
    for (ragdoll::Sphere& sph : flesh[b]) {
      if (sph.r <= 0.0f) continue;
      near.clear();
      Vector3 mean{};
      for (size_t k = 0; k < t.at.size(); ++k) {
        if (t.bone[k][0] != b || t.weight[k][0] < 0.5f) continue;
        const Vector3 was = Vector3Transform(t.at[k], in), at = Vector3Add(was, kJ[b]);
        if (std::fabs(Vector3Distance(at, sph.c) - sph.r) > kNear) continue;
        near.emplace_back(at, Vector3Subtract(Vector3Transform(st.mesh->mold.touch[k], in), was));
        mean = Vector3Add(mean, near.back().second);
      }
      if (near.size() < 5) continue;  // (no telling: as it is)
      mean = Vector3Scale(mean, 1.0f / static_cast<float>(near.size()));
      float out = 0.0f;
      for (const auto& [at, moved] : near)
        out += Vector3DotProduct(Vector3Subtract(moved, mean), Vector3Normalize(Vector3Subtract(at, sph.c)));
      sph.c = Vector3Add(sph.c, mean);
      sph.r = std::max(0.4f * sph.r, sph.r + out / static_cast<float>(near.size()));
    }
  }
  return flesh;
}

// Where he was when the contact that knocked him down came (world): the match
// has moved him since (fall::distance).
Vector2 fallFrom(const Body& b) {
  const float speed = std::hypot(b.fallVel.x, b.fallVel.y);
  if (speed < 1e-4f) return b.pos;
  const float gone = match::fall::distance(speed, b.actTime) / speed;
  return {b.pos.x - b.fallVel.x * gone, b.pos.y - b.fallVel.y * gone};
}

// Somebody `dt` s later, going on with what he was doing (as Match has it).
Body goneOn(Body b, float dt) {
  b.actTime += dt;
  if (b.actEta >= 0.0f) b.actEta = std::max(0.0f, b.actEta - dt);
  if (b.holdingBall) b.holdTime += dt;
  switch (b.act) {
    case Act::Kick:
    case Act::Header:
    case Act::ThrowIn:
    case Act::GkThrow:
    case Act::GkVolley:
      if (b.actEta < 0.0f && b.actTime >= (b.actHit >= 0.0f ? b.actHit : b.actDur) + match::hold::kFollow) b.act = Act::None;
      break;
    case Act::Tackle:
    case Act::GetUp:
    case Act::Signal:
    case Act::Card:
    case Act::Whistle:
    case Act::Celebrate:
    case Act::React:
      if (b.actTime >= b.actDur) b.act = Act::None;
      break;
    default: break;  // (lying, holding the ball: he stays so)
  }
  return b;
}

bool sameFall(const Body& b, Vector2 vel) { return std::fabs(b.fallVel.x - vel.x) <= 1e-3f && std::fabs(b.fallVel.y - vel.y) <= 1e-3f; }

// The body `t` s into the fall, the people around him where they are now: its
// bones in the figure's space (`out`) and in the world (AnimState::ragWorld).
void followFall(const Body& b, float hs, float t, AnimState& s, std::array<Matrix, kBoneCount>& out) {
  // the people standing around him, in the frame of the fall
  s.rag.obstacleCount = 0;
  for (int k = 0; k < s.nearCount && k < ragdoll::kMaxObstacles; ++k) {
    const AnimState::Near& o = s.near[static_cast<size_t>(k)];
    const Vector3 at = intoFigure(s.ragFacing, hs, Vector2{o.at.x - s.ragFrom.x, o.at.y - s.ragFrom.y});
    const Vector3 vel = intoFigure(s.ragFacing, hs, o.vel);
    s.rag.obstacles[static_cast<size_t>(s.rag.obstacleCount++)] = {{at.x, at.z}, 0.24f / hs, 1.85f / hs, {vel.x, vel.z}};
  }
  ragdoll::advance(s.rag, t);
  s.ragTime = t;
  std::array<Matrix, kBoneCount> w;
  ragdoll::bones(s.rag, t, w);
  const Matrix toWorld = figureModel(s.ragFrom, b.floorY, s.ragFacing, hs);
  const Matrix toFigure = mul(MatrixInvert(figureModel(b.pos, b.floorY, b.facing, hs)), toWorld);
  for (size_t i = 0; i < w.size(); ++i) {
    out[i] = mul(toFigure, w[i]);
    s.ragWorld[i] = mul(toWorld, w[i]);
  }
}

// Knocked down: the bones by the physics of the fall (render/Ragdoll), in the
// figure's frame. It starts from the pose he was last drawn in, the one he
// had when the contact came (`seen`), or, when the fall is the first thing
// seen of him, from `pre`.
void ragdollSkeleton(const Body& b, const FigureStyle& st, AnimState& s, bool seen, const Angles& pre, Skeleton& sk) {
  const float hs = std::max(0.3f, st.heightScale);
  // the physics is drawn from where the fall began, steered along the way the
  // match takes him, so the body is where the match has it (and goes along if
  // the match moves it, pushed by another player)
  const Vector2 v0 = b.fallVel;
  const float speed = std::hypot(v0.x, v0.y);
  const Vector2 way = speed > 1e-4f ? Vector2{v0.x / speed, v0.y / speed} : Vector2{0.0f, 0.0f};
  const Vector2 from = fallFrom(b);
  // (another fall than the one going on: brought down again while still on
  // the grass; or the picture has gone to another moment, a replay)
  if (!s.rag.active || !sameFall(b, s.ragVel)) {
    ragdoll::Start start;
    if (seen && b.actTime < kFallAgain) {
      const AnimState::Drawn &now = s.drawn[0], &was = s.drawn[1];
      start.bones = now.bones;
      // (his limbs move as they moved; faster than any limb does, it was the
      // picture that went to another moment)
      bool moved = now.dt > 0.0f;
      for (size_t i = 0; i < now.bones.size() && moved; ++i)
        moved = Vector3Distance(origin(now.bones[i]), origin(was.bones[i])) < kLimbFastest * now.dt;
      if (moved) {
        start.earlier = was.bones;
        start.earlierBy = now.dt;
        // (a larger facing angle is a turn to his right, about -Y)
        start.spin = std::clamp(-match::wrapAngle(now.facing - was.facing) / now.dt, -8.0f, 8.0f);
      }
    } else {
      Skeleton pk;
      forward(pre, st.len, pk);
      for (int i = 0; i < kBoneCount; ++i) {
        start.bones[static_cast<size_t>(i)] = pk.W[static_cast<size_t>(i)];
        start.bones[static_cast<size_t>(i)].m13 += pk.lift;
      }
    }
    start.vel = intoFigure(b.facing, hs, Vector2{v0.x - b.hitPush.x, v0.y - b.hitPush.y});
    start.push = intoFigure(b.facing, hs, b.hitPush);
    start.pushHeight = b.hitHeight;
    start.mass = b.mass;
    start.firm = b.firm;
    start.shoulders = st.len.shoulders, start.trunk = st.len.trunk, start.arms = st.len.arms, start.head = st.len.head;
    start.flesh = fleshOf(st);
    start.heightScale = hs;
    if (speed > 1e-4f) {
      start.wayDir = Vector3Normalize(intoFigure(b.facing, hs, way));
      start.waySpeed = speed;
    }
    // (the get-up's first pose, the hands as it puts them)
    Skeleton down, up;
    forward(lyingToGetUp(false, st), st.len, down);
    forward(lyingToGetUp(true, st), st.len, up);
    std::array<HandShape, 2> hands;
    getUpHands(UpFrom{false}, 0.0f, st, down, hands);
    getUpHands(UpFrom{true}, 0.0f, st, up, hands);
    ragdoll::getUpFrom(start, b.actDur, down.W, up.W);
    ragdoll::begin(s.rag, start);
    s.ragFacing = b.facing;
    s.ragVel = v0;
  }
  s.ragFrom = from;
  followFall(b, hs, b.actTime, s, sk.W);
  sk.lift = 0.0f;
}

}  // namespace

// ---------------------------------------------------------------------------
// Styles
// ---------------------------------------------------------------------------
Vector3 restJoint(int bone) { return kJ[std::clamp(bone, 0, kBoneCount - 1)]; }

Kit officialsKit(const Kit& home, const Kit& away, const Kit* homeKeeper, const Kit* awayKeeper) {
  static const Rgb kShirts[] = {{22, 22, 26}, {236, 236, 40}, {230, 60, 70}, {70, 220, 120}, {70, 190, 240}, {240, 120, 200}};
  float best = -1;
  Kit k;
  k.type = KitType::Alternative;
  k.pattern = KitPattern::Plain;
  for (const Rgb& shirt : kShirts) {
    float d = std::min({colorDistance(shirt, home.dominant()), colorDistance(shirt, away.dominant()),
                        colorDistance(shirt, home.primary) + 40, colorDistance(shirt, away.primary) + 40});
    for (const Kit* keeper : {homeKeeper, awayKeeper})
      if (keeper) d = std::min(d, colorDistance(shirt, keeper->dominant()));
    if (d > best) {
      best = d;
      k.primary = shirt;
      k.secondary = shade(shirt, -0.25f);
      k.tertiary = Rgb{20, 20, 24};
      k.shorts = Rgb{22, 22, 26};
      k.socks = Rgb{22, 22, 26};
    }
  }
  return k;
}

namespace {
// The age of somebody whose own is not known.
int usualAge(FigureRole role, uint32_t seed) {
  const float u = gfx::hash01(gfx::hash32(seed ^ 0xa6e5u));
  switch (role) {
    case FigureRole::Referee:
    case FigureRole::Assistant: return 31 + static_cast<int>(14.0f * u);
    case FigureRole::Staff: return 38 + static_cast<int>(22.0f * u);
    case FigureRole::Dignitary: return 46 + static_cast<int>(22.0f * u);
    default: return 19 + static_cast<int>(14.0f * u);
  }
}
}  // namespace

PersonFacts factsOf(const Player& p) {
  PersonFacts f;
  f.age = std::clamp(p.age(Date{2026, 12, 1}).value_or(0), 0, 60);
  if (f.age > 0) f.age = std::max(f.age, 16);  // (a youngster of a career's later seasons)
  f.strength = match::attr01(p.attributes.get(Attr::Strength));
  f.pace = match::attr01(p.attributes.get(Attr::SprintSpeed));
  return f;
}

FigureStyle makeFigureStyle(const Kit& kit, const Appearance& look, int number, int heightCm, FigureRole role,
                            const std::string& seedKey, const PersonFacts& facts) {
  FigureStyle s;
  s.role = role;
  s.seed = hashKey(seedKey);
  s.rightFooted = (s.seed % 100) >= 22;
  Rgb skin = figure::skinInLight(look.skin);
  Rgb sleeve = kit.effectiveSleeves();
  bool keeper = role == FigureRole::Keeper;
  s.slots[kSlotShirt] = v4(kit.primary);
  s.slots[kSlotSleeve] = v4(sleeve);
  s.slots[kSlotShorts] = v4(kit.shorts);
  s.slots[kSlotSocks] = v4(kit.socks);
  s.slots[kSlotSkin] = v4(skin);
  s.slots[kSlotFace] = v4(skin);
  s.slots[kSlotHair] = v4(look.hairColor);
  s.slots[kSlotBoots] = v4(look.bootColor);
  s.slots[kSlotGloves] = keeper ? v4(look.gloveColor) : v4(skin);
  s.slots[kSlotBeard] = look.beard == BeardStyle::Stubble ? v4(mix(skin, look.beardColor, 0.55f)) : v4(look.beardColor);
  s.slots[kSlotForearm] = keeper ? v4(sleeve) : v4(skin);
  s.slots[kSlotProp] = v4(Rgb{40, 40, 44});
  s.slots[kSlotPropCloth] = v4(Rgb{250, 220, 30});
  s.slots[kSlotSpare] = v4(Rgb{230, 40, 40});
  s.slots[kSlotLeg] = v4(skin);
  s.slots[kSlotEye] = v4(look.eyeColor);
  s.pattern = static_cast<float>(kit.pattern);
  s.shirt2 = v3(kit.secondary);
  s.shirt3 = v3(kit.tertiary);
  s.outfit = keeper ? figure::Outfit::Keeper : figure::Outfit::Player;
  if (role == FigureRole::Dignitary || role == FigureRole::Staff) {
    // Long sleeves and trousers (the kit's shorts colour from the waist to
    // the shoes): a suit (the kit's primary colour, the tie its secondary,
    // a white shirt at the neck) or the club's training top (a zip and a
    // collar in the tertiary colour). Shoes: the look's boots colour.
    s.slots[kSlotForearm] = v4(sleeve);
    s.slots[kSlotGloves] = v4(skin);
    s.slots[kSlotSocks] = s.slots[kSlotLeg] = v4(kit.shorts);
    s.pattern = role == FigureRole::Dignitary ? 10.0f : 11.0f;
    if (role == FigureRole::Dignitary) s.shirt3 = v3(Rgb{238, 238, 242});
    s.outfit = figure::Outfit::Suit;
  }
  if (role != FigureRole::Outfield && role != FigureRole::Keeper) number = 0;
  if (number <= 0) s.number = {-1, 0, 0, 0};
  else if (number < 10) s.number = {-1, static_cast<float>(number), 1, 0};
  else s.number = {static_cast<float>((number / 10) % 10), static_cast<float>(number % 10), 1, 0};
  s.numberColor = v3(kit.effectiveNumberColor());
  const float h = heightCm > 0 ? heightCm / 100.0f : 1.78f + 0.08f * (gfx::hash01(s.seed) - 0.5f);
  s.heightScale = std::clamp(h, 1.55f, 2.08f) / 1.80f;
  figure::Person who;
  who.heightCm = static_cast<int>(std::lround(h * 100.0f));
  who.age = facts.age > 0 ? facts.age : usualAge(role, s.seed);
  if (facts.strength > 0.0f) who.strength = facts.strength;
  if (facts.pace > 0.0f) who.pace = facts.pace;
  if (role == FigureRole::Dignitary || role == FigureRole::Staff) who.strength = 0.4f, who.pace = 0.2f;
  who.keeper = keeper;
  s.body = figure::physiqueOf(look, who, s.seed);
  s.len.trunk = s.body.trunk, s.len.arms = s.body.arms, s.len.shoulders = s.body.shoulders, s.len.head = s.body.head;
  return s;
}

// ---------------------------------------------------------------------------
// The body on the GPU
// ---------------------------------------------------------------------------
namespace {

template <class T>
T* copyForMesh(const std::vector<T>& v) {
  T* p = static_cast<T*>(MemAlloc(static_cast<unsigned int>(v.size() * sizeof(T))));
  std::memcpy(p, v.data(), v.size() * sizeof(T));
  return p;
}

// `moves`: its positions and normals are sent again while it is drawn.
Mesh uploadGeometry(const figure::Geometry& g, bool moves) {
  Mesh m{};
  if (g.idx.empty()) return m;
  m.vertexCount = static_cast<int>(g.vertexCount());
  m.triangleCount = static_cast<int>(g.triangleCount());
  m.vertices = copyForMesh(g.pos);
  m.normals = copyForMesh(g.nrm);
  m.texcoords = copyForMesh(g.uv);
  m.texcoords2 = copyForMesh(g.uv2);
  m.tangents = copyForMesh(g.skin);
  m.colors = copyForMesh(g.color);
  m.indices = copyForMesh(g.idx);
  UploadMesh(&m, moves);
  // (the copies on this side have done their work)
  auto drop = [](auto*& p) {
    MemFree(p);
    p = nullptr;
  };
  drop(m.vertices), drop(m.normals), drop(m.texcoords), drop(m.texcoords2), drop(m.tangents), drop(m.colors);
  return m;  // (raylib draws with the indices as long as the mesh has them)
}

}  // namespace

FigureMesh::~FigureMesh() {
  if (!IsWindowReady()) return;
  for (Mesh& m : level) gfx::unloadMesh(m);
  for (unsigned int id : fold)
    if (id) rlUnloadVertexBuffer(id);
}

void dressFigure(FigureStyle& s, const Appearance& look, int headSide, const std::string& savesRoot, bool closestOnly) {
  releaseFigureStyle(s);
  auto body = std::make_shared<FigureMesh>();
  if (!figure::buildMold(s.body, look, s.outfit, s.seed, body->mold, closestOnly ? 1 : figure::kLevels)) return;
  for (size_t l = 0; l < body->level.size(); ++l) {
    figure::Geometry& g = body->mold.level[l];
    body->level[l] = uploadGeometry(g, l == 0);
    body->tiedA[l] = body->tiedB[l] = -1;
    if (body->level[l].vaoId && rlEnableVertexArray(body->level[l].vaoId)) {
      body->fold[l] = rlLoadVertexBuffer(g.fold.data(), static_cast<int>(g.fold.size() * sizeof(int16_t)), false);
      rlDisableVertexArray();
      rlDisableVertexBuffer();
    }
    if (l > 0) g = figure::Geometry{};
  }
  s.len.waist = body->mold.waist, s.len.chest = body->mold.chest, s.len.lap = body->mold.lap, s.len.seat = body->mold.seat;
  s.len.lips = body->mold.lips, s.len.headTop = body->mold.headTop, s.len.headBack = body->mold.headBack;
  s.len.backHigh = body->mold.backHigh, s.len.backLow = body->mold.backLow, s.len.front = body->mold.front;
  Image head = figure::paintHead(look, s.body, s.seed, headSide, savesRoot);
  if (head.data) {
    s.headTexture = gfx::textureFromImage(head, true, false, false);
    UnloadImage(head);
  }
  s.mesh = std::move(body);
}

void releaseFigureStyle(FigureStyle& s) {
  if (s.headTexture.id) UnloadTexture(s.headTexture);
  s.headTexture = Texture2D{};
  s.mesh.reset();
  // kit textures belong to the renderer's texture cache
}

Vector3 skinPoint(const Pose& pose, const figure::Geometry& g, size_t v) {
  std::array<int, 4> bone{};
  std::array<float, 4> weight{};
  const int n = g.bonesOf(v, bone, weight);
  const Vector3 p = g.at(v);
  Vector3 out{};
  for (size_t k = 0; k < static_cast<size_t>(n); ++k)
    out = Vector3Add(out, Vector3Scale(Vector3Transform(p, pose.mesh[static_cast<size_t>(bone[k])]), weight[k]));
  return out;
}

Vector3 skinNormal(const Pose& pose, const figure::Geometry& g, size_t v) {
  const Vector3 p = g.at(v), n{g.nrm[v * 3], g.nrm[v * 3 + 1], g.nrm[v * 3 + 2]};
  const int16_t* fold = &g.fold[v * 8];
  const figure::Along s = figure::along(n, static_cast<float>(fold[3]));
  Vector3 at{}, u{}, w{}, plain{};
  for (size_t k = 0; k < 4; ++k) {
    const float b = std::floor(g.skin[v * 4 + k]), hold = (g.skin[v * 4 + k] - b) / 0.998f;
    const Matrix& m = pose.mesh[static_cast<size_t>(b)];
    const Vector3 there = Vector3Transform(p, m);
    if (k == 0) at = there;
    auto turn = [&](Vector3 d) { return Vector3Scale(dirOut(m, d), hold); };
    u = Vector3Add(u, turn(s.first)), w = Vector3Add(w, turn(s.second)), plain = Vector3Add(plain, turn(n));
    if (k == 0) continue;
    const Vector3 off = Vector3Subtract(there, at);
    u = Vector3Add(u, Vector3Scale(off, static_cast<float>(fold[k - 1]) / 256.0f));
    w = Vector3Add(w, Vector3Scale(off, static_cast<float>(fold[k + 3]) / 256.0f));
  }
  const Vector3 c = Vector3CrossProduct(u, w);
  return Vector3Normalize(Vector3LengthSqr(c) < 0.0001f ? plain : c);
}

float projectedHeightPx(const Camera3D& cam, float heightM, float distance, int viewportHeight) {
  if (viewportHeight <= 0) return 0.0f;
  if (cam.projection == CAMERA_ORTHOGRAPHIC) return cam.fovy > 0.0f ? heightM / cam.fovy * viewportHeight : 0.0f;
  float halfTan = std::tan(cam.fovy * DEG2RAD * 0.5f);
  if (halfTan <= 0.0f) return 0.0f;
  return heightM / (2.0f * std::max(distance, 0.05f) * halfTan) * static_cast<float>(viewportHeight);
}

int nextFigureLod(int current, float heightPx, float fullAbovePx, float lightBelowPx) {
  constexpr float kMargin = 0.08f;
  // (a border is moved away from the side the figure is on)
  const float full = fullAbovePx * (current == kLodFull ? 1.0f - kMargin : 1.0f + kMargin);
  const float light = lightBelowPx * (current == kLodLight ? 1.0f + kMargin : 1.0f - kMargin);
  return heightPx < light ? kLodLight : heightPx > full ? kLodFull : kLodMiddle;
}

namespace {
// Looking at a point of the world (AnimState::gazeAt) instead of where the
// pose has the head: the shoulders take a little of a wide turn (not with the
// trophy in the hands: they are where both arms reach it), the head the rest,
// as far as the neck goes, easing from one thing to the next.
void lookAtPoint(const Body& b, float hs, float dt, bool first, AnimState& s, Angles& a) {
  const float want = std::clamp(s.gazeWeight, 0.0f, 1.0f), k = first ? 1.0f : approach(6.0f, dt);
  if (want > 0.0f) {
    // from the eyes, as the trunk has them
    const Matrix chest = mul(mul(pelvisMatrix(a), T(boneOffset(kSpine, kPelvis, Lengths{}))), R(a.spine.x, a.spine.y, a.spine.z));
    const Vector3 eyes = Vector3Transform(Vector3Subtract(kEyes, kJ[kSpine]), chest);
    const Vector3 to = Vector3Subtract(toFigure(b, hs, {s.gazeAt.x, s.gazeAt.y - b.floorY, s.gazeAt.z}), eyes);
    const float turn = std::clamp(std::atan2(to.x, to.z), -1.3f, 1.3f);
    const float up = std::clamp(std::atan2(to.y, std::max(0.08f, std::hypot(to.x, to.z))), -0.75f, 0.85f);
    const float go = s.gazeOn > 0.0f ? k : 1.0f;  // (looking up at something: the turn starts there)
    s.gazeTurn += (turn - s.gazeTurn) * go;
    s.gazeUp += (up - s.gazeUp) * go;
  }
  s.gazeOn += (want - s.gazeOn) * k;
  if (s.gazeOn < 0.005f) {
    s.gazeOn = 0.0f;
    return;
  }
  const bool holds = (b.act == Act::Celebrate || b.act == Act::React) && match::gestureOf(b.actParam) == match::Gesture::Trophy;
  if (!holds) a.spine.y += std::clamp(0.28f * s.gazeTurn, -0.32f, 0.32f) * s.gazeOn;
  const float chestTurn = a.body.y + a.pelvis.y + a.spine.y, chestLean = a.body.x + a.pelvis.x + a.spine.x;
  a.head.y += (std::clamp(s.gazeTurn - chestTurn, -1.1f, 1.1f) - a.head.y) * s.gazeOn;
  a.head.x += (std::clamp(-s.gazeUp - chestLean, -0.62f, 0.55f) - a.head.x) * s.gazeOn;
}

// How the hands are held for what he is doing: loose standing, closed a
// little running, and what each action and gesture asks of them. `withBall`:
// the ball is in the hands (or they go to it), `oneHand` (0..1) in the right
// one alone.
std::array<HandShape, 2> handsFor(const Body& b, const FigureStyle& st, Act shown, bool withBall, float oneHand) {
  using match::Gesture;
  const float speed = std::hypot(b.vel.x, b.vel.y);
  // (everybody holds them a little more open or closed)
  const float loose = 0.25f * gfx::hash01(gfx::hash32(st.seed ^ 0x4a1du));
  std::array<HandShape, 2> h;
  h[0] = h[1] = mix(mix(kRelaxedHand, kRunningHand, std::clamp(speed / 4.5f, 0.0f, 1.0f)), kOpenHand, loose);
  auto both = [&h](const HandShape& s) { h[0] = h[1] = s; };
  auto bent = [](HandShape s, bool left, float flex, float side, float turn) {
    s.wrist = wrist(left, flex, side, turn);
    return s;
  };
  auto bothBent = [&](const HandShape& s, float flex, float side, float turn) {
    h[0] = bent(s, true, flex, side, turn), h[1] = bent(s, false, flex, side, turn);
  };
  if (withBall) {
    h[1] = bent(kBallHand, false, -0.5f * oneHand, 0.0f, 0.0f);
    if (oneHand < 0.6f) h[0] = kBallHand;
    return h;
  }
  switch (shown) {
    case Act::GkDive: both(mix(kOpenHand, kBallHand, 0.5f)); break;
    case Act::Slide:
    case Act::Fall:
    case Act::Tackle:
    case Act::Kick:
    case Act::GkVolley:
    case Act::Header: both(mix(kRelaxedHand, kOpenHand, 0.6f)); break;
    case Act::Signal: h[0] = h[1] = kOpenHand; break;
    case Act::Card: h[1] = kPinch; break;
    case Act::Whistle: h[1] = kPinch; break;
    case Act::Celebrate:
    case Act::React: {
      const float lat = b.actDir.x * std::sin(b.facing) - b.actDir.y * std::cos(b.facing);
      const size_t near = lat >= 0.0f ? 0 : 1;  // the arm on the side the gesture goes to
      const bool fists = (st.seed >> 3) % 3 == 0;  // (some raise their fists, some their open hands)
      switch (match::gestureOf(b.actParam)) {
        case Gesture::KneeSlide: both(fists ? kFist : kOpenHand); break;
        case Gesture::Point: h[near] = kPointing; break;
        case Gesture::Jump: both(kFist); break;
        case Gesture::ArmsOpen: bothBent(kOpenHand, -0.25f, 0.0f, -0.5f); break;
        case Gesture::Hug: both(kRestingHand); break;
        case Gesture::Shove:
        case Gesture::HoldBack: both(kPressing); break;
        case Gesture::FaceOff:
          bothBent(kOpenHand, -0.25f, 0.0f, -0.7f);
          if (b.actSpeed > 0.5f) h[0] = kFist, h[1] = kPointing;
          break;
        case Gesture::Grab: both(kFist); break;
        case Gesture::Part: bothBent(kOpenHand, -1.15f, 0.0f, 0.0f); break;
        case Gesture::ArmsUp: both(fists ? kFist : kOpenHand); break;
        case Gesture::Applaud: both(kFlatHand); break;
        case Gesture::HandsOnHips: bothBent(kCupped, -0.75f, -0.1f, 0.0f); break;
        case Gesture::HandsOnHead:
        case Gesture::Crouch:
        case Gesture::KneelHead: both(kHeadHand); break;
        case Gesture::LookUp: both(kNapeHand); break;
        case Gesture::Protest: bothBent(kOpenHand, -0.2f, 0.0f, -0.6f); break;
        case Gesture::HeadDown: both(kRelaxedHand); break;
        case Gesture::Calm: bothBent(kOpenHand, -0.6f, 0.0f, 0.9f); break;
        case Gesture::BadgeKiss: b.actDur > 0.0f && b.actTime / b.actDur > 0.58f ? both(kFist) : both(kPinch); break;
        case Gesture::CupEar: h[near] = bent(kCupped, near == 0, -0.3f, 0.0f, -0.4f); break;
        case Gesture::Shush: h[1] = kPointing; break;
        case Gesture::SkyPoint: both(kPointing); break;
        case Gesture::Trophy: both(mix(kBallHand, kGrip, 0.35f)); break;
        case Gesture::Present: both(kPinch); break;
        case Gesture::Anticipate:
        case Gesture::Winded:
        case Gesture::PhotoKneel: bothBent(kCupped, -0.5f, 0.0f, 0.9f); break;
        case Gesture::Plead: both(kFlatHand); break;
        case Gesture::WaveOff:
        case Gesture::RaiseArm: both(kOpenHand); break;
        default: break;
      }
      break;
    }
    default: break;
  }
  // the assistant's flag stays in his right hand
  if (st.role == FigureRole::Assistant) h[1] = bent(kGrip, false, 0.0f, -0.42f, 0.0f);
  return h;
}

// The face for what he is doing. `time`: for the blinking and the shouting.
figure::Expression faceFor(const Body& b, const FigureStyle& st, Act shown, float time) {
  using match::Gesture;
  figure::Expression e;
  const float own = gfx::hash01(gfx::hash32(st.seed ^ 0x7ace5u));
  const float speed = std::hypot(b.vel.x, b.vel.y);
  const float voice = 0.5f + 0.5f * std::sin(time * (7.0f + 3.0f * own) + 6.0f * own) * std::sin(time * 3.1f + 9.0f * own);  // talking, shouting
  e[figure::mMouthOpen] = 0.28f * std::clamp((speed - 3.0f) / 4.0f, 0.0f, 1.0f);
  switch (shown) {
    case Act::Kick:
    case Act::GkVolley:
    case Act::Header:
    case Act::Tackle: e[figure::mBrowsDown] = 0.45f, e[figure::mTeeth] = 0.2f; break;
    case Act::Slide:
    case Act::GkDive: e[figure::mBrowsDown] = 0.4f, e[figure::mMouthOpen] = 0.35f; break;
    case Act::Fall: e[figure::mBrowsDown] = 0.7f, e[figure::mMouthOpen] = 0.45f, e[figure::mSad] = 0.35f; break;
    case Act::Celebrate:
    case Act::React:
      switch (match::gestureOf(b.actParam)) {
        case Gesture::KneeSlide:
        case Gesture::Jump:
        case Gesture::ArmsOpen:
        case Gesture::ArmsUp:
        case Gesture::Point: e[figure::mSmile] = 0.75f, e[figure::mMouthOpen] = 0.35f + 0.5f * voice, e[figure::mBrowsUp] = 0.3f; break;
        case Gesture::Hug:
        case Gesture::Applaud:
        case Gesture::Medal:
        case Gesture::Present: e[figure::mSmile] = 0.6f, e[figure::mTeeth] = 0.3f * own; break;
        case Gesture::Trophy:
          e[figure::mSmile] = 0.8f * (1.0f - b.actDir.y), e[figure::mMouthOpen] = (0.2f + 0.5f * voice) * (1.0f - b.actDir.y);
          e[figure::mBlink] = b.actDir.y;  // (the eyes closed as he kisses it)
          break;
        case Gesture::Anticipate:
        case Gesture::PhotoKneel: e[figure::mSmile] = 0.7f, e[figure::mTeeth] = 0.35f; break;
        case Gesture::BadgeKiss:
        case Gesture::SkyPoint: e[figure::mSmile] = 0.45f; break;
        case Gesture::HandsOnHead:
        case Gesture::KneelHead:
        case Gesture::LookUp: e[figure::mSad] = 0.55f, e[figure::mMouthOpen] = 0.4f, e[figure::mBrowsUp] = 0.5f; break;
        case Gesture::HeadDown:
        case Gesture::Crouch:
        case Gesture::Sit:
        case Gesture::Despair: e[figure::mSad] = 0.8f, e[figure::mBlink] = 0.35f; break;
        case Gesture::HandsOnHips: e[figure::mSad] = 0.3f, e[figure::mBrowsDown] = 0.25f; break;
        case Gesture::Protest:
        case Gesture::Plead:
        case Gesture::WaveOff: e[figure::mBrowsDown] = 0.55f, e[figure::mMouthOpen] = 0.15f + 0.55f * voice; break;
        case Gesture::FaceOff:
        case Gesture::Grab: e[figure::mBrowsDown] = 0.85f, e[figure::mTeeth] = 0.45f, e[figure::mMouthOpen] = 0.12f + 0.5f * voice; break;
        case Gesture::Shove: e[figure::mBrowsDown] = 0.9f, e[figure::mTeeth] = 0.75f, e[figure::mMouthOpen] = 0.15f; break;
        case Gesture::Part: e[figure::mBrowsDown] = 0.5f, e[figure::mMouthOpen] = 0.15f + 0.55f * voice; break;
        case Gesture::HoldBack:
        case Gesture::Calm: e[figure::mBrowsUp] = 0.35f, e[figure::mMouthOpen] = 0.3f * voice; break;
        case Gesture::Winded: e[figure::mMouthOpen] = 0.4f + 0.2f * voice, e[figure::mBrowsDown] = 0.2f; break;
        default: break;
      }
      break;
    default: break;
  }
  // blinking: every three to six seconds, a sixth of a second
  const float every = 3.0f + 3.0f * own, into = std::fmod(time + 17.0f * own, every);
  if (into < 0.17f) e[figure::mBlink] = std::max(e[figure::mBlink], std::sin(PI * into / 0.17f));
  return e;
}

// The things people carry: the assistant's flag, the referee's card and his
// whistle, in the right hand (its frame: from the wrist, the fingers along -y, the thumb
// towards +z), as the model has it.
figure::Geometry propGeometry(int style) {
  gfx::MeshBuilder b;
  const Color c{255, static_cast<unsigned char>(style == 2 ? 255 : 0), 0, 0};  // (green marks the card: a bright one, the light coming through it)
  if (style == 1) {
    // the pole through the fist and out past the thumb; a two coloured cloth
    const Vector3 grip{0.044f, -0.088f, 0.004f}, dir = Vector3Normalize({0.0f, -0.82f, 0.57f});
    const Vector3 a = Vector3Subtract(grip, Vector3Scale(dir, 0.075f)), e = Vector3Add(grip, Vector3Scale(dir, 0.46f));
    b.cylinder(a, e, 0.0105f, 0.0105f, 8, c, true, {0.0f, static_cast<float>(kSlotProp)});
    const Vector3 m = lerp3(a, e, 0.5f), out{-0.34f, 0.0f, 0.0f}, half = Vector3Scale(out, 0.5f);
    const Vector3 off = Vector3Scale(Vector3Normalize(Vector3CrossProduct(Vector3Subtract(e, m), out)), 0.0015f);
    for (int side = 0; side < 2; ++side) {
      const Vector3 o = side == 0 ? off : Vector3Negate(off);
      auto quad = [&](Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3, int slot) {
        p0 = Vector3Add(p0, o), p1 = Vector3Add(p1, o), p2 = Vector3Add(p2, o), p3 = Vector3Add(p3, o);
        if (side == 0) b.quad(p0, p1, p2, p3, c, {0, 0}, {1, 1}, {0.0f, static_cast<float>(slot)});
        else b.quad(p3, p2, p1, p0, c, {0, 0}, {1, 1}, {0.0f, static_cast<float>(slot)});
      };
      quad(m, e, Vector3Add(e, half), Vector3Add(m, half), kSlotSpare);
      quad(Vector3Add(m, half), Vector3Add(e, half), Vector3Add(e, out), Vector3Add(m, out), kSlotPropCloth);
    }
  } else if (style == 2) {
    b.box(kCardCentre, kCardHalf, c, {0.0f, static_cast<float>(kSlotPropCloth)});
  } else if (style == 3) {
    // the round body between the two fingers, the mouthpiece out of it
    const Vector3 across = Vector3Normalize({0.70f, 0.54f, -0.46f}), out = Vector3Normalize(kWhistleOut);
    const Vector2 uv2{0.0f, static_cast<float>(kSlotProp)};
    b.cylinder(Vector3Subtract(kWhistleGrip, Vector3Scale(across, 0.007f)), Vector3Add(kWhistleGrip, Vector3Scale(across, 0.007f)), 0.0095f, 0.0095f, 14, c, true, uv2);
    b.cylinder(kWhistleGrip, Vector3Add(kWhistleGrip, Vector3Scale(out, kWhistleReach)), 0.0065f, 0.0048f, 8, c, true, uv2);
  }
  figure::Geometry g;
  g.pos = b.positions(), g.nrm = b.normals(), g.idx = b.indices();
  const Matrix out = MatrixInvert(intoBones()[figure::kHandR]);
  for (size_t v = 0; v < b.vertexCount(); ++v) {
    const Vector3 p = Vector3Transform({g.pos[v * 3], g.pos[v * 3 + 1], g.pos[v * 3 + 2]}, out);
    const Vector3 n = dirOut(out, {g.nrm[v * 3], g.nrm[v * 3 + 1], g.nrm[v * 3 + 2]});
    g.pos[v * 3] = p.x, g.pos[v * 3 + 1] = p.y, g.pos[v * 3 + 2] = p.z;
    g.nrm[v * 3] = n.x, g.nrm[v * 3 + 1] = n.y, g.nrm[v * 3 + 2] = n.z;
    const Vector2 uv = b.vertexUv(v), uv2 = b.vertexUv2(v);
    g.uv.insert(g.uv.end(), {uv.x, uv.y});
    g.uv2.insert(g.uv2.end(), {uv2.x, uv2.y});
    g.skin.insert(g.skin.end(), {static_cast<float>(figure::kHandR) + 0.998f, 0.0f, 0.0f, 0.0f});
    g.color.insert(g.color.end(), {c.r, c.g, c.b, c.a});
  }
  return g;
}

}  // namespace

// ---------------------------------------------------------------------------
// PlayerModel
// ---------------------------------------------------------------------------
bool PlayerModel::init(const std::string& fontFile) {
  shutdown();
  if (!figure::asset()) return false;
  // (the points that keep a figure out of the grass: gathered now, not at the
  // first fall of a match)
  groundOf(figure::Outfit::Player);
  for (int i = 1; i < kPropStyles; ++i) prop_[static_cast<size_t>(i)] = uploadGeometry(propGeometry(i), false);
  material_ = LoadMaterialDefault();
  Image w = GenImageColor(4, 4, WHITE);
  white_ = LoadTextureFromImage(w);
  UnloadImage(w);
  // Digit atlas for the shirt numbers: ten cells of 128x192, the widest and the
  // tallest digit filling theirs but for a margin.
  constexpr int kCellW = 128, kCellH = 192, kMargin = 10;
  Image atlas = GenImageColor(10 * kCellW, kCellH, {255, 255, 255, 0});
  std::vector<unsigned char> bytes;
  if (readFileBytes(pathFromUtf8(fontFile), bytes) && !bytes.empty()) {
    constexpr int count = 10;
    int cps[count];
    for (int i = 0; i < 10; ++i) cps[i] = '0' + i;
    GlyphInfo* glyphs = LoadFontData(bytes.data(), static_cast<int>(bytes.size()), 256, cps, 10, FONT_DEFAULT);
    int wide = 1, tall = 1;
    for (int i = 0; glyphs && i < count; ++i) wide = std::max(wide, glyphs[i].image.width), tall = std::max(tall, glyphs[i].image.height);
    for (int i = 0; glyphs && i < count; ++i) {
      Image ink = ImageCopy(glyphs[i].image);  // (grey: how much of the texel is ink)
      const int digit = glyphs[i].value - '0';
      if (!ink.data || ink.width < 1 || digit < 0 || digit > 9) {
        UnloadImage(ink);
        continue;
      }
      const int w = std::max(1, ink.width * (kCellW - 2 * kMargin) / wide), h = std::max(1, ink.height * (kCellH - 2 * kMargin) / tall);
      ImageResize(&ink, w, h);
      Color* out = static_cast<Color*>(atlas.data);
      for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) out[((kCellH - h) / 2 + y) * atlas.width + digit * kCellW + (kCellW - w) / 2 + x].a = GetImageColor(ink, x, y).r;
      UnloadImage(ink);
    }
    if (glyphs) UnloadFontData(glyphs, count);
  }
  digits_ = gfx::textureFromImage(atlas, true, false, false);
  UnloadImage(atlas);
  ready_ = true;
  return true;
}

void PlayerModel::shutdown() {
  ready_ = false;
  for (Mesh& m : prop_) gfx::unloadMesh(m);
  // The material only borrows shaders and textures: free the map array only.
  if (material_.maps) MemFree(material_.maps);
  material_ = Material{};
  if (digits_.id) UnloadTexture(digits_);
  if (white_.id) UnloadTexture(white_);
  digits_ = white_ = Texture2D{};
}

void PlayerModel::computePose(const Body& b, const FigureStyle& st, float time, float dt, AnimState& s, Pose& out) {
  // Knocked down since the last picture: the contact came somewhere between
  // the two (this one may be of that very moment: actTime 0). Until then he
  // went on with what he was doing, and the fall takes over from there.
  const bool knocked = b.act == Act::Fall && match::fall::knockedDown(b) && !b.holdingBall;
  if (knocked && s.init && !(s.body.act == Act::Fall && sameFall(b, s.body.fallVel))) {
    const float until = dt - b.actTime;
    if (until > kSameMoment) {
      Body on = goneOn(s.body, until);
      on.pos = fallFrom(b);
      on.facing = b.facing;
      computePose(on, st, time - b.actTime, until, s, out);
      if (b.actTime <= 0.0f) return;
      dt = b.actTime;  // (the rest of the time since the last picture)
    }
  }
  // A kick or a header whose ball is still too far off for the wind-up to
  // have begun: the player runs on until it does.
  Act shown = b.act;
  if ((b.act == Act::Kick || b.act == Act::Header) && swingPhase(b) <= 0.0f) shown = Act::None;
  if (b.act == Act::GkVolley && swingPhase(b) <= 0.0f) shown = Act::GkHold;  // (the ball still in his hands)
  auto swings = [](Act a) { return a == Act::Kick || a == Act::GkVolley || a == Act::Tackle; };
  // (whatever he is doing: he goes on from it into his run)
  feelAccel(b, dt, s);
  feelContact(b, dt, s);
  bool first = !s.init;
  if (first) {
    s.init = true;
    s.idlePhase = gfx::hash01(st.seed) * 10.0f;
    s.lastAct = shown;
  }
  // one gesture after another (both Celebrate or React): a change of pose too
  bool gestureNow = shown == Act::Celebrate || shown == Act::React;
  bool newGesture = gestureNow && shown == s.lastAct && b.actParam != s.lastGesture;
  if (gestureNow) s.lastGesture = b.actParam;
  if (shown != s.lastAct || newGesture) {
    const bool handed = s.strike.struck;  // (a kick or a tackle: the gait has the feet back)
    if (swings(shown))
      strike::begin(s.strike, b, st.heightScale, st.rightFooted, feetNow(b, st.heightScale, first, s), first ? -1.0f : dt);
    else if (!handed)
      s.strike.on = false;
    if (shown == Act::GetUp) {
      // from the side the dive went to (a forward smother gets up from the front)
      s.upSide = s.lastAct == Act::GkDive ? diveSide(b) : 0.0f;
    }
    s.upSlide = shown == Act::GetUp && s.lastAct == Act::Slide;
    if (shown == Act::GkDive) {
      // where the feet are as the dive begins (they push off from there)
      Angles last;
      std::memcpy(static_cast<void*>(&last), s.last.data(), sizeof(Angles));
      for (size_t i = 0; i < 2; ++i) {
        float pitch = 0.0f;
        s.diveFeet[i] = fromFigure(b, st.heightScale, ankleOf(last, i == 0, pitch));
        s.diveKnees[i] = i == 0 ? kneeTurn(last.hipL, last.knL) : kneeTurn(last.hipR, last.knR);
      }
      s.diveFeetSet = true;
    }
    if (shown == Act::Slide) s.slideRun = Vector2Distance(match::slide::restPlace(b), b.pos);
    if (shown == Act::Fall) s.rag.active = false;  // (a new fall: its own physics)
    s.upFromRag = false;
    if (shown == Act::GetUp && s.lastAct == Act::Fall && s.ragShown) {
      // up from where the fall left him: on his back or his front, the body
      // lying where it is, turned the way it is (the get-up starts there)
      s.upFromRag = true;
      s.upOnBack = ragdoll::onBack(s.rag);
      // (a frame on from the last one of the fall: what is left of that frame
      // after the end of it is not lost)
      s.upRagTime = std::clamp(s.ragTime + dt - b.actTime, s.rag.start.getUpAt, s.rag.start.getUpAt + 0.05f);
      const float hs = std::max(0.3f, st.heightScale);
      Matrix inv = MatrixInvert(figureModel(b.pos, b.floorY, b.facing, hs));
      Matrix pelvis = mul(inv, s.ragWorld[kPelvis]), spine = mul(inv, s.ragWorld[kSpine]);
      Vector3 up = dirOut(spine, {0.0f, 1.0f, 0.0f});  // towards the head
      float along = std::hypot(up.x, up.z);
      s.upYaw = along < 0.3f ? 0.0f : s.upOnBack ? std::atan2(-up.x, -up.z) : std::atan2(up.x, up.z);
      Vector3 lying = Vector3Add(kJ[kPelvis], lyingToGetUp(s.upOnBack, st).offset);
      Vector3 at = origin(pelvis);
      s.upShift = {at.x - lying.x, 0.0f, at.z - lying.z};
      std::array<Matrix, kBoneCount> rag;
      for (size_t i = 0; i < rag.size(); ++i) rag[i] = mul(inv, s.ragWorld[i]);
      legsRound(rag, st, s);
      s.upTurnSet = false;
      s.armTurnSet = false;
    }
    // (a kick comes in over the run by itself, and goes out again)
    const bool strikes = swings(shown) || (shown == Act::None && handed);
    const bool byItself = strikes && s.lastWeight < 0.02f && s.fade <= 0.0f;
    s.from = s.last;
    s.fromGait = s.lastGait;
    s.fromOwn = s.own;
    s.fadeGround = s.lastGround;
    if (s.armGesture)
      for (size_t i = 0; i < 2; ++i)
        if (s.ikWeight[i] > 0.0f && s.ikGone[i] <= 0.0f) s.armWas[i] = {s.ikRot[i], s.ikWrist[i], s.ikElbow[i], s.ikWeight[i], 1.0f, s.ikHand[i]};
    // (up from the physics of a fall: the bones go from where it left them
    // (kRagBlend), not from the angles of the pose the fall had before)
    s.fade = s.upFromRag || byItself ? 0.0f : 1.0f;
    // (kicks, tackles and headers start from the feet of the gait; a kick or
    // tackle that handed the feet back leaves them to the gait, and so does
    // a header, whose feet are the gait's all through it)
    bool fromGait = swings(shown) || shown == Act::Header;
    bool toGait = (swings(s.lastAct) && handed) || s.lastAct == Act::Header;
    s.fadeFeet = !(fromGait || toGait);
    s.lastAct = shown;
  }
  // (aimed again as the body slows or turns, or the ball does)
  if (s.strike.on && !s.strike.struck) {
    if (woundUp(b)) strike::hit(s.strike, b, st.heightScale, first ? -1.0f : dt, s.gait);
    else strike::look(s.strike, b, st.heightScale);
  }
  const float hs0 = st.heightScale;
  if (shown == Act::Slide || (shown == Act::GetUp && s.upSlide)) {
    // where the body comes to rest; getting up, the feet stand there (the
    // gait goes on from them)
    s.slideRest = match::slide::restPlace(b);
    if (shown == Act::GetUp) gait::stand(s.gait, b, hs0, gait::stance(s.slideRest, b.facing, hs0));
  }
  Angles loco;
  locomotion(b, st, time, dt, s, loco);
  // Watching the ball while running another way: the head turns to it and
  // the shoulders take a part of a larger turn (Body::lookTurn, + towards a
  // larger facing angle, which is to the right; a turn about the figure's
  // vertical goes to its left). An action that drives the body has its own
  // way to look; one of the arms alone (a whistle, a signal, a gesture on his
  // feet) leaves him looking where he did.
  Angles moves = loco;
  if (b.lookTurn != 0.0f) {
    const float lt = std::clamp(b.lookTurn, -match::kMaxLookTurn, match::kMaxLookTurn);
    // (less of it with the hips turned the other way already)
    const float chest = std::clamp(std::clamp(0.35f * lt, -0.5f, 0.5f), -kTwistMost - s.gait.hips, kTwistMost - s.gait.hips);
    moves.spine.y -= chest;
    moves.head.y -= std::clamp(lt - chest, -1.3f, 1.3f);
  }
  const bool groundGesture = (shown == Act::Celebrate || shown == Act::React) && match::groundGesture(match::gestureOf(b.actParam));
  const bool armsAlone = shown == Act::Whistle || shown == Act::Signal || shown == Act::Card ||
                         ((shown == Act::Celebrate || shown == Act::React) && !groundGesture);
  Angles act = armsAlone ? moves : loco;
  float w = shown == b.act || shown == Act::GkHold ? std::clamp(actionPose(b, st, s, act), 0.0f, 1.0f) : 0.0f;
  s.lastWeight = shown == Act::GkHold ? 0.0f : w;  // (he walks with the ball: nothing but the arms)
  Angles a = blend(moves, act, w);
  // Lying, sliding, diving, getting up: the legs of the pose go by their
  // angles, and between it and another pose they reach ankles on the way
  // from the one to the other (see reachLegs).
  bool ground = (shown == Act::Slide || shown == Act::Fall || shown == Act::GetUp || shown == Act::GkDive || groundGesture) &&
                act.ik < 1.0f;
  LegEnds ends{};
  if (ground) ends = lerpEnds(legEnds(loco), legEnds(act), w);
  bool faded = false, reach = ground;
  // (standing or walking with the ball in the hands the legs are the gait's too)
  const bool legsToo = !(armsAlone || shown == Act::None || shown == Act::GkHold || shown == Act::PlaceBall);
  s.own = {w, legsToo ? w : 0.0f};
  if (s.fade > 0.0f && !first) {
    Angles from;
    std::memcpy(static_cast<void*>(&from), s.from.data(), sizeof(Angles));
    float f = smooth01(s.fade);
    s.own = {Lerp(s.own.arms, s.fromOwn.arms, f), Lerp(s.own.legs, s.fromOwn.legs, f)};
    if (!ground && !s.fadeGround) {
      Angles then;
      std::memcpy(static_cast<void*>(&then), s.fromGait.data(), sizeof(Angles));
      goesOn(from, then, moves, 1.0f - s.fromOwn.arms, 1.0f - s.fromOwn.legs);
    }
    if (ground || s.fadeGround) {
      if (!ground) {
        // from the ground to a pose standing on its feet: from the legs it has
        Angles now = a;
        if (now.ik > 0.0f) mixSolvedLegs(b, hs0, now);
        ends = legEnds(now);
      }
      // (a dive starts from the feet as they stand on the grass)
      if (shown != Act::GkDive || !s.diveFeetSet) ends = lerpEnds(ends, legEnds(from), f);
      reach = true;
    } else if (!s.fadeFeet && a.ik > 0.0f) {
      // the feet go on from where they are: only the body and arms fade
      from.footL = a.footL, from.footR = a.footR;
      from.ik = a.ik;
    }
    a = blend(a, from, f);
    s.fade = std::max(0.0f, s.fade - dt / 0.16f);
    faded = true;
  }
  s.lastGround = ground;
  // Between two poses the legs go to the blended feet from the blended
  // pelvis (blending the angles of two legs with their feet in the same
  // place would move the foot) — the last frame of a fade too.
  bool between = (w > 0.0f && w < 1.0f) || faded;
  // (... and with the pelvis moved by a gesture that leaves the legs to the
  // gait: somebody leaning in stands where he stood)
  if (w > 0.0f && (shown == Act::Celebrate || shown == Act::React) && a.ik > 0.0f)
    between = between || Vector3Distance(a.pelvis, loco.pelvis) + Vector3Distance(a.offset, loco.offset) + Vector3Distance(a.body, loco.body) > 1e-4f;
  const TouchPoints touch = touchPoints(st);
  if (between && reach) reachLegs(a, ends);
  else if (between && a.ik > 0.0f) mixSolvedLegs(b, hs0, a);
  // A kick or a tackle has the legs from its first moment on, until the foot
  // it swung is down on the grass again (whatever he does by then with his
  // feet where the gait has them).
  if (ground || a.ik < 1.0f) s.strike.on = false;
  if (s.strike.on) {
    strikeLegs(b, st, dt, loco, s, a);
  } else if (s.sunk > 1e-3f && a.ik >= 1.0f) {
    // (as low as it had him, he comes up again)
    s.sunk *= 1.0f - approach(kRisesAgain, dt);
    a.offset.y -= s.sunk;
    solveLegs(b, hs0, a);
  } else {
    s.sunk = 0.0f;
  }
  const Lengths& len = st.len;
  const float hs = st.heightScale;
  std::memcpy(s.last.data(), &a, sizeof(Angles));
  std::memcpy(s.lastGait.data(), &moves, sizeof(Angles));
  // (what follows comes after the pose is kept: the next one fades from the
  // pose, and the bend to the ball and the look go on by themselves)
  // The ball in the hands: a low ball bends the body until the hands reach it.
  HandsPlan plan = handsPlan(b, st, s);
  const float onTheMove = smooth01((std::hypot(b.vel.x, b.vel.y) - 0.4f) / 1.4f);
  s.bendWalks = first ? onTheMove : s.bendWalks + (onTheMove - s.bendWalks) * approach(7.0f, dt);
  float bend = 0.0f;
  if (plan.active && !plan.fromDive && !plan.fromChest && !plan.dive) bend = crouchFor(a, plan, len, hs, s.bendWalks) * plan.reach;
  if (!first && bend < s.bend) bend += (s.bend - bend) * (1.0f - approach(14.0f, dt));
  s.bend = bend;
  if (bend > 1e-4f) {
    const bool walks = !ground && s.plan.stepping;
    crouch(a, bend, s.bendWalks, {walks && !s.plan.planted[0] ? &loco.footL : nullptr, walks && !s.plan.planted[1] ? &loco.footR : nullptr});
  }
  if (first || ground || knocked) s.knee = {};
  else steadyKnees(dt, s, a);
  if (s.gazeWeight > 0.0f || s.gazeOn > 0.0f) lookAtPoint(b, hs, dt, first, s, a);

  // The hands and the face, easing from what they did to what he does now.
  const std::array<HandShape, 2> held = handsFor(b, st, w > 0.0f || shown != b.act ? shown : Act::None, plan.active && !plan.dive, plan.oneHand);
  const float ease = first ? 1.0f : approach(13.0f, dt);
  for (size_t i = 0; i < 2; ++i) s.hands[i] = mix(s.hands[i], held[i], ease);
  std::array<HandShape, 2> hands = s.hands;
  {
    const figure::Expression e = faceFor(b, st, shown, time + s.idlePhase);
    const float k = first ? 1.0f : approach(9.0f, dt);
    for (size_t i = 0; i < e.w.size(); ++i) s.face.w[i] += (e.w[i] - s.face.w[i]) * k;
    s.face[figure::mBlink] = e[figure::mBlink];  // (a blink is quick)
    out.face = s.face;
  }

  Skeleton sk;
  // Knocked down by a contact: the bones go by the physics of the fall
  // (render/Ragdoll), from the pose he had when it came. Getting up, the pose
  // takes over from them, still moving as they were (nothing stops dead).
  const bool takesOver = shown == Act::GetUp && s.upFromRag && b.actTime < std::max({kRagBlend, s.legRound[0], s.legRound[1]});
  if (knocked) {
    ragdollSkeleton(b, st, s, !first, loco, sk);
  } else {
    forward(a, len, sk);
    armsRoundHim(sk, len, touch, hands, 1.0f - s.own.arms, 1.0f - s.plan.run, dt, first, s.armRound);
    if (!takesOver) s.rag.active = false;
    if (shown == Act::GetUp && s.upFromRag && w > 0.0f)
      getUpHands(upFrom(s), std::clamp(b.actTime / std::max(0.05f, b.actDur), 0.0f, 1.0f), st, sk, hands);
  }
  const bool fromRag = shown == Act::GetUp && s.upFromRag && b.actTime < kRagBlend;
  if (takesOver) {
    const float g = smooth01(b.actTime / kRagBlend);
    std::array<Matrix, kBoneCount> rag;
    followFall(b, std::max(0.3f, hs), s.upRagTime + b.actTime, s, rag);
    for (Matrix& bone : sk.W) bone.m13 += sk.lift;
    const std::array<Matrix, kBoneCount> up = sk.W;
    if (fromRag) blendSkeleton(rag, sk.W, g, s.upTurnFrom, s.upTurn, s.upTurnSet);
    for (size_t i = 0; i < 2; ++i)
      if (b.actTime < s.legRound[i]) sweepLeg(rag, up, sk.W, upFrom(s), i == 0, smooth01(b.actTime / s.legRound[i]), s.legFrom[i]);
    if (fromRag) handsStraight(rag, up, g, len, sk);
    steadyArms(sk, len, dt, s.armTurn, s.armTurnSet);
    if (fromRag) {
      handsOnGrass(sk, len, touch, 1.0f - g, hands);  // (as they lay in the fall)
      armsOverGrass(sk, len, touch, hands, false, s.elbowRound);
    }
    legsOverGrass(sk, touch);
    sk.lift = 0.0f;
  } else if (shown == Act::GetUp && s.upFromRag) {
    steadyArms(sk, len, dt, s.armTurn, s.armTurnSet);
  }
  s.ragShown = knocked;
  if (knocked) s.ikWeight = {0.0f, 0.0f};
  std::array<Matrix, kBoneCount>& W = sk.W;
  Vector3 lift{0.0f, sk.lift, 0.0f};
  auto handAt = [&](int fore) { return Vector3Add(Vector3Transform(handOffset(fore == kForearmL, len), W[fore]), lift); };
  // just beyond the middle of the hands of the pose, the way the arms reach
  auto handsTip = [&] {
    Vector3 mid = Vector3Scale(Vector3Add(handAt(kForearmL), handAt(kForearmR)), 0.5f);
    Vector3 reachDir = Vector3Normalize(Vector3Subtract(mid, Vector3Add(origin(W[kSpine]), lift)));
    return Vector3Add(mid, Vector3Scale(reachDir, 0.04f));
  };
  if (!b.holdingBall) s.diveBallSet = false;
  if (plan.active && plan.fromDive) {
    // caught in a dive: between the stretched hands (reached from where it
    // was caught), where the match has them while they reach out for it
    Vector3 tip = lerp3(handsTip(), diveReach(b, hs0),
                        diveHandsWeight(b.actTime, std::clamp(b.actParam, 0.0f, 1.0f)));
    // (no further out than both arms go: the shoulder below him is behind the
    // other as the body comes down)
    Vector3 l, r;
    plan.point = tip;
    handTargets(plan, sk, hs, l, r);
    const Vector3 shoulderL = Vector3Add(origin(W[kUpperArmL]), lift), shoulderR = Vector3Add(origin(W[kUpperArmR]), lift);
    const float over = std::max(Vector3Distance(l, shoulderL), Vector3Distance(r, shoulderR)) - 0.995f * armMax(len);
    if (over > 0.0f) tip = Vector3Add(tip, Vector3Scale(Vector3Normalize(Vector3Subtract(lerp3(shoulderL, shoulderR, 0.5f), tip)), over));
    plan.point = lerp3(figurePoint(b.holdFrom), tip, smooth01(b.holdTime / 0.15f));
    s.diveBall = plan.point;
    s.diveBallSet = true;
  } else if (plan.active && plan.fromChest) {
    Vector3 p = Vector3Add(Vector3Transform(Vector3{0.0f, 0.13f, 0.29f}, W[kSpine]), lift);
    if (plan.down > 0.0f) p = lerp3(p, handsTip(), plan.down);
    if (plan.fromDiveBall) p = lerp3(s.diveBall, p, smooth01(plan.t / 0.15f));
    p.y = std::max(p.y, (match::kBallRadius + 0.01f) / hs);  // never into the ground
    plan.point = p;
  }
  // Arms on the ball: each arm solved towards its hand target and blended
  // in or out (a few frames) when the hands take or leave the ball. Without
  // the ball, the hands of a gesture (on the hips, the head...) as well.
  constexpr float kLetsGo = 0.20f;  // s
  if (!knocked) {
    // (Diving, before the hands are out where the match has them, the arms go
    // to how they will be as they get there. The body goes over to that side
    // meanwhile: reaching for the place from where it is each moment, they
    // would be thrown out straight at it, then fold up as the shoulders come
    // to it and straighten again.)
    Skeleton later;
    Body out = b;
    if (plan.dive) out.actTime = diveAims(b.actTime);
    const bool ahead = out.actTime > b.actTime + 1e-4f;
    if (ahead) {
      plan.point = diveReach(out, hs);
      Angles then = loco;
      actionPose(out, st, s, then);
      forward(then, len, later);
    }
    const Skeleton& reaching = ahead ? later : sk;
    Vector3 tl{}, tr{};
    if (plan.active) handTargets(plan, reaching, hs, tl, tr);
    GestureHands gh;
    if (!plan.active && w > 0.0f) gh = gestureHands(b, st, s, sk);
    s.armGesture = gh.on[0] || gh.on[1];
    for (int i = 0; i < 2; ++i) {
      bool left = i == 0;
      bool gesture = !plan.active && gh.on[static_cast<size_t>(i)];
      const float holds = left ? 1.0f - plan.oneHand : 1.0f;
      bool on = (plan.active && holds > 0.0f) || gesture;
      float want = !on ? 0.0f : gesture ? w * gh.weight : plan.reach * holds;
      float& wk = s.ikWeight[static_cast<size_t>(i)];
      AnimState::ArmWas& was = s.armWas[static_cast<size_t>(i)];
      was.left = std::max(0.0f, was.left - dt / 0.18f);
      const float still = smooth01(was.left);
      want = std::max(want, was.weight * still);
      if (on || first) {
        wk = first ? want : (want > wk ? std::min(want, wk + dt / 0.09f) : std::max(want, wk - dt / 0.12f));
        s.ikHeld[static_cast<size_t>(i)] = wk, s.ikGone[static_cast<size_t>(i)] = 0.0f;
      } else {
        // let go: the arm goes from where it was to where the pose has it
        // without a jerk at either end
        float& gone = s.ikGone[static_cast<size_t>(i)];
        gone = std::min(1.0f, gone + dt / kLetsGo);
        wk = s.ikHeld[static_cast<size_t>(i)] * (1.0f - smooth01(gone));
        s.wristOff[static_cast<size_t>(i)].known = false;
      }
      if (wk <= 0.0f) continue;
      int upper = left ? kUpperArmL : kUpperArmR, fore = left ? kForearmL : kForearmR;
      if (on) {
        Vector3 target = gesture ? gh.target[static_cast<size_t>(i)] : Vector3Subtract(left ? tl : tr, lift);
        Vector3 toTarget = dirIn(reaching.W[kSpine], Vector3Subtract(target, origin(reaching.W[upper])));
        Matrix rot;
        float bend;
        const bool dive = plan.dive || plan.fromDive;
        Vector3 pole = gesture ? gh.pole[static_cast<size_t>(i)] : dive ? divePole(diveSide(b), left) : armPole(left, toTarget, plan.oneHand, plan.t);
        if (plan.fromChest && b.act == Act::GetUp && s.upSide != 0.0f) {
          // (up from his side: the elbows bend in front of him as the ball
          // comes in from over his head, clear of the grass below him, and
          // go out to where he holds it standing as he comes up)
          const Vector3 way = Vector3Normalize(toTarget);
          const float lying = std::clamp(-dirOut(W[kSpine], {s.upSide, 0.0f, 0.0f}).y, 0.0f, 1.0f);
          pole = lerp3(Vector3Normalize(pole), Vector3Normalize({-s.upSide * 0.3f, -way.z, way.y}), smooth01(lying));
        }
        const bool placed = gesture && gh.placed[static_cast<size_t>(i)];
        if (placed) {
          // the wrist goes where the part of the hand is then at its target
          // (turned no further than it goes: the arm takes what is left)
          const Matrix& turned = gh.turned[static_cast<size_t>(i)];
          const Vector3 part = gh.part[static_cast<size_t>(i)];
          const Matrix shoulder = mul(W[kSpine], T(boneOffset(upper, kSpine, len))), elbow = T(elbowOffset(left, len));
          struct Reach {
            Matrix rot{};
            float bend = 0.0f;
            Quaternion wrist{};
            Vector3 at{};           // where the wrist is with it ...
            float missed = 1e9f;    // ... and how far the part of the hand from its target
          };
          auto from = [&](Vector3 wristAt) {
            Reach best;
            // (with the wrist at its limit the hand goes with the forearm, and
            // that, near full stretch, turns far for a little way: a whole
            // step goes to and fro. Each is as long as the last one says.)
            Vector3 lastMiss{};
            float step = 1.0f;
            for (int it = 0; it < 8; ++it) {
              Reach r;
              solveArm(sk, left, len, wristAt, pole, r.rot, r.bend, 0.0f);
              const Matrix f = mul(mul(mul(shoulder, r.rot), elbow), MatrixRotateX(-r.bend));
              Matrix level = f;
              level.m12 = level.m13 = level.m14 = 0.0f;
              r.wrist = withinWrist(QuaternionFromMatrix(mul(MatrixTranspose(level), turned)));
              r.at = Vector3Transform(wristOffset(left, len), f);
              const Vector3 miss = Vector3Subtract(target, Vector3Add(r.at, dirOut(f, Vector3RotateByQuaternion(part, r.wrist))));
              r.missed = Vector3Length(miss);
              if (r.missed < best.missed) best = r;
              if (r.missed < 0.0005f) break;
              const Vector3 less = Vector3Subtract(miss, lastMiss);
              if (it > 0) step = std::clamp(-step * Vector3DotProduct(lastMiss, less) / std::max(1e-9f, Vector3DotProduct(less, less)), 0.1f, 2.0f);
              lastMiss = miss;
              wristAt = Vector3Add(r.at, Vector3Scale(miss, step));
            }
            return best;
          };
          // From where it was in the last picture; if that does not do (or
          // there is none), from where it would be with the hand turned all
          // the way, if that gets much closer. (Out of its reach, or with the
          // wrist at its limit, a bent arm and a straight one do about as well
          // as each other: going to and fro between them it shot out and back.)
          AnimState::WristOff& off = s.wristOff[static_cast<size_t>(i)];
          Reach r;
          if (off.known) r = from(Vector3Add(target, dirOut(W[kSpine], off.at)));
          if (r.missed > 0.003f)
            if (const Reach again = from(Vector3Subtract(target, dirOut(turned, part))); !off.known || again.missed < 0.6f * r.missed - 0.002f) r = again;
          off = {dirIn(W[kSpine], Vector3Subtract(r.at, target)), true};
          rot = r.rot;
          bend = r.bend;
          s.ikWrist[static_cast<size_t>(i)] = r.wrist;
        } else {
          solveArm(reaching, left, len, target, pole, rot, bend);
          s.wristOff[static_cast<size_t>(i)].known = false;
        }
        s.ikHand[static_cast<size_t>(i)] = placed;
        s.ikRot[static_cast<size_t>(i)] = QuaternionFromMatrix(rot);
        s.ikElbow[static_cast<size_t>(i)] = bend;
        if (still > 0.0f) {
          Quaternion& q = s.ikWrist[static_cast<size_t>(i)];
          const Quaternion shape = hands[static_cast<size_t>(i)].wrist;
          if (placed || was.placed) q = QuaternionSlerp(placed ? q : shape, was.placed ? was.wrist : shape, still);
          s.ikHand[static_cast<size_t>(i)] = placed || was.placed;
          s.ikRot[static_cast<size_t>(i)] = QuaternionSlerp(s.ikRot[static_cast<size_t>(i)], was.rot, still);
          s.ikElbow[static_cast<size_t>(i)] += (was.elbow - s.ikElbow[static_cast<size_t>(i)]) * still;
        }
      }
      if (s.ikHand[static_cast<size_t>(i)]) {
        Quaternion& wrist = hands[static_cast<size_t>(i)].wrist;
        wrist = QuaternionSlerp(wrist, s.ikWrist[static_cast<size_t>(i)], wk);
      }
      // (from the arm of the pose as it is by now: armsRoundHim)
      const Quaternion posed = QuaternionFromMatrix(mul(MatrixTranspose(W[kSpine]), W[upper])), there = s.ikRot[static_cast<size_t>(i)];
      const Quaternion q = plan.dive || plan.fromDive ? swingArm(posed, there, wk) : QuaternionSlerp(posed, there, wk);
      float el = (left ? a.elL : a.elR) + (s.ikElbow[static_cast<size_t>(i)] - (left ? a.elL : a.elR)) * wk;
      W[upper] = mul(mul(W[kSpine], T(boneOffset(upper, kSpine, len))), QuaternionToMatrix(q));
      W[fore] = mul(mul(W[upper], T(elbowOffset(left, len))), MatrixRotateX(-el));
    }
  }

  for (Matrix& m : W) m.m13 += sk.lift;
  sk.lift = 0.0f;
  // Nothing of the body goes into the ground: when a figure is not standing
  // on its feet (diving, sliding, falling, lying, getting up, and on the way
  // into those) an arm that would go into it is raised out of it, and the
  // whole figure is lifted onto it where the rest would go in.
  const bool low = a.clamp < 1.0f || knocked || fromRag;
  if (low && !fromRag) {
    if (!plan.active) handsOnGrass(sk, len, touch, knocked ? 1.0f : 1.0f - a.clamp, hands);
    armsOverGrass(sk, len, touch, hands, plan.active, s.elbowRound);
  }
  bodyMesh(W, len, hands, out.mesh);
  out.groundLift = 0.0f;
  if (low) {
    const float up = std::max(0.0f, -lowestInGrass(touch, out.mesh) - kSoleSink);
    if (up > 0.0f) {
      for (Matrix& m : W) m.m13 += up;
      for (Matrix& m : out.mesh) m.m13 += up;
      plan.point.y += up;
    }
    out.groundLift = up;
  }
  if (dt > 1e-5f) {
    s.drawn[1] = s.drawn[0];
    s.drawn[0].dt = first ? 0.0f : dt;
  }
  s.drawn[0].bones = W;
  s.drawn[0].pos = b.pos;
  s.drawn[0].facing = b.facing;
  for (size_t i = 0; i < 2; ++i) {
    const Angles::Foot& f = i == 0 ? a.footL : a.footR;
    const Vector3 ahead = dirOut(W[static_cast<size_t>(i == 0 ? kFootL : kFootR)], {0.0f, 0.0f, 1.0f});
    s.drawn[0].yaw[i] = a.ik > 0.0f ? f.yaw : b.facing - std::atan2(ahead.x, ahead.z);
    s.drawn[0].pitch[i] = a.ik > 0.0f ? f.pitch : std::asin(std::clamp(-ahead.y, -1.0f, 1.0f));
    s.drawn[0].turn[i] = i == 0 ? a.hipL.y : a.hipR.y;
  }
  s.body = b;
  for (int i = 0; i < kBoneCount; ++i)
    out.skin[static_cast<size_t>(i)] = mul(mul(W[static_cast<size_t>(i)], boneScale(i, len)), T(Vector3Negate(kJ[i])));
  float yaw = PI * 0.5f - b.facing;
  out.model = mul(mul(MatrixTranslate(b.pos.x, b.floorY, b.pos.y), MatrixRotateY(yaw)), MatrixScale(hs, hs, hs));
  auto world = [&](Vector3 bindPoint, int bone) {
    return Vector3Transform(Vector3Transform(bindPoint, out.skin[static_cast<size_t>(bone)]), out.model);
  };
  out.handR = Vector3Transform(Vector3Transform(handOffset(false, len), W[kForearmR]), out.model);
  out.handL = Vector3Transform(Vector3Transform(handOffset(true, len), W[kForearmL]), out.model);
  out.holdsBall = plan.ball;
  if (plan.ball) out.ball = Vector3Transform(plan.point, out.model);
  out.head = world({0.0f, 1.66f, 0.0f}, kHead);
  out.chest = world({0.0f, 1.27f, len.chest}, kSpine);
  out.chestFwd = Vector3Normalize(Vector3Subtract(world({0.0f, 1.27f, 1.0f}, kSpine), world({0.0f, 1.27f, 0.0f}, kSpine)));
  out.propStyle = 0;
  if (st.role == FigureRole::Assistant) out.propStyle = 1;
  if (b.act == Act::Card && st.role == FigureRole::Referee) {
    out.propStyle = 2;
    out.propColor = b.actParam >= 1.5f ? Vector3{0.88f, 0.12f, 0.12f} : Vector3{0.98f, 0.86f, 0.1f};
    const Matrix hand = mul(out.model, mul(mul(W[kForearmR], T(wristOffset(false, len))), QuaternionToMatrix(hands[1].wrist)));
    out.card = Vector3Transform(kCardCentre, hand);
    out.cardFace = Vector3Normalize(dirOut(hand, {0.0f, 0.0f, 1.0f}));
  }
  if (b.act == Act::Whistle && st.role != FigureRole::Assistant) {
    out.propStyle = 3;
    const Matrix hand = mul(out.model, mul(mul(W[kForearmR], T(wristOffset(false, len))), QuaternionToMatrix(hands[1].wrist)));
    out.whistle = Vector3Transform(Vector3Add(kWhistleGrip, Vector3Scale(Vector3Normalize(kWhistleOut), kWhistleReach)), hand);
  }
}

void PlayerModel::uploadPose(const ShaderLib& lib, const Pose& pose) {
  const Shader& sh = lib.player;
  Vector4 rows[figure::kMeshBones * 3];
  for (int i = 0; i < figure::kMeshBones; ++i) writeRows(&rows[i * 3], pose.mesh[static_cast<size_t>(i)]);
  if (lib.playerU.bones >= 0) SetShaderValueV(sh, lib.playerU.bones, rows, SHADER_UNIFORM_VEC4, figure::kMeshBones * 3);
}

namespace {
// The closest mesh shows the face of the pose.
void moveFace(FigureMesh& body, const figure::Expression& e) {
  const Mesh& m = body.level[kLodFull];
  if (m.vertexCount == 0 || !m.vboId) return;
  float most = 0.0f;
  for (size_t i = 0; i < e.w.size(); ++i) most = std::max(most, std::fabs(e.w[i] - body.shown.w[i]));
  if (most < 0.02f) return;
  body.shown = e;
  static std::vector<float> pos, nrm;
  figure::applyExpression(body.mold, e, pos, nrm);
  UpdateMeshBuffer(m, RL_DEFAULT_SHADER_ATTRIB_LOCATION_POSITION, pos.data(), static_cast<int>(pos.size() * sizeof(float)), 0);
  UpdateMeshBuffer(m, RL_DEFAULT_SHADER_ATTRIB_LOCATION_NORMAL, nrm.data(), static_cast<int>(nrm.size() * sizeof(float)), 0);
}

const Mesh* levelOf(const FigureStyle& st, int lod) {
  if (!st.mesh) return nullptr;
  // (a figure dressed for a portrait has only the closest)
  const Mesh& m = st.mesh->level[static_cast<size_t>(std::clamp(lod, 0, kFigureLods - 1))];
  const Mesh& used = m.vertexCount > 0 ? m : st.mesh->level[kLodFull];
  return used.vertexCount > 0 ? &used : nullptr;
}

// The buffer with the folds of a level, tied to the attributes of the shader
// that is to draw it (once; the mesh keeps it).
void tieFold(const ShaderLib& lib, FigureMesh& body, const Mesh& m) {
  constexpr int kShort = 0x1402;  // GL_SHORT
  const size_t l = static_cast<size_t>(&m - body.level.data());
  const int a = lib.playerU.foldA, b = lib.playerU.foldB;
  if (!body.fold[l] || a < 0 || b < 0 || (body.tiedA[l] == a && body.tiedB[l] == b)) return;
  if (!rlEnableVertexArray(m.vaoId)) return;
  for (const int old : {body.tiedA[l], body.tiedB[l]})
    if (old >= 0) rlDisableVertexAttribute(static_cast<unsigned>(old));
  rlEnableVertexBuffer(body.fold[l]);
  rlSetVertexAttribute(static_cast<unsigned>(a), 4, kShort, false, 8 * sizeof(int16_t), 0);
  rlEnableVertexAttribute(static_cast<unsigned>(a));
  rlSetVertexAttribute(static_cast<unsigned>(b), 4, kShort, false, 8 * sizeof(int16_t), 4 * sizeof(int16_t));
  rlEnableVertexAttribute(static_cast<unsigned>(b));
  rlDisableVertexBuffer();
  rlDisableVertexArray();
  body.tiedA[l] = a, body.tiedB[l] = b;
}
}  // namespace

void PlayerModel::draw(const ShaderLib& lib, const FigureStyle& st, const Pose& pose, Vector4 tint, int lod) {
  if (!ready()) return;
  const Shader& sh = lib.player;
  if (!st.mesh) return;
  if (lod == kLodFull) moveFace(*st.mesh, pose.face);
  if (const Mesh* m = levelOf(st, lod)) tieFold(lib, *st.mesh, *m);
  uploadPose(lib, pose);
  std::array<Vector4, kSlotCount> slots = st.slots;
  if (pose.propStyle == 2) slots[kSlotPropCloth] = {pose.propColor.x, pose.propColor.y, pose.propColor.z, 1};
  if (lib.playerU.slotColors >= 0) SetShaderValueV(sh, lib.playerU.slotColors, slots.data(), SHADER_UNIFORM_VEC4, kSlotCount);
  gfx::setFloat(sh, lib.playerU.pattern, st.pattern);
  gfx::setVec3(sh, lib.playerU.shirt2, st.shirt2);
  gfx::setVec3(sh, lib.playerU.shirt3, st.shirt3);
  gfx::setVec4(sh, lib.playerU.number, st.number);
  gfx::setVec3(sh, lib.playerU.numberColor, st.numberColor);
  gfx::setFloat(sh, lib.playerU.kitTex, st.kitTexture.id ? 1.0f : 0.0f);
  gfx::setFloat(sh, lib.playerU.headTex, st.headTexture.id ? 1.0f : 0.0f);
  gfx::setVec3(sh, lib.playerU.sleeve, {slots[kSlotSleeve].x, slots[kSlotSleeve].y, slots[kSlotSleeve].z});
  gfx::setFloat(sh, lib.playerU.shadowPass, 0.0f);
  gfx::setVec4(sh, lib.playerU.tint, tint);
  material_.shader = sh;
  material_.maps[MATERIAL_MAP_DIFFUSE].texture = st.kitTexture.id ? st.kitTexture : white_;
  material_.maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
  material_.maps[MATERIAL_MAP_SPECULAR].texture = digits_;
  material_.maps[MATERIAL_MAP_NORMAL].texture = st.headTexture.id ? st.headTexture : white_;
  // (both sides: one can look into a sleeve and under the lower edge of a shirt)
  rlDisableBackfaceCulling();
  drawParts(st, pose, pose.model, lod);
  rlEnableBackfaceCulling();
}

void PlayerModel::drawParts(const FigureStyle& st, const Pose& pose, const Matrix& xf, int lod) {
  if (const Mesh* m = levelOf(st, lod)) DrawMesh(*m, material_, xf);
  const Mesh& prop = prop_[static_cast<size_t>(std::clamp(pose.propStyle, 0, kPropStyles - 1))];
  if (prop.vertexCount > 0) DrawMesh(prop, material_, xf);
}

size_t PlayerModel::triangles(const FigureStyle& st, const Pose& pose, int lod) const {
  const Mesh* m = levelOf(st, lod);
  const Mesh& prop = prop_[static_cast<size_t>(std::clamp(pose.propStyle, 0, kPropStyles - 1))];
  return static_cast<size_t>(m ? m->triangleCount : 0) + static_cast<size_t>(prop.triangleCount);
}

void PlayerModel::drawShadow(const ShaderLib& lib, const FigureStyle& st, const Pose& pose, const Matrix& shadowMatrix) {
  if (!ready()) return;
  const Shader& sh = lib.player;
  uploadPose(lib, pose);
  gfx::setFloat(sh, lib.playerU.shadowPass, 1.0f);
  material_.shader = sh;
  material_.maps[MATERIAL_MAP_DIFFUSE].texture = white_;
  material_.maps[MATERIAL_MAP_SPECULAR].texture = white_;
  material_.maps[MATERIAL_MAP_NORMAL].texture = white_;
  drawParts(st, pose, MatrixMultiply(pose.model, shadowMatrix), kLodLight);
  gfx::setFloat(sh, lib.playerU.shadowPass, 0.0f);
}

}  // namespace rsf::render
