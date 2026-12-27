#include "render/Ragdoll.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

#include "match/MatchPlayer.hpp"
#include "render/PlayerModel.hpp"

namespace rsf::render::ragdoll {

static_assert(kParts == kBoneCount, "one rigid part per bone of the figure");

namespace {

constexpr float kGravity = 9.81f;  // m/s^2
constexpr float kHitTime = 0.08f;  // s: how long the contact pushes
constexpr float kHitSpread = 0.30f;  // figure units: how far up and down the body a contact reaches
constexpr float kAirDrag = 0.05f;    // 1/s
constexpr float kSlideSpeed = 0.15f;  // m/s: a part touching the grass slower than this lies on it
constexpr float kLieTurn = 6.0f;      // 1/s: how fast what lies on the grass stops turning there
constexpr float kRollArm = 0.015f;    // m: half the breadth of the flesh pressed flat under what lies on the grass
constexpr float kCalm = 0.03f;        // m in a tenth of a second: a body lying there, hardly moving any more
constexpr float kHoldStill = 60.0f;   // 1/s: how hard he then holds himself still
constexpr float kLimbMu = 0.6f;       // one limb on another (cloth and skin): friction
constexpr float kSweptTime = 0.30f;   // s: how long feet taken from the grass find no hold on it
constexpr float kGiveWay = 0.45f;     // s: a body still up that long after the contact: the legs give way
constexpr float kGiveWayIn = 0.20f;   // s they take to
constexpr float kApart = 0.5f;        // m/s: how fast he and a person against him come apart, and one limb of his and another
constexpr float kUnbend = 3.0f;       // rad/s: how fast a joint past its range as he went down comes back to it
constexpr float kJointBrake = 400.0f;  // rad/s2: how hard what crosses a joint slows it down before the end of its range
constexpr float kNearPast = 0.25f;    // s: how long before now the people around him are followed back
constexpr int kPasses = 80;           // of the constraints in a step, at most (two or three do for nearly all of them)
constexpr float kLooseJoint = 0.02f;  // rad past its range a joint may be left at after a step
constexpr float kLooseGap = 0.001f;   // figure units two parts may be left apart at the joint between them
constexpr float kReact = 0.12f;       // s: the contact comes as a surprise, the muscles brace only after a moment
constexpr float kSlack = 0.15f;       // how much of them holds the limbs until then
constexpr float kActiveAfterLanding = 0.12f;  // s the muscles still brace once he is down
constexpr float kLetGo = 0.35f;               // s they take to let go then
// rad: arranging himself to get up he rolls over and draws his limbs in with
// no more than the strength it takes to be this far from it (a leg thrown
// round with all of it goes at 10 m/s)
constexpr float kRollsBy = 0.45f;
constexpr float kUnhurried = 4.0f, kUnhurriedIn = 0.03f;  // rad/s: ... and turns no joint faster than this (s: down to it in so long)
// Steering the centre of mass along the way the match takes him (1/s^2,
// 1/s, and at most m/s^2: a third of the pull of gravity, which the grass
// can hold once he lies still).
constexpr float kSteerK = 9.0f;
constexpr float kSteerD = 6.0f;
constexpr float kSteerMax = 3.0f;
// Further than kLeash from where the match has him (m) — somebody running on
// over him held him back —, the body is carried after it, the faster the
// further (1/s), up to kLeashSpeed (m/s) on top of its own movement: the
// figure is never far from its player.
constexpr float kLeash = 0.45f;
constexpr float kLeashPull = 14.0f;
constexpr float kLeashSpeed = 5.0f;

// ---------------------------------------------------------------------------
// Vectors and quaternions: right-handed, the Hamilton product, a quaternion q
// turning v into q v q* (as raymath's rotation matrices turn it).
// ---------------------------------------------------------------------------
Vector3 add(Vector3 a, Vector3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vector3 sub(Vector3 a, Vector3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vector3 scl(Vector3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float dot(Vector3 a, Vector3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vector3 cross(Vector3 a, Vector3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float len(Vector3 a) { return std::sqrt(dot(a, a)); }
Vector3 mulc(Vector3 a, Vector3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
Vector3 lerp(Vector3 a, Vector3 b, float t) { return add(a, scl(sub(b, a), t)); }

Quaternion qmul(Quaternion a, Quaternion b) {
  return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
          a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
Quaternion conj(Quaternion q) { return {-q.x, -q.y, -q.z, q.w}; }
Quaternion qnorm(Quaternion q) {
  float l = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
  if (!(l > 1e-12f)) return {0.0f, 0.0f, 0.0f, 1.0f};
  return {q.x / l, q.y / l, q.z / l, q.w / l};
}
Vector3 rot(Quaternion q, Vector3 v) {
  Vector3 u{q.x, q.y, q.z};
  Vector3 t = scl(cross(u, v), 2.0f);
  return add(add(v, scl(t, q.w)), cross(u, t));
}
// q turned further by the small rotation `d` (a rotation vector, world)
Quaternion turned(Quaternion q, Vector3 d) {
  Quaternion dq = qmul(Quaternion{d.x, d.y, d.z, 0.0f}, q);
  return qnorm(Quaternion{q.x + 0.5f * dq.x, q.y + 0.5f * dq.y, q.z + 0.5f * dq.z, q.w + 0.5f * dq.w});
}
// rotation vector of q (the shorter way round)
Vector3 logq(Quaternion q) {
  if (q.w < 0.0f) q = {-q.x, -q.y, -q.z, -q.w};
  Vector3 v{q.x, q.y, q.z};
  float s = len(v);
  if (s < 1e-7f) return scl(v, 2.0f);
  return scl(v, 2.0f * std::atan2(s, q.w) / s);
}
Quaternion expq(Vector3 r) {
  float a = len(r);
  if (a < 1e-7f) return qnorm({0.5f * r.x, 0.5f * r.y, 0.5f * r.z, 1.0f});
  float s = std::sin(0.5f * a) / a;
  return {r.x * s, r.y * s, r.z * s, std::cos(0.5f * a)};
}
Quaternion qx(float a) { return {std::sin(0.5f * a), 0.0f, 0.0f, std::cos(0.5f * a)}; }
Quaternion qz(float a) { return {0.0f, 0.0f, std::sin(0.5f * a), std::cos(0.5f * a)}; }

// The rotation of a rigid matrix (its columns are the images of the axes,
// Vector3Transform) and back.
Quaternion fromMatrix(const Matrix& m) {
  const float r00 = m.m0, r10 = m.m1, r20 = m.m2, r01 = m.m4, r11 = m.m5, r21 = m.m6, r02 = m.m8, r12 = m.m9, r22 = m.m10;
  float tr = r00 + r11 + r22;
  Quaternion q;
  if (tr > 0.0f) {
    float s = std::sqrt(tr + 1.0f) * 2.0f;
    q = {(r21 - r12) / s, (r02 - r20) / s, (r10 - r01) / s, 0.25f * s};
  } else if (r00 > r11 && r00 > r22) {
    float s = std::sqrt(1.0f + r00 - r11 - r22) * 2.0f;
    q = {0.25f * s, (r01 + r10) / s, (r02 + r20) / s, (r21 - r12) / s};
  } else if (r11 > r22) {
    float s = std::sqrt(1.0f + r11 - r00 - r22) * 2.0f;
    q = {(r01 + r10) / s, 0.25f * s, (r12 + r21) / s, (r02 - r20) / s};
  } else {
    float s = std::sqrt(1.0f + r22 - r00 - r11) * 2.0f;
    q = {(r02 + r20) / s, (r12 + r21) / s, 0.25f * s, (r10 - r01) / s};
  }
  return qnorm(q);
}
Matrix toMatrix(Quaternion q, Vector3 o) {
  Vector3 ex = rot(q, {1, 0, 0}), ey = rot(q, {0, 1, 0}), ez = rot(q, {0, 0, 1});
  Matrix m = MatrixIdentity();
  m.m0 = ex.x, m.m1 = ex.y, m.m2 = ex.z;
  m.m4 = ey.x, m.m5 = ey.y, m.m6 = ey.z;
  m.m8 = ez.x, m.m9 = ez.y, m.m10 = ez.z;
  m.m12 = o.x, m.m13 = o.y, m.m14 = o.z;
  return m;
}

// ---------------------------------------------------------------------------
// Rigid parts: corrections of position (an impulse of position at a point)
// and of orientation, weighed by mass and inertia.
// ---------------------------------------------------------------------------
Vector3 invInertia(const Part& p, const PartDef& d, Vector3 v) { return rot(p.q, mulc(d.invI, rot(conj(p.q), v))); }
// how much the point `r` (from the centre of mass) gives along `n`
float weightAt(const Part& p, const PartDef& d, Vector3 r, Vector3 n) {
  Vector3 rn = cross(r, n);
  return d.invMass + dot(rn, invInertia(p, d, rn));
}
float weightTurn(const Part& p, const PartDef& d, Vector3 n) { return dot(n, invInertia(p, d, n)); }
void moveAt(Part& p, const PartDef& d, Vector3 r, Vector3 impulse) {
  p.x = add(p.x, scl(impulse, d.invMass));
  p.q = turned(p.q, invInertia(p, d, cross(r, impulse)));
}
void turn(Part& p, const PartDef& d, Vector3 angular) { p.q = turned(p.q, invInertia(p, d, angular)); }
// impulse of velocity at a point
void pushAt(Part& p, const PartDef& d, Vector3 r, Vector3 impulse) {
  p.v = add(p.v, scl(impulse, d.invMass));
  p.w = add(p.w, invInertia(p, d, cross(r, impulse)));
}
// turns `b` relative to `a` by the rotation vector `phi` (world), shared out
// by their inertia; `compliance` (alpha / h^2) leaves a part of it, a spring
void turnApart(Part& a, const PartDef& da, Part& b, const PartDef& db, Vector3 phi, float compliance) {
  float th = len(phi);
  if (th < 1e-8f) return;
  Vector3 n = scl(phi, 1.0f / th);
  float w = weightTurn(a, da, n) + weightTurn(b, db, n);
  if (w + compliance < 1e-12f) return;
  Vector3 l = scl(n, th / (w + compliance));
  turn(b, db, l);
  turn(a, da, scl(l, -1.0f));
}
Vector3 sphereCentre(const Part& p, const PartDef& d, const Sphere& s) { return add(p.x, rot(p.q, sub(s.c, d.com))); }

// ---------------------------------------------------------------------------
// The body: the parts of the procedural footballer (bind space, figure units:
// 1.80 tall facing +Z), their share of the mass (adult proportions), the box
// their inertia is taken from, the range of each joint (its rotation from the
// rest pose in the parent's frame, as a rotation vector: x the bending of the
// forward kinematics of PlayerModel, y the twist, z the sideways swing) and
// how strong its muscles are. What meets the grass and the others are spheres
// (Flesh).
// ---------------------------------------------------------------------------
struct Spec {
  int bone, parent;
  float mass;
  Vector3 com, half;
  Vector3 lo, hi;
  float stiffness;
  bool boot;
};

int mirrorBone(int b) {
  switch (b) {
    case kUpperArmL: return kUpperArmR;
    case kForearmL: return kForearmR;
    case kThighL: return kThighR;
    case kShinL: return kShinR;
    case kFootL: return kFootR;
    default: return b;
  }
}

void addPart(State& s, Spec sp, bool mirror) {
  if (mirror) {
    sp.bone = mirrorBone(sp.bone);
    sp.parent = mirrorBone(sp.parent);
    sp.com.x = -sp.com.x;
    Vector3 lo = sp.lo, hi = sp.hi;
    sp.lo = {lo.x, -hi.y, -hi.z};
    sp.hi = {hi.x, -lo.y, -lo.z};
  }
  PartDef& d = s.def[static_cast<size_t>(sp.bone)];
  const Vector3 j = restJoint(sp.bone);
  d.parent = sp.parent;
  // (his own lengths: boneOffset, boneScale of PlayerModel.cpp)
  auto along = [&s](int bone) {
    return bone == kSpine ? s.start.trunk : bone >= kUpperArmL && bone <= kForearmR ? s.start.arms : 1.0f;
  };
  static_assert(kUpperArmL < kForearmL && kForearmL < kUpperArmR && kUpperArmR < kForearmR && kForearmR - kUpperArmL == 3);
  const float tall = along(sp.bone), size = sp.bone == kHead ? s.start.head : 1.0f;
  const float wide = sp.bone == kSpine ? 1.0f + 0.6f * (s.start.shoulders - 1.0f) : 1.0f;
  if (sp.parent >= 0) {
    d.joint = sub(j, restJoint(sp.parent));
    if (sp.bone == kUpperArmL || sp.bone == kUpperArmR) d.joint.x *= s.start.shoulders;
    d.joint.y *= along(sp.parent);
  }
  d.rest = sp.parent < 0 ? j : add(s.def[static_cast<size_t>(sp.parent)].rest, d.joint);
  d.com = sub(sp.com, j);
  d.com.y *= tall;
  float m = std::max(0.05f, sp.mass * s.totalMass);
  d.invMass = 1.0f / m;
  Vector3 h = sp.half;
  d.invI = {3.0f / (m * (h.y * h.y + h.z * h.z)), 3.0f / (m * (h.x * h.x + h.z * h.z)), 3.0f / (m * (h.x * h.x + h.y * h.y))};
  d.sphereCount = 0;
  for (Sphere sph : s.start.flesh[static_cast<size_t>(sp.bone)]) {
    if (sph.r <= 0.0f) continue;
    sph.c = scl(sub(sph.c, j), size);
    sph.c.y *= tall;
    sph.c.x *= wide;
    sph.r *= size;
    d.spheres[static_cast<size_t>(d.sphereCount++)] = sph;
  }
  d.lo = sp.lo;
  d.hi = sp.hi;
  d.stiffness = sp.stiffness;
  d.muStatic = sp.boot ? 1.0f : 0.65f;
  d.muDynamic = sp.boot ? 0.75f : 0.5f;
}

void buildBody(State& s) {
  s.totalMass = std::clamp(s.start.mass, 45.0f, 130.0f);
  addPart(s, {kPelvis, -1, 0.142f, {0.0f, 0.93f, -0.01f}, {0.16f, 0.10f, 0.11f}, {}, {}, 0.0f, false}, false);
  addPart(s, {kSpine, kPelvis, 0.355f, {0.0f, 1.25f, 0.0f}, {0.17f, 0.23f, 0.115f}, {-0.45f, -0.55f, -0.45f}, {1.0f, 0.55f, 0.45f}, 260.0f, false},
          false);
  addPart(s, {kHead, kSpine, 0.081f, {0.0f, 1.62f, 0.01f}, {0.09f, 0.12f, 0.10f}, {-0.75f, -1.1f, -0.5f}, {0.75f, 1.1f, 0.5f}, 60.0f, false}, false);
  // an arm and a leg, and the same on the other side
  for (bool m : {false, true}) {
    addPart(s, {kUpperArmL, kSpine, 0.028f, {0.198f, 1.29f, 0.0f}, {0.045f, 0.14f, 0.045f}, {-2.6f, -1.3f, -0.45f}, {0.9f, 1.3f, 2.3f}, 45.0f, false},
            m);
    addPart(s, {kForearmL, kUpperArmL, 0.022f, {0.21f, 0.99f, 0.01f}, {0.04f, 0.17f, 0.04f}, {-2.6f, -0.6f, -0.12f}, {0.0f, 0.6f, 0.12f}, 25.0f,
                false},
            m);
    addPart(s, {kThighL, kPelvis, 0.100f, {0.098f, 0.73f, 0.0f}, {0.075f, 0.21f, 0.075f}, {-2.0f, -0.6f, -0.35f}, {0.45f, 0.6f, 1.0f}, 220.0f, false}, m);
    addPart(s, {kShinL, kThighL, 0.0465f, {0.10f, 0.32f, -0.01f}, {0.05f, 0.21f, 0.05f}, {0.0f, -0.35f, -0.1f}, {2.5f, 0.35f, 0.1f}, 170.0f, false}, m);
    addPart(s, {kFootL, kShinL, 0.0145f, {0.10f, 0.05f, 0.06f}, {0.045f, 0.04f, 0.13f}, {-0.75f, -0.3f, -0.4f}, {0.95f, 0.3f, 0.4f}, 50.0f, true}, m);
  }
}

// ---------------------------------------------------------------------------
// The bracing of the muscles: angles of the joints (the forward kinematics of
// PlayerModel: the spine and the head bend forward with +x; the arms and the
// thighs go forward with their flexion and out with their abduction; the
// elbows and the knees bend), for each way of going down.
// ---------------------------------------------------------------------------
struct Brace {
  float spineX = 0, spineZ = 0, headX = 0;
  float shFlex[2]{}, shAbd[2]{}, el[2]{}, hipFlex[2]{}, hipAbd[2]{}, kn[2]{}, an[2]{};  // [0] left, [1] right
};

Brace mix(const Brace& a, const Brace& b, float t) {
  Brace r;
  auto l = [t](float x, float y) { return x + (y - x) * t; };
  r.spineX = l(a.spineX, b.spineX), r.spineZ = l(a.spineZ, b.spineZ), r.headX = l(a.headX, b.headX);
  for (int i = 0; i < 2; ++i) {
    r.shFlex[i] = l(a.shFlex[i], b.shFlex[i]), r.shAbd[i] = l(a.shAbd[i], b.shAbd[i]), r.el[i] = l(a.el[i], b.el[i]);
    r.hipFlex[i] = l(a.hipFlex[i], b.hipFlex[i]), r.hipAbd[i] = l(a.hipAbd[i], b.hipAbd[i]);
    r.kn[i] = l(a.kn[i], b.kn[i]), r.an[i] = l(a.an[i], b.an[i]);
  }
  return r;
}
Brace both(float spineX, float headX, float shFlex, float shAbd, float el, float hipFlex, float hipAbd, float kn, float an) {
  Brace r;
  r.spineX = spineX, r.headX = headX;
  for (int i = 0; i < 2; ++i) {
    r.shFlex[i] = shFlex, r.shAbd[i] = shAbd, r.el[i] = el;
    r.hipFlex[i] = hipFlex, r.hipAbd[i] = hipAbd, r.kn[i] = kn, r.an[i] = an;
  }
  return r;
}
// forwards: the arms out in front to take the fall, the head up
Brace forwardBrace() { return both(0.20f, -0.50f, 1.30f, 0.30f, 0.50f, 0.30f, 0.10f, 0.45f, 0.20f); }
// backwards: curled up, the chin tucked, the hands back to take it
Brace backBrace() { return both(0.50f, 0.55f, -0.35f, 0.55f, 0.25f, 0.50f, 0.15f, 0.80f, 0.0f); }
// to his left (side 0) or right (1): that arm out to the grass, the other across
Brace sideBrace(int side) {
  Brace r = both(0.25f, 0.15f, 0.9f, 0.1f, 0.9f, 0.40f, 0.10f, 0.60f, 0.15f);
  r.shFlex[side] = 0.45f, r.shAbd[side] = 1.05f, r.el[side] = 0.30f;
  r.spineZ = side == 0 ? 0.15f : -0.15f;  // (the trunk bent away from the grass)
  return r;
}
// lying: limbs a little bent, at ease
Brace lyingBrace() { return both(0.10f, -0.10f, 0.40f, 0.40f, 0.60f, 0.25f, 0.12f, 0.50f, 0.30f); }

// the rotation each bone should have in its parent's frame (identity for the pelvis)
std::array<Quaternion, kParts> targets(const Brace& b) {
  std::array<Quaternion, kParts> t;
  t.fill({0.0f, 0.0f, 0.0f, 1.0f});
  t[kSpine] = qmul(qx(b.spineX), qz(b.spineZ));
  t[kHead] = qx(b.headX);
  t[kUpperArmL] = qmul(qx(-b.shFlex[0]), qz(b.shAbd[0]));
  t[kUpperArmR] = qmul(qx(-b.shFlex[1]), qz(-b.shAbd[1]));
  t[kForearmL] = qx(-b.el[0]);
  t[kForearmR] = qx(-b.el[1]);
  t[kThighL] = qmul(qx(-b.hipFlex[0]), qz(b.hipAbd[0]));
  t[kThighR] = qmul(qx(-b.hipFlex[1]), qz(-b.hipAbd[1]));
  t[kShinL] = qx(b.kn[0]);
  t[kShinR] = qx(b.kn[1]);
  t[kFootL] = qx(b.an[0]);
  t[kFootR] = qx(b.an[1]);
  return t;
}

// ---------------------------------------------------------------------------
// One step
// ---------------------------------------------------------------------------
struct Contacts {
  std::array<std::array<float, kMaxSpheres>, kParts> lambda{};  // summed over the passes of a step
  // one limb on another (kSelfPairs, sphere of the first, of the second): the same
  std::array<std::array<std::array<float, kMaxSpheres>, kMaxSpheres>, kLimbPairs> limbs{};
};

// The way he is going down (body frame: x his left, z his front): where his
// trunk leans and his head goes, smoothed.
void followFall(State& s, float h) {
  if (s.landed >= 0.0f) return;  // (down: the way he went down is the way he lies)
  const auto& P = s.now;
  Vector3 up = rot(P[kSpine].q, {0.0f, 1.0f, 0.0f});
  Vector3 fwd = rot(P[kPelvis].q, {0.0f, 0.0f, 1.0f}), left = rot(P[kPelvis].q, {1.0f, 0.0f, 0.0f});
  fwd.y = 0.0f;
  left.y = 0.0f;
  float fl = len(fwd), ll = len(left);
  if (fl < 0.2f || ll < 0.2f) return;  // (on his front or back: no way to tell)
  fwd = scl(fwd, 1.0f / fl);
  left = scl(left, 1.0f / ll);
  Vector3 feet = scl(add(P[kFootL].v, P[kFootR].v), 0.5f);
  Vector3 rel = sub(P[kHead].v, feet);
  Vector3 d{up.x + 0.15f * rel.x, 0.0f, up.z + 0.15f * rel.z};
  if (len(d) < 0.05f) return;
  Vector3 want{dot(d, left), 0.0f, dot(d, fwd)};
  want = scl(want, 1.0f / std::max(1e-6f, len(want)));
  Vector3 b = lerp(s.brace, want, 1.0f - std::exp(-h / 0.06f));
  float bl = len(b);
  if (bl > 1e-4f) s.brace = scl(b, 1.0f / bl);
}

Brace braceNow(const State& s) {
  float f = std::max(0.0f, s.brace.z), bk = std::max(0.0f, -s.brace.z);
  float l = std::max(0.0f, s.brace.x), r = std::max(0.0f, -s.brace.x);
  float sum = std::max(1e-4f, f + bk + l + r);
  Brace a = mix(forwardBrace(), backBrace(), bk / std::max(1e-4f, f + bk));
  Brace side = l >= r ? sideBrace(0) : sideBrace(1);
  return mix(a, side, (l + r) / sum);
}

// How much of the muscles is still working (1 bracing .. none once he lies:
// the limbs then lie as they came down, held only by the tissue around the
// joints; muscles still pulling towards a pose would press a limb the grass
// holds back on and on, and it would creep over the grass and never be still).
float effort(const State& s) {
  const float w = std::clamp(s.t / kReact, 0.0f, 1.0f);
  const float awake = kSlack + (1.0f - kSlack) * w * w * (3.0f - 2.0f * w);
  if (s.landed < 0.0f) return awake;
  float u = (s.t - s.landed - kActiveAfterLanding) / kLetGo;
  return std::min(awake, 1.0f - std::clamp(u, 0.0f, 1.0f));
}

// Where on the body a contact comes (figure units over the grass).
float contactY(float pushHeight) { return 0.08f + 1.35f * std::clamp(pushHeight, 0.0f, 1.0f); }
constexpr float kHipY = 0.93f;

void hit(State& s, float h) {
  const Start& st = s.start;
  float pl = len(st.push);
  if (pl < 1e-5f) return;
  // (legs caught on the run: the rest of the contact is a push on the body
  // as a whole, at the hips; otherwise where it came)
  const float y = contactY(st.pushHeight) + (kHipY - contactY(st.pushHeight)) * s.trip;
  std::array<float, kParts> w{};
  float sum = 0.0f;
  for (int i = 0; i < kParts; ++i) {
    float d = (s.now[static_cast<size_t>(i)].x.y - y) / kHitSpread;
    w[static_cast<size_t>(i)] = std::exp(-d * d);
    sum += w[static_cast<size_t>(i)] / s.def[static_cast<size_t>(i)].invMass;
  }
  if (sum < 1e-6f) return;
  const float share = h / kHitTime;
  for (int i = 0; i < kParts; ++i) {
    float f = std::min(3.0f, s.totalMass * w[static_cast<size_t>(i)] / sum);
    s.now[static_cast<size_t>(i)].v = add(s.now[static_cast<size_t>(i)].v, scl(st.push, share * f));
  }
}

void attach(State& s, int c) {
  const PartDef& dc = s.def[static_cast<size_t>(c)];
  const PartDef& dp = s.def[static_cast<size_t>(dc.parent)];
  Part& a = s.now[static_cast<size_t>(dc.parent)];
  Part& b = s.now[static_cast<size_t>(c)];
  Vector3 ra = rot(a.q, sub(dc.joint, dp.com));
  Vector3 rb = rot(b.q, scl(dc.com, -1.0f));
  Vector3 d = sub(add(a.x, ra), add(b.x, rb));
  float l = len(d);
  if (l < 1e-7f) return;
  Vector3 n = scl(d, 1.0f / l);
  float w = weightAt(a, dp, ra, n) + weightAt(b, dc, rb, n);
  Vector3 imp = scl(n, -l / w);
  moveAt(a, dp, ra, imp);
  moveAt(b, dc, rb, scl(imp, -1.0f));
}

Vector3 jointRotation(const State& s, int c) {
  const PartDef& dc = s.def[static_cast<size_t>(c)];
  return logq(qmul(conj(s.now[static_cast<size_t>(dc.parent)].q), s.now[static_cast<size_t>(c)].q));
}

// The rotation of a joint within its range: each turn within its own, and
// the whole of it well short of half a turn (where the rotation vector would
// jump to the other side and the range could no longer tell which it is).
constexpr float kMaxJointTurn = 2.7f;
Vector3 inRange(const PartDef& d, Vector3 r) {
  Vector3 rc{std::clamp(r.x, d.lo.x, d.hi.x), std::clamp(r.y, d.lo.y, d.hi.y), std::clamp(r.z, d.lo.z, d.hi.z)};
  float l = len(rc);
  return l > kMaxJointTurn ? scl(rc, kMaxJointTurn / l) : rc;
}

// How far a joint is past its range (rad).
float pastRange(const State& s, int c) {
  const Vector3 r = jointRotation(s, c);
  return len(sub(r, inRange(s.def[static_cast<size_t>(c)], r)));
}

void limit(State& s, int c) {
  const PartDef& dc = s.def[static_cast<size_t>(c)];
  Part& a = s.now[static_cast<size_t>(dc.parent)];
  Part& b = s.now[static_cast<size_t>(c)];
  Vector3 r = logq(qmul(conj(a.q), b.q));
  Vector3 rc = inRange(dc, r);
  const Vector3 past = sub(r, rc);
  const float far = len(past), left = s.bent[static_cast<size_t>(c)];
  if (far < left + 1e-6f) return;
  rc = add(rc, scl(past, left / far));
  Quaternion want = qmul(a.q, expq(rc));
  turnApart(a, s.def[static_cast<size_t>(dc.parent)], b, dc, logq(qmul(want, conj(b.q))), 0.0f);
}

// (`most`: farther from where they take the joint than this (rad) the muscles
// pull no harder)
Vector3 noFarther(Vector3 phi, float most) {
  const float th = len(phi);
  return th > most ? scl(phi, most / th) : phi;
}

void motor(State& s, int c, Quaternion target, float stiffness, float h, float most = 10.0f) {
  if (stiffness <= 0.0f) return;
  const PartDef& dc = s.def[static_cast<size_t>(c)];
  Part& a = s.now[static_cast<size_t>(dc.parent)];
  Part& b = s.now[static_cast<size_t>(c)];
  Quaternion want = qmul(a.q, target);
  turnApart(a, s.def[static_cast<size_t>(dc.parent)], b, dc, noFarther(logq(qmul(want, conj(b.q))), most), 1.0f / (stiffness * h * h));
}

// Arranging the body to get up: rolled onto his front or his back the way
// he lies, the limbs where the get-up starts (Start::lieDown, lieUp).
bool settling(const State& s) { return s.start.getUpAt >= 0.0f && s.landed >= 0.0f && s.t >= s.start.getUpAt - kSettle; }

void beginSettle(State& s) {
  s.settleSide = onBack(s) ? 1 : 0;
  Vector3 head = rot(s.now[kSpine].q, {0.0f, 1.0f, 0.0f});
  if (std::hypot(head.x, head.z) < 0.2f) head = rot(s.now[kPelvis].q, {0.0f, 0.0f, s.settleSide == 0 ? 1.0f : -1.0f});
  s.settleYaw = s.settleSide == 0 ? std::atan2(head.x, head.z) : std::atan2(-head.x, -head.z);
}

// the trunk turned towards the way it lies to get up (about the grass,
// with `compliance`): he rolls himself onto his front or his back
void turnTo(Part& p, const PartDef& d, Quaternion want, float compliance) {
  const Vector3 phi = noFarther(logq(qmul(want, conj(p.q))), kRollsBy);
  float th = len(phi);
  if (th < 1e-7f) return;
  Vector3 n = scl(phi, 1.0f / th);
  turn(p, d, scl(n, th / (weightTurn(p, d, n) + compliance)));
}

bool legPart(int i) { return i >= kThighL && i <= kFootR; }

// The hold of a part on the grass (of its friction, 0..1): the feet a low
// contact took from under him have none for a moment.
float hold(const State& s, int i) {
  const bool foot = i == kFootL || i == kFootR;
  return foot && s.landed < 0.0f && s.t < kSweptTime ? 1.0f - s.swept : 1.0f;
}

// How much his legs still hold him up. A contact that brings him down (the
// match says it does) but leaves the body balanced over the feet: they give
// way under him, or he would stand there on his way down.
float standing(const State& s) {
  if (s.landed >= 0.0f) return 1.0f;
  return 1.0f - 0.95f * std::clamp((s.t - kGiveWay) / kGiveWayIn, 0.0f, 1.0f);
}

bool landingPart(int i) {
  return i == kPelvis || i == kSpine || i == kHead || i == kUpperArmL || i == kUpperArmR || i == kForearmL || i == kForearmR;
}

void ground(State& s, const std::array<Part, kParts>& prev, Contacts& out) {
  const Vector3 up{0.0f, 1.0f, 0.0f};
  for (int i = 0; i < kParts; ++i) {
    Part& p = s.now[static_cast<size_t>(i)];
    const PartDef& d = s.def[static_cast<size_t>(i)];
    const float grip = hold(s, i);
    for (int k = 0; k < d.sphereCount; ++k) {
      const Sphere& sp = d.spheres[static_cast<size_t>(k)];
      Vector3 rc = rot(p.q, sub(sp.c, d.com));
      float pen = sp.r - (p.x.y + rc.y);
      // (what an earlier pass pushed too far up comes back down to the
      // grass: the grass pushes, it does not throw him up)
      float& pushed = out.lambda[static_cast<size_t>(i)][static_cast<size_t>(k)];
      if (pen <= 0.0f && pushed <= 0.0f) continue;
      Vector3 r = add(rc, {0.0f, -sp.r, 0.0f});
      const float ln = std::max(pen / weightAt(p, d, r, up), -pushed);
      moveAt(p, d, r, scl(up, ln));
      pushed += ln;
      if (ln <= 0.0f) continue;
      // static friction: the point of the body that touches does not slide
      // over the grass this step (as long as the grass can hold it). The
      // same point of the body where it was as the step began: a limb rolling
      // on the grass touches it with ever another point, none of which slides
      // (the point under the sphere would, and holding it back would spin
      // the limb on).
      Vector3 r2 = add(rot(p.q, sub(sp.c, d.com)), {0.0f, -sp.r, 0.0f});
      const Part& o = prev[static_cast<size_t>(i)];
      Vector3 was = add(o.x, rot(o.q, rot(conj(p.q), r2)));
      Vector3 dp = sub(add(p.x, r2), was);
      Vector3 tan{dp.x, 0.0f, dp.z};
      float tl = len(tan);
      if (tl > 1e-9f) {
        Vector3 t = scl(tan, 1.0f / tl);
        float lt = tl / weightAt(p, d, r2, t);
        if (lt < d.muStatic * grip * ln) moveAt(p, d, r2, scl(t, -lt));
      }
      if (s.landed < 0.0f && landingPart(i)) s.landed = s.t;
    }
  }
}

// Where a person near him is at the end of this step, the fall advanced to
// `to`; false when that is too long before `to` to tell.
bool personAt(const State& s, const Obstacle& ob, float to, float h, Vector2& at) {
  const float ago = to - (s.t + h);
  if (ago > kNearPast) return false;
  at = {ob.at.x - ob.vel.x * ago, ob.at.y - ob.vel.y * ago};
  return true;
}

// He does not go through the people standing around him: what a step takes
// into one of them is taken back. A part that was in him already as the step
// began — the contact that brought the one down has the two against each
// other, or the other walked into him where he lies — goes no further in,
// and out again is left to comeApart: taken back in one step, a hand's
// breadth would throw the body away at tens of metres a second, and a person
// over a knee would have the thigh and the shin pushed apart against the
// joint, harder with every step.
void obstacles(State& s, const std::array<Part, kParts>& prev, float to, float h) {
  for (int o = 0; o < s.obstacleCount; ++o) {
    const Obstacle& ob = s.obstacles[static_cast<size_t>(o)];
    Vector2 at;
    if (!personAt(s, ob, to, h, at)) continue;
    for (int i = 0; i < kParts; ++i) {
      Part& p = s.now[static_cast<size_t>(i)];
      const PartDef& d = s.def[static_cast<size_t>(i)];
      for (int k = 0; k < d.sphereCount; ++k) {
        const Sphere& sp = d.spheres[static_cast<size_t>(k)];
        Vector3 rc = rot(p.q, sub(sp.c, d.com));
        Vector3 c = add(p.x, rc);
        if (c.y > ob.height + sp.r) continue;
        float dx = c.x - at.x, dz = c.z - at.y;
        float dl = std::sqrt(dx * dx + dz * dz);
        if (ob.radius + sp.r <= dl || dl < 1e-6f) continue;
        const Vector3 c0 = sphereCentre(prev[static_cast<size_t>(i)], d, sp);
        const float over = std::min(ob.radius + sp.r, std::hypot(c0.x - at.x, c0.z - at.y)) - dl;
        if (over <= 0.0f) continue;
        Vector3 n{dx / dl, 0.0f, dz / dl};
        Vector3 r = sub(rc, scl(n, sp.r));
        moveAt(p, d, r, scl(n, over / weightAt(p, d, r, n)));
      }
    }
  }
}

// He and a person against him come apart: what of him is in the other goes no
// further in, and out at up to kApart (on the velocities, after the step, so
// that it never gives the body more speed than that).
void comeApart(State& s, float to, float h) {
  for (int o = 0; o < s.obstacleCount; ++o) {
    const Obstacle& ob = s.obstacles[static_cast<size_t>(o)];
    Vector2 at;
    if (!personAt(s, ob, to, h, at)) continue;
    for (int i = 0; i < kParts; ++i) {
      Part& p = s.now[static_cast<size_t>(i)];
      const PartDef& d = s.def[static_cast<size_t>(i)];
      for (int k = 0; k < d.sphereCount; ++k) {
        const Sphere& sp = d.spheres[static_cast<size_t>(k)];
        Vector3 rc = rot(p.q, sub(sp.c, d.com));
        Vector3 c = add(p.x, rc);
        if (c.y > ob.height + sp.r) continue;
        float dx = c.x - at.x, dz = c.z - at.y;
        float dl = std::sqrt(dx * dx + dz * dz);
        float over = ob.radius + sp.r - dl;
        if (over <= 0.0f || dl < 1e-6f) continue;
        Vector3 n{dx / dl, 0.0f, dz / dl};
        Vector3 r = sub(rc, scl(n, sp.r));
        const float out = dot(add(p.v, cross(p.w, r)), n), want = std::min(kApart, 0.2f * over / h);
        if (out < want) pushAt(p, d, r, scl(n, (want - out) / weightAt(p, d, r, n)));
      }
    }
  }
}

// one limb through another: the legs, and the forearms through the trunk or the head
constexpr std::array<std::pair<int, int>, kLimbPairs> kSelfPairs{{{kThighL, kThighR}, {kShinL, kShinR}, {kFootL, kFootR},
                                                          {kShinL, kFootR}, {kFootL, kShinR}, {kThighL, kShinR},
                                                          {kShinL, kThighR}, {kForearmL, kSpine}, {kForearmR, kSpine},
                                                          {kForearmL, kHead}, {kForearmR, kHead}}};

// The distance that two spheres of two limbs keep. (Flesh and cloth that
// touch when he stands upright give way to each other: only what presses
// closer than that is held apart.)
float keptApart(const PartDef& da, const Sphere& sa, const PartDef& db, const Sphere& sb) {
  return std::min(sa.r + sb.r, len(sub(add(da.rest, sa.c), add(db.rest, sb.c))));
}

// How deep the limbs of a pair are in each other (figure units).
float crossing(const State& s, size_t q) {
  const Part& a = s.now[static_cast<size_t>(kSelfPairs[q].first)];
  const Part& b = s.now[static_cast<size_t>(kSelfPairs[q].second)];
  const PartDef& da = s.def[static_cast<size_t>(kSelfPairs[q].first)];
  const PartDef& db = s.def[static_cast<size_t>(kSelfPairs[q].second)];
  float deep = 0.0f;
  for (int i = 0; i < da.sphereCount; ++i) {
    for (int k = 0; k < db.sphereCount; ++k) {
      const Sphere& sa = da.spheres[static_cast<size_t>(i)];
      const Sphere& sb = db.spheres[static_cast<size_t>(k)];
      deep = std::max(deep, keptApart(da, sa, db, sb) - len(sub(sphereCentre(a, da, sa), sphereCentre(b, db, sb))));
    }
  }
  return deep;
}

// The run crosses the legs closer than flesh allows, and a pose of the match
// may bend a joint further than this body does. Put right at once, that
// would throw the limbs like a blow (a thigh 10 cm in the other: 14 m/s): it
// goes back little by little, and never again once it has.
void keepPose(State& s) {
  for (size_t q = 0; q < kSelfPairs.size(); ++q) s.crossed[q] = crossing(s, q);
  for (int c = 0; c < kParts; ++c)
    if (s.def[static_cast<size_t>(c)].parent >= 0) s.bent[static_cast<size_t>(c)] = pastRange(s, c);
}

void easePose(State& s, float h) {
  for (size_t q = 0; q < kSelfPairs.size(); ++q)
    if (s.crossed[q] > 0.0f) s.crossed[q] = std::max(0.0f, std::min(s.crossed[q] - kApart * h, crossing(s, q)));
  for (int c = 0; c < kParts; ++c) {
    float& left = s.bent[static_cast<size_t>(c)];
    if (left > 0.0f) left = std::max(0.0f, std::min(left - kUnbend * h, pastRange(s, c)));
  }
}

void selfCollisions(State& s, Contacts& out) {
  for (size_t q = 0; q < kSelfPairs.size(); ++q) {
    const auto& pr = kSelfPairs[q];
    Part& a = s.now[static_cast<size_t>(pr.first)];
    Part& b = s.now[static_cast<size_t>(pr.second)];
    const PartDef& da = s.def[static_cast<size_t>(pr.first)];
    const PartDef& db = s.def[static_cast<size_t>(pr.second)];
    for (int i = 0; i < da.sphereCount; ++i) {
      for (int k = 0; k < db.sphereCount; ++k) {
        const Sphere& sa = da.spheres[static_cast<size_t>(i)];
        const Sphere& sb = db.spheres[static_cast<size_t>(k)];
        Vector3 ca = sphereCentre(a, da, sa), cb = sphereCentre(b, db, sb);
        Vector3 d = sub(ca, cb);
        float dl = len(d);
        const float over = keptApart(da, sa, db, sb) - s.crossed[q] - dl;
        if (over <= 0.0f || dl < 1e-6f) continue;
        Vector3 n = scl(d, 1.0f / dl);
        Vector3 ra = sub(sub(ca, scl(n, sa.r)), a.x), rb = sub(add(cb, scl(n, sb.r)), b.x);
        float w = weightAt(a, da, ra, n) + weightAt(b, db, rb, n);
        Vector3 imp = scl(n, over / w);
        moveAt(a, da, ra, imp);
        moveAt(b, db, rb, scl(imp, -1.0f));
        out.limbs[q][static_cast<size_t>(i)][static_cast<size_t>(k)] += over / w;
      }
    }
  }
}

// One limb lying on another (a leg across the other): the cloth and the skin
// between them hold it, as the grass holds what lies on it. Without, a leg
// across the other would slide down it for seconds, held back only by the
// tissue around the joints. (On the velocities, after the step: it only ever
// takes away from how they slide over each other.)
void limbFriction(State& s, const Contacts& cs, float h) {
  for (size_t q = 0; q < kSelfPairs.size(); ++q) {
    const auto& pr = kSelfPairs[q];
    Part& a = s.now[static_cast<size_t>(pr.first)];
    Part& b = s.now[static_cast<size_t>(pr.second)];
    const PartDef& da = s.def[static_cast<size_t>(pr.first)];
    const PartDef& db = s.def[static_cast<size_t>(pr.second)];
    for (int i = 0; i < da.sphereCount; ++i) {
      for (int k = 0; k < db.sphereCount; ++k) {
        const float lambda = cs.limbs[q][static_cast<size_t>(i)][static_cast<size_t>(k)];
        if (lambda <= 0.0f) continue;
        const Sphere& sa = da.spheres[static_cast<size_t>(i)];
        const Sphere& sb = db.spheres[static_cast<size_t>(k)];
        Vector3 ca = sphereCentre(a, da, sa), cb = sphereCentre(b, db, sb);
        Vector3 d = sub(ca, cb);
        float dl = len(d);
        if (dl < 1e-6f) continue;
        Vector3 n = scl(d, 1.0f / dl);
        Vector3 ra = sub(sub(ca, scl(n, sa.r)), a.x), rb = sub(add(cb, scl(n, sb.r)), b.x);
        Vector3 vr = sub(add(a.v, cross(a.w, ra)), add(b.v, cross(b.w, rb)));
        Vector3 vt = sub(vr, scl(n, dot(vr, n)));
        float vl = len(vt);
        if (vl < 1e-6f) continue;
        Vector3 t = scl(vt, -1.0f / vl);
        float j = std::min(kLimbMu * lambda / h, vl / (weightAt(a, da, ra, t) + weightAt(b, db, rb, t)));
        pushAt(a, da, ra, scl(t, j));
        pushAt(b, db, rb, scl(t, -j));
      }
    }
  }
}

void friction(State& s, const Contacts& cs, float h) {
  const Vector3 up{0.0f, 1.0f, 0.0f};
  for (int i = 0; i < kParts; ++i) {
    // (a part lying on the grass, not sliding over it: the grass and the
    // flesh give under it, and it does not go on rolling or turning where it
    // lies on the grass)
    bool touches = false, slides = false;
    for (int k = 0; k < s.def[static_cast<size_t>(i)].sphereCount; ++k) {
    const float lambda = cs.lambda[static_cast<size_t>(i)][static_cast<size_t>(k)];
    if (lambda <= 0.0f) continue;
    Part& p = s.now[static_cast<size_t>(i)];
    const PartDef& d = s.def[static_cast<size_t>(i)];
    const Sphere& sp = d.spheres[static_cast<size_t>(k)];
    Vector3 r = add(rot(p.q, sub(sp.c, d.com)), {0.0f, -sp.r, 0.0f});
    Vector3 vc = add(p.v, cross(p.w, r));
    // no bounce: what goes into the grass stops there
    if (vc.y < 0.0f) {
      pushAt(p, d, r, scl(up, -vc.y / weightAt(p, d, r, up)));
      vc = add(p.v, cross(p.w, r));
    }
    Vector3 vt{vc.x, 0.0f, vc.z};
    float vl = len(vt);
    touches = true;
    if (vl < 1e-6f) continue;
    Vector3 t = scl(vt, -1.0f / vl);
    float j = std::min(d.muDynamic * hold(s, i) * lambda / h, vl / weightAt(p, d, r, t));
    pushAt(p, d, r, scl(t, j));
    // (the grass gives under a body rolling on it)
    p.w = scl(p.w, 1.0f - std::min(1.0f, 2.5f * h));
    slides = slides || vl > kSlideSpeed;
    // (and the flesh is pressed flat under his weight: he does not roll off
    // it as a round body would, on and on, slower and slower)
    if (const float wl = len(p.w); s.landed >= 0.0f && wl > 1e-6f) {
      const Vector3 n = scl(p.w, 1.0f / wl);
      const float j = std::min(kRollArm * lambda / h, wl / weightTurn(p, d, n));
      p.w = sub(p.w, invInertia(p, d, scl(n, j)));
    }
    }
    if (touches && !slides) {
      Part& p = s.now[static_cast<size_t>(i)];
      p.w = scl(p.w, 1.0f - std::min(1.0f, kLieTurn * h));
    }
  }
}

void damp(State& s, float h) {
  const float e = settling(s) ? 1.0f : effort(s);
  // the joints: the muscles and the tissue around them hold the limbs
  // together (more once he lets go, so that he comes to rest)
  const float k = 1.0f - std::exp(-(e > 0.5f ? 5.0f : 11.0f) * h);
  for (int c = 0; c < kParts; ++c) {
    const PartDef& dc = s.def[static_cast<size_t>(c)];
    if (dc.parent < 0) continue;
    Part& a = s.now[static_cast<size_t>(dc.parent)];
    Part& b = s.now[static_cast<size_t>(c)];
    const PartDef& da = s.def[static_cast<size_t>(dc.parent)];
    Vector3 dw = sub(b.w, a.w);
    float l = len(dw);
    if (l < 1e-6f) continue;
    Vector3 n = scl(dw, 1.0f / l);
    float w = weightTurn(a, da, n) + weightTurn(b, dc, n);
    // (the light ends of the limbs held more: they would flap)
    const bool end = c == kForearmL || c == kForearmR || c == kFootL || c == kFootR;
    Vector3 j = scl(n, l * (end ? std::min(1.0f, 2.0f * k) : k) / w);
    b.w = sub(b.w, invInertia(b, dc, j));
    a.w = add(a.w, invInertia(a, da, j));
  }
  // lying there, hardly moving any more: he holds himself still. (Left to
  // itself a body would go on for seconds, rolling off its side or a bent
  // leg tipping over, slower than anyone lets himself go.)
  const float still = kHoldStill * std::clamp((s.calmFor - 0.15f) / 0.4f, 0.0f, 1.0f);
  const float air = 1.0f - std::min(1.0f, (kAirDrag + still) * h);
  for (auto& p : s.now) {
    p.v = scl(p.v, air);
    p.w = scl(p.w, air);
  }
}

// Nobody runs a joint into the end of its range at full speed: the muscles
// and tendons on the other side take the way out of it before (a knee swung
// straight by a kick, a thigh thrown up). Each turn of a joint goes no
// faster towards its end than kJointBrake can still stop it there.
void brake(State& s) {
  for (int c = 0; c < kParts; ++c) {
    const PartDef& dc = s.def[static_cast<size_t>(c)];
    if (dc.parent < 0) continue;
    Part& a = s.now[static_cast<size_t>(dc.parent)];
    Part& b = s.now[static_cast<size_t>(c)];
    const PartDef& da = s.def[static_cast<size_t>(dc.parent)];
    const Vector3 r = jointRotation(s, c), dw = rot(conj(a.q), sub(b.w, a.w));
    const float at[3] = {r.x, r.y, r.z}, by[3] = {dw.x, dw.y, dw.z};
    const float lo[3] = {dc.lo.x, dc.lo.y, dc.lo.z}, hi[3] = {dc.hi.x, dc.hi.y, dc.hi.z};
    for (int k = 0; k < 3; ++k) {
      const float left = by[k] > 0.0f ? hi[k] - at[k] : at[k] - lo[k];
      const float over = std::fabs(by[k]) - std::sqrt(2.0f * kJointBrake * std::max(0.0f, left));
      if (over <= 0.0f) continue;
      const Vector3 n = scl(rot(a.q, {k == 0 ? 1.0f : 0.0f, k == 1 ? 1.0f : 0.0f, k == 2 ? 1.0f : 0.0f}), by[k] > 0.0f ? 1.0f : -1.0f);
      const Vector3 j = scl(n, over / (weightTurn(a, da, n) + weightTurn(b, dc, n)));
      b.w = sub(b.w, invInertia(b, dc, j));
      a.w = add(a.w, invInertia(a, da, j));
    }
  }
}

// Arranging himself to get up nobody throws his limbs about, or himself round
// (kUnhurried).
void unhurried(State& s, float h) {
  const float share = 1.0f - std::exp(-h / kUnhurriedIn);
  Part& trunk = s.now[kPelvis];
  if (const float l = len(trunk.w); l > kUnhurried) trunk.w = scl(trunk.w, 1.0f - share * (l - kUnhurried) / l);
  for (int c = 0; c < kParts; ++c) {
    const PartDef& dc = s.def[static_cast<size_t>(c)];
    if (dc.parent < 0) continue;
    Part& a = s.now[static_cast<size_t>(dc.parent)];
    Part& b = s.now[static_cast<size_t>(c)];
    const PartDef& da = s.def[static_cast<size_t>(dc.parent)];
    const Vector3 dw = sub(b.w, a.w);
    const float l = len(dw);
    if (l <= kUnhurried) continue;
    const Vector3 n = scl(dw, 1.0f / l), j = scl(n, share * (l - kUnhurried) / (weightTurn(a, da, n) + weightTurn(b, dc, n)));
    b.w = sub(b.w, invInertia(b, dc, j));
    a.w = add(a.w, invInertia(a, da, j));
  }
}

Vector3 comVelocity(const State& s) {
  Vector3 v{};
  float m = 0.0f;
  for (int i = 0; i < kParts; ++i) {
    float mi = 1.0f / s.def[static_cast<size_t>(i)].invMass;
    v = add(v, scl(s.now[static_cast<size_t>(i)].v, mi));
    m += mi;
  }
  return m > 0.0f ? scl(v, 1.0f / m) : v;
}

// The pull along the way the match takes him (Start::wayDir): towards where
// the match has the centre of mass at the end of this step, at its speed;
// none once the match has him still (what is left over is the get-up's).
Vector3 steer(const State& s, float h) {
  const Start& st = s.start;
  if (st.waySpeed <= 0.0f) return {};
  const float hs = std::max(0.5f, st.heightScale);
  const float t1 = s.t + h;
  const float fade = std::clamp((match::fall::restTime(st.waySpeed) + 0.15f - t1) / 0.3f, 0.0f, 1.0f);
  if (fade <= 0.0f) return {};
  const Vector3 target = add(s.com0, scl(st.wayDir, match::fall::distance(st.waySpeed, t1) / hs));
  const float vt = match::fall::speedAt(st.waySpeed, t1) / hs;
  const Vector3 c = centreOfMass(s), v = comVelocity(s);
  Vector3 a{kSteerK * (target.x - c.x) + kSteerD * (st.wayDir.x * vt - v.x), 0.0f,
            kSteerK * (target.z - c.z) + kSteerD * (st.wayDir.z * vt - v.z)};
  const float al = len(a), cap = kSteerMax / hs;
  if (al > cap) a = scl(a, cap / al);
  return scl(a, fade);
}

// The body carried along when it has been left behind (kLeash): every part
// by the same, so that nothing of the fall itself changes.
void leash(State& s, float h) {
  const Start& st = s.start;
  if (st.waySpeed <= 0.0f) return;
  const float hs = std::max(0.5f, st.heightScale);
  const Vector3 target = add(s.com0, scl(st.wayDir, match::fall::distance(st.waySpeed, s.t) / hs));
  const Vector3 c = centreOfMass(s);
  const Vector3 gap{target.x - c.x, 0.0f, target.z - c.z};
  const float far = len(gap), over = far - kLeash / hs;
  if (over <= 0.0f) return;
  const Vector3 by = scl(gap, std::min(kLeashPull * over, kLeashSpeed / hs) * h / far);
  for (auto& p : s.now) p.x = add(p.x, by);
}

// One step on, of those that take the fall to `to` (s).
void step(State& s, float to) {
  const float h = kStep;
  const float g = kGravity / std::max(0.5f, s.start.heightScale);
  leash(s, h);
  const std::array<Part, kParts> prev = s.now;
  if (s.t < kHitTime) hit(s, h);
  const Vector3 pull = steer(s, h);
  for (auto& p : s.now) {
    p.v = add(p.v, scl(pull, h));
    p.v.y -= g * h;
    p.x = add(p.x, scl(p.v, h));
    p.q = turned(p.q, scl(p.w, h));
  }
  // the muscles: bracing the way he goes, then letting go once he is down;
  // before he gets up, arranging the body for it
  followFall(s, h);
  const float firm = (0.55f + 0.9f * std::clamp(s.start.firm, 0.0f, 1.0f)) * (s.totalMass / 75.0f);
  if (settling(s)) {
    if (s.settleSide < 0) beginSettle(s);
    const float ramp = std::clamp((s.t - (s.start.getUpAt - kSettle)) / 0.15f, 0.0f, 1.0f);
    const auto& tg = s.settleSide == 0 ? s.start.lieDown : s.start.lieUp;
    for (int c = 0; c < kParts; ++c)
      if (s.def[static_cast<size_t>(c)].parent >= 0)
        motor(s, c, tg[static_cast<size_t>(c)], s.def[static_cast<size_t>(c)].stiffness * firm * (0.12f + 0.68f * ramp), h, kRollsBy);
    const Quaternion yaw{0.0f, std::sin(0.5f * s.settleYaw), 0.0f, std::cos(0.5f * s.settleYaw)};
    const Quaternion trunk = qmul(yaw, s.settleSide == 0 ? s.start.lieDownPelvis : s.start.lieUpPelvis);
    turnTo(s.now[kPelvis], s.def[kPelvis], trunk, 1.0f / (400.0f * firm * ramp * h * h + 1e-6f));
  } else {
    const float e = effort(s);
    const Brace br = mix(lyingBrace(), braceNow(s), e);
    const auto tg = targets(br);
    const float up = standing(s);
    for (int c = 0; c < kParts; ++c)
      if (s.def[static_cast<size_t>(c)].parent >= 0)
        motor(s, c, tg[static_cast<size_t>(c)], s.def[static_cast<size_t>(c)].stiffness * firm * e * (legPart(c) ? up : 1.0f), h);
  }
  // the skeleton holds together, each joint within its range, nothing
  // through anything (twice over: the last word is the grass's)
  // (a hard landing throws the limbs far out, or catches one between the
  // trunk and the grass: more passes then, until the joints are back within
  // their range and the parts together there. What is left of a gap would be
  // closed by the next step, and at the speed that takes: a centimetre in
  // one step is 2.4 m/s, and the grass would throw him back up)
  Contacts cs;
  for (int pass = 0; pass < kPasses; ++pass) {
    for (int c = 0; c < kParts; ++c)
      if (s.def[static_cast<size_t>(c)].parent >= 0) attach(s, c);
    for (int c = 0; c < kParts; ++c)
      if (s.def[static_cast<size_t>(c)].parent >= 0) limit(s, c);
    selfCollisions(s, cs);
    obstacles(s, prev, to, h);
    ground(s, prev, cs);
    if (pass >= 1 && jointExcess(s) < kLooseJoint && jointGap(s) < kLooseGap) break;
  }
  // (a part held up at one end goes down a little at the other)
  for (int k = 0; k < 3 && lowest(s) < -0.003f; ++k) ground(s, prev, cs);
  // velocities from what the step did
  for (size_t i = 0; i < s.now.size(); ++i) {
    Part& p = s.now[i];
    p.v = scl(sub(p.x, prev[i].x), 1.0f / h);
    Quaternion dq = qmul(p.q, conj(prev[i].q));
    Vector3 w = scl(Vector3{dq.x, dq.y, dq.z}, 2.0f / h);
    p.w = dq.w < 0.0f ? scl(w, -1.0f) : w;
  }
  // (the muscles first: what he touches has the last word)
  brake(s);
  if (settling(s)) unhurried(s, h);
  friction(s, cs, h);
  limbFriction(s, cs, h);
  comeApart(s, to, h);
  damp(s, h);
  s.before = prev;
  s.t += h;
  easePose(s, h);
  // for the tests: the worst so far
  s.deepest = std::max(s.deepest, -lowest(s));
  s.worstJoint = std::max(s.worstJoint, jointExcess(s));
  // at rest on the grass: no more steps
  // (by how far each part has gone over a tenth of a second, not by how fast
  // it goes this step: a limb held between two constraints trembles in
  // place from one step to the next without going anywhere)
  if (s.landed >= 0.0f && s.t > s.landed + 0.5f && !settling(s)) {
    if (s.markT < 0.0f) {
      s.mark = s.now;
      s.markT = s.t;
    } else if (s.t - s.markT >= 0.1f - 1e-5f) {
      // (the trunk and the head still; the limbs hardly moving: a foot or an
      // arm that still turns a little on the grass is left as it is)
      bool still = true, calm = true;
      for (int i = 0; i < kParts; ++i) {
        const Part& a = s.now[static_cast<size_t>(i)];
        const Part& b = s.mark[static_cast<size_t>(i)];
        const bool limb = i != kPelvis && i != kSpine && i != kHead;
        const float gone = len(sub(a.x, b.x));
        still = still && (limb ? gone < 0.008f : gone < 0.005f && len(logq(qmul(a.q, conj(b.q)))) < 0.03f);
        calm = calm && gone < kCalm;
      }
      s.stillFor = still ? s.stillFor + (s.t - s.markT) : 0.0f;
      s.calmFor = calm ? s.calmFor + (s.t - s.markT) : 0.0f;
      s.mark = s.now;
      s.markT = s.t;
      if (s.stillFor >= 0.3f - 1e-5f) s.asleep = true;
    }
  } else {
    s.markT = -1.0f;
    s.stillFor = 0.0f;
    s.calmFor = 0.0f;
  }
}

}  // namespace

// (fitted by least squares to the surface of the drawn body, shirt, shorts
// and boots included: tools/figure/build_figure.py makes that body)
const Flesh& usualFlesh() {
  static const Flesh flesh = [] {
    Flesh f{};
    auto put = [&f](int bone, std::initializer_list<Sphere> list) {
      size_t k = 0;
      for (const Sphere& s : list) f[static_cast<size_t>(bone)][k++] = s;
    };
    // (one of the left side and the same on the other)
    auto both = [&f, &put](int bone, std::initializer_list<Sphere> list) {
      put(bone, list);
      auto& other = f[static_cast<size_t>(mirrorBone(bone))];
      other = f[static_cast<size_t>(bone)];
      for (Sphere& s : other) s.c.x = -s.c.x;
    };
    put(kPelvis, {{{0.055f, 0.885f, 0.021f}, 0.130f}, {{-0.055f, 0.885f, 0.021f}, 0.130f},
                  {{0.052f, 0.990f, 0.026f}, 0.131f}, {{-0.052f, 0.990f, 0.026f}, 0.131f}});
    put(kSpine, {{{0.048f, 1.162f, 0.029f}, 0.122f}, {{-0.048f, 1.162f, 0.029f}, 0.122f}, {{0.047f, 1.314f, 0.018f}, 0.131f},
                 {{-0.047f, 1.314f, 0.018f}, 0.131f}, {{0.094f, 1.436f, -0.017f}, 0.098f}, {{-0.094f, 1.436f, -0.017f}, 0.098f},
                 {{0.0f, 1.527f, 0.010f}, 0.066f}});
    put(kHead, {{{0.0f, 1.661f, 0.029f}, 0.080f}, {{0.0f, 1.707f, 0.008f}, 0.078f}, {{0.0f, 1.709f, 0.066f}, 0.072f},
                {{0.0f, 1.616f, 0.082f}, 0.066f}, {{0.0f, 1.567f, 0.013f}, 0.059f}});
    both(kUpperArmL, {{{0.170f, 1.422f, -0.002f}, 0.078f}, {{0.181f, 1.331f, -0.005f}, 0.066f}, {{0.183f, 1.240f, 0.004f}, 0.058f}});
    both(kForearmL, {{{0.203f, 1.121f, 0.004f}, 0.050f}, {{0.206f, 1.005f, 0.004f}, 0.038f}, {{0.205f, 0.900f, 0.000f}, 0.030f},
                     {{0.188f, 0.820f, 0.010f}, 0.036f}, {{0.172f, 0.740f, 0.000f}, 0.030f}});
    both(kThighL, {{{0.082f, 0.828f, 0.031f}, 0.104f}, {{0.085f, 0.700f, 0.024f}, 0.099f}, {{0.092f, 0.590f, 0.012f}, 0.067f}});
    both(kShinL, {{{0.103f, 0.501f, -0.014f}, 0.060f}, {{0.110f, 0.397f, -0.028f}, 0.070f}, {{0.113f, 0.261f, -0.020f}, 0.058f},
                  {{0.105f, 0.149f, -0.011f}, 0.046f}});
    both(kFootL, {{{0.102f, 0.044f, -0.022f}, 0.046f}, {{0.106f, 0.049f, 0.044f}, 0.048f}, {{0.090f, 0.033f, 0.120f}, 0.035f},
                  {{0.122f, 0.032f, 0.109f}, 0.034f}, {{0.098f, 0.030f, 0.176f}, 0.032f}});
    return f;
  }();
  return flesh;
}

void getUpFrom(Start& start, float at, const std::array<Matrix, kParts>& faceDown, const std::array<Matrix, kParts>& faceUp) {
  static constexpr std::array<int, kParts> kParentOf{-1,      kPelvis, kSpine,  kSpine, kUpperArmL, kSpine, kUpperArmR,
                                                     kPelvis, kThighL, kShinL, kPelvis, kThighR,    kShinR};
  auto relative = [](const std::array<Matrix, kParts>& w, std::array<Quaternion, kParts>& out) {
    for (int i = 0; i < kParts; ++i) {
      const int p = kParentOf[static_cast<size_t>(i)];
      out[static_cast<size_t>(i)] =
          p < 0 ? Quaternion{0.0f, 0.0f, 0.0f, 1.0f} : qnorm(qmul(conj(fromMatrix(w[static_cast<size_t>(p)])), fromMatrix(w[static_cast<size_t>(i)])));
    }
  };
  start.getUpAt = at;
  relative(faceDown, start.lieDown);
  relative(faceUp, start.lieUp);
  start.lieDownPelvis = fromMatrix(faceDown[kPelvis]);
  start.lieUpPelvis = fromMatrix(faceUp[kPelvis]);
}

void begin(State& s, const Start& from) {
  const Start start = from;  // (it may be the state's own, which is reset here)
  std::array<Obstacle, kMaxObstacles> obs = s.obstacles;
  int obsCount = s.obstacleCount;
  s = State{};
  s.obstacles = obs;
  s.obstacleCount = obsCount;
  s.active = true;
  s.start = start;
  buildBody(s);
  for (int i = 0; i < kParts; ++i) {
    Part& p = s.now[static_cast<size_t>(i)];
    const Matrix& m = start.bones[static_cast<size_t>(i)];
    p.q = fromMatrix(m);
    p.x = add(Vector3{m.m12, m.m13, m.m14}, rot(p.q, s.def[static_cast<size_t>(i)].com));
  }
  // moving as the body did, turning as it turned, each limb with its own
  // swing on top of it
  const Vector3 c = centreOfMass(s);
  s.com0 = c;
  const Vector3 spin{0.0f, start.spin, 0.0f};
  for (int i = 0; i < kParts; ++i) {
    Part& p = s.now[static_cast<size_t>(i)];
    p.v = add(start.vel, cross(spin, sub(p.x, c)));
    p.w = spin;
    if (start.earlierBy <= 0.0f) continue;
    const Matrix& m = start.earlier[static_cast<size_t>(i)];
    const Quaternion was = fromMatrix(m);
    const Vector3 at = add(Vector3{m.m12, m.m13, m.m14}, rot(was, s.def[static_cast<size_t>(i)].com));
    p.v = add(p.v, scl(sub(p.x, at), 1.0f / start.earlierBy));
    p.w = add(p.w, scl(logq(qmul(p.q, conj(was))), 1.0f / start.earlierBy));
  }
  s.before = s.now;
  keepPose(s);
  // A low contact on a body on the move catches the legs it reaches: they
  // lose the speed of the run (he trips over it, the run carrying the rest
  // of him on over them). Unless it comes from behind much faster than he
  // goes: that one takes the legs on ahead of him, as any low contact does
  // to a man standing: his feet taken from the grass, whatever the way it
  // goes, he comes down where he is, the other way.
  const float low = std::clamp((0.45f - start.pushHeight) / 0.2f, 0.0f, 1.0f);
  const float run = std::hypot(start.vel.x, start.vel.z);
  const float ahead = run > 0.3f ? (start.push.x * start.vel.x + start.push.z * start.vel.z) / (run * run) : 1.0f;
  const float caught = 1.0f - std::clamp((ahead - 0.5f) / 0.4f, 0.0f, 1.0f);
  s.trip = low * std::clamp(run / 4.0f, 0.0f, 1.0f) * caught;
  s.swept = low * std::clamp(len(start.push) / 0.6f, 0.0f, 1.0f) * (1.0f - s.trip);
  if (s.trip > 0.0f) {
    const float y = contactY(start.pushHeight);
    for (auto& p : s.now) {
      float d = (p.x.y - y) / kHitSpread;
      float k = s.trip * std::exp(-d * d);
      p.v.x -= k * p.v.x;
      p.v.z -= k * p.v.z;
      p.w = scl(p.w, 1.0f - k);
    }
  }
  // the way he will go down, as far as it can be told yet: with the run,
  // and with a high push, its way; a low one takes the feet, the rest
  // goes the other way over them
  Vector3 d = add(scl(start.vel, 0.5f + 0.5f * s.trip),
                  scl(start.push, (2.2f * std::clamp(start.pushHeight, 0.0f, 1.0f) - 0.6f) * (1.0f - s.trip) + s.trip));
  Vector3 fwd = rot(s.now[kPelvis].q, {0.0f, 0.0f, 1.0f}), left = rot(s.now[kPelvis].q, {1.0f, 0.0f, 0.0f});
  Vector3 b{dot(d, left), 0.0f, dot(d, fwd)};
  float bl = len(b);
  s.brace = bl > 1e-3f ? scl(b, 1.0f / bl) : Vector3{0.0f, 0.0f, 1.0f};
}

void advance(State& s, float t) {
  if (!s.active) return;
  if (t < s.t - 0.5f * kStep) begin(s, s.start);  // back in time: from the beginning again
  t = std::min(t, s.t + 4.0f);
  while (s.t + kStep <= t + 1e-6f) {
    if (s.asleep && settling(s)) s.asleep = false;  // (up to get ready to get up)
    if (s.asleep) {
      s.before = s.now;
      s.t += kStep;
      continue;
    }
    step(s, t);
  }
}

void bones(const State& s, float t, std::array<Matrix, kParts>& out) {
  float f = std::clamp((t - (s.t - kStep)) / kStep, 0.0f, 1.0f);
  for (int i = 0; i < kParts; ++i) {
    const Part& a = s.before[static_cast<size_t>(i)];
    const Part& b = s.now[static_cast<size_t>(i)];
    Quaternion qb = b.q;
    if (a.q.x * qb.x + a.q.y * qb.y + a.q.z * qb.z + a.q.w * qb.w < 0.0f) qb = {-qb.x, -qb.y, -qb.z, -qb.w};
    Quaternion q = qnorm({a.q.x + (qb.x - a.q.x) * f, a.q.y + (qb.y - a.q.y) * f, a.q.z + (qb.z - a.q.z) * f,
                          a.q.w + (qb.w - a.q.w) * f});
    Vector3 x = lerp(a.x, b.x, f);
    out[static_cast<size_t>(i)] = toMatrix(q, sub(x, rot(q, s.def[static_cast<size_t>(i)].com)));
  }
}

Vector3 centreOfMass(const State& s) {
  Vector3 c{};
  float m = 0.0f;
  for (int i = 0; i < kParts; ++i) {
    float mi = 1.0f / s.def[static_cast<size_t>(i)].invMass;
    c = add(c, scl(s.now[static_cast<size_t>(i)].x, mi));
    m += mi;
  }
  return m > 0.0f ? scl(c, 1.0f / m) : c;
}

bool onBack(const State& s) { return rot(s.now[kSpine].q, {0.0f, 0.0f, 1.0f}).y > 0.0f; }

float lowest(const State& s) {
  float low = 1e9f;
  for (int i = 0; i < kParts; ++i) {
    const Part& p = s.now[static_cast<size_t>(i)];
    const PartDef& d = s.def[static_cast<size_t>(i)];
    for (int k = 0; k < d.sphereCount; ++k) {
      const Sphere& sp = d.spheres[static_cast<size_t>(k)];
      low = std::min(low, sphereCentre(p, d, sp).y - sp.r);
    }
  }
  return low;
}

float jointGap(const State& s) {
  float worst = 0.0f;
  for (int c = 0; c < kParts; ++c) {
    const PartDef& dc = s.def[static_cast<size_t>(c)];
    if (dc.parent < 0) continue;
    const Part& a = s.now[static_cast<size_t>(dc.parent)];
    const Part& b = s.now[static_cast<size_t>(c)];
    const Vector3 at = add(a.x, rot(a.q, sub(dc.joint, s.def[static_cast<size_t>(dc.parent)].com)));
    const Vector3 gap = sub(at, sub(b.x, rot(b.q, dc.com)));
    worst = std::max(worst, dot(gap, gap));
  }
  return std::sqrt(worst);
}

float jointExcess(const State& s) {
  float worst = 0.0f;
  for (int c = 0; c < kParts; ++c) {
    if (s.def[static_cast<size_t>(c)].parent >= 0) worst = std::max(worst, pastRange(s, c) - s.bent[static_cast<size_t>(c)]);
  }
  return worst;
}

}  // namespace rsf::render::ragdoll
