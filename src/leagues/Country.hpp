#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "core/Color.hpp"
#include "core/Json.hpp"

namespace rsf {

// One primitive of a simplified, game-drawn flag (coordinates are 0..1).
struct FlagShape {
  enum class Type : uint8_t { Stripes, Rect, Circle, HalfCircle, Star, Crescent, Diamond, Cross, Saltire, Triangle };
  Type type = Type::Rect;
  bool vertical = false;          // stripes direction ("v")
  std::vector<Rgb> colors;        // stripes
  std::vector<float> weights;     // stripe weights (optional)
  Rgb color{255, 255, 255};
  Rgb background{0, 0, 0};
  bool hasBackground = false;
  float cx = 0.5f, cy = 0.5f, r = 0.2f, w = 0.1f, h = 0.1f, x = 0, y = 0, dx = 0;
  std::vector<float> points;      // triangle (x0,y0,x1,y1,x2,y2)
  bool hasBox = false;            // cross/saltire limited to a region
  float bx = 0, by = 0, bw = 1, bh = 1;
};

struct Country {
  std::string code;  // FIFA code ("BRA")
  std::string name;  // Portuguese name ("Brasil")
  std::vector<FlagShape> flag;
};

bool countryFromJson(const Json& j, Country& out);

}  // namespace rsf
