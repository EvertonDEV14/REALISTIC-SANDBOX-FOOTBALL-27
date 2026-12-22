#pragma once
#include <array>
#include <cstdint>

#include "render/MatchCamera.hpp"
#include "render/MatchScene.hpp"
#include "render/StadiumModel.hpp"

namespace rsf::matchday {

// Stages of the presentation before the kick-off.
enum class IntroStage : uint8_t {
  Stadium,   // establishing shot of the stadium with the match title
  WalkOut,   // teams and referees walk out of the tunnel
  LineupHome,
  LineupAway,
  Done,
};

// The walk-out of a final (official Etapa 3, items 5.1 and 5.2): the smoke
// and the flares at both ends, each in its own fans' colours, the paper
// coming down from the stands as the teams come out; in the match that
// decides it, the competition's trophy on its plinth in front of the
// tunnel, the first shot of the walk-out framing it as the teams pass it.
struct IntroFinal {
  bool on = false;
  bool trophy = false;
  std::array<Color, 4> fans{Color{200, 30, 40, 255}, Color{255, 255, 255, 255}, Color{40, 60, 160, 255}, Color{255, 255, 255, 255}};  // home A, B, away A, B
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

  // A final (after start()); none by default.
  void setFinal(const IntroFinal& f) { final_ = f; }
  const IntroFinal& finalShow() const { return final_; }
  // Where the trophy's plinth stands (a final with the trophy on show): just
  // inside the boards, beside the way out of the tunnel on the camera's side.
  Vector2 plinth() const { return {trackSide_ * 2.9f, -render::kBoardLineZ + 1.3f}; }
  // The walk-out's first shot, then the cut to the column at the halfway
  // line (seconds into WalkOut); trophyShot: that first shot frames the
  // trophy (a little longer: the first of them walk past it).
  float walkSplit() const { return walkLen_ * (final_.on && final_.trophy ? 0.58f : 0.45f); }
  bool trophyShot() const { return final_.on && final_.trophy && stage_ == IntroStage::WalkOut && stageTime_ < walkSplit(); }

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
  IntroFinal final_;
};

}  // namespace rsf::matchday
