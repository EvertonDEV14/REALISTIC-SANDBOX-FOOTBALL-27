#include "graphics/Fonts.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

#include "core/Log.hpp"
#include "core/Paths.hpp"
#include "core/Utf8.hpp"
#include "graphics/Canvas.hpp"

namespace rsf {

namespace {
const char* kFiles[kFaceCount] = {
    "BarlowCondensed-ExtraBold.ttf", "BarlowCondensed-Bold.ttf", "BarlowCondensed-SemiBold.ttf",
    "BarlowCondensed-Medium.ttf",    "Barlow-Regular.ttf",       "Barlow-Medium.ttf",
    "Barlow-SemiBold.ttf",           "Barlow-Bold.ttf",
};

struct State {
  std::vector<unsigned char> data[kFaceCount];
  std::vector<int> codepoints;
  std::map<long, Font> cache;  // key: face * 100000 + pixel size
  float builtScale = 0.0f;
  float pendingScale = 0.0f;
  float settle = 0.0f;
  bool ready = false;
};
State& st() {
  static State s;
  return s;
}

void buildCodepoints(std::vector<int>& cps) {
  cps.clear();
  for (int c = 32; c <= 126; ++c) cps.push_back(c);
  for (int c = 160; c <= 383; ++c) cps.push_back(c);
  for (int c : {0x218, 0x219, 0x21A, 0x21B, 0x2BB, 0x2BC, 0x2C6, 0x2DC, 0x2013, 0x2014, 0x2018, 0x2019, 0x201C,
                0x201D, 0x2022, 0x2026, 0x20AC, 0x2116})
    cps.push_back(c);
}

void clearCache() {
  for (auto& [k, f] : st().cache) UnloadFont(f);
  st().cache.clear();
}
}  // namespace

bool Fonts::init(const std::filesystem::path& dir, std::string* err) {
  State& s = st();
  buildCodepoints(s.codepoints);
  for (int i = 0; i < kFaceCount; ++i) {
    std::string e;
    if (!readFileBytes(dir / kFiles[i], s.data[i], &e)) {
      if (err) *err = std::string("Fonte ausente: ") + kFiles[i];
      return false;
    }
  }
  s.ready = true;
  s.builtScale = canvas::scale();
  return true;
}

void Fonts::shutdown() {
  clearCache();
  st().ready = false;
}

// Atlases are generated for a fixed set of pixel sizes (rounded up) and drawn
// scaled down slightly; this bounds memory and avoids generating a new atlas
// for every size that layout code computes.
int Fonts::bucketFor(float px) {
  static const int kBuckets[] = {10, 12, 14, 16, 18, 20, 22, 24, 28, 32, 36, 40, 48, 56, 64, 72, 80, 96, 112, 128, 160, 192, 224, 256};
  for (int b : kBuckets)
    if (px <= static_cast<float>(b) + 0.01f) return b;
  return 256;
}

const Font& Fonts::get(Face face, float virtualSize) {
  State& s = st();
  static Font fallback = GetFontDefault();
  if (!s.ready) return fallback;
  int px = bucketFor(virtualSize * s.builtScale);
  long key = static_cast<long>(face) * 100000L + px;
  auto it = s.cache.find(key);
  if (it != s.cache.end()) return it->second;
  const auto& bytes = s.data[static_cast<int>(face)];
  Font f = LoadFontFromMemory(".ttf", bytes.data(), static_cast<int>(bytes.size()), px, s.codepoints.data(),
                              static_cast<int>(s.codepoints.size()));
  if (f.texture.id == 0) {
    log::warn("Falha ao gerar fonte %s (%d px)", kFiles[static_cast<int>(face)], px);
    return fallback;
  }
  SetTextureFilter(f.texture, TEXTURE_FILTER_BILINEAR);
  return s.cache.emplace(key, f).first->second;
}

void Fonts::prewarm(int maxNew) {
  // Sizes used by most screens (virtual units).
  static const std::pair<Face, float> kCommon[] = {
      {Face::Display, 62}, {Face::Display, 40}, {Face::Heading, 30}, {Face::Heading, 26}, {Face::Heading, 24},
      {Face::Heading, 20}, {Face::Label, 22},   {Face::Label, 24},   {Face::Body, 24},    {Face::Body, 20},
      {Face::BodyMedium, 22}, {Face::BodyMedium, 19}, {Face::BodySemi, 24}, {Face::BodyBold, 22}, {Face::Title, 28},
  };
  int made = 0;
  for (auto [face, size] : kCommon) {
    if (made >= maxNew) return;
    long key = static_cast<long>(face) * 100000L + bucketFor(size * st().builtScale);
    if (st().cache.count(key)) continue;
    get(face, size);
    ++made;
  }
}

size_t Fonts::atlasCount() { return st().cache.size(); }

void Fonts::update(float dt) {
  State& s = st();
  float cur = canvas::scale();
  if (std::fabs(cur - s.builtScale) < 0.001f) {
    s.settle = 0;
    return;
  }
  if (std::fabs(cur - s.pendingScale) > 0.001f) {
    s.pendingScale = cur;
    s.settle = 0;
    return;
  }
  s.settle += dt;
  if (s.settle > 0.25f || s.cache.empty()) {
    clearCache();
    s.builtScale = cur;
    s.settle = 0;
  }
}

bool Fonts::supports(char32_t cp) {
  if (cp >= 32 && cp <= 126) return true;
  if (cp >= 160 && cp <= 383) return true;
  for (int c : st().codepoints)
    if (static_cast<char32_t>(c) == cp) return true;
  return false;
}

std::string Fonts::sanitize(std::string_view s) {
  std::string out;
  for (size_t i = 0; i < s.size();) {
    char32_t c = utf8::next(s, i);
    if (supports(c)) utf8::append(out, c);
  }
  return out;
}

}  // namespace rsf
