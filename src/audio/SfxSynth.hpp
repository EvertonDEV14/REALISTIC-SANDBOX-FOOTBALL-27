#pragma once
#include <cstdint>
#include <vector>

namespace rsf::sfx {

// Original interface sounds synthesized at startup (no audio files needed).
enum class Builtin : uint8_t { Navigate, Confirm, Back, Error, Toggle };
inline constexpr int kBuiltinCount = 5;
inline constexpr int kSampleRate = 44100;

// Mono 16-bit samples of a built-in sound.
std::vector<int16_t> synthesize(Builtin which);

}  // namespace rsf::sfx
