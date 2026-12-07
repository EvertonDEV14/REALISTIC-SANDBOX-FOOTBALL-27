#pragma once
#include <cstdint>
#include <string>
#include <string_view>

#include "core/Color.hpp"
#include "core/Json.hpp"

namespace rsf {

enum class CrestShape : uint8_t { Shield, Round, Pointed, Modern, Classic, Badge };
enum class CrestPattern : uint8_t { Plain, Stripes, Halves, Sash, Chevron, Band };
inline constexpr int kCrestShapeCount = 6;
inline constexpr int kCrestPatternCount = 6;

const char* crestShapeKey(CrestShape s);
CrestShape crestShapeFromKey(std::string_view k);
const char* crestShapeLabel(CrestShape s);
const char* crestPatternKey(CrestPattern p);
CrestPattern crestPatternFromKey(std::string_view k);
const char* crestPatternLabel(CrestPattern p);

// Provisional crest drawn by the game (replaceable by an imported image).
struct CrestSpec {
  CrestShape shape = CrestShape::Shield;
  CrestPattern pattern = CrestPattern::Plain;
  Rgb primary{30, 60, 160}, secondary{255, 255, 255}, accent{242, 244, 248};
  std::string text;  // up to 4 letters
};

CrestSpec crestFromJson(const Json& j, const CrestSpec& fallback);
Json crestToJson(const CrestSpec& c);

}  // namespace rsf
