#pragma once
#include <array>
#include <memory>
#include <string>
#include <vector>

#include "controls/HumanController.hpp"
#include "match/Match.hpp"
#include "matchday/Replay.hpp"
#include "render/CrowdMood.hpp"
#include "render/MatchScene.hpp"

namespace rsf::matchday {

// Runs a match in real time: fixed simulation steps (60 Hz) decoupled from
// the frame rate, human input read every frame, interpolation for smooth
// rendering, and the presentation state derived from the events (crowd
// mood, goal list, cards) that the HUD, audio and renderer share.
class MatchSession {
 public:
  explicit MatchSession(const match::MatchConfig& cfg);

  match::Match& match() { return *match_; }
  const match::Match& match() const { return *match_; }
  controls::HumanController& human() { return human_; }
  const controls::HumanController& human() const { return human_; }
  render::CrowdMoodTracker& crowd() { return crowd_; }
  const render::CrowdMoodTracker& crowd() const { return crowd_; }

  // Advances the match by one rendered frame. `simulate` = false freezes the
  // clock (pause, presentation, dialogs) but keeps the crowd alive.
  void frame(float dt, bool simulate, const controls::ControlMap& map, const controls::AimInfo& aim, bool inputEnabled);

  // Events produced during the last frame (all simulation steps).
  const std::vector<match::MatchEvent>& frameEvents() const { return events_; }

  // Interpolated state for the renderer.
  void fillFrame(render::SceneFrame& out, float presentationTime) const;
  // The aim on the goal at the player's penalty drawn or not (Opções de
  // visualização: "Mira do pênalti"). Hidden, it is still there: it follows
  // the mouse and the movement keys and the kick goes where it points.
  void setPenaltyAimShown(bool shown) { penaltyAimShown_ = shown; }
  Vector3 ballPosition() const;  // interpolated
  Vector3 ballVelocity() const { return match_->ball.vel; }
  match::Body playerBody(int i) const;  // interpolated

  // Pitch wear grows with the minutes played (visual only).
  float wear() const;
  // Real seconds simulated.
  float simSeconds() const { return simSeconds_; }
  // The last seconds of the match, step by step (the replays show them again).
  const ReplayRecorder& replay() const { return replay_; }

 private:
  void snapshot();

  std::unique_ptr<match::Match> match_;
  controls::HumanController human_;
  render::CrowdMoodTracker crowd_;
  float acc_ = 0.0f;
  float simSeconds_ = 0.0f;
  bool penaltyAimShown_ = true;
  std::array<match::Body, render::kScenePlayers> prevPlayers_{};
  std::array<match::Body, render::kSceneOfficials> prevOfficials_{};
  match::BallState prevBall_;
  std::vector<match::MatchEvent> events_;
  ReplayRecorder replay_;
};

}  // namespace rsf::matchday
