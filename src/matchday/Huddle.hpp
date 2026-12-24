#pragma once
// The champions together at the final whistle (TitleCeremony): who runs into
// whose arms, and where everybody stops. The two who can meet the soonest do
// it in the middle; two more pairs, who come from either side of where they
// meet, beside them; the others round them. Everybody stays on the side he
// comes from, so that nobody has to pass through the ones already there, and
// the side of the lens is left open.
#include <vector>

#include "match/MatchPlayer.hpp"
#include "raylib.h"

namespace rsf::matchday::huddle {

struct Runner {
  const match::Body* body = nullptr;
  bool hugs = true;  // (not the keepers, who come from far, nor the staff)
};

struct Pairs {
  Vector2 centre{0.0f, 0.0f};
  std::vector<int> partner;     // for each runner the one he hugs, -1 nobody
  int first = -1, second = -1;  // the two in the middle (-1: nobody to hug)
};

// Who with whom, and where; `there`: the others on the pitch.
Pairs pairUp(const std::vector<Runner>& runners, const std::vector<Vector2>& there);

struct Place {
  Vector2 at{0.0f, 0.0f};
  float face = 0.0f;
};
// Where each of them stops with the lens on the side `lens` (an angle round
// the centre).
std::vector<Place> places(const Pairs& pairs, const std::vector<Runner>& runners, const std::vector<Vector2>& there, float lens);

}  // namespace rsf::matchday::huddle
