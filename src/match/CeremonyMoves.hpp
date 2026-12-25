#pragma once
// What the ceremonies of a stoppage share (MatchCeremony.cpp, MatchClash.cpp):
// sending somebody to a place at a pace, and the moments of a ceremony.
#include <algorithm>

#include "match/MatchPlayer.hpp"

namespace rsf::match {

// Paces of goTo, of the jog.
inline constexpr float kWalkPace = 0.3f, kJogPace = 0.7f, kRunPace = 1.0f;

// Command towards a point at a pace (0..1, `sprint` for full speed), easing
// off over the last metres; facing `face` once there.
inline void goTo(PlayerCommand& c, const MatchPlayer& p, Vector2 target, float pace, bool sprint, Vector2 face, float within = 0.25f) {
  c = PlayerCommand{};
  Vector2 d{target.x - p.body.pos.x, target.y - p.body.pos.y};
  float L = len(d);
  if (L > within) {
    float m = within < 0.25f ? pace : std::min(pace, std::max(0.15f, L * 0.45f));
    c.sprint = sprint && L > 4.0f;
    if (c.sprint) m = std::min(m, std::max(MatchPlayer::kJog, p.arriveSpeed(L - 1.0f) / std::max(1.0f, p.maxSpeed())));
    c.move = Vector2{d.x / L * m, d.y / L * m};
  }
  c.hasFace = true;
  c.face = L > 1.2f ? target : face;
  c.lookOnly = L > 1.2f;
}

// True on the one step at which a clock going from `prev` to `now` reaches
// `at`: a moment of a ceremony happens once.
inline bool crossed(float prev, float now, float at) { return prev < at && now >= at; }

}  // namespace rsf::match
