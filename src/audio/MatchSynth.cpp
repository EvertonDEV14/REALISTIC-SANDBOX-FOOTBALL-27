#include "audio/MatchSynth.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include "audio/SynthDsp.hpp"

namespace rsf::sfx {

namespace {

using namespace dsp;

// ---------------------------------------------------------------------------
// Ball contacts, the goal frame and the whistle
// ---------------------------------------------------------------------------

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
  const float loop = 16.0f, xf = 1.0f;  // long enough that no voice is heard coming back
  Buf voices(kBedRate, 2, loop + xf), rumble(kBedRate, 2, loop + xf);
  BabbleOpts o;
  o.voices = 56;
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
  const float loop = 12.0f, xf = 1.0f;
  Buf voices(kBedRate, 2, loop + xf), roar(kBedRate, 2, loop + xf);
  BabbleOpts o;
  o.voices = 52;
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
                                                "groan",         "gasp",           "applause",    "jeers",     "ole"};
  int i = static_cast<int>(s);
  return i >= 0 && i < kMatchShotCount ? kNames[i] : "shot";
}

int matchShotVariants(MatchShot s) {
  switch (s) {
    case MatchShot::Roar:
    case MatchShot::Groan:
    case MatchShot::Gasp:
    case MatchShot::Applause:
    case MatchShot::Jeers:
    case MatchShot::Ole: return kMaxShotVariants;
    default: return 1;
  }
}

Pcm synthesizeLoop(MatchLoop which, uint32_t seed) {
  FlushDenormals ftz;
  switch (which) {
    case MatchLoop::CrowdBed: return crowdBed(seed);
    case MatchLoop::CrowdTension: return crowdTension(seed + 1);
    case MatchLoop::ChantHome:
    case MatchLoop::ChantAway: return chantLoop(which, seed);
    case MatchLoop::Ambience: return ambience(seed + 4);
  }
  return {};
}

Pcm synthesizeShot(MatchShot which, uint32_t seed) {
  FlushDenormals ftz;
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
      o.voices = 64;
      o.startJitter = 0.3f;
      o.len = 3.2f;
      o.lenJitter = 0.8f;
      o.f0Lo = 210.0f;
      o.f0Hi = 420.0f;
      o.glide = 1.15f;
      o.glideTime = 0.6f;
      o.wobbleHz = 6.0f;
      o.wobbleDepth = 0.03f;
      o.attack = 0.18f;
      o.release = 1.2f;
      o.vowels = {kO, kO, kA, kE};  // "gooool" and "aaah"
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
      o.wobbleHz = 4.5f;
      o.wobbleDepth = 0.015f;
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
      o.wobbleDepth = 0.0f;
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
      // whoops of encouragement: short, rising, each at its own pitch
      ShoutOpts o;
      o.voices = 22;
      o.startJitter = 1.6f;
      o.len = 0.38f;
      o.lenJitter = 0.12f;
      o.f0Lo = 240.0f;
      o.f0Hi = 430.0f;
      o.glide = 1.3f;
      o.glideTime = 0.3f;
      o.wobbleHz = 7.0f;
      o.wobbleDepth = 0.035f;
      o.attack = 0.04f;
      o.release = 0.15f;
      o.breath = 0.4f;
      o.vowels = {kE, kU, kO};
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
    case MatchShot::Ole: {
      // "o-lé!": a short "o" and a long accented "lé", the whole stand
      // shouting with the pass (each voice at its own pitch and moment)
      Buf b(kBedRate, 2, 1.7f);
      ShoutOpts o;
      o.voices = 48;
      o.startJitter = 0.09f;
      o.len = 0.2f;
      o.lenJitter = 0.05f;
      o.f0Lo = 180.0f;
      o.f0Hi = 300.0f;
      o.glide = 1.06f;
      o.glideTime = 0.15f;
      o.wobbleDepth = 0.01f;
      o.attack = 0.03f;
      o.release = 0.08f;
      o.breath = 0.35f;
      o.vowels = {kO};
      shout(b, r, o);
      ShoutOpts l = o;
      l.start = 0.24f;
      l.startJitter = 0.1f;
      l.len = 0.55f;
      l.lenJitter = 0.15f;
      l.f0Lo = 210.0f;
      l.f0Hi = 360.0f;
      l.glide = 0.85f;
      l.glideTime = 0.5f;
      l.attack = 0.04f;
      l.release = 0.25f;
      l.vowels = {kE};
      shout(b, r, l);
      reverb(b, 0.4f, 1.8f);
      fadeTail(b, 0.3f);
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
