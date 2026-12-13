// The supporters' end of the stadium: a drum section of the organised
// supporters (surdos, bumbos, caixas, repiques) and the crowd chanting and
// clapping with it.
//
// Nothing here is a tune. The chanting is rhythmic shouting by groups of
// untrained voices: each group has its own pitch, timing and articulation,
// and the only pitch movement is the stress of speech (an accented syllable
// is shouted higher). The drummers are people: each one is a little early or
// late, never exactly on the grid, the tempo breathes, ghost notes come and
// go, and everything is heard from the pitch through the stadium (distance,
// reflections of the stands and the roof, the echo of the opposite stand).
//
// A loop is one "song" of the drum section: a repique call, grooves with
// chanting and clapping, a fill, a break on a unison hit with a shout, and a
// silent gap. The match audio stops and restarts the stream in that gap, so
// the drums never fade out in the middle of a phrase.
#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_map>

#include "audio/MatchSynth.hpp"
#include "audio/SynthDsp.hpp"

namespace rsf::sfx {

namespace {

using namespace dsp;

constexpr int kSteps = 8;        // sixteenths in a 2/4 bar
constexpr float kLead = 0.05f;   // silence before the first beat of the loop
constexpr int kDrumKinds = 6;

// One drum part over a bar: the gain of each sixteenth (0 = rest). A
// negative gain is a muted stroke for the surdos (the free hand on the skin)
// and a rim shot for the repique.
using Steps = std::array<float, kSteps>;

struct Groove {
  Steps surdo1{}, surdo2{}, surdo3{}, bumbo{}, caixa{}, repique{};
  const Steps& part(Drum d) const {
    switch (d) {
      case Drum::Surdo1: return surdo1;
      case Drum::Surdo2: return surdo2;
      case Drum::Surdo3: return surdo3;
      case Drum::Bumbo: return bumbo;
      case Drum::Caixa: return caixa;
      case Drum::Repique: return repique;
    }
    return surdo1;
  }
};

enum Onset : uint8_t { kNone, kV, kM, kL, kT, kK, kP };

struct Syllable {
  float beat, len;  // beats from the start of the phrase
  int vowel;
  int glideTo;      // second vowel of a diphthong (-1: none)
  Onset onset;
  float stress;     // 0..1: an accented syllable is louder and shouted higher
};

struct Cadence {
  float beats;  // length of the phrase
  std::vector<Syllable> syl;
};

enum class Part : uint8_t { Call, Groove, Fill, Break, Gap };

struct Section {
  Part part;
  int bars;
  int groove = 0;       // Groove part: index in Torcida::grooves
  int cadence = -1;     // chanting during the section (-1: none)
  float voices = 0.0f;  // chance that a group joins each phrase
  float claps = 0.0f;   // share of the clappers who clap along
};

struct Torcida {
  float bpm = 132.0f;
  float drift = 0.012f;    // tempo wander, fraction of the tempo
  float sector = 0.5f;     // where the section stands: 0 left .. 1 right
  float width = 0.12f;     // spread of the section
  float distance = 45.0f;  // metres from the microphones
  std::array<int, kDrumKinds> drummers{};  // per Drum
  std::array<float, kDrumKinds> tune{};    // fundamental of each drum kind (Hz)
  int groups = 30;         // chanting groups of three voices
  int clappers = 40;
  std::vector<Groove> grooves;
  std::vector<Cadence> cadences;
  std::vector<Section> sections;
  Steps call1{}, call2{};  // repique call (two bars)
};

// ---------------------------------------------------------------------------
// The two supporter sections (original rhythms and chants)
// ---------------------------------------------------------------------------
Torcida homeTorcida() {
  Torcida t;
  t.bpm = 132.0f;
  t.sector = 0.5f;
  t.width = 0.16f;
  t.distance = 42.0f;
  t.drummers = {3, 2, 2, 2, 6, 2};
  t.tune = {57.0f, 65.0f, 74.0f, 86.0f, 190.0f, 430.0f};
  t.groups = 34;
  t.clappers = 60;
  Groove a;  // marching groove
  a.surdo1 = {-0.5f, 0, 0, 0, 1.0f, 0, 0, 0};
  a.surdo2 = {1.0f, 0, 0, 0, -0.45f, 0, 0, 0};
  a.surdo3 = {0, 0, 0.55f, 0.7f, 0, 0, 0.8f, 0};
  a.bumbo = {1.0f, 0, 0, 0.55f, 0.85f, 0, 0, 0.5f};
  a.caixa = {0.95f, 0.3f, 0.45f, 0.75f, 0.9f, 0.3f, 0.45f, 0.75f};
  a.repique = {0, 0, -0.55f, 0, 0, 0, -0.55f, 0.45f};
  Groove b;  // pressure: heavier, every drum on the beat
  b.surdo1 = {1.0f, 0, 0, 0, 1.0f, 0, 0, 0};
  b.surdo2 = {0, 0, 0.8f, 0, 0, 0, 0.8f, 0.55f};
  b.surdo3 = {0, 0.6f, 0, 0.75f, 0, 0.6f, 0, 0.75f};
  b.bumbo = {1.0f, 0, 0.6f, 0, 1.0f, 0, 0.6f, 0};
  b.caixa = {1.0f, 0.35f, 0.8f, 0.35f, 1.0f, 0.35f, 0.8f, 0.45f};
  b.repique = {0.7f, 0, 0, 0.6f, 0, 0, 0.7f, 0};
  t.grooves = {a, b};
  t.call1 = {0.9f, 0.6f, 0, 0.9f, 0, 0.7f, 0.9f, 0};
  t.call2 = {0.9f, 0, 0.8f, 0, 0.9f, 0.6f, 0.9f, 0.95f};
  t.cadences = {
      // "ê-ô, ê-ô"
      {4.0f, {{0.0f, 0.45f, kE, -1, kNone, 0.35f}, {0.5f, 1.3f, kO, -1, kNone, 1.0f}, {2.0f, 0.45f, kE, -1, kNone, 0.35f},
              {2.5f, 1.3f, kO, -1, kNone, 1.0f}}},
      // "va-mo, va-mo, va-mo ... êi!"
      {8.0f,
       {{0.0f, 0.55f, kA, -1, kV, 1.0f}, {1.0f, 0.6f, kO, -1, kM, 0.45f}, {2.0f, 0.55f, kA, -1, kV, 1.0f}, {3.0f, 0.6f, kO, -1, kM, 0.45f},
        {4.0f, 0.55f, kA, -1, kV, 1.0f}, {5.0f, 0.6f, kO, -1, kM, 0.45f}, {6.5f, 0.6f, kE, kI, kNone, 1.0f}}},
      // the shout on the break
      {2.0f, {{0.0f, 0.5f, kE, kI, kNone, 1.0f}}},
  };
  t.sections = {
      {Part::Call, 2},
      {Part::Groove, 16, 0, 0, 0.92f, 0.0f},
      {Part::Groove, 8, 0, -1, 0.0f, 0.75f},
      {Part::Groove, 16, 1, 1, 0.9f, 0.25f},
      {Part::Fill, 1},
      {Part::Break, 1, 0, 2, 1.0f, 0.0f},
      {Part::Gap, 2},
  };
  return t;
}

Torcida awayTorcida() {
  Torcida t;
  t.bpm = 140.0f;
  t.sector = 0.5f;
  t.width = 0.1f;
  t.distance = 60.0f;
  t.drummers = {2, 1, 1, 1, 4, 1};
  t.tune = {60.0f, 69.0f, 78.0f, 92.0f, 205.0f, 455.0f};
  t.groups = 20;
  t.clappers = 34;
  Groove a;
  a.surdo1 = {1.0f, 0, 0, 0, 0, 0, 0.7f, 0};
  a.surdo2 = {0, 0, 0, 0, 1.0f, 0, 0, 0};
  a.surdo3 = {0, 0, 0.6f, 0, 0, 0.6f, 0, 0.6f};
  a.bumbo = {1.0f, 0, 0, 0, 1.0f, 0, 0, 0};
  a.caixa = {0.9f, 0.3f, 0.3f, 0.8f, 0.3f, 0.3f, 0.8f, 0.3f};
  Groove b;
  b.surdo1 = {1.0f, 0, 0, 0.6f, 1.0f, 0, 0, 0};
  b.surdo2 = {0, 0, 0.8f, 0, 0, 0, 0.8f, 0};
  b.surdo3 = {0, 0.5f, 0, 0.6f, 0, 0.5f, 0.6f, 0};
  b.bumbo = {1.0f, 0, 0, 0.6f, 1.0f, 0, 0.6f, 0};
  b.caixa = {1.0f, 0.4f, 0.6f, 0.4f, 1.0f, 0.4f, 0.6f, 0.8f};
  b.repique = {0, 0, 0.6f, 0, 0, 0, 0.6f, 0.6f};
  t.grooves = {a, b};
  t.call1 = {0.9f, 0, 0.7f, 0.9f, 0, 0.7f, 0.9f, 0};
  t.call2 = {0.9f, 0.6f, 0.9f, 0, 0.9f, 0, 0.9f, 0.9f};
  t.cadences = {
      // "ô, ô, ôu"
      {4.0f, {{0.0f, 0.7f, kO, -1, kNone, 1.0f}, {1.0f, 0.7f, kO, -1, kNone, 0.7f}, {2.0f, 1.2f, kO, kU, kNone, 0.9f}}},
      // "lê-ô, lê-ô, lê-ô ... vai!"
      {8.0f,
       {{0.0f, 0.5f, kE, -1, kL, 1.0f}, {0.5f, 0.9f, kO, -1, kNone, 0.5f}, {2.0f, 0.5f, kE, -1, kL, 1.0f}, {2.5f, 0.9f, kO, -1, kNone, 0.5f},
        {4.0f, 0.5f, kE, -1, kL, 1.0f}, {4.5f, 0.9f, kO, -1, kNone, 0.5f}, {6.0f, 0.9f, kA, kI, kV, 1.0f}}},
      {2.0f, {{0.0f, 0.5f, kO, -1, kNone, 1.0f}}},
  };
  t.sections = {
      {Part::Call, 2},
      {Part::Groove, 12, 0, 0, 0.9f, 0.0f},
      {Part::Groove, 6, 0, -1, 0.0f, 0.8f},
      {Part::Groove, 12, 1, 1, 0.88f, 0.2f},
      {Part::Fill, 1},
      {Part::Break, 1, 0, 2, 1.0f, 0.0f},
      {Part::Gap, 2},
  };
  return t;
}

Torcida torcidaFor(MatchLoop which) { return which == MatchLoop::ChantAway ? awayTorcida() : homeTorcida(); }
uint32_t seedFor(MatchLoop which, uint32_t seed) { return which == MatchLoop::ChantAway ? seed + 3u : seed + 2u; }

// ---------------------------------------------------------------------------
// Plan: tempo map and drum hits (no audio)
// ---------------------------------------------------------------------------
struct Drummer {
  float bias = 0.0f, sigma = 0.008f, gain = 1.0f, pan = 0.5f, tune = 1.0f;
};

struct Plan {
  std::vector<float> step;  // time of every sixteenth of the loop, and of its end
  std::vector<DrumHit> hits;
  std::array<std::vector<Drummer>, kDrumKinds> drummers;
  ChantLayout layout;
  float at(float beat) const {  // beats -> seconds
    float s = std::max(0.0f, beat * 4.0f);
    size_t i = std::min(static_cast<size_t>(s), step.size() - 2);
    float f = s - static_cast<float>(i);
    return step[i] + (step[i + 1] - step[i]) * f;
  }
};

int totalBars(const Torcida& t) {
  int n = 0;
  for (const Section& s : t.sections) n += s.bars;
  return n;
}

Plan makePlan(const Torcida& tc, uint32_t seed) {
  Rand r(seed);
  Plan p;
  const int bars = totalBars(tc);
  // Tempo: the drummers drift around the tempo over a few bars and rush a
  // little in the fill.
  std::vector<Part> partOfBar;
  for (const Section& s : tc.sections)
    for (int b = 0; b < s.bars; ++b) partOfBar.push_back(s.part);
  Drift wander(r, 24.0f);
  p.step.resize(static_cast<size_t>(bars * kSteps + 1));
  float time = kLead;
  for (int k = 0; k <= bars * kSteps; ++k) {
    p.step[static_cast<size_t>(k)] = time;
    Part part = partOfBar[static_cast<size_t>(std::min(k / kSteps, bars - 1))];
    float rush = part == Part::Fill ? 0.02f : 0.0f;
    float bpm = tc.bpm * (1.0f + (2.0f * wander.next(1.0f) - 1.0f) * tc.drift + rush);
    time += 60.0f / bpm / 4.0f;
  }
  // The drummers: each one early or late by habit, more or less steady,
  // standing somewhere in the section, with a drum tuned its own way.
  for (int d = 0; d < kDrumKinds; ++d) {
    auto kind = static_cast<Drum>(d);
    bool caixa = kind == Drum::Caixa;
    for (int i = 0; i < tc.drummers[static_cast<size_t>(d)]; ++i) {
      Drummer m;
      m.bias = r.gauss() * (caixa ? 0.006f : 0.009f);
      m.sigma = caixa ? r.range(0.004f, 0.008f) : r.range(0.006f, 0.012f);
      m.gain = r.range(0.8f, 1.1f);
      m.pan = std::clamp(tc.sector + r.gauss() * tc.width * 0.5f, 0.0f, 1.0f);
      m.tune = r.range(0.95f, 1.05f);
      p.drummers[static_cast<size_t>(d)].push_back(m);
    }
  }
  auto play = [&](Drum kind, float g, int stepIndex, bool ghostsVary) {
    if (g == 0.0f) return;
    float grid = p.step[static_cast<size_t>(stepIndex)];
    const auto& list = p.drummers[static_cast<size_t>(kind)];
    for (size_t i = 0; i < list.size(); ++i) {
      const Drummer& m = list[i];
      if (ghostsVary && std::fabs(g) < 0.5f && r.uni() < 0.3f) continue;  // not everyone plays every ghost note
      DrumHit h;
      h.grid = grid;
      h.time = std::max(0.0f, grid + m.bias + r.gauss() * m.sigma);
      h.drum = kind;
      h.drummer = static_cast<uint8_t>(i);
      h.gain = g * m.gain * std::clamp(1.0f + 0.1f * r.gauss(), 0.7f, 1.3f);
      p.hits.push_back(h);
    }
  };
  int bar = 0;
  for (const Section& s : tc.sections) {
    for (int b = 0; b < s.bars; ++b, ++bar) {
      for (int k = 0; k < kSteps; ++k) {
        int idx = bar * kSteps + k;
        switch (s.part) {
          case Part::Call: {
            play(Drum::Repique, (b == 0 ? tc.call1 : tc.call2)[static_cast<size_t>(k)], idx, false);
            // the caixas pick up the last beat of the call
            if (b == s.bars - 1 && k >= 6) play(Drum::Caixa, 0.5f + 0.2f * static_cast<float>(k - 6), idx, false);
            break;
          }
          case Part::Groove: {
            const Groove& gr = tc.grooves[static_cast<size_t>(s.groove)];
            for (int d = 0; d < kDrumKinds; ++d) {
              auto kind = static_cast<Drum>(d);
              float g = gr.part(kind)[static_cast<size_t>(k)];
              // every fourth bar the third surdo plays a variation
              if (kind == Drum::Surdo3 && b % 4 == 3) g = (k % 2 == 1) ? 0.7f : 0.0f;
              play(kind, g, idx, true);
            }
            break;
          }
          case Part::Fill: {
            float rise = 0.45f + 0.55f * static_cast<float>(k) / static_cast<float>(kSteps - 1);
            play(Drum::Caixa, rise, idx, false);
            play(Drum::Repique, rise * 0.9f, idx, false);
            if (k % 2 == 0) {
              play(Drum::Surdo1, 0.9f, idx, false);
              play(Drum::Surdo2, 0.9f, idx, false);
              play(Drum::Bumbo, 0.8f, idx, false);
            }
            break;
          }
          case Part::Break: {
            if (k == 0)
              for (int d = 0; d < kDrumKinds; ++d) play(static_cast<Drum>(d), 1.0f, idx, false);
            break;
          }
          case Part::Gap: break;
        }
      }
    }
  }
  std::sort(p.hits.begin(), p.hits.end(), [](const DrumHit& a, const DrumHit& b) { return a.time < b.time; });
  int gapBar = 0;
  for (const Section& s : tc.sections) {
    if (s.part == Part::Gap) break;
    gapBar += s.bars;
  }
  p.layout.bars = bars;
  p.layout.bpm = tc.bpm;
  p.layout.seconds = p.step.back();
  // the gap starts once the reverberation of the final hit has died down
  p.layout.gapStart = p.step[static_cast<size_t>(gapBar * kSteps)] + 0.6f;
  return p;
}

// ---------------------------------------------------------------------------
// Drums
// ---------------------------------------------------------------------------
// Membrane modes of a circular drum head (ideal ratios, the higher ones die
// first), struck with a felt mallet or a stick.
struct Membrane {
  float f0, tau, glide;               // fundamental, decay, pitch drop at the strike
  std::array<float, 4> ratio, amp, decay;  // decay: fraction of tau
  float thump, thumpHz, thumpTau;     // mallet / hand noise
  float click, clickTau;              // stick click (bright)
};

void strike(Buf& out, Rand& r, float at, float gain, float pan, const Membrane& m) {
  const float sr = out.rate();
  Biquad lp, hp;
  lp.lowpass(m.thumpHz, 0.7f, sr);
  hp.highpass(2500.0f, 0.7f, sr);
  PanGain pg = panGain(pan);
  size_t n0 = frameAt(out, at), count = frameAt(out, std::min(1.2f, m.tau * 5.0f + 0.03f));
  std::array<float, 4> ph{};
  for (size_t i = 0; i < count && n0 + i < out.frames(); ++i) {
    float t = static_cast<float>(i) / sr;
    float bend = 1.0f + m.glide * std::exp(-t / 0.035f);
    float body = 0.0f;
    for (size_t k = 0; k < 4; ++k) {
      if (m.amp[k] <= 0.0f) continue;
      ph[k] += kTau * m.f0 * m.ratio[k] * bend / sr;
      if (ph[k] > kTau) ph[k] -= kTau;
      body += std::sin(ph[k]) * m.amp[k] * std::exp(-t / (m.tau * m.decay[k]));
    }
    float nz = r.noise();
    float y = body * std::min(1.0f, t / 0.0015f) + lp.run(nz) * m.thump * std::exp(-t / m.thumpTau) +
              hp.run(nz) * m.click * std::exp(-t / m.clickTau);
    out.add(n0 + i, y * gain, pg);
  }
}

// Snare drum of the stands: a short shell tone and the rattle of the wires.
void caixaHit(Buf& out, Rand& r, float at, float gain, float pan, float f0, bool ghost) {
  const float sr = out.rate();
  Biquad wires, crack;
  wires.bandpass(4200.0f, 0.6f, sr);
  crack.highpass(2000.0f, 0.7f, sr);
  PanGain pg = panGain(pan);
  float tauW = ghost ? 0.08f : r.range(0.11f, 0.14f);  // ghost notes are short
  size_t n0 = frameAt(out, at), count = frameAt(out, tauW * 4.0f);
  float p1 = 0.0f, p2 = 0.0f;
  for (size_t i = 0; i < count && n0 + i < out.frames(); ++i) {
    float t = static_cast<float>(i) / sr;
    p1 += kTau * f0 / sr;
    p2 += kTau * f0 * 1.74f / sr;
    float nz = r.noise();
    float shell = std::sin(p1) * std::exp(-t / 0.035f) * 0.5f + std::sin(p2) * std::exp(-t / 0.022f) * 0.25f;
    float y = shell + wires.run(nz) * std::exp(-t / tauW) * 0.9f + crack.run(nz) * std::exp(-t / 0.0025f) * 0.6f;
    out.add(n0 + i, y * gain * std::min(1.0f, t / 0.001f), pg);
  }
}

// One stroke of a drummer (unit level, mono): open or muted surdo, bumbo,
// caixa accent or ghost note, repique open or rim shot.
void stroke(Buf& out, Rand& r, const Torcida& tc, const Drummer& m, Drum kind, bool alt) {
  float f0 = tc.tune[static_cast<size_t>(kind)] * m.tune;
  switch (kind) {
    case Drum::Surdo1:
    case Drum::Surdo2:
    case Drum::Surdo3: {
      Membrane s{f0, alt ? 0.075f : r.range(0.36f, 0.5f), 0.32f,
                 {1.0f, 1.59f, 2.14f, 2.65f}, {1.0f, 0.32f, 0.18f, 0.1f}, {1.0f, 0.45f, 0.3f, 0.2f},
                 alt ? 0.9f : 0.55f, alt ? 1100.0f : 700.0f, alt ? 0.02f : 0.01f,
                 0.0f, 0.002f};
      strike(out, r, 0.0f, alt ? 0.6f : 1.0f, 0.5f, s);
      break;
    }
    case Drum::Bumbo: {
      Membrane b{f0, r.range(0.18f, 0.24f), 0.25f, {1.0f, 1.5f, 2.0f, 0.0f}, {1.0f, 0.25f, 0.12f, 0.0f}, {1.0f, 0.5f, 0.3f, 1.0f},
                 0.5f, 900.0f, 0.008f, 0.25f, 0.003f};
      strike(out, r, 0.0f, 0.9f, 0.5f, b);
      break;
    }
    case Drum::Caixa: caixaHit(out, r, 0.0f, 0.55f, 0.5f, f0, alt); break;
    case Drum::Repique: {
      Membrane q{f0, alt ? 0.03f : 0.11f, 0.08f, {1.0f, 1.59f, 2.14f, 0.0f}, {1.0f, 0.4f, 0.25f, 0.0f}, {1.0f, 0.55f, 0.4f, 1.0f},
                 alt ? 0.7f : 0.2f, alt ? 2600.0f : 1500.0f, 0.006f, alt ? 0.9f : 0.6f, 0.002f};
      strike(out, r, 0.0f, 0.5f, 0.5f, q);
      break;
    }
  }
}

// The drum section. A drummer strikes his drum the same way many times:
// three takes of each of his strokes are rendered once, and every hit mixes
// one of them at its own level, from where he stands.
void renderDrums(Buf& out, const Torcida& tc, const Plan& p, Rand& r) {
  constexpr int kTakes = 3;
  std::unordered_map<int, std::vector<std::vector<float>>> takes;
  for (const DrumHit& h : p.hits) {
    const Drummer& m = p.drummers[static_cast<size_t>(h.drum)][h.drummer];
    // muted surdo / rim shot (negative gain), ghost note of a caixa
    bool alt = h.gain < 0.0f || (h.drum == Drum::Caixa && h.gain < 0.5f);
    int key = (static_cast<int>(h.drum) * 32 + h.drummer) * 2 + (alt ? 1 : 0);
    auto& list = takes[key];
    if (list.empty()) {
      for (int k = 0; k < kTakes; ++k) {
        Buf mono(kBedRate, 1, 1.25f);
        stroke(mono, r, tc, m, h.drum, alt);
        float peak = 0.0f;
        for (float v : mono.d) peak = std::max(peak, std::fabs(v));
        size_t last = mono.d.size();
        while (last > 0 && std::fabs(mono.d[last - 1]) < peak * 1e-3f) --last;  // -60 dB
        mono.d.resize(last);
        list.push_back(std::move(mono.d));
      }
    }
    const std::vector<float>& take = list[static_cast<size_t>(r.pick(kTakes))];
    PanGain pg = panGain(m.pan);
    float g = std::fabs(h.gain);
    size_t n0 = frameAt(out, h.time), n = std::min(take.size(), out.frames() > n0 ? out.frames() - n0 : 0);
    for (size_t i = 0; i < n; ++i) {
      out.d[(n0 + i) * 2] += take[i] * g * pg.l;
      out.d[(n0 + i) * 2 + 1] += take[i] * g * pg.r;
    }
  }
}

// ---------------------------------------------------------------------------
// Chanting voices
// ---------------------------------------------------------------------------
// Glottal source of one person: a buzz with jitter and shimmer.
struct Glottis {
  float phase = 0.0f, period = 1.0f, amp = 1.0f, edge = 0.0f;
  float jitter = 0.02f, shimmer = 0.15f;
  float tick(float f0, Rand& r, float sr) {
    phase += f0 * period / sr;
    if (phase >= 1.0f) {
      phase -= 1.0f;
      period = 1.0f + r.noise() * jitter;
      amp = 1.0f + r.noise() * shimmer;
    }
    edge += ((2.0f * phase - 1.0f) * amp - edge) * 0.6f;
    return edge;
  }
};

struct Bank {  // the three formants of a vocal tract (bandwidths of a shout)
  Biquad f1, f2, f3;
  Formants accent{1.0f, 1.0f, 1.0f};  // how this group says its vowels
  void tune(const Formants& v, float k, float sr) {
    float a = v.f1 * k * accent.f1, b = v.f2 * k * accent.f2, c = v.f3 * k * accent.f3;
    f1.bandpass(a, std::max(1.5f, a / 140.0f), sr);
    f2.bandpass(b, std::max(2.5f, b / 180.0f), sr);
    f3.bandpass(c, std::max(3.5f, c / 240.0f), sr);
  }
  float run(float x) { return f1.run(x) + 0.6f * f2.run(x) + 0.25f * f3.run(x); }
};

// Three neighbours in the stand shouting together: their own pitches and
// voices, the same timing (they hear each other).
struct Group {
  std::array<Glottis, 3> glottis;
  std::array<float, 3> f0{};
  Bank bank;
  float k = 1.0f;          // vocal tract length (formant scale)
  PanGain pan;
  float gain = 1.0f;
  float bias = 0.0f;       // how late they come in after the drums
  float sigma = 0.02f;     // their timing spread
  float stressSemis = 2.0f;  // how much higher they shout an accented syllable
  float artic = 0.85f;     // how long they hold a syllable
  float lazy = 0.8f;       // level of unaccented syllables
  float breath = 0.35f;
};

struct Consonant {
  Formants f;
  float len;        // seconds before the vowel
  float voicing;    // level of the voiced murmur during the consonant
  float noise, noiseHz, noiseQ, noiseTau;  // burst or friction
};

Consonant consonant(Onset o) {
  switch (o) {
    case kV: return {{250.0f, 1100.0f, 2300.0f}, 0.05f, 0.35f, 0.18f, 3500.0f, 0.8f, 0.03f};
    case kM: return {{280.0f, 1000.0f, 2300.0f}, 0.06f, 0.45f, 0.0f, 1000.0f, 1.0f, 0.01f};
    case kL: return {{350.0f, 1200.0f, 2700.0f}, 0.04f, 0.6f, 0.0f, 1000.0f, 1.0f, 0.01f};
    case kT: return {{400.0f, 1700.0f, 2600.0f}, 0.015f, 0.0f, 0.55f, 4500.0f, 0.7f, 0.008f};
    case kK: return {{350.0f, 1600.0f, 2400.0f}, 0.02f, 0.0f, 0.55f, 1900.0f, 1.2f, 0.01f};
    case kP: return {{300.0f, 900.0f, 2300.0f}, 0.012f, 0.0f, 0.45f, 900.0f, 0.8f, 0.006f};
    case kNone: break;
  }
  return {{0.0f, 0.0f, 0.0f}, 0.0f, 1.0f, 0.0f, 1000.0f, 1.0f, 0.01f};
}

Formants lerp(const Formants& a, const Formants& b, float x) {
  return {a.f1 + (b.f1 - a.f1) * x, a.f2 + (b.f2 - a.f2) * x, a.f3 + (b.f3 - a.f3) * x};
}

void syllable(Buf& out, Rand& r, Group& g, const Syllable& s, float start, float dur, float amp, float semis) {
  const float sr = out.rate();
  const Consonant c = consonant(s.onset);
  const Formants va = kVowels[s.vowel], vb = s.glideTo >= 0 ? kVowels[s.glideTo] : va;
  const float release = 0.08f;
  const float jit = r.range(-0.6f, 0.6f);  // nobody hits the same pitch twice
  Biquad burst;
  burst.bandpass(c.noiseHz, c.noiseQ, sr);
  size_t n0 = frameAt(out, start - c.len), count = frameAt(out, c.len + dur + release);
  float mult = 1.0f;
  for (size_t i = 0; i < count && n0 + i < out.frames(); ++i) {
    float t = static_cast<float>(i) / sr - c.len;  // 0 at the vowel onset
    float x = std::clamp(t / dur, 0.0f, 1.0f);
    if (i % 32 == 0) {
      Formants f;
      if (t < 0.0f) {
        f = c.f;
      } else {
        float glide = std::clamp((x - 0.55f) / 0.45f, 0.0f, 1.0f);
        Formants v = lerp(va, vb, glide * glide * (3.0f - 2.0f * glide));
        f = s.onset == kNone ? v : lerp(c.f, v, std::min(1.0f, t / 0.035f));
      }
      g.bank.tune(f, g.k, sr);
      // shouted prosody: up at the attack, then falling; an accented
      // syllable falls further
      float contour = x < 0.12f ? 0.8f * x / 0.12f : 0.8f - (1.8f + s.stress) * (x - 0.12f) / 0.88f;
      mult = std::exp2((semis + jit + contour) / 12.0f);
    }
    float env;
    if (t < 0.0f) env = c.voicing * std::min(1.0f, (t + c.len) / 0.01f);
    else if (t < dur) env = std::min(1.0f, t / 0.03f) * (1.0f - 0.25f * x);
    else env = 0.75f * std::max(0.0f, 1.0f - (t - dur) / release);
    float src = 0.0f;
    for (size_t k = 0; k < 3; ++k) src += g.glottis[k].tick(g.f0[k] * mult, r, sr);
    src = src * 0.577f * (1.0f - g.breath) + r.noise() * g.breath * 1.3f;
    float y = g.bank.run(src) * env;
    if (c.noise > 0.0f) {
      float tb = t + c.len;
      y += burst.run(r.noise()) * c.noise * std::exp(-tb / c.noiseTau);
    }
    out.add(n0 + i, y * amp, g.pan);
  }
}

void chantVoices(Buf& out, const Torcida& tc, const Plan& p, Rand& r) {
  for (int gi = 0; gi < tc.groups; ++gi) {
    Group g;
    bool women = r.uni() < 0.2f;
    for (size_t k = 0; k < 3; ++k) {
      g.f0[k] = women ? r.range(290.0f, 430.0f) : r.range(165.0f, 290.0f);  // shouting voices sit high
      g.glottis[k].jitter = r.range(0.015f, 0.04f);
      g.glottis[k].shimmer = r.range(0.12f, 0.25f);
      g.glottis[k].phase = r.uni();
    }
    g.k = women ? r.range(1.1f, 1.2f) : r.range(0.96f, 1.08f);
    g.bank.accent = {r.range(0.88f, 1.18f), r.range(0.9f, 1.1f), r.range(0.94f, 1.06f)};  // and a mouth opened wider or narrower
    g.pan = panGain(std::clamp(tc.sector + r.gauss() * tc.width, 0.0f, 1.0f));
    g.gain = r.range(0.3f, 1.0f);
    g.gain *= g.gain;  // a few loud neighbours, many distant ones
    g.bias = 0.02f + r.gauss() * 0.03f;
    g.sigma = r.range(0.015f, 0.04f);
    g.stressSemis = r.range(0.8f, 3.2f);
    g.artic = r.range(0.7f, 0.95f);
    g.lazy = r.range(0.5f, 0.9f);
    g.breath = r.range(0.25f, 0.45f);
    int bar = 0;
    for (const Section& s : tc.sections) {
      if (s.cadence >= 0 && s.voices > 0.0f) {
        const Cadence& cd = tc.cadences[static_cast<size_t>(s.cadence)];
        float b0 = static_cast<float>(bar) * 2.0f, b1 = static_cast<float>(bar + s.bars) * 2.0f;
        int reps = std::max(1, static_cast<int>((b1 - b0) / cd.beats));
        int rep = 0;
        for (float pb = b0; pb + 1e-3f < b1; pb += cd.beats, ++rep) {
          if (r.uni() > s.voices) continue;  // not everyone sings every phrase
          float cresc = 0.75f + 0.25f * static_cast<float>(rep) / static_cast<float>(std::max(1, reps - 1));  // the chant grows
          for (const Syllable& sy : cd.syl) {
            float beat = pb + sy.beat;
            if (beat >= b1) break;
            float t0 = p.at(beat) + g.bias + r.gauss() * g.sigma;
            float dur = (p.at(beat + sy.len) - p.at(beat)) * g.artic;
            float amp = g.gain * cresc * (0.55f + 0.45f * sy.stress) * (sy.stress < 0.5f ? g.lazy : 1.0f);
            syllable(out, r, g, sy, t0, dur, amp, g.stressSemis * sy.stress);
          }
        }
      }
      bar += s.bars;
    }
  }
}

void crowdClaps(Buf& out, const Torcida& tc, const Plan& p, Rand& r) {
  for (int c = 0; c < tc.clappers; ++c) {
    float pan = std::clamp(tc.sector + r.gauss() * tc.width * 1.3f, 0.0f, 1.0f);
    float bias = 0.015f + r.gauss() * 0.02f, sigma = r.range(0.01f, 0.03f), gain = r.range(0.3f, 1.0f);
    int every = r.uni() < 0.2f ? 2 : 4;  // some clap the eighths
    int bar = 0;
    for (const Section& s : tc.sections) {
      if (s.claps > 0.0f && r.uni() < s.claps) {
        for (int b = 0; b < s.bars; ++b)
          for (int k = 0; k < kSteps; k += every) {
            if (r.uni() < 0.06f) continue;
            float t = p.step[static_cast<size_t>((bar + b) * kSteps + k)] + bias + r.gauss() * sigma;
            clap(out, r, t, gain * (k % 4 ? 0.6f : 1.0f), pan);
          }
      }
      bar += s.bars;
    }
  }
}

// Adds what rings past the loop end onto its head (the loop is circular), so
// the reverberation of the final hit flows into the call without a seam.
void wrapTail(Buf& b, size_t loopFrames) {
  size_t total = b.frames(), ch = static_cast<size_t>(b.ch);
  if (loopFrames >= total) return;
  for (size_t i = loopFrames; i < total; ++i)
    for (size_t c = 0; c < ch; ++c) b.d[(i - loopFrames) % loopFrames * ch + c] += b.d[i * ch + c];
  b.d.resize(loopFrames * ch);
}

}  // namespace

ChantLayout chantLayout(MatchLoop which, uint32_t seed) {
  if (which != MatchLoop::ChantHome && which != MatchLoop::ChantAway) return {};
  return makePlan(torcidaFor(which), seedFor(which, seed)).layout;
}

std::vector<DrumHit> chantDrumHits(MatchLoop which, uint32_t seed) {
  if (which != MatchLoop::ChantHome && which != MatchLoop::ChantAway) return {};
  return makePlan(torcidaFor(which), seedFor(which, seed)).hits;
}

namespace dsp {

Pcm chantLoop(MatchLoop which, uint32_t seed) {
  const Torcida tc = torcidaFor(which);
  const uint32_t s = seedFor(which, seed);
  const Plan p = makePlan(tc, s);
  const float len = p.layout.seconds;
  const float tail = 2.5f;  // the reverberation of the final hit
  Buf drums(kBedRate, 2, len + tail), voices(kBedRate, 2, len + tail);
  Rand rd(s * 2654435761u + 11u), rv(s * 2246822519u + 23u), rc(s * 3266489917u + 37u);
  renderDrums(drums, tc, p, rd);
  Buf claps(kBedRate, 2, len + tail);
  crowdClaps(claps, tc, p, rc);
  normalizeRms(drums, 0.08f);
  normalizeRms(claps, 0.022f);
  drums.mix(claps, 1.0f);
  claps = Buf(kBedRate, 1, 0.0f);
  chantVoices(voices, tc, p, rv);
  stadium(drums, tc.distance, 0.4f, 2.0f);
  stadium(voices, tc.distance * 1.2f, 0.5f, 2.2f);  // a crowd spread over a stand is more diffuse
  normalizeRms(voices, 0.085f);
  drums.mix(voices, 1.0f);
  normalizeRms(drums, 0.15f);
  wrapTail(drums, frameAt(drums, len));
  return toPcm(drums, true);
}

}  // namespace dsp

}  // namespace rsf::sfx
