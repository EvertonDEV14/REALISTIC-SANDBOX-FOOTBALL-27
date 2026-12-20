#include "render/MatchCamera.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include "match/Match.hpp"
#include "raymath.h"

namespace rsf::render {

const char* cameraStyleLabel(int style) {
  switch (style) {
    case 1: return "Alta";
    case 2: return "Próxima";
    default: return "Transmissão";
  }
}

namespace {
float expK(float rate, float dt) { return 1.0f - std::exp(-rate * std::max(0.0f, dt)); }

float smooth01(float x) {
  x = std::clamp(x, 0.0f, 1.0f);
  return x * x * (3.0f - 2.0f * x);
}

// Where the ball will be in t seconds (gravity only; enough for framing).
Vector3 ballAhead(Vector3 p, Vector3 v, float t) {
  Vector3 q{p.x + v.x * t, p.y + v.y * t - 4.9f * t * t, p.z + v.z * t};
  q.y = std::max(q.y, 0.11f);
  return q;
}

struct Fit {
  Vector3 pos, target;
};

// The closest camera looking along (yaw, pitch) (radians; yaw on the ground,
// pitch downwards) that shows every point inside `safe` (screen fractions),
// centred in it. For a fixed direction each point limits the camera's
// sideways and vertical place to an interval that widens as the camera moves
// back, so the closest distance is found by bisection.
Fit fitView(float yaw, float pitch, float fovy, float aspect, const Vector3* pts, int n, Rectangle safe) {
  Vector3 f{std::cos(pitch) * std::cos(yaw), -std::sin(pitch), std::cos(pitch) * std::sin(yaw)};
  Vector3 r = Vector3Normalize(Vector3CrossProduct(f, Vector3{0.0f, 1.0f, 0.0f}));
  Vector3 u = Vector3CrossProduct(r, f);
  float ty = std::tan(fovy * 0.5f * DEG2RAD), tx = ty * std::max(0.2f, aspect);
  // safe area in normalised device coordinates (y upwards)
  float ax0 = 2.0f * safe.x - 1.0f, ax1 = 2.0f * (safe.x + safe.width) - 1.0f;
  float ay0 = 1.0f - 2.0f * (safe.y + safe.height), ay1 = 1.0f - 2.0f * safe.y;
  std::array<Vector3, 16> q{};
  n = std::clamp(n, 1, static_cast<int>(q.size()));
  float zNear = 1e9f, zSum = 0.0f;
  for (int i = 0; i < n; ++i) {
    q[i] = Vector3{Vector3DotProduct(pts[i], r), Vector3DotProduct(pts[i], u), Vector3DotProduct(pts[i], f)};
    zNear = std::min(zNear, q[i].z);
    zSum += q[i].z;
  }
  float crLo = 0, crHi = 0, cuLo = 0, cuHi = 0;
  auto fits = [&](float cf) {
    crLo = cuLo = -1e9f;
    crHi = cuHi = 1e9f;
    for (int i = 0; i < n; ++i) {
      float z = q[i].z - cf;
      crLo = std::max(crLo, q[i].x - ax1 * tx * z);
      crHi = std::min(crHi, q[i].x - ax0 * tx * z);
      cuLo = std::max(cuLo, q[i].y - ay1 * ty * z);
      cuHi = std::min(cuHi, q[i].y - ay0 * ty * z);
    }
    return crLo <= crHi && cuLo <= cuHi;
  };
  float hi = zNear - 4.0f;  // the nearest point at least 4 m in front
  float lo = hi - 600.0f;
  if (!fits(hi)) {
    for (int it = 0; it < 40; ++it) {
      float mid = 0.5f * (lo + hi);
      if (fits(mid)) lo = mid;
      else hi = mid;
    }
    hi = lo;
    fits(hi);
  }
  float cr = 0.5f * (crLo + crHi), cu = 0.5f * (cuLo + cuHi), cf = hi;
  Vector3 pos = Vector3Add(Vector3Add(Vector3Scale(r, cr), Vector3Scale(u, cu)), Vector3Scale(f, cf));
  float depth = std::max(4.0f, zSum / static_cast<float>(n) - cf);
  return Fit{pos, Vector3Add(pos, Vector3Scale(f, depth))};
}
}  // namespace

Vector3 screenPoint(const Camera3D& cam, Vector3 p, float aspect) {
  Vector3 f = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
  Vector3 r = Vector3Normalize(Vector3CrossProduct(f, cam.up));
  Vector3 u = Vector3CrossProduct(r, f);
  Vector3 v = Vector3Subtract(p, cam.position);
  float z = Vector3DotProduct(v, f);
  float ty = std::tan(cam.fovy * 0.5f * DEG2RAD), tx = ty * std::max(0.2f, aspect);
  float zz = std::fabs(z) > 1e-4f ? z : 1e-4f;
  return Vector3{0.5f + 0.5f * Vector3DotProduct(v, r) / (zz * tx), 0.5f - 0.5f * Vector3DotProduct(v, u) / (zz * ty), z};
}

void MatchCamera::smoothNextChange(float seconds) {
  if (!initialized_ || seconds <= 0.0f) return;
  from_ = cam_;
  changeTime_ = 0.0f;
  changeLength_ = seconds;
}

void MatchCamera::blend(Vector3 pos, Vector3 target, float fovy, float rate, float dt) {
  goalPos_ = pos;
  goalTarget_ = target;
  goalFov_ = fovy;
  if (!initialized_) {
    snap();
    return;
  }
  // the shot's own camera: a cut (rate 0) or a smooth follow of its framing
  float k = rate <= 0.0f ? 1.0f : expK(rate, dt);
  live_.position = Vector3Lerp(live_.position, goalPos_, k);
  live_.target = Vector3Lerp(live_.target, goalTarget_, k);
  live_.fovy += (goalFov_ - live_.fovy) * k;
  if (changing()) {
    // a smooth change of shot: from where the camera was, starting and
    // ending gently, to the new shot (which may itself be moving); the
    // camera travels in a straight line and turns at an even rate
    changeTime_ = std::min(changeLength_, changeTime_ + std::max(0.0f, dt));
    float s = smooth01(changeTime_ / changeLength_);
    Vector3 fd = Vector3Subtract(from_.target, from_.position), ld = Vector3Subtract(live_.target, live_.position);
    float fl = std::max(0.01f, Vector3Length(fd)), ll = std::max(0.01f, Vector3Length(ld));
    Vector3 fn = Vector3Scale(fd, 1.0f / fl), ln = Vector3Scale(ld, 1.0f / ll);
    cam_.position = Vector3Lerp(from_.position, live_.position, s);
    if (Vector3DotProduct(fn, ln) > -0.95f) {
      Quaternion turn = QuaternionSlerp(QuaternionIdentity(), QuaternionFromVector3ToVector3(fn, ln), s);
      cam_.target = Vector3Add(cam_.position, Vector3Scale(Vector3RotateByQuaternion(fn, turn), fl + (ll - fl) * s));
    } else {
      cam_.target = Vector3Lerp(from_.target, live_.target, s);
    }
    cam_.fovy = from_.fovy + (live_.fovy - from_.fovy) * s;
  } else {
    cam_.position = live_.position;
    cam_.target = live_.target;
    cam_.fovy = live_.fovy;
  }
}

void MatchCamera::snap() {
  live_.position = goalPos_;
  live_.target = goalTarget_;
  live_.fovy = goalFov_;
  cam_ = live_;
  cam_.up = live_.up = {0.0f, 1.0f, 0.0f};
  cam_.projection = live_.projection = CAMERA_PERSPECTIVE;
  changeTime_ = changeLength_ = 0.0f;  // a cut ends a smooth change
  initialized_ = true;
}

void MatchCamera::styleAngles(float* elevDeg, float* fovDeg, float* distance) const {
  float h = std::clamp(prefs_.height, 0.0f, 1.0f), z = std::clamp(prefs_.zoom, 0.0f, 1.0f);
  // distance to the action and elevation angle of each style
  switch (prefs_.style) {
    case 1: *distance = 60.0f + 28.0f * (1.0f - z); *elevDeg = 30.0f + 14.0f * h; *fovDeg = 21.0f; break;   // alta (tele)
    case 2: *distance = 18.0f + 12.0f * (1.0f - z); *elevDeg = 18.0f + 14.0f * h; *fovDeg = 40.0f; break;   // próxima
    default: *distance = 30.0f + 24.0f * (1.0f - z); *elevDeg = 22.0f + 14.0f * h; *fovDeg = 30.0f; break;  // transmissão
  }
}

void MatchCamera::follow(const match::Match& m, Vector3 ball, Vector3 ballVel, Vector2 focus, bool hasFocus, float dt,
                         float reachX) {
  bool wasFollowing = mode_ == CamMode::Follow;
  mode_ = CamMode::Follow;
  Vector3 want{ball.x + std::clamp(ballVel.x * 0.45f, -9.0f, 9.0f), 0.0f,
               ball.z + std::clamp(ballVel.z * 0.3f, -5.0f, 5.0f)};
  if (hasFocus) {
    want.x += (focus.x - want.x) * 0.22f;
    want.z += (focus.y - want.z) * 0.22f;
  }
  if (m.phase() == match::Phase::Restart) {
    const auto& r = m.restart;
    if (r.kind == match::RestartKind::FreeKick || r.kind == match::RestartKind::IndirectFreeKick) {
      float goalX = r.spot.x > 0 ? 52.5f : -52.5f;
      if (std::fabs(goalX - r.spot.x) < 35.0f) want.x = r.spot.x + (goalX - r.spot.x) * 0.4f;
    }
  }
  want.x = std::clamp(want.x, -reachX, reachX);
  want.z = std::clamp(want.z, -26.0f, 24.0f);
  float rate = 1.5f + 3.0f * prefs_.speed;
  if (!initialized_ || !wasFollowing) smoothFocus_ = want;
  else smoothFocus_ = Vector3Lerp(smoothFocus_, want, expK(rate, dt));

  float dist, elev, fov;
  styleAngles(&elev, &fov, &dist);
  float H = dist * std::sin(elev * DEG2RAD), back = dist * std::cos(elev * DEG2RAD);
  zoomBlend_ += ((zoomToggle_ ? 1.0f : 0.0f) - zoomBlend_) * expK(4.0f, dt);
  float closer = 1.0f - 0.3f * zoomBlend_;
  if (m.phase() == match::Phase::GoalPause) closer *= 0.85f;
  H *= closer;
  back *= closer;
  // Like a camera in the main stand: it tracks the play sideways, moves only part
  // of the way towards the far touchline (steeper view near us, flatter far away)
  // and zooms so the players keep the same size on screen wherever the ball is.
  Vector3 target{smoothFocus_.x, 0.6f, smoothFocus_.z * 0.9f};
  Vector3 pos{smoothFocus_.x * 0.86f, H, smoothFocus_.z * 0.62f + back};
  float nominal = std::sqrt(H * H + back * back);
  float actual = std::max(1.0f, Vector3Distance(pos, target));
  float zoomFov = 2.0f * std::atan(std::tan(fov * 0.5f * DEG2RAD) * nominal / actual) * RAD2DEG;
  blend(pos, target, zoomFov, wasFollowing ? rate * 2.2f : 0.0f, dt);
}

namespace {

// The penalty as television shows it: from far behind the spot, a little
// above head height, on a long lens: the taker, the ball and the whole goal
// in line, the goal large. The foot of the goal sits just above the middle
// of the picture, the taker's feet near the bottom.
constexpr float kPenaltyBack = 22.0f;    // behind the spot (m)
constexpr float kPenaltyHeight = 4.6f;
constexpr float kPenaltyFov = 15.0f;     // vertical (degrees)
constexpr float kPenaltyGoalFoot = 0.06f;  // the goal line's height on screen (NDC, up)

Vector3 penaltyCamPos(Vector2 spot, float d) { return Vector3{spot.x - d * kPenaltyBack, kPenaltyHeight, spot.y * 0.3f}; }

Vector3 penaltyCamTarget(Vector2 spot, float d) {
  Vector3 pos = penaltyCamPos(spot, d);
  float toGoal = std::fabs(52.5f * d - pos.x);
  float pitch = std::atan2(kPenaltyHeight, toGoal) - std::atan(kPenaltyGoalFoot * std::tan(kPenaltyFov * 0.5f * DEG2RAD));
  return Vector3{pos.x + d * toGoal, pos.y - std::tan(pitch) * toGoal, spot.y * 0.15f};
}

}  // namespace

void MatchCamera::penalty(Vector2 spot, int attackDir, float dt) {
  bool cut = mode_ != CamMode::Penalty;
  mode_ = CamMode::Penalty;
  float d = attackDir >= 0 ? 1.0f : -1.0f;
  blend(penaltyCamPos(spot, d), penaltyCamTarget(spot, d), kPenaltyFov, cut ? 0.0f : 3.0f, dt);
}

void MatchCamera::penaltyFollow(Vector2 spot, int attackDir, Vector3 ball, Vector3 ballVel, float dt) {
  mode_ = CamMode::Penalty;
  float d = attackDir >= 0 ? 1.0f : -1.0f;
  // the place of the penalty camera; its view holds while the ball is within
  // the goal frame and turns to the ball (slightly ahead of it) beyond it
  Vector3 pos = penaltyCamPos(spot, d);
  Vector3 base = penaltyCamTarget(spot, d);
  Vector3 lead = ballAhead(ball, ballVel, 0.12f);
  Vector3 vb = Vector3Normalize(Vector3Subtract(base, pos));
  Vector3 vl = Vector3Normalize(Vector3Subtract(lead, pos));
  float ang = std::acos(std::clamp(Vector3DotProduct(vb, vl), -1.0f, 1.0f));
  float k = smooth01((ang - 0.08f) / 0.10f);  // from the posts (~5 degrees off the goal) to ~10 degrees
  blend(pos, Vector3Lerp(base, lead, k), kPenaltyFov, 5.0f, dt);
}

void MatchCamera::corner(Vector2 spot, Vector2 taker, Vector3 ball, Vector3 ballVel, bool kicked, float aspect, float dt) {
  bool enter = mode_ != CamMode::Corner;
  mode_ = CamMode::Corner;
  float end = spot.x >= 0.0f ? 1.0f : -1.0f, side = spot.y >= 0.0f ? 1.0f : -1.0f;
  float elev, fov, distance;
  styleAngles(&elev, &fov, &distance);
  float pitch = std::max(elev, 28.0f) * DEG2RAD;
  // the goal and the area the ball is crossed into (heads included), then
  // the ball and the taker (head and feet)
  const std::array<Vector3, 8> setup{{{end * 52.5f, 2.44f, 3.66f},
                                      {end * 52.5f, 2.44f, -3.66f},
                                      {end * 47.0f, 0.0f, 9.16f},
                                      {end * 47.0f, 0.0f, -9.16f},
                                      {end * 41.5f, 1.9f, 0.0f},
                                      {spot.x, 0.11f, spot.y},
                                      {taker.x, 1.9f, taker.y},
                                      {taker.x, 0.0f, taker.y}}};
  // A corner on the main camera's side is seen from behind the flag, into the
  // box; a far one across the pitch from the main stand. Both directions are
  // within about 15 degrees of the main camera's. Beyond the goal line the
  // camera would be inside the stand behind the goal, which is then hidden
  // (visibleSectionsFor): it turns towards the main camera's direction until
  // it is in front of the closest stand a stadium can have.
  constexpr float kMaxX = 52.5f + 5.0f;
  float yaw = side > 0.0f ? std::atan2(-spot.y, end * 45.0f - spot.x) : std::atan2(-1.0f, end * 0.25f);
  Fit v = fitView(yaw, pitch, fov, aspect, setup.data(), static_cast<int>(setup.size()), kSetPieceSafeArea);
  for (int i = 0; i < 16 && std::fabs(v.pos.x) > kMaxX; ++i) {
    yaw += (-0.5f * PI - yaw) * 0.2f;
    v = fitView(yaw, pitch, fov, aspect, setup.data(), static_cast<int>(setup.size()), kSetPieceSafeArea);
  }
  if (kicked) {
    // the same direction after the kick: the ball, where it is going and the
    // area where it is contested
    std::array<Vector3, 8> flight{setup[0], setup[1], setup[2], setup[3], setup[4], ball, ballAhead(ball, ballVel, 0.35f),
                                  ballAhead(ball, ballVel, 0.7f)};
    v = fitView(yaw, pitch, fov, aspect, flight.data(), static_cast<int>(flight.size()), kSetPieceSafeArea);
  }
  float over = std::fabs(v.pos.x) - kMaxX;
  if (over > 0.0f) {
    float dx = v.pos.x > 0.0f ? -over : over;
    v.pos.x += dx;
    v.target.x += dx;
  }
  blend(v.pos, v.target, fov, enter ? 0.0f : (kicked ? 4.5f : 3.0f), dt);
}

void MatchCamera::freeKick(Vector2 spot, int attackDir, Vector2 taker, float aspect, float dt) {
  (void)aspect;
  bool enter = mode_ != CamMode::FreeKick;
  mode_ = CamMode::FreeKick;
  float d = attackDir >= 0 ? 1.0f : -1.0f;
  const float goalX = 52.5f * d;
  // As a broadcast frames a free kick: from behind the ball on its line to
  // the middle of the goal, high enough to see the wall and the goal over it,
  // the ball low in the middle of the picture and the taker whole at his
  // mark, to the side (the camera a little over to his side, so that he is
  // not between it and the wall).
  float gx = goalX - spot.x, gz = -spot.y;
  float gl = std::sqrt(gx * gx + gz * gz);
  Vector2 to = gl > 1e-3f ? Vector2{gx / gl, gz / gl} : Vector2{d, 0.0f};
  Vector2 right{-to.y, to.x};  // the kicker's right looking at the goal
  float takerSide = (taker.x - spot.x) * right.x + (taker.y - spot.y) * right.y >= 0.0f ? 1.0f : -1.0f;
  const float back = 12.5f, height = 4.4f, aside = 0.3f, fov = 38.0f;
  Vector3 pos{spot.x - to.x * back + right.x * aside * takerSide, height, spot.y - to.y * back + right.y * aside * takerSide};
  // looking at the middle of the goal, pitched down so that the ball sits a
  // little under the middle of the picture (the taker's feet over the
  // free-kick panel)
  float yaw = std::atan2(-pos.z, goalX - pos.x);
  Vector3 fl{std::cos(yaw), 0.0f, std::sin(yaw)};
  float ahead = (spot.x - pos.x) * fl.x + (spot.y - pos.z) * fl.z;
  float below = std::atan2(height - 0.11f, std::max(1.0f, ahead));
  float pitch = below - std::atan(0.24f * std::tan(fov * 0.5f * DEG2RAD));
  Vector3 f{std::cos(pitch) * fl.x, -std::sin(pitch), std::cos(pitch) * fl.z};
  Vector3 target = Vector3Add(pos, Vector3Scale(f, back + 9.15f));  // (at the wall)
  setPiecePos_ = pos;
  setPieceTarget_ = target;
  setPieceFov_ = fov;
  blend(pos, target, fov, enter ? 0.0f : 2.5f, dt);
}

void MatchCamera::freeKickFollow(Vector3 ball, Vector3 ballVel, float dt) {
  mode_ = CamMode::FreeKick;
  // the view holds while the ball is near the line of the aim and turns to it
  // (slightly ahead) when it goes elsewhere: wide, over, back out
  Vector3 lead = ballAhead(ball, ballVel, 0.12f);
  Vector3 vb = Vector3Normalize(Vector3Subtract(setPieceTarget_, setPiecePos_));
  Vector3 vl = Vector3Normalize(Vector3Subtract(lead, setPiecePos_));
  float ang = std::acos(std::clamp(Vector3DotProduct(vb, vl), -1.0f, 1.0f));
  float k = smooth01((ang - 0.12f) / 0.18f);
  Vector3 aim = Vector3Lerp(setPieceTarget_, lead, k);
  blend(setPiecePos_, aim, setPieceFov_, 5.0f, dt);
}

void MatchCamera::shot(Vector3 pos, Vector3 target, float fovy, float rate, float dt, bool xray) {
  mode_ = CamMode::Cinematic;
  shotXray_ = xray;
  blend(pos, target, fovy, rate, dt);
}

float MatchCamera::yaw() const {
  return std::atan2(cam_.target.z - cam_.position.z, cam_.target.x - cam_.position.x);
}

std::array<bool, kSectionCount> MatchCamera::visibleSections(float aspect, const StandVolumes& stands) const {
  return visibleSectionsFor(cam_, aspect, stands, seesThroughStands());
}

bool boxInView(const Camera3D& cam, float aspect, const BoundingBox& box) {
  Vector3 eye = cam.position;
  Vector3 f = Vector3Normalize(Vector3Subtract(cam.target, eye));
  Vector3 r = Vector3CrossProduct(f, cam.up);
  if (Vector3Length(r) < 1e-5f) r = Vector3CrossProduct(f, {0.0f, 0.0f, 1.0f});  // looking straight down or up
  r = Vector3Normalize(r);
  Vector3 u = Vector3CrossProduct(r, f);
  float ty = std::tan(cam.fovy * DEG2RAD * 0.5f), tx = ty * std::max(aspect, 0.1f);
  // planes through the eye facing into the view (left, right, bottom, top),
  // and the near plane; a box is out when all of it is behind one of them
  const Vector3 inward[4] = {Vector3Add(Vector3Scale(f, tx), r), Vector3Subtract(Vector3Scale(f, tx), r),
                             Vector3Add(Vector3Scale(f, ty), u), Vector3Subtract(Vector3Scale(f, ty), u)};
  auto farthest = [&](Vector3 n) {  // the corner of the box furthest along n
    return Vector3{n.x >= 0.0f ? box.max.x : box.min.x, n.y >= 0.0f ? box.max.y : box.min.y, n.z >= 0.0f ? box.max.z : box.min.z};
  };
  for (const Vector3& n : inward)
    if (Vector3DotProduct(n, Vector3Subtract(farthest(n), eye)) < 0.0f) return false;
  constexpr float kNear = 0.25f, kFar = 1600.0f;  // the scene's clip planes (MatchScene::drawScene)
  if (Vector3DotProduct(f, Vector3Subtract(farthest(f), eye)) < kNear) return false;
  // A big box can be out of the view and still on the inner side of every
  // plane (near a corner of the view): it is also out when the whole view
  // (its eight corners) lies beyond one face of the box.
  Vector3 lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f};
  for (float d : {kNear, kFar})
    for (float sx : {-1.0f, 1.0f})
      for (float sy : {-1.0f, 1.0f}) {
        Vector3 c = Vector3Add(eye, Vector3Scale(Vector3Add(f, Vector3Add(Vector3Scale(r, sx * tx), Vector3Scale(u, sy * ty))), d));
        lo = Vector3Min(lo, c);
        hi = Vector3Max(hi, c);
      }
  return !(hi.x < box.min.x || lo.x > box.max.x || hi.y < box.min.y || lo.y > box.max.y || hi.z < box.min.z || lo.z > box.max.z);
}

std::array<bool, kSectionCount> visibleSectionsFor(const Camera3D& cam, float aspect, const StandVolumes& stands, bool xray) {
  std::array<bool, kSectionCount> v;
  v.fill(true);
  for (size_t s = 0; s < v.size(); ++s)
    if (stands.present[s] && !boxInView(cam, aspect, stands.box[s])) v[s] = false;
  if (!xray) return v;
  // the stand the camera is in, above or behind (beyond its first row), with
  // the corners on that side: it would stand between the camera and the pitch
  const float X0 = 52.5f + stands.front, Z0 = 34.0f + stands.front;
  Vector3 p = cam.position;
  auto hide = [&](std::initializer_list<int> s) {
    for (int i : s) v[static_cast<size_t>(i)] = false;
  };
  if (p.z > Z0 - 2.0f) hide({kNear, kCornerNR, kCornerNL});
  if (p.z < -(Z0 - 2.0f)) hide({kFar, kCornerFR, kCornerFL});
  if (p.x > X0 - 2.0f) hide({kRight, kCornerFR, kCornerNR});
  if (p.x < -(X0 - 2.0f)) hide({kLeft, kCornerNL, kCornerFL});
  return v;
}

}  // namespace rsf::render
