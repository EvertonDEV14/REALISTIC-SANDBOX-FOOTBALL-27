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
  Penalty,    // behind the penalty taker, looking at the goal (then at the ball)
  Corner,     // a corner: the taker, the ball and the box, then the cross
  FreeKick,   // behind the ball of a free kick within shooting range, looking at the goal
  Cinematic,  // presentation shots (intro, half time, full time)
};

// Part of the screen the set-piece cameras keep their subject in, clear of
// the HUD (scoreboard at the top; player panels, radar and the restart hint
// at the bottom), as fractions of the width and height.
inline constexpr Rectangle kSetPieceSafeArea{0.06f, 0.14f, 0.88f, 0.56f};

// Where p appears in a camera's image: x, y from 0 (left / top) to 1 (right /
// bottom), z the distance in front of the camera (negative: behind it).
Vector3 screenPoint(const Camera3D& cam, Vector3 p, float aspect);

// True when some of `box` can be in the image of `cam` (aspect = width /
// height): the box is not wholly behind the camera or off one side of it.
bool boxInView(const Camera3D& cam, float aspect, const BoundingBox& box);

// Stand sections to draw for a camera whose image is `aspect` wide:
//  - never one wholly outside the image (behind the camera, off a side): the
//    same picture for less work;
//  - with `xray` (the cameras of play, which look at the pitch from where a
//    stand would be: the main camera over the near stand, a camera behind a
//    goal), also not the stand the camera is in, above or behind, nor its
//    corners, so the pitch is never hidden behind it;
//  - without it (composed shots: the presentation's aerial views, the
//    walk-out), every stand in the image, whatever the distance or height.
std::array<bool, kSectionCount> visibleSectionsFor(const Camera3D& cam, float aspect, const StandVolumes& stands, bool xray);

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
  // It looks no further along the pitch than `reachX` from the middle (a
  // goal kick's preparation lets it look behind the goal).
  void follow(const match::Match& m, Vector3 ball, Vector3 ballVel, Vector2 focus, bool hasFocus, float dt,
              float reachX = 46.0f);
  // Penalty camera behind the spot (attackDir: +1 penalty at +X).
  void penalty(Vector2 spot, int attackDir, float dt);
  // The same camera after the kick: it stays in place and turns to keep the
  // ball in view when it leaves the goal frame (wide, over, a rebound).
  void penaltyFollow(Vector2 spot, int attackDir, Vector3 ball, Vector3 ballVel, float dt);
  // Corner at `spot`. Before the kick: the ball, the taker (at `taker`) and
  // the box he crosses into; after it: the ball and the area where it lands.
  // The view stays within ~15 degrees of the main camera's direction, so the
  // controls (relative to the camera) keep their sense.
  void corner(Vector2 spot, Vector2 taker, Vector3 ball, Vector3 ballVel, bool kicked, float aspect, float dt);
  // Free kick within shooting range at `spot` (attackDir: +1 towards +X):
  // low behind the ball along the line to the goal, closer than the main
  // camera, with the ball, the taker at his mark (`taker`), the wall and the
  // goal in view.
  void freeKick(Vector2 spot, int attackDir, Vector2 taker, float aspect, float dt);
  // The same camera after the kick: it stays where it was and turns to keep
  // the ball (a little ahead of it) in view.
  void freeKickFollow(Vector3 ball, Vector3 ballVel, float dt);
  // Presentation shot: blends to the given framing (rate 0 = cut). Stands in
  // the image are all drawn unless `xray` (a shot from where the main camera
  // is, over a stand: see visibleSectionsFor).
  void shot(Vector3 pos, Vector3 target, float fovy, float rate, float dt, bool xray = false);
  void snap();  // jump to the current goal framing (after a cut)
  // The next change of framing is a smooth move of `seconds` (easing in and
  // out from the camera as it is now) instead of a cut, e.g. back to the main
  // camera after a set piece. A snap() ends it.
  void smoothNextChange(float seconds);
  bool changing() const { return changeTime_ < changeLength_; }

  const Camera3D& camera() const { return cam_; }
  CamMode mode() const { return mode_; }
  float yaw() const;  // direction the camera faces on the ground (atan2(z, x))

  // Stand sections to draw for the camera as it is (visibleSectionsFor; the
  // cameras of play see through the stand they are over).
  std::array<bool, kSectionCount> visibleSections(float aspect, const StandVolumes& stands) const;
  bool seesThroughStands() const { return mode_ != CamMode::Cinematic || shotXray_; }

 private:
  void blend(Vector3 pos, Vector3 target, float fovy, float rate, float dt);
  void styleAngles(float* elevDeg, float* fovDeg, float* distance) const;

  CameraPrefs prefs_;
  CamMode mode_ = CamMode::Follow;
  bool shotXray_ = false;  // a composed shot that sees through stands (shot())
  bool zoomToggle_ = false;
  bool initialized_ = false;
  // cam_ is what is shown; live_ the framing of the current shot. They are
  // the same except during a smooth change, which eases from `from_` to live_.
  Camera3D cam_{{0.0f, 30.0f, 60.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, 30.0f, CAMERA_PERSPECTIVE};
  Camera3D live_ = cam_;
  Camera3D from_ = cam_;
  float changeTime_ = 0.0f, changeLength_ = 0.0f;
  Vector3 goalPos_{0.0f, 30.0f, 60.0f}, goalTarget_{0.0f, 0.0f, 0.0f};
  float goalFov_ = 30.0f;
  Vector3 smoothFocus_{0.0f, 0.0f, 0.0f};
  Vector3 setPiecePos_{0.0f, 0.0f, 0.0f}, setPieceTarget_{0.0f, 0.0f, 0.0f};  // free-kick framing before the kick
  float setPieceFov_ = 36.0f;
  float zoomBlend_ = 0.0f;
};

}  // namespace rsf::render
