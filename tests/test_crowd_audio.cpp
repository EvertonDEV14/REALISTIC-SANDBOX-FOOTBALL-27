// Crowd sound: no melody, a drum section played by people, varied reactions.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <map>
#include <vector>

#include "TestFramework.hpp"
#include "audio/MatchSynth.hpp"

using namespace rsf;

namespace {

constexpr uint32_t kSeed = 0x5EED0100u;  // the seed the match audio uses

std::vector<float> mono(const sfx::Pcm& p) {
  std::vector<float> m(p.samples.size() / static_cast<size_t>(std::max(1, p.channels)));
  for (size_t i = 0; i < m.size(); ++i) {
    float s = 0.0f;
    for (int c = 0; c < p.channels; ++c) s += p.samples[i * static_cast<size_t>(p.channels) + static_cast<size_t>(c)] / 32768.0f;
    m[i] = s / static_cast<float>(p.channels);
  }
  return m;
}

void fft(std::vector<std::complex<double>>& a) {
  const size_t n = a.size();
  for (size_t i = 1, j = 0; i < n; ++i) {
    size_t bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) std::swap(a[i], a[j]);
  }
  for (size_t len = 2; len <= n; len <<= 1) {
    double ang = -2.0 * 3.14159265358979 / static_cast<double>(len);
    std::complex<double> wl(std::cos(ang), std::sin(ang));
    for (size_t i = 0; i < n; i += len) {
      std::complex<double> w(1.0, 0.0);
      for (size_t k = 0; k < len / 2; ++k) {
        auto u = a[i + k], v = a[i + k + len / 2] * w;
        a[i + k] = u + v;
        a[i + k + len / 2] = u - v;
        w *= wl;
      }
    }
  }
}

// Share of the analysis frames (93 ms, hop 46 ms at 22 kHz) that hold a
// sustained tone: a narrow spectral peak between 150 Hz and 1.2 kHz, well
// above the spectrum around it (a harmonic, not the broad hump of a vowel
// formant), that stays at the same pitch for four frames. A melody sung or
// played holds such tones on every note; a crowd of voices, each at its own
// pitch, and drums do not.
double sustainedToneShare(const sfx::Pcm& p) {
  const std::vector<float> x = mono(p);
  const size_t n = 2048, hop = 1024;
  if (x.size() < n * 2) return 0.0;
  const double binHz = static_cast<double>(p.sampleRate) / static_cast<double>(n);
  const size_t lo = static_cast<size_t>(150.0 / binHz), hi = static_cast<size_t>(1200.0 / binHz);
  std::vector<std::vector<size_t>> peaks;
  std::vector<std::complex<double>> buf(n);
  std::vector<double> db(n / 2);
  for (size_t at = 0; at + n <= x.size(); at += hop) {
    for (size_t i = 0; i < n; ++i) {
      double w = 0.5 - 0.5 * std::cos(2.0 * 3.14159265358979 * static_cast<double>(i) / static_cast<double>(n - 1));
      buf[i] = {x[at + i] * w, 0.0};
    }
    fft(buf);
    for (size_t k = 0; k < n / 2; ++k) db[k] = 20.0 * std::log10(std::abs(buf[k]) + 1e-9);
    std::vector<double> band(db.begin() + static_cast<std::ptrdiff_t>(lo), db.begin() + static_cast<std::ptrdiff_t>(hi));
    std::nth_element(band.begin(), band.begin() + static_cast<std::ptrdiff_t>(band.size() / 2), band.end());
    double median = band[band.size() / 2];
    std::vector<size_t> pk;
    for (size_t k = lo + 4; k + 4 < hi; ++k) {
      bool local = db[k] > db[k - 1] && db[k] >= db[k + 1];
      bool narrow = db[k] - std::max(db[k - 4], db[k + 4]) > 10.0;
      if (local && narrow && db[k] > median + 15.0) pk.push_back(k);
    }
    peaks.push_back(std::move(pk));
  }
  auto has = [&](size_t f, size_t k) {
    for (size_t q : peaks[f])
      if (q + 1 >= k && q <= k + 1) return true;
    return false;
  };
  size_t held = 0, frames = peaks.size() > 3 ? peaks.size() - 3 : 0;
  for (size_t f = 0; f < frames; ++f) {
    bool found = false;
    for (size_t k : peaks[f])
      if (has(f + 1, k) && has(f + 2, k) && has(f + 3, k)) {
        found = true;
        break;
      }
    held += found ? 1 : 0;
  }
  return frames ? static_cast<double>(held) / static_cast<double>(frames) : 0.0;
}

bool crowdShot(sfx::MatchShot s) { return static_cast<int>(s) >= static_cast<int>(sfx::MatchShot::Roar); }

}  // namespace

TEST_CASE("torcida: cânticos, murmúrio e reações sem melodia (nenhum tom sustentado)") {
  for (auto which : {sfx::MatchLoop::ChantHome, sfx::MatchLoop::ChantAway, sfx::MatchLoop::CrowdBed, sfx::MatchLoop::CrowdTension}) {
    sfx::Pcm p = sfx::synthesizeLoop(which, kSeed);
    double share = sustainedToneShare(p);
    std::printf("  %-14s tons sustentados em %.1f%% dos quadros\n", sfx::matchLoopName(which), share * 100.0);
    CHECK(share < 0.15);
  }
  for (int i = 0; i < sfx::kMatchShotCount; ++i) {
    auto which = static_cast<sfx::MatchShot>(i);
    if (!crowdShot(which)) continue;
    for (int v = 0; v < sfx::matchShotVariants(which); ++v) {
      sfx::Pcm p = sfx::synthesizeShot(which, 7u + 101u * static_cast<uint32_t>(v));
      double share = sustainedToneShare(p);
      if (share >= 0.15) std::printf("  tom sustentado: %s/%d (%.1f%%)\n", sfx::matchShotName(which), v, share * 100.0);
      CHECK(share < 0.15);
    }
  }
}

TEST_CASE("torcida: o detector de melodia reconhece uma melodia de notas") {
  // control for the test above: a plain sung tune (a few voices on the same
  // notes, like the old chant) must be flagged
  sfx::Pcm p;
  p.sampleRate = 22050;
  p.channels = 1;
  const int notes[] = {7, 7, 9, 7, 4, 4, 2, 4, 7, 9, 7, 4, 0, 0, 2, 4};
  const double beat = 0.5;
  p.samples.resize(static_cast<size_t>(p.sampleRate * beat * 16.0));
  for (size_t i = 0; i < p.samples.size(); ++i) {
    double t = static_cast<double>(i) / p.sampleRate;
    int k = std::min(15, static_cast<int>(t / beat));
    double f = 196.0 * std::pow(2.0, notes[k] / 12.0);
    double y = 0.0;
    for (int h = 1; h <= 6; ++h) y += std::sin(2.0 * 3.14159265358979 * f * h * t) / h;
    p.samples[i] = static_cast<int16_t>(y * 6000.0);
  }
  double share = sustainedToneShare(p);
  std::printf("  melodia de controle: tons sustentados em %.0f%% dos quadros\n", share * 100.0);
  CHECK(share > 0.5);
}

TEST_CASE("torcida: bateria tocada por pessoas, com chamada, breque e silêncio para recomeçar") {
  for (auto which : {sfx::MatchLoop::ChantHome, sfx::MatchLoop::ChantAway}) {
    const char* name = sfx::matchLoopName(which);
    sfx::ChantLayout lay = sfx::chantLayout(which, kSeed);
    std::vector<sfx::DrumHit> hits = sfx::chantDrumHits(which, kSeed);
    REQUIRE(hits.size() > 500);
    // a long song, with the silence at its end
    CHECK(lay.seconds > 25.0f);
    CHECK(lay.seconds < 50.0f);
    CHECK(lay.gapStart < lay.seconds - 0.5f);
    CHECK(lay.gapStart > lay.seconds * 0.85f);
    sfx::Pcm pcm = sfx::synthesizeLoop(which, kSeed);
    CHECK(std::fabs(pcm.seconds() - lay.seconds) < 0.01f);
    // every instrument of the section plays
    std::map<sfx::Drum, int> per;
    for (const auto& h : hits) per[h.drum]++;
    for (auto d : {sfx::Drum::Surdo1, sfx::Drum::Surdo2, sfx::Drum::Surdo3, sfx::Drum::Bumbo, sfx::Drum::Caixa, sfx::Drum::Repique})
      CHECK(per[d] > 0);
    // the song opens with the repique call and ends before the gap
    for (size_t i = 0; i < 6; ++i) CHECK(hits[i].drum == sfx::Drum::Repique);
    CHECK(hits.back().time < lay.gapStart - 0.5f);
    // human timing: off the grid by a few milliseconds, never all together
    double sum = 0.0, sum2 = 0.0;
    int exact = 0;
    for (const auto& h : hits) {
      double d = h.time - h.grid;
      sum += d;
      sum2 += d * d;
      if (std::fabs(d) < 0.0005) ++exact;
    }
    double n = static_cast<double>(hits.size());
    double sd = std::sqrt(std::max(0.0, sum2 / n - (sum / n) * (sum / n)));
    std::printf("  %s: %zu toques, desvio do tempo %.1f ms, %.1f%% exatos na grade\n", name, hits.size(), sd * 1000.0, 100.0 * exact / n);
    CHECK(sd > 0.004);
    CHECK(sd < 0.025);
    CHECK(exact < static_cast<int>(n * 0.1));
    // drummers of the same instrument on the same beat are spread (a flam)
    std::map<std::pair<int, long>, std::pair<float, float>> spread;  // (drum, grid in µs) -> (min, max)
    for (const auto& h : hits) {
      auto key = std::make_pair(static_cast<int>(h.drum), std::lround(h.grid * 1e6f));
      auto it = spread.find(key);
      if (it == spread.end()) spread[key] = {h.time, h.time};
      else it->second = {std::min(it->second.first, h.time), std::max(it->second.second, h.time)};
    }
    int shared = 0, loose = 0;
    for (const auto& [key, mm] : spread) {
      (void)key;
      if (mm.second <= mm.first) continue;
      ++shared;
      if (mm.second - mm.first > 0.002f) ++loose;
    }
    CHECK(shared > 100);
    CHECK(loose > shared * 8 / 10);
    // the tempo breathes: sixteenths are not all the same length
    std::vector<float> grid;
    for (const auto& h : hits)
      if (h.drum == sfx::Drum::Caixa) grid.push_back(h.grid);
    std::sort(grid.begin(), grid.end());
    grid.erase(std::unique(grid.begin(), grid.end(), [](float a, float b) { return std::fabs(a - b) < 1e-5f; }), grid.end());
    float lo = 1e9f, hi = 0.0f;
    float nominal = 60.0f / lay.bpm / 4.0f;
    for (size_t i = 1; i < grid.size(); ++i) {
      float d = grid[i] - grid[i - 1];
      if (d > nominal * 1.5f) continue;  // a rest in the caixas
      lo = std::min(lo, d);
      hi = std::max(hi, d);
    }
    std::printf("  %s: semicolcheia entre %.1f e %.1f ms (nominal %.1f)\n", name, lo * 1000.0f, hi * 1000.0f, nominal * 1000.0f);
    CHECK(hi / lo > 1.01f);
    CHECK(hi / lo < 1.1f);
  }
}

TEST_CASE("torcida: reações gravadas em várias versões diferentes") {
  for (int i = 0; i < sfx::kMatchShotCount; ++i) {
    auto which = static_cast<sfx::MatchShot>(i);
    int n = sfx::matchShotVariants(which);
    if (!crowdShot(which)) {
      CHECK_EQ(n, 1);
      continue;
    }
    CHECK_EQ(n, sfx::kMaxShotVariants);
    std::vector<sfx::Pcm> takes;
    for (int v = 0; v < n; ++v) takes.push_back(sfx::synthesizeShot(which, 7u + 101u * static_cast<uint32_t>(v)));
    for (int a = 0; a < n; ++a)
      for (int b = a + 1; b < n; ++b) CHECK(takes[static_cast<size_t>(a)].samples != takes[static_cast<size_t>(b)].samples);
  }
}
