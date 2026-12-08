#include "audio/MatchSynth.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace rsf::sfx {

namespace {

constexpr float kPi = 3.14159265358979f;
constexpr float kTau = 6.28318530717959f;
constexpr int kBedRate = 22050;  // crowd and ambience: their energy sits below 6 kHz
constexpr int kFxRate = 44100;   // whistle and ball contacts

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
  void set(float nb0, float nb1, float nb2, float a0, float na1, float na2) {
    b0 = nb0 / a0;
    b1 = nb1 / a0;
    b2 = nb2 / a0;
    a1 = na1 / a0;
    a2 = na2 / a0;
  }
  static float omega(float f, float sr) { return kTau * std::clamp(f, 10.0f, sr * 0.45f) / sr; }
  void bandpass(float f, float q, float sr) {  // 0 dB at the centre
    float w = omega(f, sr), al = std::sin(w) / (2.0f * q), c = std::cos(w);
    set(al, 0.0f, -al, 1.0f + al, -2.0f * c, 1.0f - al);
  }
  void lowpass(float f, float q, float sr) {
    float w = omega(f, sr), al = std::sin(w) / (2.0f * q), c = std::cos(w);
    set((1.0f - c) * 0.5f, 1.0f - c, (1.0f - c) * 0.5f, 1.0f + al, -2.0f * c, 1.0f - al);
  }
  void highpass(float f, float q, float sr) {
    float w = omega(f, sr), al = std::sin(w) / (2.0f * q), c = std::cos(w);
    set((1.0f + c) * 0.5f, -(1.0f + c), (1.0f + c) * 0.5f, 1.0f + al, -2.0f * c, 1.0f - al);
  }
};

struct PanGain {
  float l = 0.7071f, r = 0.7071f;
};
PanGain panGain(float pan) {  // 0 left .. 1 right, equal power
  pan = std::clamp(pan, 0.0f, 1.0f);
  return PanGain{std::cos(pan * kPi * 0.5f), std::sin(pan * kPi * 0.5f)};
}

// Interleaved float buffer.
struct Buf {
  int sr = kFxRate;
  int ch = 1;
  std::vector<float> d;
  Buf(int rate, int channels, float seconds)
      : sr(rate), ch(channels), d(static_cast<size_t>(std::max(0.0f, seconds) * static_cast<float>(rate)) * static_cast<size_t>(channels), 0.0f) {}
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
  void mix(const Buf& o, float gain) {
    size_t n = std::min(d.size(), o.d.size());
    for (size_t i = 0; i < n; ++i) d[i] += o.d[i] * gain;
  }
};

size_t frameAt(const Buf& b, float seconds) { return static_cast<size_t>(std::max(0.0f, seconds) * b.rate()); }

float rms(const Buf& b) {
  if (b.d.empty()) return 0.0f;
  double s = 0.0;
  for (float v : b.d) s += static_cast<double>(v) * v;
  return static_cast<float>(std::sqrt(s / static_cast<double>(b.d.size())));
}

void scale(Buf& b, float k) {
  for (float& v : b.d) v *= k;
}

void normalizeRms(Buf& b, float target) {
  float r = rms(b);
  if (r > 1e-7f) scale(b, target / r);
}

void normalizePeak(Buf& b, float target) {
  float p = 0.0f;
  for (float v : b.d) p = std::max(p, std::fabs(v));
  if (p > 1e-7f) scale(b, target / p);
}

// Fades the last `seconds` out (cosine), so a one-shot never ends with a click.
void fadeTail(Buf& b, float seconds) {
  size_t n = std::min(b.frames(), frameAt(b, seconds));
  if (n == 0) return;
  size_t start = b.frames() - n;
  for (size_t i = 0; i < n; ++i) {
    float g = 0.5f + 0.5f * std::cos(kPi * static_cast<float>(i + 1) / static_cast<float>(n));
    for (int c = 0; c < b.ch; ++c) b.d[(start + i) * static_cast<size_t>(b.ch) + static_cast<size_t>(c)] *= g;
  }
}

// Slowly varying random value 0..1 (cosine-interpolated knots).
struct Drift {
  float a, b, t = 0.0f, period;
  Rand* r;
  Drift(Rand& rng, float periodSeconds) : a(rng.uni()), b(rng.uni()), period(periodSeconds), r(&rng) {}
  float next(float dt) {
    t += dt / period;
    while (t >= 1.0f) {
      t -= 1.0f;
      a = b;
      b = r->uni();
    }
    float k = 0.5f - 0.5f * std::cos(t * kPi);
    return a + (b - a) * k;
  }
};

// Schroeder reverb: four damped combs and two all-passes per channel (the
// right channel uses longer delays for width). Approximates the reflections
// of the stands and the roof.
void reverb(Buf& b, float wet, float rt60 = 1.5f) {
  if (wet <= 0.0f) return;
  const float combMs[4] = {29.7f, 37.1f, 41.1f, 43.7f};
  const float apMs[2] = {5.0f, 1.7f};
  size_t n = b.frames();
  for (int c = 0; c < b.ch; ++c) {
    float spread = c == 0 ? 0.0f : 1.37f;
    std::vector<float> out(n, 0.0f);
    for (float ms : combMs) {
      size_t delay = static_cast<size_t>((ms + spread) * 0.001f * b.rate());
      float g = std::pow(10.0f, -3.0f * (ms + spread) * 0.001f / rt60);
      std::vector<float> line(delay, 0.0f);
      size_t pos = 0;
      float damp = 0.0f;
      for (size_t i = 0; i < n; ++i) {
        float y = line[pos];
        damp = y * 0.55f + damp * 0.45f;  // high frequencies die first
        line[pos] = b.d[i * static_cast<size_t>(b.ch) + static_cast<size_t>(c)] + damp * g;
        pos = (pos + 1) % delay;
        out[i] += y * 0.25f;
      }
    }
    for (float ms : apMs) {
      size_t delay = static_cast<size_t>((ms + spread * 0.3f) * 0.001f * b.rate());
      std::vector<float> line(std::max<size_t>(1, delay), 0.0f);
      size_t pos = 0;
      for (size_t i = 0; i < n; ++i) {
        float buf = line[pos];
        float x = out[i];
        float y = -0.7f * x + buf;
        line[pos] = x + 0.7f * y;
        pos = (pos + 1) % line.size();
        out[i] = y;
      }
    }
    for (size_t i = 0; i < n; ++i) {
      float& v = b.d[i * static_cast<size_t>(b.ch) + static_cast<size_t>(c)];
      v = v * (1.0f - wet * 0.5f) + out[i] * wet;
    }
  }
}

// Cross-fades the frames past loopFrames into the head so the buffer loops
// without a seam. Equal power for uncorrelated noise, linear for material
// that repeats exactly (rhythms).
void loopify(Buf& b, size_t loopFrames, bool equalPower) {
  size_t total = b.frames();
  if (loopFrames >= total) return;
  size_t x = total - loopFrames;
  size_t ch = static_cast<size_t>(b.ch);
  for (size_t i = 0; i < x; ++i) {
    float a = static_cast<float>(i) / static_cast<float>(x);
    float gh = equalPower ? std::sqrt(a) : a;
    float gt = equalPower ? std::sqrt(1.0f - a) : 1.0f - a;
    for (size_t c = 0; c < ch; ++c) {
      float& head = b.d[i * ch + c];
      head = head * gh + b.d[(loopFrames + i) * ch + c] * gt;
    }
  }
  b.d.resize(loopFrames * ch);
}

Pcm toPcm(const Buf& b, bool softClip) {
  Pcm p;
  p.sampleRate = b.sr;
  p.channels = b.ch;
  p.samples.resize(b.d.size());
  for (size_t i = 0; i < b.d.size(); ++i) {
    float v = softClip ? std::tanh(b.d[i]) : std::clamp(b.d[i], -1.0f, 1.0f);
    p.samples[i] = static_cast<int16_t>(std::lround(v * 32000.0f));
  }
  return p;
}

// ---------------------------------------------------------------------------
// Voices
// ---------------------------------------------------------------------------
struct Formants {
  float f1, f2, f3;
};
enum Vowel { kA, kE, kI, kO, kU };
constexpr Formants kVowels[5] = {{800, 1200, 2500}, {500, 1800, 2500}, {300, 2200, 2900}, {500, 900, 2400}, {330, 800, 2300}};

// Source (saw + breath noise) through three formant filters.
struct VoiceFx {
  Biquad f1, f2, f3;
  float phase = 0.0f;
  void tune(const Formants& v, float k, float sr) {
    f1.bandpass(v.f1 * k, std::max(2.0f, v.f1 * k / 90.0f), sr);
    f2.bandpass(v.f2 * k, std::max(3.0f, v.f2 * k / 120.0f), sr);
    f3.bandpass(v.f3 * k, std::max(4.0f, v.f3 * k / 160.0f), sr);
  }
  float tick(float f0, float noise, float breath, float sr) {
    phase += f0 / sr;
    if (phase >= 1.0f) phase -= 1.0f;
    float src = (2.0f * phase - 1.0f) * (1.0f - breath) + noise * breath * 1.6f;
    return f1.run(src) + 0.6f * f2.run(src) + 0.25f * f3.run(src);
  }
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
void babble(Buf& out, Rand& r, const BabbleOpts& o) {
  const float sr = out.rate();
  const float end = static_cast<float>(out.frames()) / sr;
  for (int v = 0; v < o.voices; ++v) {
    PanGain pg = panGain(r.uni());
    float g = r.range(o.gainLo, o.gainHi);
    g *= g;
    float k = r.range(0.95f, 1.22f);
    float base = r.range(o.f0Lo, o.f0Hi);
    VoiceFx fx;
    float t = r.range(0.0f, 0.6f);
    while (t < end) {
      if (r.uni() < o.pauseProb) t += r.range(o.pauseLo, o.pauseHi);
      float len = r.range(o.sylLo, o.sylHi);
      fx.tune(kVowels[o.vowels[static_cast<size_t>(r.pick(static_cast<int>(o.vowels.size())))]], k, sr);
      float f0 = base * r.range(0.9f, 1.1f);
      size_t n0 = frameAt(out, t), n1 = frameAt(out, t + len);
      float inv = 1.0f / static_cast<float>(std::max<size_t>(1, n1 - n0));
      for (size_t n = n0; n < n1 && n < out.frames(); ++n) {
        float x = static_cast<float>(n - n0) * inv;
        float env = std::min(1.0f, x / 0.18f) * std::min(1.0f, (1.0f - x) / 0.3f);
        float pitch = f0 * (1.0f + o.intonation * (0.5f - x));
        out.add(n, fx.tick(pitch, r.noise(), o.breath, sr) * env * g, pg);
      }
      t += len;
    }
  }
}

struct ShoutOpts {
  int voices = 40;
  float start = 0.0f, startJitter = 0.2f;
  float len = 2.0f, lenJitter = 0.5f;
  float f0Lo = 200.0f, f0Hi = 380.0f;
  float glide = 1.0f, glideTime = 1.0f;  // pitch multiplier reached after glideTime
  float vibratoHz = 5.5f, vibratoDepth = 0.02f;
  float attack = 0.12f, release = 0.8f;
  float breath = 0.3f;
  float gainLo = 0.3f, gainHi = 1.0f;
  std::vector<int> vowels{kA};
};

// Sustained voices (cheering, groaning, booing).
void shout(Buf& out, Rand& r, const ShoutOpts& o) {
  const float sr = out.rate();
  for (int v = 0; v < o.voices; ++v) {
    PanGain pg = panGain(r.uni());
    float g = r.range(o.gainLo, o.gainHi);
    g *= g;
    float onset = o.start + r.range(0.0f, o.startJitter);
    float len = std::max(0.2f, o.len + r.range(-o.lenJitter, o.lenJitter));
    float f0 = r.range(o.f0Lo, o.f0Hi);
    float vib = o.vibratoHz * r.range(0.85f, 1.15f), vp = r.range(0.0f, kTau);
    VoiceFx fx;
    fx.tune(kVowels[o.vowels[static_cast<size_t>(r.pick(static_cast<int>(o.vowels.size())))]], r.range(0.95f, 1.2f), sr);
    size_t n0 = frameAt(out, onset), count = frameAt(out, len);
    for (size_t i = 0; i < count && n0 + i < out.frames(); ++i) {
      float t = static_cast<float>(i) / sr;
      float env = std::min(1.0f, t / o.attack) * std::clamp((len - t) / o.release, 0.0f, 1.0f);
      float glide = std::pow(o.glide, std::min(1.0f, t / o.glideTime));
      vp += kTau * vib / sr;
      float pitch = f0 * glide * (1.0f + o.vibratoDepth * std::sin(vp));
      out.add(n0 + i, fx.tick(pitch, r.noise(), o.breath, sr) * env * g, pg);
    }
  }
}

// ---------------------------------------------------------------------------
// Percussion and impacts
// ---------------------------------------------------------------------------
void clap(Buf& out, Rand& r, float at, float gain) {
  Biquad bp;
  bp.bandpass(r.range(900.0f, 2400.0f), 1.3f, out.rate());
  PanGain pg = panGain(r.uni());
  size_t n0 = frameAt(out, at), count = frameAt(out, 0.035f);
  float second = r.range(0.002f, 0.006f);
  for (size_t i = 0; i < count; ++i) {
    float t = static_cast<float>(i) / out.rate();
    float env = std::exp(-t / 0.006f) + (t > second ? 0.5f * std::exp(-(t - second) / 0.005f) : 0.0f);
    out.add(n0 + i, bp.run(r.noise()) * env * gain * 2.5f, pg);
  }
}

// Surdo (big bass drum of the stands).
void surdo(Buf& out, Rand& r, float at, float gain, float pan) {
  Biquad lp;
  lp.lowpass(1200.0f, 0.7f, out.rate());
  PanGain pg = panGain(pan);
  size_t n0 = frameAt(out, at), count = frameAt(out, 0.6f);
  float ph = 0.0f;
  for (size_t i = 0; i < count; ++i) {
    float t = static_cast<float>(i) / out.rate();
    float f = 52.0f + 45.0f * std::exp(-t / 0.03f);
    ph += kTau * f / out.rate();
    if (ph > kTau) ph -= kTau;
    float body = std::sin(ph) * std::exp(-t / 0.24f) * std::min(1.0f, t / 0.002f);
    float click = lp.run(r.noise()) * std::exp(-t / 0.006f) * 0.35f;
    out.add(n0 + i, (body + click) * gain, pg);
  }
}

// Caixa (snare drum).
void caixa(Buf& out, Rand& r, float at, float gain, float pan) {
  Biquad hp, bp;
  hp.highpass(1800.0f, 0.7f, out.rate());
  bp.bandpass(3500.0f, 0.8f, out.rate());
  PanGain pg = panGain(pan);
  size_t n0 = frameAt(out, at), count = frameAt(out, 0.2f);
  for (size_t i = 0; i < count; ++i) {
    float t = static_cast<float>(i) / out.rate();
    float nz = r.noise();
    float y = (hp.run(nz) * 0.6f + bp.run(nz) * 0.5f) * std::exp(-t / 0.045f) + std::sin(kTau * 190.0f * t) * std::exp(-t / 0.03f) * 0.35f;
    out.add(n0 + i, y * gain, pg);
  }
}

struct Impact {
  float f0, f1, tau, amp;              // pitch-dropping thump
  float slapF, slapQ, slapTau, slapAmp;  // leather / glove slap
  float click;                          // very short bright transient
};

void impact(Buf& out, Rand& r, float at, const Impact& k, float len) {
  Biquad bp, hp;
  bp.bandpass(k.slapF, k.slapQ, out.rate());
  hp.highpass(3000.0f, 0.7f, out.rate());
  PanGain pg;
  size_t n0 = frameAt(out, at), count = frameAt(out, len);
  float ph = 0.0f;
  for (size_t i = 0; i < count; ++i) {
    float t = static_cast<float>(i) / out.rate();
    float f = k.f1 + (k.f0 - k.f1) * std::exp(-t / 0.03f);
    ph += kTau * f / out.rate();
    if (ph > kTau) ph -= kTau;
    float thump = std::sin(ph) * std::exp(-t / k.tau) * std::min(1.0f, t / 0.0015f) * k.amp;
    float nz = r.noise();
    float slap = bp.run(nz) * std::exp(-t / k.slapTau) * k.slapAmp * 3.0f;
    float click = hp.run(nz) * std::exp(-t / 0.0015f) * k.click;
    out.add(n0 + i, thump + slap + click, pg);
  }
}

// Struck metal tube (goal frame): inharmonic partials with fast decay of
// the upper ones, plus a detuned copy for the beating of a real post.
void clang(Buf& out, Rand& r, float at, float f0, float len) {
  const float ratio[5] = {1.0f, 2.76f, 5.40f, 8.93f, 13.34f};
  const float amp[5] = {1.0f, 0.7f, 0.45f, 0.3f, 0.18f};
  const float tau[5] = {0.9f, 0.55f, 0.32f, 0.2f, 0.12f};
  PanGain pg;
  size_t n0 = frameAt(out, at), count = frameAt(out, len);
  float ph[10] = {};
  for (size_t i = 0; i < count; ++i) {
    float t = static_cast<float>(i) / out.rate();
    float y = 0.0f;
    for (int p = 0; p < 5; ++p) {
      float e = std::exp(-t / tau[p]) * amp[p];
      ph[p] += kTau * f0 * ratio[p] / out.rate();
      ph[p + 5] += kTau * f0 * ratio[p] * 1.007f / out.rate();
      if (ph[p] > kTau) ph[p] -= kTau;
      if (ph[p + 5] > kTau) ph[p + 5] -= kTau;
      y += (std::sin(ph[p]) + 0.5f * std::sin(ph[p + 5])) * e;
    }
    y *= std::min(1.0f, t / 0.001f);
    out.add(n0 + i, y * 0.5f, pg);
  }
  impact(out, r, at, Impact{160.0f, 90.0f, 0.03f, 0.7f, 2400.0f, 1.0f, 0.004f, 0.4f, 0.5f}, 0.2f);
}

// Pea whistle: a ~3 kHz tone warbled by the pea (~28 Hz), with harmonics
// and breath noise.
void whistle(Buf& out, Rand& r, float at, float len) {
  float f0 = 2900.0f * r.range(0.985f, 1.015f), trill = r.range(25.0f, 31.0f), tp = r.range(0.0f, kTau), ph = 0.0f;
  Biquad br;
  br.bandpass(3200.0f, 1.5f, out.rate());
  PanGain pg;
  size_t n0 = frameAt(out, at), count = frameAt(out, len + 0.07f);
  for (size_t i = 0; i < count; ++i) {
    float t = static_cast<float>(i) / out.rate();
    float env = std::min(1.0f, t / 0.012f) * std::clamp((len + 0.06f - t) / 0.06f, 0.0f, 1.0f);
    tp += kTau * trill / out.rate();
    float fm = 1.0f + 0.03f * std::sin(tp);
    float am = 0.7f + 0.3f * std::sin(tp + 0.8f);
    float bend = 1.0f - 0.07f * std::exp(-t / 0.025f);
    ph += kTau * f0 * fm * bend / out.rate();
    if (ph > kTau) ph -= kTau;
    float s = std::sin(ph) + 0.2f * std::sin(2.0f * ph) + 0.06f * std::sin(3.0f * ph);
    out.add(n0 + i, (s * am * 0.8f + br.run(r.noise()) * 0.5f) * env, pg);
  }
}

// ---------------------------------------------------------------------------
// Chants
// ---------------------------------------------------------------------------
struct Note {
  float beat, len;
  int semi;  // semitones above the root; -99 = rest
};

void choir(Buf& out, Rand& r, const std::vector<Note>& notes, float bpm, float rootHz, int singers, int vowel, float cycleBeats) {
  const float sr = out.rate();
  const float beatSec = 60.0f / bpm;
  const float end = static_cast<float>(out.frames()) / sr;
  for (int s = 0; s < singers; ++s) {
    PanGain pg = panGain(r.uni());
    float g = r.range(0.35f, 1.0f);
    float detune = std::pow(2.0f, r.range(-25.0f, 25.0f) / 1200.0f) * (r.uni() < 0.35f ? 0.5f : 1.0f);
    VoiceFx fx;
    fx.tune(kVowels[vowel], r.range(0.95f, 1.2f), sr);
    float vp = r.range(0.0f, kTau);
    for (float cycle = 0.0f; cycle * cycleBeats * beatSec < end; cycle += 1.0f) {
      for (const Note& n : notes) {
        if (n.semi == -99) continue;
        float start = (cycle * cycleBeats + n.beat) * beatSec + r.range(-0.035f, 0.035f);
        float len = n.len * beatSec * 0.92f;
        if (start >= end) continue;
        float f = rootHz * std::pow(2.0f, static_cast<float>(n.semi) / 12.0f) * detune;
        size_t n0 = frameAt(out, start), count = frameAt(out, len);
        for (size_t i = 0; i < count && n0 + i < out.frames(); ++i) {
          float t = static_cast<float>(i) / sr;
          float env = std::min(1.0f, t / 0.05f) * std::clamp((len - t) / 0.08f, 0.0f, 1.0f);
          vp += kTau * 5.0f / sr;
          float vib = t > 0.15f ? 0.012f * std::sin(vp) : 0.0f;
          out.add(n0 + i, fx.tick(f * (1.0f + vib), r.noise(), 0.18f, sr) * env * g, pg);
        }
      }
    }
  }
}

struct ChantSpec {
  float bpm = 120.0f;
  float rootHz = 196.0f;
  int vowel = kO;
  int singers = 24;
  std::vector<Note> melody;
  std::vector<std::pair<float, float>> surdoHits;  // (beat in bar, gain)
  std::array<float, 16> caixa{};                   // 16th-note accents per bar
  std::vector<float> clapBeats;                    // beats of the bar with mass claps
  int clappers = 32;
};

Pcm chant(const ChantSpec& c, uint32_t seed) {
  Rand r(seed);
  const float beatSec = 60.0f / c.bpm;
  const float cycle = 16.0f * beatSec;  // four bars
  const float xfade = 0.25f;
  Buf voices(kBedRate, 2, cycle + xfade), drums(kBedRate, 2, cycle + xfade), claps(kBedRate, 2, cycle + xfade);
  choir(voices, r, c.melody, c.bpm, c.rootHz, c.singers, c.vowel, 16.0f);
  for (int bar = 0; bar < 5; ++bar) {
    float barStart = static_cast<float>(bar) * 4.0f * beatSec;
    if (barStart > cycle + xfade) break;
    for (auto [beat, gain] : c.surdoHits) {
      surdo(drums, r, barStart + beat * beatSec + r.range(-0.006f, 0.006f), gain, 0.42f);
      surdo(drums, r, barStart + beat * beatSec + r.range(0.004f, 0.012f), gain * 0.6f, 0.62f);
    }
    for (int k = 0; k < 16; ++k) {
      float acc = c.caixa[static_cast<size_t>(k)];
      if (acc <= 0.0f) continue;
      caixa(drums, r, barStart + static_cast<float>(k) * beatSec * 0.25f + r.range(-0.004f, 0.004f), acc, 0.55f);
    }
    for (float beat : c.clapBeats)
      for (int p = 0; p < c.clappers; ++p) clap(claps, r, barStart + beat * beatSec + r.range(-0.022f, 0.022f), r.range(0.3f, 1.0f));
  }
  normalizeRms(voices, 0.09f);
  normalizeRms(drums, 0.075f);
  normalizeRms(claps, 0.04f);
  voices.mix(drums, 1.0f);
  voices.mix(claps, 1.0f);
  reverb(voices, 0.3f, 1.6f);
  normalizeRms(voices, 0.15f);
  loopify(voices, static_cast<size_t>(cycle * kBedRate), false);
  return toPcm(voices, true);
}

ChantSpec homeChant() {
  ChantSpec c;
  c.bpm = 120.0f;
  c.rootHz = 196.0f;  // G3
  c.vowel = kO;
  c.singers = 26;
  // Original melody (major): call in bars 1-2, answer in bars 3-4.
  c.melody = {{0, 1, 7},  {1, 1, 7},  {2, 1, 9},  {3, 1, 7},  {4, 2, 4},  {6, 1, 4},  {7, 1, 2},
              {8, 1, 4},  {9, 1, 7},  {10, 2, 9}, {12, 1, 7}, {13, 1, 4}, {14, 2, 0}};
  c.surdoHits = {{0.0f, 1.0f}, {1.5f, 0.5f}, {2.0f, 0.9f}, {3.0f, 0.45f}};
  c.caixa = {0.9f, 0.25f, 0.25f, 0.8f, 0.25f, 0.25f, 0.8f, 0.25f, 0.9f, 0.25f, 0.25f, 0.8f, 0.25f, 0.25f, 0.8f, 0.3f};
  c.clapBeats = {1.0f, 3.0f};
  c.clappers = 36;
  return c;
}

ChantSpec awayChant() {
  ChantSpec c;
  c.bpm = 120.0f;
  c.rootHz = 174.6f;  // F3
  c.vowel = kA;
  c.singers = 20;
  // Original melody (minor feel).
  c.melody = {{0, 0.5f, 0}, {0.5f, 0.5f, 0}, {1, 1, 3},  {2, 1, 5},  {3, 1, 3}, {4, 2, 0},  {6, 2, -2},
              {8, 1, 0},    {9, 1, 3},       {10, 1, 5}, {11, 1, 7}, {12, 2, 5}, {14, 2, 3}};
  c.surdoHits = {{0.0f, 1.0f}, {0.75f, 0.45f}, {2.0f, 0.9f}, {2.5f, 0.5f}, {3.0f, 0.4f}};
  c.caixa = {0.9f, 0.0f, 0.3f, 0.3f, 0.8f, 0.0f, 0.3f, 0.3f, 0.9f, 0.0f, 0.3f, 0.3f, 0.8f, 0.3f, 0.6f, 0.3f};
  c.clapBeats = {0.0f, 1.0f, 2.0f, 3.0f};
  c.clappers = 22;
  return c;
}

// ---------------------------------------------------------------------------
// Beds
// ---------------------------------------------------------------------------
void brownNoise(Buf& out, Rand& r, float cutoff, float gain, Drift* gust) {
  for (int c = 0; c < out.ch; ++c) {
    Biquad lp;
    lp.lowpass(cutoff, 0.7f, out.rate());
    float b = 0.0f;
    for (size_t i = 0; i < out.frames(); ++i) {
      b = b * 0.995f + r.noise() * 0.05f;
      float g = gain * (gust && c == 0 ? 0.45f + 0.55f * gust->next(1.0f / out.rate()) : 1.0f);
      out.d[i * static_cast<size_t>(out.ch) + static_cast<size_t>(c)] += lp.run(b) * g;
    }
  }
}

Pcm crowdBed(uint32_t seed) {
  Rand r(seed);
  const float loop = 10.0f, xf = 1.0f;
  Buf voices(kBedRate, 2, loop + xf), rumble(kBedRate, 2, loop + xf);
  BabbleOpts o;
  o.voices = 44;
  o.f0Lo = 95.0f;
  o.f0Hi = 260.0f;
  o.sylLo = 0.09f;
  o.sylHi = 0.28f;
  o.pauseProb = 0.35f;
  o.pauseHi = 0.6f;
  babble(voices, r, o);
  brownNoise(rumble, r, 220.0f, 1.0f, nullptr);
  normalizeRms(voices, 0.1f);
  normalizeRms(rumble, 0.045f);
  voices.mix(rumble, 1.0f);
  reverb(voices, 0.32f, 1.6f);
  normalizeRms(voices, 0.14f);
  loopify(voices, static_cast<size_t>(loop * kBedRate), true);
  return toPcm(voices, true);
}

Pcm crowdTension(uint32_t seed) {
  Rand r(seed);
  const float loop = 10.0f, xf = 1.0f;
  Buf voices(kBedRate, 2, loop + xf), roar(kBedRate, 2, loop + xf);
  BabbleOpts o;
  o.voices = 40;
  o.f0Lo = 170.0f;
  o.f0Hi = 340.0f;
  o.sylLo = 0.35f;
  o.sylHi = 1.1f;
  o.pauseProb = 0.15f;
  o.breath = 0.3f;
  o.intonation = -0.15f;  // rising: anticipation
  o.vowels = {kA, kO, kE};
  babble(voices, r, o);
  Drift swell(r, 2.4f);
  for (int c = 0; c < 2; ++c) {
    Biquad bp;
    bp.bandpass(900.0f, 0.55f, kBedRate);
    for (size_t i = 0; i < roar.frames(); ++i) {
      float g = c == 0 ? 0.55f + 0.45f * swell.next(1.0f / kBedRate) : 1.0f;
      roar.d[i * 2 + static_cast<size_t>(c)] = bp.run(r.noise()) * g;
    }
  }
  normalizeRms(voices, 0.1f);
  normalizeRms(roar, 0.05f);
  voices.mix(roar, 1.0f);
  reverb(voices, 0.35f, 1.6f);
  normalizeRms(voices, 0.14f);
  loopify(voices, static_cast<size_t>(loop * kBedRate), true);
  return toPcm(voices, true);
}

Pcm ambience(uint32_t seed) {
  Rand r(seed);
  const float loop = 12.0f, xf = 1.0f;
  Buf wind(kBedRate, 2, loop + xf), city(kBedRate, 2, loop + xf), hiss(kBedRate, 2, loop + xf);
  Drift gust(r, 2.5f);
  brownNoise(wind, r, 450.0f, 1.0f, &gust);
  brownNoise(city, r, 90.0f, 1.0f, nullptr);
  for (int c = 0; c < 2; ++c) {
    Biquad hp;
    hp.highpass(5000.0f, 0.7f, kBedRate);
    for (size_t i = 0; i < hiss.frames(); ++i) hiss.d[i * 2 + static_cast<size_t>(c)] = hp.run(r.noise());
  }
  normalizeRms(wind, 0.06f);
  normalizeRms(city, 0.04f);
  normalizeRms(hiss, 0.006f);
  wind.mix(city, 1.0f);
  wind.mix(hiss, 1.0f);
  normalizeRms(wind, 0.08f);
  loopify(wind, static_cast<size_t>(loop * kBedRate), true);
  return toPcm(wind, true);
}

}  // namespace

const char* matchLoopName(MatchLoop l) {
  switch (l) {
    case MatchLoop::CrowdBed: return "crowd-bed";
    case MatchLoop::CrowdTension: return "crowd-tension";
    case MatchLoop::ChantHome: return "chant-home";
    case MatchLoop::ChantAway: return "chant-away";
    case MatchLoop::Ambience: return "ambience";
  }
  return "loop";
}

const char* matchShotName(MatchShot s) {
  static const char* kNames[kMatchShotCount] = {"whistle-short", "whistle-double", "whistle-end", "kick-pass", "kick-shot",
                                                "header",        "touch",          "bounce",      "catch",     "parry",
                                                "post",          "net",            "boards",      "tackle",    "roar",
                                                "groan",         "gasp",           "applause",    "jeers"};
  int i = static_cast<int>(s);
  return i >= 0 && i < kMatchShotCount ? kNames[i] : "shot";
}

Pcm synthesizeLoop(MatchLoop which, uint32_t seed) {
  switch (which) {
    case MatchLoop::CrowdBed: return crowdBed(seed);
    case MatchLoop::CrowdTension: return crowdTension(seed + 1);
    case MatchLoop::ChantHome: return chant(homeChant(), seed + 2);
    case MatchLoop::ChantAway: return chant(awayChant(), seed + 3);
    case MatchLoop::Ambience: return ambience(seed + 4);
  }
  return {};
}

Pcm synthesizeShot(MatchShot which, uint32_t seed) {
  Rand r(seed * 2654435761u + static_cast<uint32_t>(which) * 97u + 1u);
  switch (which) {
    case MatchShot::WhistleShort: {
      Buf b(kFxRate, 1, 0.45f);
      whistle(b, r, 0.0f, 0.32f);
      normalizePeak(b, 0.85f);
      return toPcm(b, false);
    }
    case MatchShot::WhistleDouble: {
      Buf b(kFxRate, 1, 1.75f);
      whistle(b, r, 0.0f, 0.3f);
      whistle(b, r, 0.45f, 1.15f);
      normalizePeak(b, 0.85f);
      return toPcm(b, false);
    }
    case MatchShot::WhistleEnd: {
      Buf b(kFxRate, 1, 2.6f);
      whistle(b, r, 0.0f, 0.3f);
      whistle(b, r, 0.42f, 0.3f);
      whistle(b, r, 0.84f, 1.5f);
      normalizePeak(b, 0.85f);
      return toPcm(b, false);
    }
    case MatchShot::KickPass: {
      Buf b(kFxRate, 1, 0.3f);
      impact(b, r, 0.0f, Impact{150.0f, 70.0f, 0.045f, 0.8f, 1300.0f, 1.1f, 0.011f, 0.55f, 0.25f}, 0.3f);
      normalizePeak(b, 0.9f);
      return toPcm(b, false);
    }
    case MatchShot::KickShot: {
      Buf b(kFxRate, 1, 0.45f);
      impact(b, r, 0.0f, Impact{130.0f, 55.0f, 0.075f, 1.0f, 950.0f, 1.0f, 0.017f, 0.85f, 0.45f}, 0.45f);
      normalizePeak(b, 0.92f);
      return toPcm(b, false);
    }
    case MatchShot::Header: {
      Buf b(kFxRate, 1, 0.3f);
      impact(b, r, 0.0f, Impact{240.0f, 140.0f, 0.04f, 0.8f, 700.0f, 1.2f, 0.014f, 0.45f, 0.1f}, 0.3f);
      normalizePeak(b, 0.85f);
      return toPcm(b, false);
    }
    case MatchShot::Touch: {
      Buf b(kFxRate, 1, 0.2f);
      impact(b, r, 0.0f, Impact{120.0f, 85.0f, 0.025f, 0.5f, 1500.0f, 1.3f, 0.008f, 0.25f, 0.05f}, 0.2f);
      normalizePeak(b, 0.8f);
      return toPcm(b, false);
    }
    case MatchShot::Bounce: {
      Buf b(kFxRate, 1, 0.2f);
      impact(b, r, 0.0f, Impact{95.0f, 60.0f, 0.035f, 0.6f, 900.0f, 1.0f, 0.006f, 0.15f, 0.0f}, 0.2f);
      normalizePeak(b, 0.8f);
      return toPcm(b, false);
    }
    case MatchShot::Catch: {
      Buf b(kFxRate, 1, 0.32f);
      impact(b, r, 0.0f, Impact{110.0f, 80.0f, 0.04f, 0.6f, 1700.0f, 0.9f, 0.025f, 0.8f, 0.1f}, 0.3f);
      impact(b, r, 0.012f, Impact{100.0f, 80.0f, 0.02f, 0.2f, 1400.0f, 1.0f, 0.02f, 0.4f, 0.0f}, 0.25f);
      normalizePeak(b, 0.85f);
      return toPcm(b, false);
    }
    case MatchShot::Parry: {
      Buf b(kFxRate, 1, 0.32f);
      impact(b, r, 0.0f, Impact{140.0f, 75.0f, 0.05f, 0.7f, 1100.0f, 1.0f, 0.02f, 0.9f, 0.3f}, 0.3f);
      normalizePeak(b, 0.88f);
      return toPcm(b, false);
    }
    case MatchShot::Post: {
      Buf b(kFxRate, 1, 1.6f);
      clang(b, r, 0.0f, 410.0f * r.range(0.97f, 1.03f), 1.6f);
      normalizePeak(b, 0.9f);
      return toPcm(b, false);
    }
    case MatchShot::Net: {
      Buf b(kFxRate, 1, 0.7f);
      Biquad bp, lp;
      bp.bandpass(2800.0f, 0.6f, kFxRate);
      lp.lowpass(700.0f, 0.7f, kFxRate);
      float rattle = r.range(32.0f, 44.0f);
      for (size_t i = 0; i < b.frames(); ++i) {
        float t = static_cast<float>(i) / kFxRate;
        float att = std::min(1.0f, t / 0.004f);
        float nz = r.noise();
        float y = bp.run(nz) * std::exp(-t / 0.13f) * (1.0f + 0.6f * std::sin(kTau * rattle * t)) + lp.run(nz) * std::exp(-t / 0.2f) * 0.5f;
        b.d[i] = y * att;
      }
      normalizePeak(b, 0.85f);
      return toPcm(b, false);
    }
    case MatchShot::Boards: {
      Buf b(kFxRate, 1, 0.45f);
      impact(b, r, 0.0f, Impact{170.0f, 120.0f, 0.07f, 0.9f, 600.0f, 4.0f, 0.09f, 0.25f, 0.2f}, 0.45f);
      normalizePeak(b, 0.85f);
      return toPcm(b, false);
    }
    case MatchShot::Tackle: {
      Buf b(kFxRate, 1, 0.4f);
      impact(b, r, 0.0f, Impact{85.0f, 55.0f, 0.06f, 0.9f, 500.0f, 0.7f, 0.045f, 0.6f, 0.0f}, 0.4f);
      Biquad hp;
      hp.highpass(2200.0f, 0.7f, kFxRate);
      for (size_t i = 0; i < b.frames(); ++i) {
        float t = static_cast<float>(i) / kFxRate;
        b.d[i] += hp.run(r.noise()) * std::exp(-t / 0.09f) * 0.18f;
      }
      normalizePeak(b, 0.85f);
      return toPcm(b, false);
    }
    case MatchShot::Roar: {
      Buf b(kBedRate, 2, 4.8f), noise(kBedRate, 2, 4.8f), claps(kBedRate, 2, 4.8f);
      ShoutOpts o;
      o.voices = 52;
      o.startJitter = 0.3f;
      o.len = 3.2f;
      o.lenJitter = 0.8f;
      o.f0Lo = 210.0f;
      o.f0Hi = 420.0f;
      o.glide = 1.15f;
      o.glideTime = 0.6f;
      o.vibratoHz = 6.0f;
      o.vibratoDepth = 0.03f;
      o.attack = 0.18f;
      o.release = 1.2f;
      o.vowels = {kA, kA, kO, kE};
      shout(b, r, o);
      for (int c = 0; c < 2; ++c) {
        Biquad bp;
        bp.bandpass(1000.0f, 0.5f, kBedRate);
        for (size_t i = 0; i < noise.frames(); ++i) {
          float t = static_cast<float>(i) / kBedRate;
          float env = std::min(1.0f, t / 0.2f) * (t < 2.6f ? 1.0f : std::max(0.0f, 1.0f - (t - 2.6f) / 2.0f));
          noise.d[i * 2 + static_cast<size_t>(c)] = bp.run(r.noise()) * env;
        }
      }
      for (int k = 0; k < 500; ++k) clap(claps, r, r.range(1.2f, 4.4f), r.range(0.2f, 0.8f));
      normalizeRms(b, 0.12f);
      normalizeRms(noise, 0.06f);
      normalizeRms(claps, 0.03f);
      b.mix(noise, 1.0f);
      b.mix(claps, 1.0f);
      reverb(b, 0.35f, 1.6f);
      normalizePeak(b, 0.92f);
      return toPcm(b, true);
    }
    case MatchShot::Groan: {
      Buf b(kBedRate, 2, 2.6f);
      ShoutOpts o;
      o.voices = 40;
      o.startJitter = 0.15f;
      o.len = 1.8f;
      o.lenJitter = 0.35f;
      o.f0Lo = 200.0f;
      o.f0Hi = 330.0f;
      o.glide = 0.62f;
      o.glideTime = 1.6f;
      o.vibratoHz = 4.5f;
      o.vibratoDepth = 0.015f;
      o.attack = 0.22f;
      o.release = 0.8f;
      o.breath = 0.35f;
      o.vowels = {kO, kU, kO};
      shout(b, r, o);
      reverb(b, 0.35f, 1.6f);
      normalizePeak(b, 0.9f);
      return toPcm(b, true);
    }
    case MatchShot::Gasp: {
      Buf b(kBedRate, 2, 1.3f);
      ShoutOpts o;
      o.voices = 40;
      o.startJitter = 0.08f;
      o.len = 0.75f;
      o.lenJitter = 0.2f;
      o.f0Lo = 190.0f;
      o.f0Hi = 340.0f;
      o.glide = 1.3f;
      o.glideTime = 0.3f;
      o.vibratoDepth = 0.0f;
      o.attack = 0.05f;
      o.release = 0.45f;
      o.breath = 0.55f;
      o.vowels = {kA, kO};
      shout(b, r, o);
      reverb(b, 0.3f, 1.5f);
      normalizePeak(b, 0.9f);
      return toPcm(b, true);
    }
    case MatchShot::Applause: {
      Buf b(kBedRate, 2, 3.4f), cheers(kBedRate, 2, 3.4f);
      for (int k = 0; k < 900; ++k) {
        float t = -std::log(std::max(1e-4f, r.uni())) * 1.0f;  // denser at the start
        if (t > 3.0f) t = r.range(0.0f, 2.0f);
        clap(b, r, t, r.range(0.2f, 1.0f));
      }
      ShoutOpts o;
      o.voices = 10;
      o.startJitter = 1.5f;
      o.len = 0.5f;
      o.lenJitter = 0.15f;
      o.f0Lo = 260.0f;
      o.f0Hi = 420.0f;
      o.attack = 0.05f;
      o.release = 0.2f;
      o.vowels = {kE, kU};
      shout(cheers, r, o);
      normalizeRms(b, 0.08f);
      normalizeRms(cheers, 0.025f);
      b.mix(cheers, 1.0f);
      reverb(b, 0.3f, 1.4f);
      normalizePeak(b, 0.9f);
      return toPcm(b, true);
    }
    case MatchShot::Jeers: {
      Buf b(kBedRate, 2, 2.6f), boo(kBedRate, 2, 2.6f);
      for (int w = 0; w < 24; ++w) {
        PanGain pg = panGain(r.uni());
        float f = r.range(2200.0f, 3600.0f), vib = r.range(5.0f, 7.0f), g = r.range(0.2f, 0.6f), ph = 0.0f, vp = r.range(0.0f, kTau);
        float t0 = r.range(0.0f, 0.6f);
        int segs = 1 + r.pick(3);
        for (int s = 0; s < segs && t0 < 1.9f; ++s) {
          float len = std::min(r.range(0.3f, 0.9f), 2.2f - t0);
          size_t n0 = frameAt(b, t0), count = frameAt(b, len);
          for (size_t i = 0; i < count && n0 + i < b.frames(); ++i) {
            float t = static_cast<float>(i) / kBedRate;
            vp += kTau * vib / kBedRate;
            ph += kTau * (f + 80.0f * std::sin(vp)) / kBedRate;
            if (ph > kTau) ph -= kTau;
            float env = std::min(1.0f, t / 0.05f) * std::clamp((len - t) / 0.08f, 0.0f, 1.0f);
            b.add(n0 + i, std::sin(ph) * env * g, pg);
          }
          t0 += len + r.range(0.05f, 0.3f);
        }
      }
      ShoutOpts o;
      o.voices = 28;
      o.startJitter = 0.2f;
      o.len = 1.8f;
      o.lenJitter = 0.4f;
      o.f0Lo = 95.0f;
      o.f0Hi = 170.0f;
      o.attack = 0.25f;
      o.release = 0.7f;
      o.vowels = {kU};
      shout(boo, r, o);
      normalizeRms(b, 0.05f);
      normalizeRms(boo, 0.08f);
      b.mix(boo, 1.0f);
      reverb(b, 0.3f, 1.5f);
      fadeTail(b, 0.35f);
      normalizePeak(b, 0.9f);
      return toPcm(b, true);
    }
  }
  return {};
}

std::vector<unsigned char> encodeWav(const Pcm& p) {
  const uint32_t dataBytes = static_cast<uint32_t>(p.samples.size() * 2);
  std::vector<unsigned char> out;
  out.reserve(44 + dataBytes);
  auto u32 = [&](uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<unsigned char>((v >> (8 * i)) & 0xFF));
  };
  auto u16 = [&](uint16_t v) {
    out.push_back(static_cast<unsigned char>(v & 0xFF));
    out.push_back(static_cast<unsigned char>(v >> 8));
  };
  auto tag = [&](const char* t) { out.insert(out.end(), t, t + 4); };
  tag("RIFF");
  u32(36 + dataBytes);
  tag("WAVE");
  tag("fmt ");
  u32(16);
  u16(1);  // PCM
  u16(static_cast<uint16_t>(p.channels));
  u32(static_cast<uint32_t>(p.sampleRate));
  u32(static_cast<uint32_t>(p.sampleRate * p.channels * 2));
  u16(static_cast<uint16_t>(p.channels * 2));
  u16(16);
  tag("data");
  u32(dataBytes);
  for (int16_t s : p.samples) u16(static_cast<uint16_t>(s));
  return out;
}

}  // namespace rsf::sfx
