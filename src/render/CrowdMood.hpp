#pragma once
#include <vector>

#include "raylib.h"

namespace rsf::match {
class Match;
struct MatchEvent;
}  // namespace rsf::match

namespace rsf::render {

// Reaction levels of the supporters, per side: x home, y away, z neutral
// (0..1 each). Read by the crowd shader (arms, standing up, jumping).
struct CrowdMood {
  Vector3 excite{0.0f, 0.0f, 0.0f};    // attack near the box, shot in flight
  Vector3 cheer{0.0f, 0.0f, 0.0f};     // goal celebration
  Vector3 dejected{0.0f, 0.0f, 0.0f};  // goal conceded
};

// One-shot reactions for the crowd audio.
enum class CrowdShout : unsigned char {
  GoalRoar,  // goal for this side
  Groan,     // near miss / chance lost
  Gasp,      // post or crossbar
  Applause,  // save, good tackle, end of a half
  Whistles,  // fans whistling (foul or card against their team, offside call...)
  Cheer,     // a roar of approval (penalty awarded, red card for the rival)
  Ole,       // "olé!" on each pass of a long spell of possession
};
struct CrowdReaction {
  CrowdShout kind;
  int side;        // 0 home fans, 1 away fans
  float strength;  // 0..1
};

// Turns the match situation and its events into crowd emotions. Shared by
// the crowd renderer (animation) and the match audio (ambience level and
// reactions), so what is seen and heard agrees.
class CrowdMoodTracker {
 public:
  void reset();
  void onEvent(const match::MatchEvent& e, const match::Match& m);
  void update(float dt, const match::Match& m);

  CrowdMood mood() const;
  float tension(int side) const { return tension_[side & 1]; }
  float joy(int side) const { return cheer_[side & 1]; }
  float pulse(int side) const { return pulse_[side & 1]; }
  float sadness(int side) const { return dejected_[side & 1]; }
  float loudness() const;  // overall noise level 0..1 (ambience)
  std::vector<CrowdReaction> takeReactions();
  // A presentation after the match (the title ceremony): the fans of `side`
  // at this joy, sadness and excitement (called every frame: update lets
  // them go down again when it stops), and a reaction for the audio.
  void hold(int side, float joy, float sadness, float excite);
  void shout(CrowdShout kind, int side, float strength) { push(kind, side, strength); }

 private:
  void push(CrowdShout kind, int side, float strength);

  float tension_[2]{0.0f, 0.0f};
  float pulse_[2]{0.0f, 0.0f};
  float cheer_[2]{0.0f, 0.0f};
  float dejected_[2]{0.0f, 0.0f};
  float held_ = 0.0f;  // 1 while a ceremony holds the moods: the neutral stands on their feet, clapping
  float tackleCooldown_ = 0.0f;
  float whistleCooldown_ = 0.0f;
  int passTeam_ = -1;  // team of the current spell of passes
  int passes_ = 0;     // passes in that spell
  std::vector<CrowdReaction> pending_;
};

}  // namespace rsf::render
