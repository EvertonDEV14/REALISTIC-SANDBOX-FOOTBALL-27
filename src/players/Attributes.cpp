#include "players/Attributes.hpp"

namespace rsf {

namespace {
const char* kKeys[kAttrCount] = {
    "acceleration", "sprintSpeed", "positioning", "finishing", "shotPower", "longShots", "vision",
    "crossing", "shortPassing", "longPassing", "agility", "reactions", "ballControl", "dribbling",
    "composure", "interceptions", "heading", "marking", "tackling", "jumping", "stamina",
    "strength", "aggression", "gkDiving", "gkHandling", "gkKicking", "gkReflexes", "gkPositioning",
};
}

const char* attrKey(Attr a) {
  int i = static_cast<int>(a);
  return (i >= 0 && i < kAttrCount) ? kKeys[i] : "?";
}

std::optional<Attr> attrFromKey(std::string_view key) {
  for (int i = 0; i < kAttrCount; ++i)
    if (key == kKeys[i]) return static_cast<Attr>(i);
  return std::nullopt;
}

}  // namespace rsf
