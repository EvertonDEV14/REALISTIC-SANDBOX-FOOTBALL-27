#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "raylib.h"

namespace rsf {

// Font faces of the RSF27 identity (Barlow / Barlow Condensed, SIL OFL).
enum class Face : uint8_t {
  Display,     // Barlow Condensed ExtraBold - big titles, ratings
  Heading,     // Barlow Condensed Bold - section titles, buttons
  Title,       // Barlow Condensed SemiBold
  Label,       // Barlow Condensed Medium - small caps labels
  Body,        // Barlow Regular
  BodyMedium,  // Barlow Medium
  BodySemi,    // Barlow SemiBold
  BodyBold,    // Barlow Bold
};
inline constexpr int kFaceCount = 8;

// Generates font atlases at the exact on-screen pixel size (virtual size x
// canvas scale) so text stays sharp at any resolution. Atlases are rebuilt
// lazily after the window scale changes.
class Fonts {
 public:
  static bool init(const std::filesystem::path& fontDir, std::string* err);
  static void shutdown();
  static const Font& get(Face face, float virtualSize);
  static int bucketFor(float pixelSize);  // atlas pixel size used for a requested size
  // Generates up to `maxNew` atlases of commonly used sizes (loading screen).
  static void prewarm(int maxNew);
  static size_t atlasCount();
  static void update(float dt);  // detects scale changes (debounced)
  static bool supports(char32_t cp);
  // Removes characters the fonts cannot draw (used by text fields).
  static std::string sanitize(std::string_view utf8);
};

}  // namespace rsf
