#pragma once
#include "players/PenaltyStyle.hpp"

namespace rsf::match {

// A penalty's run-up in each style (PenaltyStyle, item 3.3): where it starts,
// how fast he comes, the check of his stride before the ball (the stutter,
// the pause) and what the style does to the strike and to the keeper. The
// movements are the ones every player has (the run, slowing down, shorter
// quicker steps), so the animation follows the body as in any run-up: the
// check only slows him down (the ball is not touched until the strike, so
// its physics never see the stop) and the strike is timed by the kick as
// in any other.
struct PenaltyRun {
  float back = 2.7f;         // the mark: metres behind the spot along the kick
  float side = 0.9f;         //   and out to the side of the kicking foot
  float pace = 0.72f;        // the run-up's pace (PlayerCommand::move length)
  // The check before the ball: it leaves him that far from it (m; < 0 none).
  // He begins to slow where the pace he has come at and his legs ask for it
  // (checkLength: they brake him as in any run, MatchPlayer::braking), down
  // to `holdPace` if there is time for it, and `holdTime` s after that goes
  // on to the ball at `afterPace`.
  float holdTo = -1.0f;
  float holdTime = 0.0f;
  float holdPace = 0.0f;
  float afterPace = 0.0f;
  // The aim can still change during the check: the player moves it; a CPU
  // taker who sees the keeper go early puts it the other way.
  bool reAim = false;
  float keeperEarly = 0.0f;  // how likely a keeper is to go during the check (x his own chance to bite)
  float sigma = 1.0f;        // the strike's error (x)
  float keeperRead = 1.0f;   // the keeper's chance to read the kick as it is struck (x)
  float power = 1.0f;        // the pace of the strike (x)
  float stepScale = 1.0f;    // the length of his steps in the run-up (< 1: shorter, quicker)
};
const PenaltyRun& penaltyRun(PenaltyStyle s);
// How far the check takes one who comes at `speed` and slows to `slow` (m/s)
// with legs that brake him at `braking` (m/s^2).
float checkLength(const PenaltyRun& run, float speed, float slow, float braking);

// The stutter's stop, and how far into it a keeper who bites goes.
inline constexpr float kPenaltyStutter = 0.5f;
inline constexpr float kKeeperEarlyAt = 0.18f;
// How far into a check `holdTime` long a keeper who bites goes (the
// stutter's: kKeeperEarlyAt).
inline float keeperEarlyAt(float holdTime) { return kKeeperEarlyAt * holdTime / kPenaltyStutter; }

}  // namespace rsf::match
