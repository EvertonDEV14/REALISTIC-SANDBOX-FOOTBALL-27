#include "audio/SynthDsp.hpp"

#include <algorithm>
#include <cmath>

namespace rsf::sfx::dsp {

void Biquad::set(float nb0, float nb1, float nb2, float a0, float na1, float na2) {
  b0 = nb0 / a0;
  b1 = nb1 / a0;
  b2 = nb2 / a0;
  a1 = na1 / a0;
  a2 = na2 / a0;
}

namespace {
float omega(float f, float sr) { return kTau * std::clamp(f, 10.0f, sr * 0.45f) / sr; }
}  // namespace

void Biquad::bandpass(float f, float q, float sr) {
  float w = omega(f, sr), al = std::sin(w) / (2.0f * q), c = std::cos(w);
  set(al, 0.0f, -al, 1.0f + al, -2.0f * c, 1.0f - al);
}

void Biquad::lowpass(float f, float q, float sr) {
  float w = omega(f, sr), al = std::sin(w) / (2.0f * q), c = std::cos(w);
  set((1.0f - c) * 0.5f, 1.0f - c, (1.0f - c) * 0.5f, 1.0f + al, -2.0f * c, 1.0f - al);
}

void Biquad::highpass(float f, float q, float sr) {
  float w = omega(f, sr), al = std::sin(w) / (2.0f * q), c = std::cos(w);
  set((1.0f + c) * 0.5f, -(1.0f + c), (1.0f + c) * 0.5f, 1.0f + al, -2.0f * c, 1.0f - al);
}

PanGain panGain(float pan) {
  pan = std::clamp(pan, 0.0f, 1.0f);
  return PanGain{std::cos(pan * kPi * 0.5f), std::sin(pan * kPi * 0.5f)};
}

Buf::Buf(int rate, int channels, float seconds)
    : sr(rate), ch(channels), d(static_cast<size_t>(std::max(0.0f, seconds) * static_cast<float>(rate)) * static_cast<size_t>(channels), 0.0f) {}

void Buf::mix(const Buf& o, float gain) {
  size_t n = std::min(d.size(), o.d.size());
  for (size_t i = 0; i < n; ++i) d[i] += o.d[i] * gain;
}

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

void fadeTail(Buf& b, float seconds) {
  size_t n = std::min(b.frames(), frameAt(b, seconds));
  if (n == 0) return;
  size_t start = b.frames() - n;
  for (size_t i = 0; i < n; ++i) {
    float g = 0.5f + 0.5f * std::cos(kPi * static_cast<float>(i + 1) / static_cast<float>(n));
    for (int c = 0; c < b.ch; ++c) b.d[(start + i) * static_cast<size_t>(b.ch) + static_cast<size_t>(c)] *= g;
  }
}

float Drift::next(float dt) {
  t += dt / period;
  while (t >= 1.0f) {
    t -= 1.0f;
    a = b;
    b = r->uni();
  }
  float k = 0.5f - 0.5f * std::cos(t * kPi);
  return a + (b - a) * k;
}

void reverb(Buf& b, float wet, float rt60) {
  if (wet <= 0.0f || b.frames() == 0) return;
  // comb and all-pass lengths of the public-domain Freeverb, in milliseconds
  const float combMs[8] = {25.31f, 26.94f, 28.96f, 30.75f, 32.24f, 33.81f, 35.31f, 36.67f};
  const float apMs[4] = {12.61f, 10.0f, 7.73f, 5.10f};
  const float preMs = 16.0f;
  const size_t n = b.frames();
  const size_t ch = static_cast<size_t>(b.ch);
  std::vector<float> in(n), out(n);
  for (size_t c = 0; c < ch; ++c) {
    float spread = c == 0 ? 0.0f : 0.52f;
    size_t pre = static_cast<size_t>((preMs + spread * 3.0f) * 0.001f * b.rate());
    for (size_t i = 0; i < n; ++i) in[i] = i >= pre ? b.d[(i - pre) * ch + c] : 0.0f;
    std::fill(out.begin(), out.end(), 0.0f);
    for (float ms : combMs) {
      float sec = (ms + spread) * 0.001f;
      size_t delay = std::max<size_t>(1, static_cast<size_t>(sec * b.rate()));
      float g = std::pow(10.0f, -3.0f * sec / std::max(0.1f, rt60));
      std::vector<float> line(delay, 0.0f);
      size_t pos = 0;
      float damp = 0.0f;
      for (size_t i = 0; i < n; ++i) {
        float y = line[pos];
        damp = y * 0.55f + damp * 0.45f;  // high frequencies die first
        line[pos] = in[i] + damp * g;
        if (++pos == delay) pos = 0;
        out[i] += y * 0.177f;
      }
    }
    for (float ms : apMs) {
      size_t delay = std::max<size_t>(1, static_cast<size_t>((ms + spread * 0.3f) * 0.001f * b.rate()));
      std::vector<float> line(delay, 0.0f);
      size_t pos = 0;
      for (size_t i = 0; i < n; ++i) {
        float buf = line[pos];
        float x = out[i];
        float y = -0.5f * x + buf;
        line[pos] = x + 0.5f * y;
        if (++pos == delay) pos = 0;
        out[i] = y;
      }
    }
    for (size_t i = 0; i < n; ++i) {
      float& v = b.d[i * ch + c];
      v = v * (1.0f - wet * 0.5f) + out[i] * wet;
    }
  }
}

void stadium(Buf& b, float distance, float wet, float rt60) {
  const size_t n = b.frames();
  const size_t ch = static_cast<size_t>(b.ch);
  if (n == 0) return;
  // air absorption: the farther the source, the duller it reaches the pitch
  float cutoff = std::clamp(16000.0f / (1.0f + distance / 22.0f), 2200.0f, 0.45f * b.rate());
  for (size_t c = 0; c < ch; ++c) {
    Biquad lp;
    lp.lowpass(cutoff, 0.6f, b.rate());
    for (size_t i = 0; i < n; ++i) b.d[i * ch + c] = lp.run(b.d[i * ch + c]);
  }
  // early reflections (roof, neighbouring stands) and the late echo of the
  // stand across the pitch; each tap leans to one side
  struct Tap {
    float ms, gain, lean, cutoff;
  };
  const Tap taps[] = {{17.0f, 0.30f, 0.2f, 5000.0f}, {29.0f, 0.25f, 0.8f, 4500.0f}, {46.0f, 0.20f, 0.3f, 4000.0f},
                      {71.0f, 0.16f, 0.7f, 3500.0f}, {103.0f, 0.12f, 0.4f, 3000.0f}, {310.0f, 0.09f, 0.65f, 1500.0f},
                      {470.0f, 0.05f, 0.35f, 1200.0f}};
  std::vector<float> src(b.d);
  for (const Tap& t : taps) {
    size_t delay = static_cast<size_t>(t.ms * 0.001f * b.rate());
    PanGain pg = panGain(t.lean);
    for (size_t c = 0; c < ch; ++c) {
      float g = t.gain * (ch == 1 ? 1.0f : (c == 0 ? pg.l : pg.r) * 1.4142f);
      Biquad lp;
      lp.lowpass(t.cutoff, 0.7f, b.rate());
      for (size_t i = delay; i < n; ++i) b.d[i * ch + c] += lp.run(src[(i - delay) * ch + c]) * g;
    }
  }
  reverb(b, wet, rt60);
}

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
void VoiceFx::tune(const Formants& v, float k, float sr) {
  // bandwidths of a raised, shouting voice (wider than in quiet speech)
  f1.bandpass(v.f1 * k, std::max(1.5f, v.f1 * k / 130.0f), sr);
  f2.bandpass(v.f2 * k, std::max(2.5f, v.f2 * k / 170.0f), sr);
  f3.bandpass(v.f3 * k, std::max(3.5f, v.f3 * k / 230.0f), sr);
}

float VoiceFx::tick(float f0, Rand& r, float breath, float sr) {
  phase += f0 * period / sr;
  if (phase >= 1.0f) {
    phase -= 1.0f;
    period = 1.0f + r.noise() * jitter;
    amp = 1.0f + r.noise() * shimmer;
  }
  float buzz = (2.0f * phase - 1.0f) * amp;
  edge += (buzz - edge) * 0.6f;  // a vocal fold closes fast, not instantly
  float open = phase < 0.6f ? 1.0f : 0.45f;  // breath leaks while the glottis is open
  float src = edge * (1.0f - breath) + r.noise() * breath * 1.6f * open;
  return f1.run(src) + 0.6f * f2.run(src) + 0.25f * f3.run(src);
}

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
    fx.jitter = r.range(0.01f, 0.025f);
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
        out.add(n, fx.tick(pitch, r, o.breath, sr) * env * g, pg);
      }
      t += len;
    }
  }
}

void shout(Buf& out, Rand& r, const ShoutOpts& o) {
  const float sr = out.rate();
  for (int v = 0; v < o.voices; ++v) {
    PanGain pg = panGain(r.uni());
    float g = r.range(o.gainLo, o.gainHi);
    g *= g;
    float onset = o.start + r.range(0.0f, o.startJitter);
    float len = std::max(0.2f, o.len + r.range(-o.lenJitter, o.lenJitter));
    float f0 = r.range(o.f0Lo, o.f0Hi);
    // every voice wanders in pitch at its own irregular pace (people do not
    // sing vibrato when they shout)
    Drift wander(r, 1.0f / std::max(0.5f, o.wobbleHz * r.range(0.7f, 1.3f)));
    VoiceFx fx;
    fx.jitter = r.range(0.015f, 0.035f);
    fx.shimmer = r.range(0.12f, 0.25f);
    fx.tune(kVowels[o.vowels[static_cast<size_t>(r.pick(static_cast<int>(o.vowels.size())))]], r.range(0.95f, 1.2f), sr);
    size_t n0 = frameAt(out, onset), count = frameAt(out, len);
    for (size_t i = 0; i < count && n0 + i < out.frames(); ++i) {
      float t = static_cast<float>(i) / sr;
      float env = std::min(1.0f, t / o.attack) * std::clamp((len - t) / o.release, 0.0f, 1.0f);
      float glide = std::pow(o.glide, std::min(1.0f, t / o.glideTime));
      float wob = (2.0f * wander.next(1.0f / sr) - 1.0f) * o.wobbleDepth;
      out.add(n0 + i, fx.tick(f0 * glide * (1.0f + wob), r, o.breath, sr) * env * g, pg);
    }
  }
}

void clap(Buf& out, Rand& r, float at, float gain, float pan) {
  Biquad bp;
  bp.bandpass(r.range(900.0f, 2400.0f), 1.3f, out.rate());
  PanGain pg = panGain(pan < 0.0f ? r.uni() : pan);
  size_t n0 = frameAt(out, at), count = frameAt(out, 0.035f);
  float second = r.range(0.002f, 0.006f);
  for (size_t i = 0; i < count; ++i) {
    float t = static_cast<float>(i) / out.rate();
    float env = std::exp(-t / 0.006f) + (t > second ? 0.5f * std::exp(-(t - second) / 0.005f) : 0.0f);
    out.add(n0 + i, bp.run(r.noise()) * env * gain * 2.5f, pg);
  }
}

}  // namespace rsf::sfx::dsp
