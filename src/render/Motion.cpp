#include "render/Motion.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <vector>

#include "core/Log.hpp"
#include "core/Paths.hpp"
#include "render/Gfx.hpp"

namespace rsf::render::motion {

namespace {

// Where each angle is among the numbers of a stride. One that is the same for
// both sides (kBoth) goes twice through a stride: mean, 2nd and 4th harmonics;
// one that goes from side to side (kSides) has the 1st and 3rd; the arms all.
constexpr size_t kPelvisX = 0, kPelvisY = 5, kPelvisZ = 9, kSpineX = 13, kSpineY = 18, kSpineZ = 22;
constexpr size_t kShoulderX = 26, kShoulderY = 35, kShoulderZ = 44, kElbow = 53, kOffX = 62, kOffY = 66;
constexpr size_t kHeadX = 71, kHeadY = 76, kHeadZ = 80;
constexpr size_t kAll = Stride::kBody + Stride::kHead;
static_assert(kOffY + 5 == Stride::kBody && kHeadZ + 4 == kAll);

// The harmonic of each number of a stride (0: a mean), and whether it is a sine.
struct Term {
  uint8_t harmonic = 0;
  bool sine = false;
};
constexpr std::array<Term, kAll> kTerms = [] {
  std::array<Term, kAll> t{};
  size_t n = 0;
  auto put = [&](int first, int last, int step) {
    for (int k = first; k <= last; k += step) {
      t[n++] = {static_cast<uint8_t>(k), false};
      if (k > 0) t[n++] = {static_cast<uint8_t>(k), true};
    }
  };
  auto both = [&] { put(0, 4, 2); };
  auto sides = [&] { put(1, 3, 2); };
  auto arm = [&] { put(0, 4, 1); };
  both(), sides(), sides();     // pelvis
  both(), sides(), sides();     // trunk
  arm(), arm(), arm(), arm();   // shoulder and elbow
  sides(), both();              // the way of the pelvis
  both(), sides(), sides();     // head
  return t;
}();

// ---------------------------------------------------------------------------
// The file: people and how a stride goes with the speed
// ---------------------------------------------------------------------------
struct Timed {
  Stride stride;
  float time = 1.0f;  // s
};
struct Asset {
  float walk = 0.0f, run = 0.0f;  // m/s: the speeds the strides of the people are at
  Timed walkGoes, runGoes;        // how a stride changes, per m/s
  Timed walkMean, runMean;        // of all of them
  Timed sad;
  std::vector<std::array<Timed, 2>> people;  // walking, running
};

float bounceOf(const Stride& s) { return std::hypot(s.c[kOffY + 1], s.c[kOffY + 2]); }

std::unique_ptr<Asset> unpack(const std::vector<unsigned char>& file) {
  constexpr size_t kHeader = 24, kRow = Stride::kBody + 1;
  constexpr float kOne = 8192.0f;
  uint16_t version = 0, people = 0, body = 0, sad = 0;
  if (file.size() < kHeader || std::memcmp(file.data(), "RSFM", 4) != 0) return nullptr;
  std::memcpy(&version, &file[4], 2), std::memcpy(&people, &file[6], 2), std::memcpy(&body, &file[8], 2), std::memcpy(&sad, &file[10], 2);
  if (version != 1 || people < 2 || body != Stride::kBody || sad != kAll || file.size() != kHeader + 2 * (kRow * (2u + 2u * people) + kAll + 1)) return nullptr;
  auto a = std::make_unique<Asset>();
  std::memcpy(&a->walk, &file[12], 4), std::memcpy(&a->run, &file[16], 4);
  size_t at = kHeader;
  auto next = [&](Timed& t, size_t numbers) {
    auto number = [&] {
      int16_t v = 0;
      std::memcpy(&v, &file[at], 2);
      at += 2;
      return static_cast<float>(v) / kOne;
    };
    for (size_t i = 0; i < numbers; ++i) t.stride.c[i] = number();
    t.time = number();
  };
  next(a->walkGoes, Stride::kBody);
  next(a->runGoes, Stride::kBody);
  next(a->sad, kAll);
  a->people.resize(people);
  for (auto& p : a->people) next(p[0], Stride::kBody), next(p[1], Stride::kBody);
  auto mean = [&](Timed& m, size_t gait) {
    m = Timed{};
    m.time = 0.0f;
    const float share = 1.0f / static_cast<float>(people);
    for (const auto& p : a->people) {
      for (size_t i = 0; i < Stride::kBody; ++i) m.stride.c[i] += share * p[gait].stride.c[i];
      m.time += share * p[gait].time;
    }
  };
  mean(a->walkMean, 0), mean(a->runMean, 1);
  if (!(a->walkMean.time > 0.3f) || !(a->runMean.time > 0.3f) || !(bounceOf(a->runMean.stride) > 0.01f)) return nullptr;
  return a;
}

struct Source {
  std::string folder = "assets/models";
  bool read = false;  // (once: whatever came of it)
  std::unique_ptr<Asset> asset;
};
Source& source() {
  static Source s;
  return s;
}

const Asset* asset() {
  Source& s = source();
  if (!s.read) {
    s.read = true;
    std::vector<unsigned char> file;
    std::string err;
    if (readFileBytes(pathFromUtf8(s.folder) / "motion.bin", file, &err)) {
      s.asset = unpack(file);
      if (!s.asset) err = "arquivo danificado ou de outra versão";
    }
    if (!s.asset) log::error("Movimentos capturados não carregados de %s/motion.bin (%s): os jogadores correm pelas fórmulas do jogo", s.folder.c_str(), err.c_str());
  }
  return s.asset.get();
}

float smooth01(float t) {
  t = std::clamp(t, 0.0f, 1.0f);
  return t * t * (3.0f - 2.0f * t);
}

}  // namespace

// ---------------------------------------------------------------------------
Upper Stride::at(float phase) const {
  const float x = 2.0f * PI * (phase - std::floor(phase));
  std::array<float, 5> cs{1.0f, std::cos(x)}, sn{0.0f, std::sin(x)};
  for (size_t k = 2; k < 5; ++k) cs[k] = cs[k - 1] * cs[1] - sn[k - 1] * sn[1], sn[k] = sn[k - 1] * cs[1] + cs[k - 1] * sn[1];
  auto both = [&](size_t i) { return c[i] + c[i + 1] * cs[2] + c[i + 2] * sn[2] + c[i + 3] * cs[4] + c[i + 4] * sn[4]; };
  auto sides = [&](size_t i) { return c[i] * cs[1] + c[i + 1] * sn[1] + c[i + 2] * cs[3] + c[i + 3] * sn[3]; };
  // (the right arm does what the left one did half a stride before)
  auto arm = [&](size_t i, float sign) {
    return c[i] + c[i + 3] * cs[2] + c[i + 4] * sn[2] + c[i + 7] * cs[4] + c[i + 8] * sn[4] +
           sign * (c[i + 1] * cs[1] + c[i + 2] * sn[1] + c[i + 5] * cs[3] + c[i + 6] * sn[3]);
  };
  Upper u;
  u.pelvis = {both(kPelvisX), sides(kPelvisY), sides(kPelvisZ)};
  u.spine = {both(kSpineX), sides(kSpineY), sides(kSpineZ)};
  u.head = {both(kHeadX), sides(kHeadY), sides(kHeadZ)};
  u.shL = {arm(kShoulderX, 1.0f), arm(kShoulderY, 1.0f), arm(kShoulderZ, 1.0f)};
  u.shR = {arm(kShoulderX, -1.0f), arm(kShoulderY, -1.0f), arm(kShoulderZ, -1.0f)};
  u.elL = arm(kElbow, 1.0f), u.elR = arm(kElbow, -1.0f);
  u.side = sides(kOffX);
  return u;
}

Stride::Sway Stride::turns() const { return {c[kPelvisY], c[kPelvisY + 1], c[kPelvisY + 2], c[kPelvisY + 3]}; }
Stride::Sway Stride::lists() const { return {c[kPelvisZ], c[kPelvisZ + 1], c[kPelvisZ + 2], c[kPelvisZ + 3]}; }

bool ready() { return asset() != nullptr; }
void setAssetFolder(const std::string& folder) {
  if (folder != source().folder) source() = Source{folder, false, nullptr};
}

Way wayOf(uint32_t seed) {
  Way way;
  const Asset* a = asset();
  if (!a) return way;
  const auto n = static_cast<uint32_t>(a->people.size());
  const uint32_t one = gfx::hash32(seed ^ 0x3a7c15u) % n, other = (one + 1 + gfx::hash32(seed ^ 0x91e2bdu) % (n - 1)) % n;
  const float share = 0.45f * gfx::hash01(gfx::hash32(seed ^ 0x5bd1e9u));
  auto between = [&](size_t gait, Stride& to) {
    const Timed &p = a->people[one][gait], &q = a->people[other][gait];
    for (size_t i = 0; i < Stride::kBody; ++i) to.c[i] = p.stride.c[i] + share * (q.stride.c[i] - p.stride.c[i]);
    return p.time + share * (q.time - p.time);
  };
  way.walkTime = between(0, way.walk) / a->walkMean.time;
  way.runTime = between(1, way.run) / a->runMean.time;
  way.bounce = bounceOf(way.run) / bounceOf(a->runMean.stride);
  return way;
}

Stride strideOf(const Way& way, float speed, float run, float onward, float duty) {
  Stride s;
  const Asset* a = asset();
  if (!a) return s;
  // his stride at this speed
  const float slow = std::clamp(speed, 0.7f, 1.7f) - a->walk, quick = std::clamp(speed, 2.0f, 4.8f) - a->run;
  for (size_t i = 0; i < Stride::kBody; ++i) {
    const float w = way.walk.c[i] + slow * a->walkGoes.stride.c[i], r = way.run.c[i] + quick * a->runGoes.stride.c[i];
    s.c[i] = w + (r - w) * run;
  }
  // Sprinting the arms swing from the hip to the chin, the elbows nearly at a
  // right angle, a little more closed ahead of him than behind.
  if (const float sprint = run * smooth01((speed - 4.5f) / 3.7f); sprint > 0.0f) {
    struct Swing {
      size_t at;
      float mean, wide;
    };
    constexpr float kFarthest = 0.24f;  // (the left arm ahead as the left foot leaves the ground)
    for (const Swing& w : {Swing{kShoulderX, -0.12f, 0.86f}, Swing{kShoulderY, -0.14f, 0.05f}, Swing{kShoulderZ, 0.24f, -0.04f}, Swing{kElbow, 1.66f, 0.24f}}) {
      const float own = 0.35f * (way.run.c[w.at] - a->runMean.stride.c[w.at]);  // (he keeps something of his own)
      std::array<float, 9> to{w.mean + own, w.wide * std::cos(2.0f * PI * kFarthest), w.wide * std::sin(2.0f * PI * kFarthest)};
      for (size_t i = 0; i < to.size(); ++i) s.c[w.at + i] += sprint * (to[i] - s.c[w.at + i]);
    }
  }
  // Backwards the legs go through the stride the other way round: the foot
  // that came down ahead of him leaves the ground there; the rest goes with
  // them, and swings less.
  const float ahead = smooth01(std::max(0.0f, onward)), back = 0.7f * smooth01(std::max(0.0f, -onward));
  for (size_t i = 0; i < Stride::kBody; ++i) {
    if (kTerms[i].harmonic == 0) continue;
    const float k = 2.0f * PI * static_cast<float>(kTerms[i].harmonic) * duty, cs = std::cos(k), sn = std::sin(k);
    const float c = s.c[i], z = s.c[i + 1];
    s.c[i] = ahead * c + back * (c * cs + z * sn);
    s.c[i + 1] = ahead * z + back * (c * sn - z * cs);
    ++i;
  }
  return s;
}

Stride dejected() {
  const Asset* a = asset();
  return a ? a->sad.stride : Stride{};
}

}  // namespace rsf::render::motion
