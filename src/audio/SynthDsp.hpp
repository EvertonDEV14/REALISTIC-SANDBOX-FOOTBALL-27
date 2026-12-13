#pragma once
// Building blocks of the match sound synthesis (internal to src/audio):
// random numbers, filters, buffers, the stadium reverb and the voice and
// percussion generators shared by MatchSynth.cpp and CrowdChant.cpp.
#include <cstddef>
#include <cstdint>
#include <vector>

#include "audio/MatchSynth.hpp"

#if defined(__SSE__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 1)
#include <xmmintrin.h>
#define RSF_SYNTH_MXCSR 1
#endif

namespace rsf::sfx::dsp {

// Denormal numbers make the reverberation and the filters crawl while a
// signal decays into silence; the synthesis flushes them to zero and puts
// the previous floating-point mode back when it is done.
struct FlushDenormals {
#ifdef RSF_SYNTH_MXCSR
  unsigned int saved;
  FlushDenormals() : saved(_mm_getcsr()) { _mm_setcsr(saved | 0x8040u); }
  ~FlushDenormals() { _mm_setcsr(saved); }
  FlushDenormals(const FlushDenormals&) = delete;
  FlushDenormals& operator=(const FlushDenormals&) = delete;
#endif
};

inline constexpr float kPi = 3.14159265358979f;
inline constexpr float kTau = 6.28318530717959f;
inline constexpr int kBedRate = 22050;  // crowd and ambience: their energy sits below 6 kHz
inline constexpr int kFxRate = 44100;   // whistle and ball contacts

struct Rand {
  uint32_t s;
  explicit Rand(uint32_t seed) : s(seed ? seed : 0x9E3779B9u) {
    for (int i = 0; i < 4; ++i) next();
  }
  uint32_t next() {
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
  }
  float uni() { return static_cast<float>(next() >> 8) * (1.0f / 16777216.0f); }
  float range(float a, float b) { return a + (b - a) * uni(); }
  float noise() { return uni() * 2.0f - 1.0f; }
  int pick(int n) { return static_cast<int>(next() % static_cast<uint32_t>(n)); }
  // Approximately normal (sum of four uniforms), mean 0 and deviation 1.
  float gauss() { return (uni() + uni() + uni() + uni() - 2.0f) * 1.7320508f; }
};

// Audio EQ cookbook biquad, transposed direct form II.
struct Biquad {
  float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
  float z1 = 0.0f, z2 = 0.0f;
  float run(float x) {
    float y = b0 * x + z1;
    z1 = b1 * x - a1 * y + z2;
    z2 = b2 * x - a2 * y;
    return y;
  }
  void set(float nb0, float nb1, float nb2, float a0, float na1, float na2);
  void bandpass(float f, float q, float sr);  // 0 dB at the centre
  void lowpass(float f, float q, float sr);
  void highpass(float f, float q, float sr);
};

struct PanGain {
  float l = 0.7071f, r = 0.7071f;
};
PanGain panGain(float pan);  // 0 left .. 1 right, equal power

// Interleaved float buffer.
struct Buf {
  int sr = kFxRate;
  int ch = 1;
  std::vector<float> d;
  Buf(int rate, int channels, float seconds);
  size_t frames() const { return d.size() / static_cast<size_t>(ch); }
  float rate() const { return static_cast<float>(sr); }
  void add(size_t frame, float v, const PanGain& g) {
    if (frame >= frames()) return;
    if (ch == 1) {
      d[frame] += v;
    } else {
      d[frame * 2] += v * g.l;
      d[frame * 2 + 1] += v * g.r;
    }
  }
  void mix(const Buf& o, float gain);
};

size_t frameAt(const Buf& b, float seconds);
float rms(const Buf& b);
void scale(Buf& b, float k);
void normalizeRms(Buf& b, float target);
void normalizePeak(Buf& b, float target);
// Fades the last `seconds` out (cosine), so a one-shot never ends with a click.
void fadeTail(Buf& b, float seconds);

// Slowly varying random value 0..1 (cosine-interpolated knots).
struct Drift {
  float a, b, t = 0.0f, period;
  Rand* r;
  Drift(Rand& rng, float periodSeconds) : a(rng.uni()), b(rng.uni()), period(periodSeconds), r(&rng) {}
  float next(float dt);
};

// Reverberation of the stadium bowl: eight damped combs and four all-passes
// per channel (Schroeder/Moorer structure; the right channel uses slightly
// longer delays for width), after a short pre-delay.
void reverb(Buf& b, float wet, float rt60 = 1.5f);
// Places a source in the stands seen from the pitch-side microphones: air
// absorption grows with the distance (metres), the roof and the stands add
// early reflections, the opposite stand returns a late echo, and the bowl
// reverberates.
void stadium(Buf& b, float distance, float wet, float rt60);

// Cross-fades the frames past loopFrames into the head so the buffer loops
// without a seam. Equal power for uncorrelated noise, linear for material
// that repeats exactly (rhythms).
void loopify(Buf& b, size_t loopFrames, bool equalPower);
Pcm toPcm(const Buf& b, bool softClip);

// ---------------------------------------------------------------------------
// Voices
// ---------------------------------------------------------------------------
struct Formants {
  float f1, f2, f3;
};
enum Vowel { kA, kE, kI, kO, kU };
inline constexpr Formants kVowels[5] = {{800, 1200, 2500}, {500, 1800, 2500}, {300, 2200, 2900}, {500, 900, 2400}, {330, 800, 2300}};

// Source (glottal buzz + breath) through three formant filters. The buzz has
// the cycle-to-cycle pitch and level wobble of a real voice (jitter and
// shimmer) and a softened edge, so a crowd of them never fuses into the
// clean chord of a synthesizer.
struct VoiceFx {
  Biquad f1, f2, f3;
  float phase = 0.0f;
  float period = 1.0f, amp = 1.0f;  // this cycle's jitter and shimmer
  float jitter = 0.02f, shimmer = 0.15f;
  float edge = 0.0f;
  void tune(const Formants& v, float k, float sr);
  float tick(float f0, Rand& r, float breath, float sr);
};

struct BabbleOpts {
  int voices = 30;
  float f0Lo = 100.0f, f0Hi = 240.0f;
  float sylLo = 0.10f, sylHi = 0.30f;
  float pauseProb = 0.3f, pauseLo = 0.05f, pauseHi = 0.5f;
  float breath = 0.35f;
  float intonation = 0.12f;  // pitch movement over a syllable (+ falls, - rises)
  float gainLo = 0.2f, gainHi = 1.0f;
  std::vector<int> vowels{kA, kE, kI, kO, kU};
};
// Many people talking at once: each voice says syllables with a random
// vowel, pitch and pause; the sum becomes the murmur of the stands.
void babble(Buf& out, Rand& r, const BabbleOpts& o);

struct ShoutOpts {
  int voices = 40;
  float start = 0.0f, startJitter = 0.2f;
  float len = 2.0f, lenJitter = 0.5f;
  float f0Lo = 200.0f, f0Hi = 380.0f;
  float glide = 1.0f, glideTime = 1.0f;  // pitch multiplier reached after glideTime
  float wobbleHz = 5.5f, wobbleDepth = 0.02f;  // irregular pitch wander of a shouting voice
  float attack = 0.12f, release = 0.8f;
  float breath = 0.3f;
  float gainLo = 0.3f, gainHi = 1.0f;
  std::vector<int> vowels{kA};
};
// Sustained voices (cheering, groaning, booing).
void shout(Buf& out, Rand& r, const ShoutOpts& o);

// The supporters' drum section and chanting of ChantHome / ChantAway
// (CrowdChant.cpp).
Pcm chantLoop(MatchLoop which, uint32_t seed);

// One hand clap of someone in the stands (pan 0 left .. 1 right; negative =
// anywhere).
void clap(Buf& out, Rand& r, float at, float gain, float pan = -1.0f);

}  // namespace rsf::sfx::dsp
