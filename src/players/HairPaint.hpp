#pragma once
#include <cstdint>
#include <vector>

#include "players/Appearance.hpp"

namespace rsf::hairpaint {

// Painting on the masks of the hair editor (kHairMaskW x kHairMaskH cells,
// values 0..255; see HairLayer). The mask goes around the head: x = 0 and
// x = W - 1 are neighbours (the nape), x = W / 2 is the middle of the
// forehead and the top row is the crown. Coordinates are continuous, in
// cells (cell i spans [i, i + 1)). `mirror` also paints the point symmetric
// about the forehead, for symmetric haircuts.

enum class Tool : uint8_t { Brush, Eraser, Fill };

struct Stroke {
  Tool tool = Tool::Brush;
  float radius = 2.5f;    // cells
  float hardness = 0.6f;  // share of the radius painted at full strength
  float strength = 1.0f;  // 0..1: brush value, or how much the eraser removes
  bool mirror = false;
};

// Resizes the mask to the editor size (zeros) when it has any other size.
void ensureMask(std::vector<uint8_t>& mask);
// One dab of the brush (values only go up, to strength) or of the eraser
// (values only go down) centred on (x, y).
void dab(std::vector<uint8_t>& mask, float x, float y, const Stroke& s);
// Dabs along a straight segment of the map, close enough for a continuous
// stroke (x past the edges wraps around the head).
void line(std::vector<uint8_t>& mask, float x0, float y0, float x1, float y1, const Stroke& s);
// Fills the connected area around (x, y) whose values are within `tolerance`
// of the starting value.
void fill(std::vector<uint8_t>& mask, int x, int y, uint8_t value, int tolerance, bool mirror);
// Painted amount (0 nothing .. 1 everything at full strength).
float coverage(const std::vector<uint8_t>& mask);
bool isEmpty(const std::vector<uint8_t>& mask);

}  // namespace rsf::hairpaint
