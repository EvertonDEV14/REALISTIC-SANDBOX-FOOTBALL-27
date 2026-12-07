#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace rsf {

// The 28 detailed attributes (order matches data/rules/rating_model.json).
enum class Attr : uint8_t {
  Acceleration, SprintSpeed,
  Positioning, Finishing, ShotPower, LongShots,
  Vision, Crossing, ShortPassing, LongPassing,
  Agility, Reactions, BallControl, Dribbling, Composure,
  Interceptions, Heading, Marking, Tackling,
  Jumping, Stamina, Strength, Aggression,
  GkDiving, GkHandling, GkKicking, GkReflexes, GkPositioning,
};
inline constexpr int kAttrCount = 28;

const char* attrKey(Attr a);
std::optional<Attr> attrFromKey(std::string_view key);
inline Attr attrAt(int i) { return static_cast<Attr>(i); }

struct Attributes {
  std::array<uint8_t, kAttrCount> values{};

  Attributes() { values.fill(50); }
  int get(Attr a) const { return values[static_cast<size_t>(a)]; }
  void set(Attr a, int v) { values[static_cast<size_t>(a)] = static_cast<uint8_t>(v < 1 ? 1 : (v > 99 ? 99 : v)); }
  bool operator==(const Attributes&) const = default;
};

}  // namespace rsf
