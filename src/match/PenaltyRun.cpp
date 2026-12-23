#include "match/PenaltyRun.hpp"

#include <algorithm>
#include <array>

namespace rsf::match {

namespace {

PenaltyRun normalRun() { return PenaltyRun{}; }

PenaltyRun stutterRun() {
  // a longer run, the stop a stride and a half out (watching the keeper),
  // then on to the ball: a little less true, and the keeper had a long look
  PenaltyRun r;
  r.back = 3.4f, r.side = 1.05f, r.pace = 0.6f;
  r.holdTo = 1.22f, r.holdTime = kPenaltyStutter, r.holdPace = 0.04f, r.afterPace = 0.5f;
  r.reAim = true;
  r.keeperEarly = 1.0f;
  r.sigma = 1.2f;
  r.keeperRead = 1.25f;
  return r;
}

PenaltyRun quickRun() {
  // a step or two and a brisk strike: little for the keeper to read
  PenaltyRun r;
  r.back = 1.5f, r.side = 0.55f, r.pace = 0.95f;
  r.sigma = 1.12f;
  r.keeperRead = 0.45f;
  return r;
}

PenaltyRun pauseRun() {
  // the last stride held for an instant (he slows, he does not stop), then
  // the strike: the keeper's timing broken, now and then he twitches early
  PenaltyRun r;
  r.back = 2.9f, r.side = 0.95f, r.pace = 0.7f;
  r.holdTo = 0.78f, r.holdTime = 0.34f, r.holdPace = 0.16f, r.afterPace = 0.62f;
  r.keeperEarly = 0.35f;
  r.sigma = 1.07f;
  r.keeperRead = 0.8f;
  return r;
}

PenaltyRun longRun() {
  // from far back and wide, faster at the ball: struck harder, a little
  // less placed
  PenaltyRun r;
  r.back = 5.0f, r.side = 1.4f, r.pace = 0.86f;
  r.sigma = 1.12f;
  r.keeperRead = 0.95f;
  r.power = 1.06f;
  return r;
}

PenaltyRun shortStepsRun() {
  // a jog of short, quick steps straight at the ball: the keeper cannot
  // tell which step is the last one
  PenaltyRun r;
  r.back = 3.2f, r.side = 0.75f, r.pace = 0.6f;
  r.stepScale = 0.55f;
  r.sigma = 1.05f;
  r.keeperRead = 0.8f;
  return r;
}

const std::array<PenaltyRun, kPenaltyStyleCount> kRuns = {
    normalRun(), stutterRun(), quickRun(), pauseRun(), longRun(), shortStepsRun(),
};

}  // namespace

const PenaltyRun& penaltyRun(PenaltyStyle s) {
  int k = std::clamp(static_cast<int>(s), 0, kPenaltyStyleCount - 1);
  return kRuns[static_cast<size_t>(k)];
}

float checkLength(const PenaltyRun& run, float speed, float slow, float braking) {
  const float t = std::clamp((speed - slow) / std::max(0.5f, braking), 0.0f, run.holdTime);
  return speed * t - 0.5f * braking * t * t + slow * (run.holdTime - t);
}

}  // namespace rsf::match
