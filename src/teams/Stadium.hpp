#pragma once
#include <string>

#include "core/Json.hpp"

namespace rsf {

struct Stadium {
  std::string id;
  std::string name;
  std::string city;
  std::string region;
  std::string country;
  int capacity = 0;
  std::string surface = "natural";  // "natural", "hybrid", "artificial"
  std::string image;                // imported photo (relative to saves/)
  std::string source;
  bool custom = false;
};

bool stadiumFromJson(const Json& j, Stadium& out, std::string* err);
Json stadiumToJson(const Stadium& s);
const char* surfaceLabel(const std::string& surface);

}  // namespace rsf
