#include "audio/SfxSynth.hpp"

#include <algorithm>
#include <cmath>

namespace rsf::sfx {

namespace {
constexpr float kPi = 3.14159265358979f;

struct Tone {
  float start;     // seconds
  float duration;  // seconds
  float freqFrom, freqTo;
  float gain;
  float harmonics;  // 0 = pure sine, 1 = brighter
};

// Short attack and exponential release keep the sounds click-free.
float envelope(float t, float duration) {
  float attack = std::min(0.004f, duration * 0.2f);
  if (t < attack) return t / attack;
  float rel = (t - attack) / std::max(0.001f, duration - attack);
  return std::exp(-4.2f * rel) * (1.0f - rel * 0.15f);
}

std::vector<int16_t> render(const std::vector<Tone>& tones, float total, float master) {
  size_t n = static_cast<size_t>(total * kSampleRate);
  std::vector<float> mix(n, 0.0f);
  for (const Tone& tone : tones) {
    size_t s0 = static_cast<size_t>(tone.start * kSampleRate);
    size_t len = static_cast<size_t>(tone.duration * kSampleRate);
    float phase = 0.0f;
    for (size_t i = 0; i < len && s0 + i < n; ++i) {
      float t = static_cast<float>(i) / kSampleRate;
      float k = t / tone.duration;
      float f = tone.freqFrom + (tone.freqTo - tone.freqFrom) * k;
      phase += 2.0f * kPi * f / kSampleRate;
      float v = std::sin(phase) + tone.harmonics * (0.35f * std::sin(2.0f * phase) + 0.18f * std::sin(3.0f * phase));
      mix[s0 + i] += v * tone.gain * envelope(t, tone.duration);
    }
  }
  float peak = 0.0f;
  for (float v : mix) peak = std::max(peak, std::fabs(v));
  float norm = peak > 0.0f ? master / peak : 0.0f;
  std::vector<int16_t> out(n);
  for (size_t i = 0; i < n; ++i) out[i] = static_cast<int16_t>(std::clamp(mix[i] * norm, -1.0f, 1.0f) * 32000.0f);
  return out;
}
}  // namespace

std::vector<int16_t> synthesize(Builtin which) {
  switch (which) {
    case Builtin::Navigate: return render({{0.0f, 0.045f, 1850.0f, 1700.0f, 1.0f, 0.1f}}, 0.05f, 0.22f);
    case Builtin::Toggle: return render({{0.0f, 0.035f, 1300.0f, 1450.0f, 1.0f, 0.2f}}, 0.04f, 0.24f);
    case Builtin::Confirm:
      return render({{0.0f, 0.07f, 880.0f, 900.0f, 0.8f, 0.25f}, {0.055f, 0.11f, 1318.0f, 1330.0f, 1.0f, 0.25f}}, 0.17f, 0.34f);
    case Builtin::Back: return render({{0.0f, 0.10f, 700.0f, 470.0f, 1.0f, 0.3f}}, 0.11f, 0.30f);
    case Builtin::Error:
      return render({{0.0f, 0.16f, 196.0f, 190.0f, 1.0f, 1.0f}, {0.0f, 0.16f, 207.0f, 201.0f, 0.8f, 1.0f}}, 0.17f, 0.30f);
  }
  return {};
}

}  // namespace rsf::sfx
