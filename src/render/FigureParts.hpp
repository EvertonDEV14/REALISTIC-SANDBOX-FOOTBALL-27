#pragma once
#include <cstdint>
#include <vector>

#include "render/Figure.hpp"

// What the parts of the figure's code share: the body (Figure.cpp), the hair
// and the beard (FigureHair.cpp) and the picture of the head
// (FigurePaint.cpp).
namespace rsf::render::figure {

// Numbers of one person: always the same for the same seed and `what`.
float evenOf(uint32_t seed, int what);    // 0..1, all alike
float normalOf(uint32_t seed, int what);  // around 0, two thirds within ±1, never past ±2.6

// Smooth noise in space (-1..1): one value per metre / `cell`, blended.
float noiseAt(Vector3 p, float cell, uint32_t seed);

// The triangle that shows at each texel of a map (the highest where the
// surface folds over itself), and where in it.
struct Texel {
  int tri = -1;
  float b = 0.0f, c = 0.0f;  // weights of its second and third vertices
};
std::vector<Texel> rasterise(const std::vector<Vector2>& at, const std::vector<uint16_t>& tris, const std::vector<float>& height,
                             int w, int h);

// The maps of the head at a point of it (u, v as the mesh has them): `c` 0..3
// (see Asset::faceMap, headMap).
Vector2 windowOf(Vector2 uv);  // where that is in the window of the face (0..1 inside; down)
float faceField(const Asset& a, int c, Vector2 window);
float headField(const Asset& a, int c, Vector2 uv);
// How far inside the full beard's border a point of the head is (m).
float beardDepth(const Asset& a, Vector2 uv);
// ... inside the border of the part of it a style of beard has. `p`: the
// place on the base head.
float beardStyleDepth(const Asset& a, BeardStyle s, Vector3 p, float full);

// The hairline of a person against the usual one (high foreheads, temples
// that have thinned out): how far inside it starts (m) at a place of the base
// head; and whether his sides are cut short.
struct Hairline {
  float high = 0.0f, temples = 0.0f, peak = 0.0f;
  float at(Vector3 p) const;
};
Hairline hairlineOf(uint32_t seed, int age);
bool fadedSides(uint32_t seed, HairStyle s);

inline float ease(float a, float b, float x) {  // 0 at a .. 1 at b
  const float t = b == a ? (x >= b ? 1.0f : 0.0f) : (x - a) / (b - a);
  return t <= 0.0f ? 0.0f : t >= 1.0f ? 1.0f : t * t * (3.0f - 2.0f * t);
}
inline float mixf(float a, float b, float t) { return a + (b - a) * t; }

// The shape of one person: every vertex of the file moved to it.
struct Shape {
  const Asset& asset;
  std::vector<Vector3> pos, nrm;
};

// Hair and beard of a level, on his own skull. addBeard returns its vertices'
// roots (one per vertex added).
void addHair(const Shape& s, const Appearance& look, uint32_t seed, int age, int level, Geometry& g);
std::vector<Rooted> addBeard(const Shape& s, const Appearance& look, int level, Geometry& g);
// Adds a vertex to a level. `hold`: see Asset::hold (none: the bones hold all
// that is round it alike).
uint16_t put(Geometry& g, Vector3 p, Vector3 n, Vector2 uv, float aux, int slot, const std::array<uint8_t, 4>& color,
             const std::array<uint8_t, 4>& bone, const std::array<uint8_t, 4>& weight, const std::array<Vector3, 3>& hold = {});

}  // namespace rsf::render::figure
