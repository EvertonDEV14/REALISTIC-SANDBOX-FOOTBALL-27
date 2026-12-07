#pragma once
#include <cstdint>
#include <string>
#include <string_view>

namespace rsf {

// Renderer-independent RGB color used by the data model.
struct Rgb {
  uint8_t r = 0, g = 0, b = 0;

  static Rgb hex(std::string_view s);  // black when invalid
  static Rgb hex(std::string_view s, Rgb fallback);
  std::string toHex() const;
  float luminance() const;  // relative luminance 0..1 (sRGB)
  bool isLight() const { return luminance() > 0.45f; }
  bool operator==(const Rgb&) const = default;
};

// Perceptual distance (redmean approximation), 0..~765.
float colorDistance(Rgb a, Rgb b);
Rgb mix(Rgb a, Rgb b, float t);
Rgb shade(Rgb c, float amount);  // amount < 0 darkens, > 0 lightens

}  // namespace rsf
