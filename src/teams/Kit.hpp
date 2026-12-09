#pragma once
#include <cstdint>
#include <string>
#include <string_view>

#include "core/Color.hpp"
#include "core/Json.hpp"

namespace rsf {

enum class KitType : uint8_t { Home, Away, Third, Goalkeeper, Alternative };
enum class KitPattern : uint8_t { Plain, Stripes, Pinstripes, Hoops, Sash, Halves, Sleeves, Chestband, Tristripes, Quarters };
inline constexpr int kKitPatternCount = 10;

const char* kitTypeKey(KitType t);
KitType kitTypeFromKey(std::string_view k);
const char* kitTypeLabel(KitType t);  // "Principal", "Reserva"...
const char* kitPatternKey(KitPattern p);
KitPattern kitPatternFromKey(std::string_view k);
const char* kitPatternLabel(KitPattern p);  // "Listras verticais"...

struct Kit {
  std::string id;    // "home", "away", "third", "gk" or "alt-<n>"
  std::string name;  // shown to the player
  KitType type = KitType::Home;
  KitPattern pattern = KitPattern::Plain;
  Rgb primary{255, 255, 255}, secondary{20, 20, 20}, tertiary{20, 20, 20}, shorts{255, 255, 255}, socks{255, 255, 255};
  std::string image;  // imported shirt image (relative to saves/), empty = drawn by the game
  // Match details (3D kit): number color, sleeves and an optional texture
  // wrapped around the shirt of the 3D players.
  bool numberAuto = true;
  Rgb numberColor{255, 255, 255};
  bool sleevesAuto = true;
  Rgb sleeves{255, 255, 255};
  std::string texture;  // relative to saves/ (PNG/JPG), empty = pattern only

  Rgb effectiveNumberColor() const;
  Rgb effectiveSleeves() const;

  // Colors that dominate visually (used for clash checks and pitch icons).
  Rgb dominant() const;
  Rgb accent() const;
};

bool kitFromJson(const Json& j, Kit& out);
Json kitToJson(const Kit& k);

// How similar two kits look on the pitch (0 = identical, larger = more distinct).
float kitContrast(const Kit& a, const Kit& b);
// True when the two kits are too similar to be used in the same match.
bool kitsClash(const Kit& a, const Kit& b);
// Stricter rule for a goalkeeper kit against another kit (outfield players or
// the other keeper): besides kitsClash, two shirts of the same strong hue
// (emerald against dark green) count as a clash.
bool keeperKitClash(const Kit& keeper, const Kit& other);

}  // namespace rsf
