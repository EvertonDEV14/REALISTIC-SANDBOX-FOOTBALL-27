#include "core/Color.hpp"

#include <algorithm>
#include <cmath>

#include "core/Strings.hpp"

namespace rsf {

Rgb Rgb::hex(std::string_view s) { return hex(s, Rgb{0, 0, 0}); }

Rgb Rgb::hex(std::string_view s, Rgb fallback) {
  Rgb c;
  if (!str::parseHexColor(s, c.r, c.g, c.b)) return fallback;
  return c;
}

std::string Rgb::toHex() const { return str::hexColor(r, g, b); }

float Rgb::luminance() const {
  auto lin = [](uint8_t v) {
    float c = v / 255.0f;
    return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
  };
  return 0.2126f * lin(r) + 0.7152f * lin(g) + 0.0722f * lin(b);
}

float colorDistance(Rgb a, Rgb b) {
  float rm = (a.r + b.r) / 2.0f;
  float dr = static_cast<float>(a.r) - b.r, dg = static_cast<float>(a.g) - b.g, db = static_cast<float>(a.b) - b.b;
  return std::sqrt((2.0f + rm / 256.0f) * dr * dr + 4.0f * dg * dg + (2.0f + (255.0f - rm) / 256.0f) * db * db);
}

Rgb mix(Rgb a, Rgb b, float t) {
  t = std::clamp(t, 0.0f, 1.0f);
  auto m = [t](uint8_t x, uint8_t y) { return static_cast<uint8_t>(std::lround(x + (y - x) * t)); };
  return {m(a.r, b.r), m(a.g, b.g), m(a.b, b.b)};
}

Rgb shade(Rgb c, float amount) {
  return amount < 0 ? mix(c, Rgb{0, 0, 0}, -amount) : mix(c, Rgb{255, 255, 255}, amount);
}

}  // namespace rsf
