#include "graphics/Canvas.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace rsf::canvas {

namespace {
float gScale = 1.0f;
Vector2 gOffset{0, 0};
std::vector<Rectangle> gClips;  // screen-space rectangles

Rectangle intersect(Rectangle a, Rectangle b) {
  float x0 = std::max(a.x, b.x), y0 = std::max(a.y, b.y);
  float x1 = std::min(a.x + a.width, b.x + b.width), y1 = std::min(a.y + a.height, b.y + b.height);
  return Rectangle{x0, y0, std::max(0.0f, x1 - x0), std::max(0.0f, y1 - y0)};
}

void applyTop() {
  const Rectangle& r = gClips.back();
  BeginScissorMode(static_cast<int>(std::floor(r.x)), static_cast<int>(std::floor(r.y)),
                   static_cast<int>(std::ceil(r.width)), static_cast<int>(std::ceil(r.height)));
}
}  // namespace

void update() {
  float w = static_cast<float>(GetRenderWidth()), h = static_cast<float>(GetRenderHeight());
  if (w < 1 || h < 1) return;
  gScale = std::min(w / kWidth, h / kHeight);
  gOffset = {std::floor((w - kWidth * gScale) * 0.5f), std::floor((h - kHeight * gScale) * 0.5f)};
}

float scale() { return gScale; }
Vector2 offset() { return gOffset; }

Vector2 toVirtual(Vector2 s) { return {(s.x - gOffset.x) / gScale, (s.y - gOffset.y) / gScale}; }
Vector2 toScreen(Vector2 v) { return {v.x * gScale + gOffset.x, v.y * gScale + gOffset.y}; }

Rectangle visibleArea() {
  Vector2 a = toVirtual({0, 0});
  Vector2 b = toVirtual({static_cast<float>(GetRenderWidth()), static_cast<float>(GetRenderHeight())});
  return {a.x, a.y, b.x - a.x, b.y - a.y};
}

Rectangle full() { return {0, 0, kWidth, kHeight}; }

void begin() {
  Camera2D cam{};
  cam.offset = gOffset;
  cam.target = {0, 0};
  cam.rotation = 0;
  cam.zoom = gScale;
  BeginMode2D(cam);
}

void end() { EndMode2D(); }

void pushClip(Rectangle r) {
  Vector2 a = toScreen({r.x, r.y});
  Rectangle s{a.x, a.y, r.width * gScale, r.height * gScale};
  if (!gClips.empty()) s = intersect(s, gClips.back());
  gClips.push_back(s);
  applyTop();
}

void popClip() {
  if (gClips.empty()) return;
  gClips.pop_back();
  if (gClips.empty()) EndScissorMode();
  else applyTop();
}

}  // namespace rsf::canvas
