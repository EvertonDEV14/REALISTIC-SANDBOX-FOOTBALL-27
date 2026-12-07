#pragma once
#include <vector>

#include "raylib.h"

namespace rsf::draw {

using Poly = std::vector<Vector2>;

void rect(Rectangle r, Color c);
void gradientV(Rectangle r, Color top, Color bottom);
void gradientH(Rectangle r, Color left, Color right);
void rounded(Rectangle r, float radius, Color c);
void roundedOutline(Rectangle r, float radius, float thick, Color c);
void outline(Rectangle r, float thick, Color c);
// Soft drop shadow made of stacked translucent rounded rectangles.
void shadow(Rectangle r, float radius, float spread, Color c);
// Horizontal glow line (bright core + soft halo).
void glowLine(Vector2 a, Vector2 b, float thick, Color c, float glow = 1.0f);
// Parallelogram leaning right by `skew` pixels at the top.
void slanted(Rectangle r, float skew, Color c);
void slantedOutline(Rectangle r, float skew, float thick, Color c);
Poly slantedPoly(Rectangle r, float skew);

// Convex polygon fill (any winding) and outline.
void poly(const Poly& p, Color c);
void polyOutline(const Poly& p, float thick, Color c);
// Clips polygon `subject` against convex polygon `clip` (Sutherland–Hodgman).
Poly clipConvex(const Poly& subject, const Poly& clip);
void polyClipped(const Poly& p, const Poly& clip, Color c);
Poly rectPoly(Rectangle r);
Poly circlePoly(Vector2 center, float radius, int segments = 48);
Poly transform(const Poly& unit, Rectangle box);  // maps unit-space (0..1) points into box
Poly inset(const Poly& convex, float amount);     // shrinks a convex polygon towards its centroid

// Simple 5-point star.
void star(Vector2 c, float outer, float inner, float rotationDeg, Color col);
// Filled circle / ring helpers in virtual coordinates.
void circle(Vector2 c, float r, Color col);
void ring(Vector2 c, float inner, float outer, Color col, float startDeg = 0, float endDeg = 360);

// Fit a texture into a box preserving aspect ratio (contain), optionally covering it.
void textureFit(const Texture2D& t, Rectangle box, Color tint = WHITE, bool cover = false);

bool inside(Vector2 p, Rectangle r);
Rectangle shrink(Rectangle r, float by);
Rectangle shrink(Rectangle r, float dx, float dy);
Rectangle center(Rectangle outer, float w, float h);

}  // namespace rsf::draw
