#pragma once
#include <array>
#include <cstdint>

#include "render/DepthOfField.hpp"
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
// coming down from the stands as the teams come out.
//
// The match that decides it (`trophy`) has an entrance of its own
// (FinalEntrance.cpp): the competition's trophy on its pedestal in the middle
// of the pitch, the two files coming out of the tunnel on either side of its
// axis, the referee on it, a step ahead of them; about five seconds of the
// camera on the trophy while they walk in behind it; then the files open to
// both sides of it and line up, without a cut in anybody's walk.
struct IntroFinal {
  bool on = false;
  bool trophy = false;
  std::array<Color, 4> fans{Color{200, 30, 40, 255}, Color{255, 255, 255, 255}, Color{40, 60, 160, 255}, Color{255, 255, 255, 255}};  // home A, B, away A, B
  std::array<int, 2> captain{0, 0};  // who leads each file: the captain's place among the team's eleven (0..10)
  float trophyHeight = 0.49f;        // of the competition's trophy (its shot frames it)
};

// Pre-match presentation: the officials and both teams walk out of the
// tunnel side by side and line up facing the main stand, with camera shots
// that change from match to match (orbit direction, angles, tracking side).
// Lineup cards are drawn by the HUD while the stage is LineupHome/LineupAway.
class MatchIntro {
 public:
  // totalSeconds: configured length (10, 18 or 30 s; the entrance of the
  // match that decides a final takes a little longer, see finalLength).
  // tunnel: mouth of the tunnel.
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
  void setFinal(const IntroFinal& f);
  const IntroFinal& finalShow() const { return final_; }
  // The entrance with the trophy: how long it all takes for a configured
  // length (10, 18, 30 s: 22, 28, 36 s), and the scene of the trophy in it.
  static float finalLength(float seconds);
  static constexpr float kTrophyScene = 5.0f;
  bool trophyOnShow() const { return final_.on && final_.trophy; }
  // The trophy's pedestal: the centre spot.
  Vector2 plinth() const { return {0.0f, 0.0f}; }
  // The scene of the trophy: when it starts (seconds into WalkOut), whether
  // it is on, and how much of it is in (0..1, easing in and out).
  float trophySceneAt() const { return sceneAt_; }
  bool trophyShot() const {
    return trophyOnShow() && stage_ == IntroStage::WalkOut && stageTime_ >= sceneAt_ && stageTime_ < sceneAt_ + kTrophyScene;
  }
  float trophySceneAmount() const;
  // The lens of that scene: the trophy sharp, the teams behind it soft.
  render::DofParams dof() const;
  // A dark veil over the change from the stadium seen from the air to the
  // pitch (0..1; the entrance with the trophy).
  float veil() const;
  // The walk-out's first shot, then the cut to the column at the halfway
  // line (seconds into WalkOut); not in the entrance with the trophy, which
  // is one single shot.
  float walkSplit() const { return walkLen_ * 0.45f; }

 private:
  void place(float t);
  // --- the entrance with the trophy (FinalEntrance.cpp)
  // The way of one of them: down his file, a turn outwards, straight to his
  // place in the row; everybody at the same pace, slowing down at the end.
  struct Way {
    float file = 0.0f, tunnel = 0.0f;  // x of his file: on the pitch, inside the tunnel
    Vector2 end{0.0f, 0.0f};           // his place
    float side = 0.0f;                 // the side he turns to (-1, +1; 0 straight on)
    float turnZ = 0.0f;                // where he leaves the file
    float radius = 0.0f, arc = 0.0f;   // the turn: its radius and its length
    float straight = 0.0f;             // from the end of the turn to his place
    float arrive = 0.0f;               // when he gets there (seconds from the start)
  };
  void planFinal();
  void placeFinal(float dt);
  void driveFinal(render::MatchCamera& cam, float dt) const;
  // The camera of the entrance `t` seconds into WalkOut (on through the
  // line-ups): one continuous move.
  struct Shot {
    Vector3 pos{}, target{};
    float fovy = 40.0f;
  };
  Shot finalShot(float t) const;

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
  std::array<Way, render::kSceneFigures> way_{};
  float sceneAt_ = 0.0f;
  float pace_ = 1.6f;  // how fast they walk in the entrance with the trophy (m/s)
  float configured_ = 18.0f;  // the length start() was given
};

}  // namespace rsf::matchday
