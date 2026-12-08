#pragma once
#include <string>

#include "core/Color.hpp"
#include "core/Json.hpp"

namespace rsf {

// How the 3D stadium is built. "auto" values are derived from the capacity,
// so stadiums without a saved layout still get a fitting venue.
struct StadiumLayout {
  std::string size = "auto";       // auto | small | medium | large
  std::string distance = "auto";   // auto | close | standard | distant
  std::string roof = "auto";       // auto | open | partial | covered
  std::string corners = "auto";    // auto | open | closed
  std::string lights = "auto";     // auto | masts | roof
  std::string pitchPattern = "stripes";  // stripes | checker | circles | diagonal | plain
  bool clubSeats = true;           // seats in the home club colors
  Rgb seatColor{140, 145, 155};    // when clubSeats is false
  std::string model;               // imported GLB/GLTF/OBJ (relative to saves/)
  float modelScale = 1.0f;
  float modelYaw = 0.0f;           // degrees
  float modelOffsetY = 0.0f;       // metres
  bool modelOnly = false;          // the imported model replaces the generated stands
  std::string ambience;            // stadium crowd ambience (audio, relative to saves/)
  bool isDefault() const;
};

Json stadiumLayoutToJson(const StadiumLayout& l);
StadiumLayout stadiumLayoutFromJson(const Json& j);

struct Stadium {
  std::string id;
  std::string name;
  std::string city;
  std::string region;
  std::string country;
  int capacity = 0;
  std::string surface = "natural";  // "natural", "hybrid", "artificial"
  std::string image;                // imported photo (relative to saves/)
  StadiumLayout layout;
  std::string source;
  bool custom = false;
};

bool stadiumFromJson(const Json& j, Stadium& out, std::string* err);
Json stadiumToJson(const Stadium& s);
const char* surfaceLabel(const std::string& surface);

}  // namespace rsf
