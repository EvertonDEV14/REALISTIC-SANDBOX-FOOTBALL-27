#include "matchday/CameraDirector.hpp"

#include <algorithm>
#include <cmath>

#include "raymath.h"

namespace rsf::matchday {

using match::Phase;
using match::RestartKind;

const char* cameraShotLabel(CameraShot s) {
  switch (s) {
    case CameraShot::CornerSetup: return "Escanteio: preparação";
    case CameraShot::CornerFlight: return "Escanteio: bola no ar";
    case CameraShot::PenaltyAim: return "Pênalti: cobrador posicionado";
    case CameraShot::PenaltyFlight: return "Pênalti: acompanhamento da bola";
    case CameraShot::PenaltyResult: return "Pênalti: resultado";
    case CameraShot::FreeKickAim: return "Falta: cobrador na marca";
    case CameraShot::FreeKickFlight: return "Falta: acompanhamento da bola";
    default: return "Jogo";
  }
}

namespace {

constexpr float kReturnSeconds = 1.3f;       // back to the main camera after a set piece: a smooth move, not a cut
constexpr float kCornerEnterSeconds = 1.0f;  // from the main camera to the corner framing
constexpr float kCornerFlightMax = 3.2f;     // the cross is followed this long at most
constexpr float kCornerAfterTouch = 0.5f;    // and this long after the first contact
constexpr float kPenaltyLooseMax = 2.5f;     // a loose ball after the kick (a parry, the post) is followed this long
constexpr float kFreeKickEnterSeconds = 1.2f;  // from the main camera to the free-kick framing
constexpr float kFreeKickFlightMax = 3.0f;     // the free kick is followed this long at most
constexpr float kFreeKickHold = 0.9f;          // and this long once settled (goal, out, held, cleared)

// A direct free kick within shooting range, once the ball is on the spot:
// the taker walks back to his mark, aims and runs up.
bool freeKickAiming(const match::Match& m) {
  const match::RestartState& r = m.restart;
  return m.phase() == Phase::Restart && r.kind == RestartKind::FreeKick &&
         (r.stage == match::PrepStage::StepBack || r.stage == match::PrepStage::Set || r.stage == match::PrepStage::RunUp);
}

// The penalty taker has put the ball on the spot: the penalty camera takes
// over (the main camera shows the protest and him fetching the ball).
bool takerAtSpot(const match::Match& m, Vector2 taker) {
  const match::RestartState& r = m.restart;
  if (r.ready || r.timer > 30.0f) return true;
  if (r.stage == match::PrepStage::Adjust || r.stage == match::PrepStage::StepBack || r.stage == match::PrepStage::Set ||
      r.stage == match::PrepStage::RunUp)
    return true;
  return r.stage == match::PrepStage::None && r.taker >= 0 && Vector2Distance(taker, r.spot) < 5.0f;
}

// Where the corner taker stands: just behind the ball, outside the pitch
// (as the set-piece AI places him), with room for his run-up.
Vector2 cornerTakerSpot(Vector2 spot) {
  Vector2 in = Vector2Normalize(Vector2{-spot.x * 0.2f, -spot.y});
  return Vector2{spot.x - in.x * 1.0f, spot.y - in.y * 1.0f};
}

}  // namespace

void CameraDirector::enter(CameraShot s, const match::Match& m, render::MatchCamera& cam) {
  shot_ = s;
  time_ = 0.0f;
  switch (s) {
    case CameraShot::Play:
      // 6. back to the match camera, smoothly
      cam.smoothNextChange(kReturnSeconds);
      break;
    case CameraShot::CornerSetup:
      spot_ = m.restart.spot;
      takerSpot_ = cornerTakerSpot(spot_);
      taker_ = m.restart.taker;
      cam.smoothNextChange(kCornerEnterSeconds);
      break;
    case CameraShot::CornerFlight:
      touched_ = -1.0f;
      if (m.lastTouch >= 0) taker_ = m.lastTouch;  // who kicked it
      break;
    case CameraShot::PenaltyAim:
      // 2. the taker is at the ball: cut to the camera behind him
      penaltySpot_ = m.restart.spot;
      penaltyDir_ = m.restart.spot.x >= 0.0f ? 1 : -1;
      cut_ = true;
      break;
    case CameraShot::PenaltyFlight:
      frozen_ = false;
      break;
    case CameraShot::FreeKickAim:
      spot_ = m.restart.spot;
      fkDir_ = m.attackDir(m.restart.team);
      cam.smoothNextChange(kFreeKickEnterSeconds);
      break;
    case CameraShot::FreeKickFlight:
      fkSettled_ = -1.0f;
      if (m.lastTouch >= 0) taker_ = m.lastTouch;  // who kicked it
      break;
    case CameraShot::PenaltyResult:
      // 5. long enough to see what happened: the ball in the net, out of play
      // (it is put back for the restart 0.9 s after the whistle), held by the
      // keeper; play that goes on takes the main camera back sooner
      if (m.phase() == Phase::GoalPause) hold_ = 1.8f;
      else if (m.phase() != Phase::Play) hold_ = 1.6f;
      else if (m.owner >= 0 && m.players[static_cast<size_t>(m.owner)].body.holdingBall) hold_ = 1.0f;
      else hold_ = 0.5f;
      break;
  }
}

void CameraDirector::update(const match::Match& m, render::MatchCamera& cam, const CameraInputs& in, float dt) {
  time_ += dt;
  const match::RestartState& r = m.restart;
  bool restart = m.phase() == Phase::Restart;
  bool penaltyRestart = restart && r.kind == RestartKind::Penalty;
  bool cornerRestart = restart && r.kind == RestartKind::Corner;

  // ---- which shot ----
  switch (shot_) {
    case CameraShot::Play:
      // 1. a penalty's preparation stays on the main camera until the taker is at the ball
      if (penaltyRestart && takerAtSpot(m, in.taker)) enter(CameraShot::PenaltyAim, m, cam);
      else if (cornerRestart) enter(CameraShot::CornerSetup, m, cam);
      else if (freeKickAiming(m)) enter(CameraShot::FreeKickAim, m, cam);
      break;
    case CameraShot::FreeKickAim:
      if (m.phase() == Phase::Play && m.lastKicker >= 0) enter(CameraShot::FreeKickFlight, m, cam);
      else if (!freeKickAiming(m) || r.spot.x != spot_.x || r.spot.y != spot_.y) enter(CameraShot::Play, m, cam);
      break;
    case CameraShot::FreeKickFlight: {
      // followed until the situation is settled: a goal, out of play, in the
      // keeper's hands, somebody else on it, or cleared away from the goal
      bool cleared = static_cast<float>(fkDir_) * in.ball.x < static_cast<float>(fkDir_) * spot_.x - 6.0f;
      bool other = m.lastTouch >= 0 && m.lastTouch != taker_;
      if (fkSettled_ < 0.0f && (m.phase() != Phase::Play || m.owner >= 0 || cleared || other)) fkSettled_ = time_;
      if (time_ > kFreeKickFlightMax || (fkSettled_ >= 0.0f && time_ - fkSettled_ > kFreeKickHold)) enter(CameraShot::Play, m, cam);
      break;
    }
    case CameraShot::CornerSetup:
      if (m.phase() == Phase::Play) enter(CameraShot::CornerFlight, m, cam);
      else if (!cornerRestart || r.spot.x != spot_.x || r.spot.y != spot_.y) enter(CameraShot::Play, m, cam);
      else if (r.taker >= 0) taker_ = r.taker;
      break;
    case CameraShot::CornerFlight: {
      if (touched_ < 0.0f && m.lastTouch >= 0 && m.lastTouch != taker_) touched_ = time_;
      bool cleared = std::fabs(in.ball.x) < 30.0f;  // far from the box: ordinary play again
      if (m.phase() != Phase::Play || time_ > kCornerFlightMax || cleared ||
          (touched_ >= 0.0f && time_ - touched_ > kCornerAfterTouch))
        enter(CameraShot::Play, m, cam);
      break;
    }
    case CameraShot::PenaltyAim:
      // 3. the kick
      if (m.penaltyInProgress && m.phase() == Phase::Play) enter(CameraShot::PenaltyFlight, m, cam);
      else if (!penaltyRestart && !m.penaltyInProgress) enter(CameraShot::Play, m, cam);
      break;
    case CameraShot::PenaltyFlight:
      // 4. the ball is followed until the situation is settled: a goal, out
      // of play, in somebody's hands or at his feet, or a loose ball for a while
      if (m.phase() != Phase::Play || m.owner >= 0 || time_ > kPenaltyLooseMax) enter(CameraShot::PenaltyResult, m, cam);
      break;
    case CameraShot::PenaltyResult:
      if (time_ > hold_) enter(CameraShot::Play, m, cam);
      break;
  }

  // ---- the camera ----
  switch (shot_) {
    case CameraShot::Play:
      if (restart && match::preparingStage(r.stage)) {
        // a goal kick being prepared: the keeper fetching the ball, carrying it
        // and putting it down (the ball that went out is not followed)
        Vector3 keeper{in.taker.x, 0.0f, in.taker.y};
        cam.follow(m, keeper, Vector3{0.0f, 0.0f, 0.0f}, in.taker, true, dt, 50.5f);
      } else {
        cam.follow(m, in.ball, in.ballVel, in.focus, in.hasFocus, dt);
      }
      break;
    case CameraShot::CornerSetup:
      cam.corner(spot_, takerSpot_, in.ball, in.ballVel, false, in.aspect, dt);
      break;
    case CameraShot::FreeKickAim: {
      // framed on the taker's mark (where he walks back to and runs up
      // from), so that the view holds still while he moves
      cam.freeKick(spot_, fkDir_, r.mark, in.aspect, dt);
      break;
    }
    case CameraShot::FreeKickFlight:
      cam.freeKickFollow(in.ball, in.ballVel, dt);
      break;
    case CameraShot::CornerFlight:
      cam.corner(spot_, takerSpot_, in.ball, in.ballVel, true, in.aspect, dt);
      break;
    case CameraShot::PenaltyAim:
      cam.penalty(penaltySpot_, penaltyDir_, dt);
      if (cut_) {
        cam.snap();
        cut_ = false;
      }
      break;
    case CameraShot::PenaltyFlight:
    case CameraShot::PenaltyResult: {
      // the ball is followed until it is put back on a spot for the restart
      // (or for the kick-off): the camera does not jump with it
      bool putBack = (restart && r.placed) || m.phase() == Phase::Kickoff ||
                     Vector3Distance(in.ball, ball_) > std::max(4.0f, 40.0f * dt);
      if (shot_ == CameraShot::PenaltyFlight && time_ == 0.0f) putBack = false;  // first frame after the kick
      if (putBack) frozen_ = true;
      if (!frozen_) {
        ball_ = in.ball;
        ballVel_ = in.ballVel;
      } else {
        ballVel_ = Vector3{0.0f, 0.0f, 0.0f};
      }
      cam.penaltyFollow(penaltySpot_, penaltyDir_, ball_, ballVel_, dt);
      break;
    }
  }
}

}  // namespace rsf::matchday
