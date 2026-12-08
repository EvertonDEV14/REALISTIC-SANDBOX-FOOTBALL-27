#pragma once
#include <array>

#include "raylib.h"
#include "render/StadiumModel.hpp"

namespace rsf::match {
class Match;
}

namespace rsf::render {

// Player preferences for the match camera (Configurações > Câmera).
struct CameraPrefs {
  int style = 0;        // 0 transmissão (elevated side view), 1 alta (tele, far), 2 próxima (lower and closer)
  float height = 0.5f;  // 0..1
  float zoom = 0.5f;    // 0..1 framing: wide .. close
  float speed = 0.5f;   // 0..1 follow responsiveness
};
inline constexpr int kCameraStyleCount = 3;
const char* cameraStyleLabel(int style);

// What the camera is doing.
enum class CamMode : unsigned char {
  Follow,     // main elevated camera following the play
  Penalty,    // behind the penalty taker, looking at the goal
  Cinematic,  // presentation shots (intro, half time, full time)
};

// Stand sections to draw for a camera: a stand the camera is in, above or
// behind is hidden (standFront: distance of the first row beyond the lines).
std::array<bool, kSectionCount> visibleSectionsFor(const Camera3D& cam, float standFront);

// Smoothed match camera. Everything is driven by the rendered frame time,
// never by the simulation step, so camera speed and framing do not change
// the physics.
class MatchCamera {
 public:
  void setPrefs(const CameraPrefs& p) { prefs_ = p; }
  const CameraPrefs& prefs() const { return prefs_; }
  void setZoomToggle(bool on) { zoomToggle_ = on; }
  bool zoomToggle() const { return zoomToggle_; }

  // Main camera: follows the ball (with look-ahead) and the controlled player.
  void follow(const match::Match& m, Vector3 ball, Vector3 ballVel, Vector2 focus, bool hasFocus, float dt);
  // Penalty camera behind the spot (attackDir: +1 penalty at +X).
  void penalty(Vector2 spot, int attackDir, float dt);
  // Presentation shot: blends to the given framing (rate 0 = cut).
  void shot(Vector3 pos, Vector3 target, float fovy, float rate, float dt);
  void snap();  // jump to the current goal framing (after a cut)

  const Camera3D& camera() const { return cam_; }
  CamMode mode() const { return mode_; }
  float yaw() const;  // direction the camera faces on the ground (atan2(z, x))

  // Stand sections hidden because the camera is in or behind them.
  std::array<bool, kSectionCount> visibleSections(float standFront) const;

 private:
  void blend(Vector3 pos, Vector3 target, float fovy, float rate, float dt);

  CameraPrefs prefs_;
  CamMode mode_ = CamMode::Follow;
  bool zoomToggle_ = false;
  bool initialized_ = false;
  Camera3D cam_{{0.0f, 30.0f, 60.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, 30.0f, CAMERA_PERSPECTIVE};
  Vector3 goalPos_{0.0f, 30.0f, 60.0f}, goalTarget_{0.0f, 0.0f, 0.0f};
  float goalFov_ = 30.0f;
  Vector3 smoothFocus_{0.0f, 0.0f, 0.0f};
  float zoomBlend_ = 0.0f;
};

}  // namespace rsf::render
