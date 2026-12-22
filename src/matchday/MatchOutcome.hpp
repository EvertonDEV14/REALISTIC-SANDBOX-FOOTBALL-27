#pragma once
#include "match/Match.hpp"
#include "quickmatch/MatchSetup.hpp"

namespace rsf {

// The result of a 3D match played for a competition (the career): the
// score, who scored and who was booked (by player id: a substitute takes the
// match index of the player he replaced), and who played. `abandoned`: the
// match was left before the final whistle (`minute` then says when).
MatchOutcome outcomeOf(const match::Match& m, bool abandoned);

}  // namespace rsf
