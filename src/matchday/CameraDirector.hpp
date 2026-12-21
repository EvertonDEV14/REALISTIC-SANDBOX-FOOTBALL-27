// Which camera the match shows (Etapa 2.5, item 10): the main camera, or the
// set-piece cameras of corners and penalties, each with its own states, the
// moments it changes and how (a cut or a smooth move).
#pragma once

#include "match/Match.hpp"
#include "raylib.h"
#include "render/MatchCamera.hpp"

namespace rsf::matchday {

enum class CameraShot : unsigned char {
  Play,           // main camera following the play (a penalty's preparation too: the taker walks up)
  CornerSetup,    // the taker, the ball and the box while the corner is prepared
  CornerFlight,   // the cross and the area where it is contested
  PenaltyAim,     // taker at the ball: behind him, looking at the goal; the kick
  PenaltyFlight,  // the ball after the kick, wherever it goes
  PenaltyResult,  // goal, save or miss, held for a moment before going back to play
  FreeKickAim,    // free kick within shooting range: behind the ball, looking at the goal (the taker at his mark, the run-up)
  FreeKickFlight, // the ball after the kick, from the same place, until the situation is settled
};
const char* cameraShotLabel(CameraShot s);

// What the director needs from the rendered frame (interpolated positions).
struct CameraInputs {
  Vector3 ball{0.0f, 0.0f, 0.0f};
  Vector3 ballVel{0.0f, 0.0f, 0.0f};
  Vector2 focus{0.0f, 0.0f};  // controlled player (or the ball carrier)
  bool hasFocus = false;
  Vector2 taker{0.0f, 0.0f};  // the restart taker, when there is one
  float aspect = 16.0f / 9.0f;
};

class CameraDirector {
 public:
  // Picks the shot for this frame and moves the camera.
  void update(const match::Match& m, render::MatchCamera& cam, const CameraInputs& in, float dt);
  // Back to the main camera's shot with nothing pending: a scene of the
  // presentation (matchday/Cinematics) had the camera, what it was showing
  // is over; the next update picks the shot again from the match.
  void reset() {
    shot_ = CameraShot::Play;
    time_ = 0.0f;
    frozen_ = false;
    cut_ = false;
  }
  CameraShot shot() const { return shot_; }
  bool penaltyView() const {
    return shot_ == CameraShot::PenaltyAim || shot_ == CameraShot::PenaltyFlight || shot_ == CameraShot::PenaltyResult;
  }
  bool freeKickView() const { return shot_ == CameraShot::FreeKickAim || shot_ == CameraShot::FreeKickFlight; }
  Vector2 penaltySpot() const { return penaltySpot_; }
  int penaltyDir() const { return penaltyDir_; }

 private:
  void enter(CameraShot s, const match::Match& m, render::MatchCamera& cam);

  CameraShot shot_ = CameraShot::Play;
  float time_ = 0.0f;     // seconds in the current shot
  float hold_ = 0.0f;     // how long the penalty result is shown
  float touched_ = -1.0f; // corner: when somebody other than the taker reached the ball
  Vector2 spot_{0.0f, 0.0f};
  Vector2 takerSpot_{0.0f, 0.0f};
  int taker_ = -1;
  int fkDir_ = 1;          // the free kick's attacking direction
  float fkSettled_ = -1.0f;  // free-kick flight: when the situation was settled (a goal, out, in the keeper's hands)
  Vector2 penaltySpot_{0.0f, 0.0f};
  int penaltyDir_ = 1;
  Vector3 ball_{0.0f, 0.0f, 0.0f};  // ball followed by the penalty camera (kept when it is put back for the restart)
  Vector3 ballVel_{0.0f, 0.0f, 0.0f};
  bool frozen_ = false;  // the ball was put back on a spot: the penalty camera stops following it
  bool cut_ = false;     // the next penalty framing is a cut
};

}  // namespace rsf::matchday
