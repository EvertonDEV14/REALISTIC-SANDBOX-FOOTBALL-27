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
  // The pointer moved this frame: an aim that follows it (the penalty's) goes
  // where it points; otherwise it stays where the keys left it.
  bool pointerMoved = true;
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
  // The cursor aims on the goal, the movement keys move the point where the
  // foot will meet the ball (the small square in the big one round the
  // ball: on its right side it bends to the left, on its left side to the
  // right, under it a rising ball that goes higher, over it a dipping one,
  // through the middle the straightest and fastest), the shot button
  // charges the power; the preview is the kick without its error. The taker
  // goes to the start of the run-up that strike needs. Aiming lasts until
  // the kick: during the run-up nothing changes and there is no preview.
  bool freeKickAiming() const { return fkAim_; }
  // The point of contact on the ball as the kicker sees it (-1..1 each, the
  // unit disk: x + its right side, y + its top).
  Vector2 freeKickContact() const { return fkContact_; }
  float freeKickCurl() const { return -fkContact_.x; }  // -1..1, + bends to the kicker's right
  float freeKickDip() const { return fkContact_.y; }    // -1..1, + topspin dip, - backspin float
  Vector3 freeKickTarget() const { return fkTarget_; }  // aim point on the plane of the goal
  const std::vector<Vector3>& freeKickPath() const { return fkPath_; }
  // The shot the taker would strike with `power` (finesse / low: modifiers).
  rsf::match::KickOrder freeKickOrder(const rsf::match::Match& m, float power, bool finesse, bool low) const;

  // ---- penalty, the human taker at his mark ----
  // The style (the taker's own to begin with; its key goes through the
  // others for this kick) and the circle round the ball: once he can take
  // it, it grows and shrinks; the size it has when the shot is released
  // decides how true the strike goes (small and green: true; large and red:
  // wide). The aim on the goal follows the mouse as it moves, and the
  // movement keys move it too (no mouse needed); in a stutter it can still
  // be changed while he waits on the keeper.
  bool penaltyTaking() const { return penTake_; }
  rsf::match::PenaltyStyle penaltyStyle() const { return penStyle_; }
  float penaltyRing() const { return penRing_; }          // 0 smallest .. 1 largest
  float penaltyLockedRing() const { return penLocked_; }  // the size at the release, -1 before
  bool penaltyRingLive() const { return penRingOn_; }     // pulsing (he can take it, not ordered yet)
  Vector3 penaltyTarget() const { return penTarget_; }    // aim point on the plane of the goal
  // How long the circle takes to grow, shrink and grow again for a taker of
  // `composure` (0..1): slower for a cool head, quicker late in a tight game.
  static float penaltyRingPeriod(float composure, bool pressure);
  // Its size `t` seconds after it started pulsing: it starts large and is
  // smallest half a period later.
  static float penaltyRingAt(float t, float period);
  float penaltyRingPeriodNow() const { return penPeriod_; }
  // The band a size falls in: 0 green (smallest), 1 yellow, 2 orange, 3 red;
  // its colour, and its name for the HUD.
  static int penaltyRingBand(float size);
  static Color penaltyRingColor(float size);
  static const char* penaltyRingName(float size);
  // The circle's radius on the grass (m) for a size.
  static float penaltyRingRadius(float size) { return 0.3f + 0.85f * size; }
  // The aim on the goal moved for `dt` s by the movement keys (or a stick):
  // `ix` -1..1 to the left / right of the screen, across the goal; `iy`
  // -1..1 down / up. It stays within reach of the goal.
  static Vector3 penaltyAimStep(Vector3 target, float ix, float iy, float cameraYaw, float dt);
  static constexpr float kPenaltyAimAcross = 3.2f;  // m/s across the goal
  static constexpr float kPenaltyAimUp = 1.6f;      // m/s up and down

  // ---- scripted input (the screenshot tour, tests) ----
  // The penalty's style, as its key would choose it (the taker goes to that mark).
  void setPenaltyStyle(rsf::match::Match& m, rsf::match::PenaltyStyle s) {
    penStyle_ = s;
    m.setPenaltyStyle(s);
  }
  // The circle `t` seconds into its pulse (penaltyRingPeriodNow() / 2: the smallest).
  void setPenaltyRingTime(float t);
  // The point of contact of the free kick being aimed (as the keys move it;
  // kept on the ball), or the spin it gives (curl + to the right: struck on
  // the left side of the ball; dip: over or under the middle).
  void setFreeKickContact(Vector2 contact);
  void setFreeKickSpin(float curl, float dip) { setFreeKickContact(Vector2{-curl, dip}); }
  // A kick as if its button had been held to `power` and released now (with
  // the modifiers given): taken at the next simulation step it can be.
  void orderKick(Cmd which, float power, bool finesse = false, bool low = false);
  // The celebration button, as if pressed now (a goal celebrated by the
  // player: Match::celebrationControl). The shot button is it then.
  void celebrate() { celebrateLatched_ = true; }
  // The movement keys held towards `dir` (a direction on the pitch) for
  // `seconds`, with the sprint key or not: a run, as if the keys were down.
  // The keys the player presses still come first; it ends when the input
  // stops (a scene) or with reset().
  void holdMove(Vector2 dir, bool sprint, float seconds);
  bool celebrating() const { return celebrating_; }  // the player moves the scorer of his goal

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
  bool celebrateLatched_ = false;  // the celebration button, for the next step
  Vector2 heldMove_{0.0f, 0.0f};   // holdMove: the direction, the sprint, the time left
  bool heldSprint_ = false;
  float heldFor_ = 0.0f;
  bool celebrating_ = false;
  bool press_ = false;
  bool jockey_ = false;
  bool shield_ = false;
  int preview_ = -1;
  bool fkAim_ = false;
  Vector2 fkContact_{0.0f, 0.0f};
  Vector3 fkTarget_{0.0f, 1.3f, 0.0f};
  std::vector<Vector3> fkPath_;
  rsf::match::KickOrder fkPathOrder_{};  // what the preview was worked out for
  Vector3 fkPathBall_{0.0f, 0.0f, 0.0f};
  bool fkPathValid_ = false;
  bool penTake_ = false;
  bool penRingOn_ = false;
  rsf::match::PenaltyStyle penStyle_ = rsf::match::PenaltyStyle::Normal;
  float penRingTime_ = 0.0f;
  float penRing_ = 1.0f;
  float penPeriod_ = 1.6f;
  float penLocked_ = -1.0f;
  Vector3 penTarget_{0.0f, 1.0f, 0.0f};
};

}  // namespace rsf::controls
