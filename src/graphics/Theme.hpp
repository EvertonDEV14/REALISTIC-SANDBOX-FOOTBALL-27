#pragma once
#include "core/Color.hpp"
#include "raylib.h"

// Visual identity of RSF27: deep navy/black backgrounds, intense blue light,
// geometric luminous lines and lime-yellow highlights.
namespace rsf::theme {

inline constexpr Color rgba(unsigned hex, unsigned char a = 255) {
  return Color{static_cast<unsigned char>((hex >> 16) & 0xFF), static_cast<unsigned char>((hex >> 8) & 0xFF),
               static_cast<unsigned char>(hex & 0xFF), a};
}

// Backgrounds
inline constexpr Color bgDeep = rgba(0x050817);
inline constexpr Color bgNavy = rgba(0x0B1230);
inline constexpr Color bgBlue = rgba(0x13235E);
inline constexpr Color glowBlue = rgba(0x2F6BFF);
inline constexpr Color glowBright = rgba(0x4C8DFF);
inline constexpr Color glowDeep = rgba(0x1E3FB8);
// Panels / cards
inline constexpr Color panel = rgba(0x161B2B, 238);
inline constexpr Color panelSolid = rgba(0x161B2B);
inline constexpr Color panelLight = rgba(0x222A3E);
inline constexpr Color panelLighter = rgba(0x2C3550);
inline constexpr Color panelBorder = rgba(0x3A4560);
inline constexpr Color rowAlt = rgba(0x1B2135);
// Text
inline constexpr Color text = rgba(0xFFFFFF);
inline constexpr Color textSoft = rgba(0xC9D1E3);
inline constexpr Color textMuted = rgba(0x8592AD);
inline constexpr Color textDisabled = rgba(0x5A6580);
inline constexpr Color textOnLime = rgba(0x0A0F1F);
// Accents
inline constexpr Color lime = rgba(0xE1F25C);
inline constexpr Color limeDeep = rgba(0xC6E03A);
inline constexpr Color limeText = rgba(0xCDF35A);
inline constexpr Color cyan = rgba(0x48D7EA);
inline constexpr Color lightBlue = rgba(0x9CC4FF);
inline constexpr Color tabRed = rgba(0xFF2E63);
inline constexpr Color magenta = rgba(0xE43BCB);
inline constexpr Color violet = rgba(0x7B2FF7);
inline constexpr Color success = rgba(0x3ED37A);
inline constexpr Color warning = rgba(0xF2B233);
inline constexpr Color danger = rgba(0xF0475A);
inline constexpr Color info = rgba(0x48A6F0);

// Rating colors
inline Color ratingColor(int v) {
  if (v >= 80) return rgba(0x3ED37A);
  if (v >= 70) return rgba(0x9BD84E);
  if (v >= 60) return rgba(0xF2C200);
  if (v >= 50) return rgba(0xF28C28);
  return rgba(0xE5484D);
}

inline Color fromRgb(Rgb c, unsigned char a = 255) { return Color{c.r, c.g, c.b, a}; }
inline Color withAlpha(Color c, float a) {
  float v = a < 0 ? 0 : (a > 1 ? 1 : a);
  return Color{c.r, c.g, c.b, static_cast<unsigned char>(c.a * v)};
}
inline Color lerp(Color a, Color b, float t) {
  float v = t < 0 ? 0 : (t > 1 ? 1 : t);
  auto m = [v](unsigned char x, unsigned char y) { return static_cast<unsigned char>(x + (y - x) * v); };
  return Color{m(a.r, b.r), m(a.g, b.g), m(a.b, b.b), m(a.a, b.a)};
}
// Readable text color for a background.
inline Color contrastText(Rgb bg) { return bg.isLight() ? rgba(0x0A0F1F) : rgba(0xFFFFFF); }

// Metrics (virtual 1920x1080 canvas)
inline constexpr float radius = 10.0f;
inline constexpr float radiusSmall = 6.0f;
inline constexpr float gap = 16.0f;
inline constexpr float margin = 64.0f;
inline constexpr float headerHeight = 132.0f;
inline constexpr float hintBarHeight = 64.0f;

}  // namespace rsf::theme
