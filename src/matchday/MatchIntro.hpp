#pragma once
#include <array>
#include <cstdint>

#include "render/MatchCamera.hpp"
#include "render/MatchScene.hpp"

namespace rsf::matchday {

// Stages of the presentation before the kick-off.
enum class IntroStage : uint8_t {
  Stadium,   // establishing shot of the stadium with the match title
  WalkOut,   // teams and referees walk out of the tunnel
  LineupHome,
  LineupAway,
  Done,
};

// Pre-match presentation: the officials and both teams walk out of the
// tunnel side by side and line up facing the main stand, with camera shots
// that change from match to match (orbit direction, angles, tracking side).
// Lineup cards are drawn by the HUD while the stage is LineupHome/LineupAway.
class MatchIntro {
 public:
  // totalSeconds: configured length (10, 18 or 30 s). tunnel: mouth of the tunnel.
  void start(float totalSeconds, Vector3 tunnel, float standFront, uint32_t seed);
  void update(float dt);
  void skip() { stage_ = IntroStage::Done; }
  bool done() const { return stage_ == IntroStage::Done; }
  IntroStage stage() const { return stage_; }
  float stageTime() const { return stageTime_; }
  float stageLength() const;
  float progress() const;  // 0..1 of the whole presentation

  void fillFrame(render::SceneFrame& f) const;
  void driveCamera(render::MatchCamera& cam, float dt) const;

 private:
  void place(float t);

  IntroStage stage_ = IntroStage::Done;
  float total_ = 18.0f;
  float stageTime_ = 0.0f, time_ = 0.0f;
  float walkLen_ = 8.0f, stadiumLen_ = 3.0f, lineupLen_ = 3.5f;
  Vector3 tunnel_{0.0f, 0.0f, -44.0f};
  float front_ = 10.0f;
  uint32_t seed_ = 1;
  float orbitDir_ = 1.0f, orbitStart_ = 0.0f;
  float trackSide_ = 1.0f;
  std::array<match::Body, render::kScenePlayers> players_{};
  std::array<match::Body, render::kSceneOfficials> officials_{};
  std::array<Vector2, render::kSceneFigures> targets_{};
  std::array<float, render::kSceneFigures> delay_{};
  std::array<float, render::kSceneFigures> column_{};
  std::array<float, render::kSceneFigures> covered_{};
};

}  // namespace rsf::matchday
