#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace rsf {

// How a player takes a penalty (item 3.3): the run-up he goes to and the way
// he comes to the ball. Every style is built from the movements every
// player already has (the run, the check of the stride, shorter quicker
// steps), so any player can take any of them; what each changes in the
// match (the mark, the pace, the check before the ball, the accuracy, what
// the keeper can read) is in match/PenaltyRun.hpp.
//
// A new style is added at the end of the enum (the saved key, not the
// number, identifies it: older saves stay valid), with its names here and
// its row in the run-up table.
enum class PenaltyStyle : uint8_t {
  Normal,      // tradicional: an even run-up from a few strides back
  Stutter,     // paradinha: all but stops a stride and a half out, watching the keeper (he may still change the aim)
  Quick,       // corrida curta: a step or two, a brisk early strike
  Pause,       // pausa: a short check of the stride just before the ball, breaking the keeper's timing
  LongRun,     // corrida longa: from far back, wide, faster at the ball and struck harder
  ShortSteps,  // passos curtos (the characteristic one): a jog of short, quick steps right up to the ball
};
inline constexpr int kPenaltyStyleCount = 6;

const char* penaltyStyleKey(PenaltyStyle s);  // as saved: "traditional", "stutter", "short-run", "pause", "long-run", "short-steps"
std::optional<PenaltyStyle> penaltyStyleFromKey(std::string_view key);
const char* penaltyStyleLabel(PenaltyStyle s);  // HUD: "TRADICIONAL", "PARADINHA", "CORRIDA CURTA", ...
const char* penaltyStyleName(PenaltyStyle s);   // editor: "Tradicional", "Paradinha", "Corrida curta", ..., "Característico: passos curtos"
const char* penaltyStyleAbout(PenaltyStyle s);  // one line on how it is taken and what it gives
// The style after `s` (wraps round): the key that changes it before a kick.
PenaltyStyle nextPenaltyStyle(PenaltyStyle s);

// The style of a player who was never given one: drawn from his id (always
// the same for him), the traditional run-up the most common; a cool head
// (composure) leans to the stutter and the pause, a powerful striker (shot
// power) to the long run. Attributes 0..99.
PenaltyStyle generatedPenaltyStyle(const std::string& id, int composure, int shotPower);

}  // namespace rsf
