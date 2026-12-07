#pragma once
#include "raylib.h"

// Everything is laid out on a virtual 1920x1080 canvas that is scaled to the
// window (letterboxed for other aspect ratios). Backgrounds may draw over the
// whole visible area, which can extend beyond the canvas on wide or tall
// windows.
namespace rsf::canvas {

inline constexpr float kWidth = 1920.0f;
inline constexpr float kHeight = 1080.0f;

void update();  // recompute from the current render size (call once per frame)
float scale();
Vector2 offset();
Vector2 toVirtual(Vector2 screen);
Vector2 toScreen(Vector2 virt);
Rectangle visibleArea();  // whole window in virtual coordinates
Rectangle full();         // {0, 0, 1920, 1080}

void begin();  // BeginMode2D with the canvas camera
void end();

// Nested clipping in virtual coordinates.
void pushClip(Rectangle r);
void popClip();

}  // namespace rsf::canvas
