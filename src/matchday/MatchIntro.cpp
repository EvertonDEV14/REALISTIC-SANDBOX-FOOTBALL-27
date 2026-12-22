#include "matchday/MatchIntro.hpp"

#include <algorithm>
#include <cmath>

#include "match/MatchTypes.hpp"

namespace rsf::matchday {

using namespace rsf::match;

namespace {
constexpr float kWalkSpeed = 1.45f;
constexpr float kRankSpacing = 1.3f;
constexpr float kLineZ = -2.2f;   // the teams line up here, facing the main stand
constexpr float kWalkEndZ = -5.0f;
float facingCamera() { return std::atan2(1.0f, 0.0f); }  // +Z (towards the main stand)

uint32_t mix32(uint32_t x) {
  x ^= x >> 16;
  x *= 0x7feb352du;
  x ^= x >> 15;
  x *= 0x846ca68bu;
  x ^= x >> 16;
  return x;
}
}  // namespace

void MatchIntro::start(float totalSeconds, Vector3 tunnel, float standFront, uint32_t seed) {
  total_ = std::max(6.0f, totalSeconds);
  tunnel_ = tunnel;
  front_ = standFront;
  seed_ = seed;
  stadiumLen_ = std::max(2.5f, total_ * 0.2f);
  walkLen_ = std::max(3.5f, total_ * 0.42f);
  lineupLen_ = std::max(1.8f, (total_ - stadiumLen_ - walkLen_) * 0.5f);
  uint32_t h = mix32(seed);
  orbitDir_ = (h & 1u) ? 1.0f : -1.0f;
  orbitStart_ = static_cast<float>((h >> 1) % 628) / 100.0f;
  trackSide_ = (h & 4u) ? 1.0f : -1.0f;
  // line-up positions: referee trio in the middle, home on the left (seen from the main stand), away on the right
  for (int i = 0; i < render::kScenePlayers; ++i) {
    int team = i < 11 ? 0 : 1, rank = i % 11;
    float side = team == 0 ? -1.0f : 1.0f;
    targets_[static_cast<size_t>(i)] = {side * (2.4f + rank * 1.05f), kLineZ};
    column_[static_cast<size_t>(i)] = side * 0.75f;
    delay_[static_cast<size_t>(i)] = static_cast<float>(rank + 1);
  }
  for (int k = 0; k < render::kSceneOfficials; ++k) {
    float x = k == 0 ? 0.0f : (k == 1 ? -0.95f : 0.95f);
    targets_[static_cast<size_t>(render::kScenePlayers + k)] = {x, kLineZ};
    column_[static_cast<size_t>(render::kScenePlayers + k)] = x;
    delay_[static_cast<size_t>(render::kScenePlayers + k)] = 0.0f;
  }
  for (auto& b : players_) b = Body{};
  for (auto& b : officials_) b = Body{};
  stage_ = IntroStage::Stadium;
  stageTime_ = time_ = 0.0f;
  place(0.0f);
}

float MatchIntro::stageLength() const {
  switch (stage_) {
    case IntroStage::Stadium: return stadiumLen_;
    case IntroStage::WalkOut: return walkLen_;
    case IntroStage::LineupHome:
    case IntroStage::LineupAway: return lineupLen_;
    default: return 0.0f;
  }
}

float MatchIntro::progress() const {
  if (stage_ == IntroStage::Done) return 1.0f;
  return std::clamp(time_ / (stadiumLen_ + walkLen_ + 2.0f * lineupLen_), 0.0f, 1.0f);
}

void MatchIntro::update(float dt) {
  if (stage_ == IntroStage::Done) return;
  stageTime_ += dt;
  time_ += dt;
  if (stageTime_ >= stageLength()) {
    stageTime_ = 0.0f;
    stage_ = static_cast<IntroStage>(static_cast<int>(stage_) + 1);
  }
  place(dt);
}

// Positions of every figure for the current stage.
void MatchIntro::place(float dt) {
  bool walking = stage_ == IntroStage::Stadium || stage_ == IntroStage::WalkOut;
  float tau = stage_ == IntroStage::Stadium ? 0.0f : stageTime_;
  // Two shots: the column comes out of the tunnel, then (after a cut) it
  // arrives at the halfway line.
  float split = walkSplit();
  float leaderZ = tau < split ? tunnel_.z + 0.8f + kWalkSpeed * tau : kWalkEndZ - kWalkSpeed * (walkLen_ - tau);
  auto setBody = [&](Body& b, size_t i) {
    if (walking) {
      float z = leaderZ - delay_[i] * kRankSpacing;
      Vector2 p{column_[i], z};
      bool moving = stage_ == IntroStage::WalkOut;
      if (moving && dt > 0.0f) b.stride += kWalkSpeed * dt / (1.05f + 0.10f * kWalkSpeed);
      b.pos = p;
      b.vel = moving ? Vector2{0.0f, kWalkSpeed} : Vector2{0.0f, 0.0f};
      b.facing = facingCamera();
    } else {
      b.pos = targets_[i];
      b.vel = {0.0f, 0.0f};
      b.facing = facingCamera();
    }
    b.act = Act::None;
    b.lean = 0.0f;
    b.turn = 0.0f;
  };
  for (size_t i = 0; i < players_.size(); ++i) setBody(players_[i], i);
  for (size_t k = 0; k < officials_.size(); ++k) setBody(officials_[k], render::kScenePlayers + k);
}

void MatchIntro::fillFrame(render::SceneFrame& f) const {
  for (size_t i = 0; i < players_.size(); ++i) {
    f.players[i] = players_[i];
    // still inside the tunnel
    f.active[i] = players_[i].pos.y > tunnel_.z - 0.4f;
  }
  for (size_t k = 0; k < officials_.size(); ++k) f.officials[k] = officials_[k];
  f.officialsVisible = true;
  f.ball = BallState{};
  f.ball.pos = {0.0f, kBallRadius, 0.0f};
  f.ballVisible = stage_ == IntroStage::LineupHome || stage_ == IntroStage::LineupAway;
  f.controlled = -1;
  f.passTarget = -1;
  f.showAim = false;
  f.tunnelGateOpen = true;
  // a final: the stands lit up at both ends, the paper as the teams come
  // out, the trophy waiting by the tunnel
  render::CeremonyFrame& c = f.ceremony;
  c = render::CeremonyFrame{};
  if (!final_.on) return;
  c.bothEnds = true;
  c.fans = final_.fans;
  c.flaresAge = 3.0f + time_;  // (lit before the cameras came in)
  const float out = time_ - stadiumLen_;
  c.paperAge = out > 0.0f ? out : -1.0f;
  if (final_.trophy) {
    const Vector2 p = plinth();
    c.plinth = true;
    c.plinthAt = {p.x, 0.0f, p.y};
  }
}

void MatchIntro::driveCamera(render::MatchCamera& cam, float dt) const {
  float p = stageLength() > 0.0f ? std::clamp(stageTime_ / stageLength(), 0.0f, 1.0f) : 1.0f;
  bool first = stageTime_ <= dt + 1e-4f;
  switch (stage_) {
    case IntroStage::Stadium: {
      // high over the stands, looking down into the bowl, slowly descending
      float ang = orbitStart_ + orbitDir_ * 0.16f * time_;
      float r = 118.0f + 22.0f * front_ / 10.0f;
      Vector3 pos{std::cos(ang) * r, 104.0f - 16.0f * p, std::sin(ang) * r * 0.82f};
      cam.shot(pos, {0.0f, 0.0f, 0.0f}, 40.0f, first ? 0.0f : 6.0f, dt);
      break;
    }
    case IntroStage::WalkOut: {
      float split = walkSplit();
      if (stageTime_ < split && final_.on && final_.trophy) {
        // the trophy on its plinth in the foreground, the teams coming out of
        // the tunnel behind it and walking past it, the camera drifting in
        float q = stageTime_ / split;
        const Vector2 pl = plinth();
        Vector3 pos{pl.x + trackSide_ * (2.0f - 0.45f * q), 1.45f + 0.12f * q, pl.y + 5.2f - 1.0f * q};
        Vector3 target{-trackSide_ * 0.6f, 1.4f, -render::kBoardLineZ - 1.0f};  // (the end of the tunnel's canopy)
        cam.shot(pos, target, 38.0f, first ? 0.0f : 5.0f, dt);
        break;
      }
      if (stageTime_ < split) {  // facing the tunnel mouth
        float q = stageTime_ / split;
        Vector3 pos{trackSide_ * (4.5f - 1.5f * q), 2.4f + 0.6f * q, tunnel_.z + 10.0f - 1.5f * q};
        cam.shot(pos, {0.0f, 1.6f, tunnel_.z + 1.0f}, 44.0f, first ? 0.0f : 5.0f, dt);
        break;
      }
      bool cut = stageTime_ - dt < split;
      float leaderZ = kWalkEndZ - kWalkSpeed * (walkLen_ - stageTime_);
      bool crane = (seed_ & 8u) != 0;
      Vector3 pos, target;
      first = cut;
      if (crane) {  // high shot from the pitch, looking back at the tunnel
        pos = {trackSide_ * 6.0f, 7.5f - 3.0f * p, leaderZ + 13.0f};
        target = {0.0f, 1.2f, leaderZ - 4.0f};
      } else {      // tracking shot beside the column
        pos = {trackSide_ * 7.5f, 2.3f, leaderZ + 5.0f};
        target = {0.0f, 1.35f, leaderZ - 3.0f};
      }
      cam.shot(pos, target, 46.0f, first ? 0.0f : 5.0f, dt);
      break;
    }
    case IntroStage::LineupHome:
    case IntroStage::LineupAway: {
      float side = stage_ == IntroStage::LineupHome ? -1.0f : 1.0f;
      float x = side * (2.5f + 10.0f * p);
      Vector3 pos{x, 1.75f, kLineZ + 4.2f};
      Vector3 target{x + side * 0.6f, 1.45f, kLineZ};
      cam.shot(pos, target, 40.0f, first ? 0.0f : 8.0f, dt);
      break;
    }
    case IntroStage::Done: break;
  }
}

}  // namespace rsf::matchday
