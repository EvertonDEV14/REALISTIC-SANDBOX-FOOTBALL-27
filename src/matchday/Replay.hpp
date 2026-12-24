// What a replay shows again (Etapa 3, items 2.5 and 11): the last seconds of
// the match kept step by step, as they were drawn (everybody on the pitch,
// the officials, the ball and what happened at each moment), so that a goal
// or a foul can be shown once more, from other cameras and slowed down,
// exactly as it happened. Showing a replay reads these frames only: the
// match itself is not touched, so nothing has to be put back afterwards.
#pragma once
#include <array>
#include <cstddef>
#include <vector>

#include "match/Match.hpp"
#include "render/MatchScene.hpp"

namespace rsf::matchday {

// A body between two simulation steps `dt` seconds apart: positions, facing
// and the clocks of an action interpolated. An action the second step has as
// a new one is there from the moment it began (its clock tells how long
// before that step), and until then he goes on with what he did; the same
// goes for a contact. A teleport (the positions of a restart) is not
// interpolated.
match::Body lerpBody(const match::Body& a, const match::Body& b, float t, float dt = match::kDt);

// One simulation step as it was drawn.
struct ReplayFrame {
  float time = 0.0f;  // Match::simTime() after the step
  std::array<match::Body, render::kScenePlayers> players{};
  std::array<bool, render::kScenePlayers> active{};  // drawn (on the pitch or walking off)
  std::array<match::Body, render::kSceneOfficials> officials{};
  match::BallState ball;
};

// An event of the match and the moment it happened (the nets moving again in
// a replay; the moments a replay frames: the pass, the shot, the goal, the foul).
struct TimedEvent {
  float time = 0.0f;
  match::MatchEvent event;
};

// A stretch of the match kept to be shown again.
struct ReplayClip {
  std::vector<ReplayFrame> frames;
  std::vector<TimedEvent> events;

  bool empty() const { return frames.size() < 2; }
  float start() const { return frames.empty() ? 0.0f : frames.front().time; }
  float end() const { return frames.empty() ? 0.0f : frames.back().time; }
  float length() const { return end() - start(); }
  // The state at `t` (kept within the clip), interpolated between the two
  // steps around it. Only the people and the ball are filled: what the
  // player aims and controls is not shown in a replay.
  void sample(float t, render::SceneFrame& out) const;
  Vector3 ballAt(float t) const;
  Vector2 playerAt(int i, float t) const;
  match::Body playerBody(int i, float t) const;
  // The first event of that type in the clip (and by that player, unless
  // -1) at or after `from`; nullptr when there is none.
  const TimedEvent* find(match::EventType type, int player = -1, float from = -1e9f) const;
  // The last one before `before`.
  const TimedEvent* findLast(match::EventType type, int player = -1, float before = 1e9f) const;
};

// The last seconds of the match, one frame per simulation step (a ring:
// the oldest frame makes room for the newest).
class ReplayRecorder {
 public:
  explicit ReplayRecorder(float seconds = 14.0f);
  // After a simulation step: its state and its events.
  void record(const match::Match& m);
  void clear();
  bool empty() const { return count_ == 0; }
  size_t size() const { return count_; }
  size_t capacity() const { return ring_.size(); }
  float earliest() const;
  float latest() const;
  // A copy of the frames (and events) from `from` to `to`, as far as they
  // are still kept.
  ReplayClip clip(float from, float to) const;
  const std::vector<TimedEvent>& events() const { return events_; }

 private:
  const ReplayFrame& at(size_t k) const { return ring_[(head_ + ring_.size() - count_ + k) % ring_.size()]; }

  std::vector<ReplayFrame> ring_;
  size_t head_ = 0;   // where the next frame goes
  size_t count_ = 0;  // frames kept
  std::vector<TimedEvent> events_;
};

}  // namespace rsf::matchday
