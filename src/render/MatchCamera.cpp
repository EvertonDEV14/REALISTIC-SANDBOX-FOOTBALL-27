#include "render/MatchCamera.hpp"

#include <algorithm>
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
}  // namespace

void MatchCamera::blend(Vector3 pos, Vector3 target, float fovy, float rate, float dt) {
  goalPos_ = pos;
  goalTarget_ = target;
  goalFov_ = fovy;
  if (!initialized_ || rate <= 0.0f) {
    snap();
    return;
  }
  float k = expK(rate, dt);
  cam_.position = Vector3Lerp(cam_.position, goalPos_, k);
  cam_.target = Vector3Lerp(cam_.target, goalTarget_, k);
  cam_.fovy += (goalFov_ - cam_.fovy) * k;
  cam_.up = {0.0f, 1.0f, 0.0f};
}

void MatchCamera::snap() {
  cam_.position = goalPos_;
  cam_.target = goalTarget_;
  cam_.fovy = goalFov_;
  cam_.up = {0.0f, 1.0f, 0.0f};
  cam_.projection = CAMERA_PERSPECTIVE;
  initialized_ = true;
}

void MatchCamera::follow(const match::Match& m, Vector3 ball, Vector3 ballVel, Vector2 focus, bool hasFocus, float dt) {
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
    if (r.kind == match::RestartKind::Corner) {  // frame the box the corner goes into
      want.x = r.spot.x * 0.78f;
      want.z = r.spot.y * 0.35f;
    } else if (r.kind == match::RestartKind::FreeKick || r.kind == match::RestartKind::IndirectFreeKick) {
      float goalX = r.spot.x > 0 ? 52.5f : -52.5f;
      if (std::fabs(goalX - r.spot.x) < 35.0f) want.x = r.spot.x + (goalX - r.spot.x) * 0.4f;
    }
  }
  want.x = std::clamp(want.x, -46.0f, 46.0f);
  want.z = std::clamp(want.z, -26.0f, 24.0f);
  float rate = 1.5f + 3.0f * prefs_.speed;
  if (!initialized_ || !wasFollowing) smoothFocus_ = want;
  else smoothFocus_ = Vector3Lerp(smoothFocus_, want, expK(rate, dt));

  float h = std::clamp(prefs_.height, 0.0f, 1.0f), z = std::clamp(prefs_.zoom, 0.0f, 1.0f);
  // distance to the action and elevation angle of each style
  float dist, elev, fov;
  switch (prefs_.style) {
    case 1: dist = 60.0f + 28.0f * (1.0f - z); elev = 30.0f + 14.0f * h; fov = 21.0f; break;   // alta (tele)
    case 2: dist = 18.0f + 12.0f * (1.0f - z); elev = 18.0f + 14.0f * h; fov = 40.0f; break;   // próxima
    default: dist = 30.0f + 24.0f * (1.0f - z); elev = 22.0f + 14.0f * h; fov = 30.0f; break;  // transmissão
  }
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

void MatchCamera::penalty(Vector2 spot, int attackDir, float dt) {
  bool cut = mode_ != CamMode::Penalty;
  mode_ = CamMode::Penalty;
  float d = attackDir >= 0 ? 1.0f : -1.0f;
  float goalX = 52.5f * d;
  Vector3 pos{spot.x - d * 16.0f, 8.5f, spot.y * 0.3f};
  Vector3 target{goalX - d * 5.0f, 1.2f, spot.y * 0.15f};
  blend(pos, target, 36.0f, cut ? 0.0f : 3.0f, dt);
}

void MatchCamera::shot(Vector3 pos, Vector3 target, float fovy, float rate, float dt) {
  mode_ = CamMode::Cinematic;
  blend(pos, target, fovy, rate, dt);
}

float MatchCamera::yaw() const {
  return std::atan2(cam_.target.z - cam_.position.z, cam_.target.x - cam_.position.x);
}

std::array<bool, kSectionCount> MatchCamera::visibleSections(float standFront) const { return visibleSectionsFor(cam_, standFront); }

std::array<bool, kSectionCount> visibleSectionsFor(const Camera3D& cam, float standFront) {
  std::array<bool, kSectionCount> v;
  v.fill(true);
  const float X0 = 52.5f + standFront, Z0 = 34.0f + standFront;
  Vector3 p = cam.position;
  Vector3 f = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
  auto hide = [&](std::initializer_list<int> s) {
    for (int i : s) v[static_cast<size_t>(i)] = false;
  };
  // inside or above a stand, or the stand is behind the camera
  if (p.z > Z0 - 2.0f || (p.z > 16.0f && f.z < -0.35f)) hide({kNear, kCornerNR, kCornerNL});
  if (p.z < -(Z0 - 2.0f) || (p.z < -16.0f && f.z > 0.35f)) hide({kFar, kCornerFR, kCornerFL});
  if (p.x > X0 - 2.0f || (p.x > 30.0f && f.x < -0.5f)) hide({kRight, kCornerFR, kCornerNR});
  if (p.x < -(X0 - 2.0f) || (p.x < -30.0f && f.x > 0.5f)) hide({kLeft, kCornerNL, kCornerFL});
  return v;
}

}  // namespace rsf::render
