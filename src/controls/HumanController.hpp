#pragma once
#include <vector>

#include "controls/Bindings.hpp"
#include "match/Match.hpp"

namespace rsf::controls {

// Where the mouse points in the match world.
struct AimInfo {
  Vector2 ground{0.0f, 0.0f};     // point on the pitch under the cursor
  bool groundValid = false;
  Vector3 goalPlane{0.0f, 0.0f, 0.0f};  // cursor on the plane of the goal being attacked (penalties)
  bool goalValid = false;
  float cameraYaw = 0.0f;         // direction the camera looks at (XZ plane), for camera-relative movement
};

// Turns keyboard + mouse input into commands for the selected player:
// movement relative to the camera, kicks charged by holding the button
// (power), aim with the cursor, passes to the teammate nearest to the
// cursor, defensive actions and set pieces.
class HumanController {
 public:
  // Reads the input of one rendered frame.
  void frame(rsf::match::Match& m, const ControlMap& map, const AimInfo& aim, float dt, bool inputEnabled);
  // Command for one simulation step (one-shot actions are consumed).
  rsf::match::PlayerCommand commandForStep(rsf::match::Match& m);
  void reset();

  // ---- HUD feedback ----
  bool charging() const { return charging_; }
  float power() const;
  Cmd chargingCmd() const { return chargeCmd_; }
  int previewReceiver() const { return preview_; }
  Vector2 aimPoint() const { return aim_.ground; }
  bool aimValid() const { return aim_.groundValid; }
  const AimInfo& aim() const { return aim_; }
  bool pressing() const { return press_; }

  // ---- direct free kick within shooting range, the taker at his mark ----
  // The cursor aims on the goal, the movement keys choose the spin (left /
  // right: curl, up: dip over the wall, down: a floated ball), the shot
  // button charges the power; the preview is the kick without its error.
  // Aiming lasts until the kick: during the run-up nothing changes and there
  // is no preview.
  bool freeKickAiming() const { return fkAim_; }
  float freeKickCurl() const { return fkCurl_; }   // -1..1, + bends to the kicker's right
  float freeKickDip() const { return fkDip_; }     // -1..1, + topspin dip, - backspin float
  Vector3 freeKickTarget() const { return fkTarget_; }  // aim point on the plane of the goal
  const std::vector<Vector3>& freeKickPath() const { return fkPath_; }
  // The shot the taker would strike with `power` (finesse / low: modifiers).
  rsf::match::KickOrder freeKickOrder(const rsf::match::Match& m, float power, bool finesse, bool low) const;

  // ---- scripted input (the screenshot tour, tests) ----
  // The spin of the free kick being aimed (-1..1 each), as the keys set it.
  void setFreeKickSpin(float curl, float dip);
  // A kick as if its button had been held to `power` and released now (with
  // the modifiers given): taken at the next simulation step it can be.
  void orderKick(Cmd which, float power, bool finesse = false, bool low = false);

 private:
  rsf::match::KickOrder buildOrder(rsf::match::Match& m, Cmd which, float power) const;
  int chooseReceiver(const rsf::match::Match& m, int self, Vector2 aim) const;
  bool canKickNow(const rsf::match::Match& m) const;

  AimInfo aim_;
  Vector2 move_{0.0f, 0.0f};
  bool sprint_ = false;
  bool charging_ = false;
  Cmd chargeCmd_ = Cmd::Shoot;
  float chargeTime_ = 0.0f;
  bool kickLatched_ = false;
  Cmd latchedCmd_ = Cmd::Shoot;
  float latchedPower_ = 0.0f;
  bool latchFinesse_ = false, latchLow_ = false, latchChip_ = false;
  bool tackleLatched_ = false;
  bool slideLatched_ = false;
  bool press_ = false;
  bool jockey_ = false;
  bool shield_ = false;
  int preview_ = -1;
  bool fkAim_ = false;
  float fkCurl_ = 0.0f, fkDip_ = 0.0f;
  Vector3 fkTarget_{0.0f, 1.3f, 0.0f};
  std::vector<Vector3> fkPath_;
  rsf::match::KickOrder fkPathOrder_{};  // what the preview was worked out for
  Vector3 fkPathBall_{0.0f, 0.0f, 0.0f};
  bool fkPathValid_ = false;
};

}  // namespace rsf::controls
