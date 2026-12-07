#include <algorithm>
#include <cmath>

#include "graphics/Draw.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/TextureCache.hpp"
#include "graphics/Theme.hpp"

namespace rsf {

namespace {
using draw::Poly;

struct ShirtGeometry {
  Poly body, leftSleeve, rightSleeve, leftCuff, rightCuff, collar, collarInner;
};

Vector2 lerpV(Vector2 a, Vector2 b, float t) { return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t}; }

ShirtGeometry shirtGeometry(Rectangle b) {
  auto P = [&](float x, float y) { return Vector2{b.x + x * b.width, b.y + y * b.height}; };
  ShirtGeometry g;
  g.body = {P(0.30f, 0.07f), P(0.70f, 0.07f), P(0.765f, 0.15f), P(0.75f, 0.97f), P(0.25f, 0.97f), P(0.235f, 0.15f)};
  Vector2 rA = P(0.66f, 0.07f), rB = P(0.97f, 0.31f), rC = P(0.87f, 0.46f), rD = P(0.75f, 0.37f);
  Vector2 lA = P(0.34f, 0.07f), lB = P(0.03f, 0.31f), lC = P(0.13f, 0.46f), lD = P(0.25f, 0.37f);
  g.rightSleeve = {rA, rB, rC, rD};
  g.leftSleeve = {lA, lD, lC, lB};
  g.rightCuff = {lerpV(rA, rB, 0.8f), rB, rC, lerpV(rD, rC, 0.8f)};
  g.leftCuff = {lerpV(lA, lB, 0.8f), lerpV(lD, lC, 0.8f), lC, lB};
  g.collar = {P(0.385f, 0.07f), P(0.615f, 0.07f), P(0.5f, 0.205f)};
  g.collarInner = {P(0.425f, 0.07f), P(0.575f, 0.07f), P(0.5f, 0.155f)};
  return g;
}

void fillClipped(const std::vector<Poly>& pieces, const Poly& clip, Color c) {
  for (const auto& p : pieces) draw::polyClipped(p, clip, c);
}

void drawPattern(const Kit& kit, const ShirtGeometry& g, Rectangle b) {
  Color sec = theme::fromRgb(kit.secondary), ter = theme::fromRgb(kit.tertiary), pri = theme::fromRgb(kit.primary);
  auto R = [&](float x, float y, float w, float h) { return draw::rectPoly({b.x + x * b.width, b.y + y * b.height, w * b.width, h * b.height}); };
  std::vector<Poly> pieces;
  switch (kit.pattern) {
    case KitPattern::Plain: break;
    case KitPattern::Stripes:
      for (int i = 0; i < 6; ++i) pieces.push_back(R(0.25f + 0.1f + i * 0.2f - 0.1f, 0, 0.1f, 1));
      fillClipped(pieces, g.body, sec);
      break;
    case KitPattern::Pinstripes:
      for (int i = 0; i < 9; ++i) pieces.push_back(R(0.27f + i * 0.058f, 0, 0.012f, 1));
      fillClipped(pieces, g.body, sec);
      break;
    case KitPattern::Hoops:
      for (int i = 0; i < 5; ++i) pieces.push_back(R(0, 0.18f + i * 0.2f, 1, 0.1f));
      fillClipped(pieces, g.body, sec);
      fillClipped(pieces, g.leftSleeve, sec);
      fillClipped(pieces, g.rightSleeve, sec);
      break;
    case KitPattern::Sash: {
      auto P = [&](float x, float y) { return Vector2{b.x + x * b.width, b.y + y * b.height}; };
      pieces.push_back({P(0.22f, 0.12f), P(0.36f, 0.06f), P(0.82f, 0.86f), P(0.68f, 0.98f)});
      fillClipped(pieces, g.body, sec);
      break;
    }
    case KitPattern::Halves:
      pieces.push_back(R(0.5f, 0, 0.5f, 1));
      fillClipped(pieces, g.body, sec);
      draw::poly(g.rightSleeve, sec);
      break;
    case KitPattern::Sleeves:
      draw::poly(g.leftSleeve, sec);
      draw::poly(g.rightSleeve, sec);
      break;
    case KitPattern::Chestband: {
      bool two = !(kit.tertiary == kit.secondary);
      std::vector<Poly> top{R(0, 0.3f, 1, two ? 0.065f : 0.12f)};
      fillClipped(top, g.body, sec);
      fillClipped(top, g.leftSleeve, sec);
      fillClipped(top, g.rightSleeve, sec);
      if (two) {
        std::vector<Poly> low{R(0, 0.375f, 1, 0.065f)};
        fillClipped(low, g.body, ter);
        fillClipped(low, g.leftSleeve, ter);
        fillClipped(low, g.rightSleeve, ter);
      }
      break;
    }
    case KitPattern::Tristripes:
      // Alternating primary/secondary stripes separated by thin tertiary lines.
      for (int i = 0; i < 7; ++i) {
        float x = 0.2f + i * 0.09f;
        std::vector<Poly> s{R(x, 0, 0.09f, 1)};
        fillClipped(s, g.body, i % 2 ? sec : pri);
        std::vector<Poly> line{R(x - 0.008f, 0, 0.016f, 1)};
        fillClipped(line, g.body, ter);
      }
      break;
    case KitPattern::Quarters:
      pieces.push_back(R(0.5f, 0, 0.5f, 0.5f));
      pieces.push_back(R(0, 0.5f, 0.5f, 0.5f));
      fillClipped(pieces, g.body, sec);
      draw::poly(g.rightSleeve, sec);
      break;
  }
}

void drawShirtVector(const Kit& kit, Rectangle b, int number, bool simple) {
  ShirtGeometry g = shirtGeometry(b);
  Color pri = theme::fromRgb(kit.primary), ter = theme::fromRgb(kit.tertiary), sec = theme::fromRgb(kit.secondary);
  Color outline = kit.primary.isLight() ? Color{20, 26, 44, 150} : Color{0, 0, 0, 140};
  // Shadow
  Poly sh = g.body;
  for (auto& v : sh) {
    v.x += b.width * 0.015f;
    v.y += b.height * 0.03f;
  }
  draw::poly(sh, Color{0, 0, 0, 70});
  draw::poly(g.leftSleeve, pri);
  draw::poly(g.rightSleeve, pri);
  draw::poly(g.body, pri);
  drawPattern(kit, g, b);
  draw::poly(g.leftCuff, ter);
  draw::poly(g.rightCuff, ter);
  draw::poly(g.collar, kit.pattern == KitPattern::Plain ? sec : ter);
  draw::poly(g.collarInner, theme::lerp(pri, BLACK, 0.45f));
  if (!simple) {
    // Fabric shading: darker sides, light on the chest.
    Poly left = draw::clipConvex(draw::rectPoly({b.x, b.y, b.width * 0.33f, b.height}), g.body);
    Poly right = draw::clipConvex(draw::rectPoly({b.x + b.width * 0.67f, b.y, b.width * 0.33f, b.height}), g.body);
    draw::poly(left, Color{0, 0, 0, 28});
    draw::poly(right, Color{0, 0, 0, 36});
    Poly chest = draw::clipConvex(draw::rectPoly({b.x + b.width * 0.36f, b.y, b.width * 0.18f, b.height * 0.6f}), g.body);
    draw::poly(chest, Color{255, 255, 255, 18});
  }
  float th = std::max(1.0f, b.width * 0.012f);
  draw::polyOutline(g.leftSleeve, th, outline);
  draw::polyOutline(g.rightSleeve, th, outline);
  draw::polyOutline(g.body, th, outline);
  if (number > 0) {
    Color numCol = kit.primary.isLight() ? theme::fromRgb(kit.secondary.isLight() ? Rgb{12, 16, 32} : kit.secondary) : WHITE;
    if (kit.pattern == KitPattern::Stripes || kit.pattern == KitPattern::Tristripes) {
      // Number on a plate for busy patterns.
      draw::rounded({b.x + b.width * 0.36f, b.y + b.height * 0.42f, b.width * 0.28f, b.height * 0.3f}, b.width * 0.03f,
                    Color{255, 255, 255, 220});
      numCol = Color{12, 16, 32, 255};
    }
    drawTextBox(std::to_string(number), {b.x + b.width * 0.3f, b.y + b.height * 0.4f, b.width * 0.4f, b.height * 0.34f},
                ts(Face::Display, b.height * 0.3f, numCol), HAlign::Center, VAlign::Middle);
  }
}

Rectangle fitAspect(Rectangle box, float aspect) {  // aspect = w / h
  float w = box.width, h = box.width / aspect;
  if (h > box.height) {
    h = box.height;
    w = h * aspect;
  }
  return draw::center(box, w, h);
}
}  // namespace

void drawShirt(const Kit& kit, Rectangle box, int number, bool showImage) {
  if (showImage && !kit.image.empty()) {
    if (const Texture2D* t = textures().get(kit.image)) {
      draw::textureFit(*t, box);
      return;
    }
  }
  drawShirtVector(kit, fitAspect(box, 1.0f), number, false);
}

void drawMiniShirt(const Kit& kit, Rectangle box) { drawShirtVector(kit, fitAspect(box, 1.0f), 0, true); }

void drawKitFull(const Kit& kit, Rectangle box, bool showImage) {
  if (showImage && !kit.image.empty()) {
    if (const Texture2D* t = textures().get(kit.image)) {
      draw::textureFit(*t, box);
      return;
    }
  }
  Rectangle b = fitAspect(box, 0.62f);
  Rectangle shirt{b.x, b.y, b.width, b.width};
  drawShirtVector(kit, shirt, 0, false);
  // Shorts
  float sy = b.y + b.width * 0.93f, sh = b.height * 0.24f;
  auto P = [&](float x, float y) { return Vector2{b.x + x * b.width, sy + y * sh}; };
  Color shorts = theme::fromRgb(kit.shorts);
  Color outline = kit.shorts.isLight() ? Color{20, 26, 44, 150} : Color{0, 0, 0, 150};
  Poly left{P(0.26f, 0), P(0.505f, 0), P(0.49f, 1), P(0.22f, 0.94f)};
  Poly right{P(0.495f, 0), P(0.74f, 0), P(0.78f, 0.94f), P(0.51f, 1)};
  draw::poly(left, shorts);
  draw::poly(right, shorts);
  Color trim = theme::fromRgb(kit.shorts == kit.secondary ? kit.primary : kit.secondary);
  draw::poly({P(0.26f, 0), P(0.74f, 0), P(0.742f, 0.1f), P(0.258f, 0.1f)}, theme::lerp(shorts, BLACK, 0.25f));
  draw::poly({P(0.225f, 0.55f), P(0.245f, 0.12f), P(0.26f, 0.12f), P(0.245f, 0.9f)}, trim);
  draw::poly({P(0.775f, 0.55f), P(0.755f, 0.12f), P(0.74f, 0.12f), P(0.755f, 0.9f)}, trim);
  draw::polyOutline(left, 1.0f, outline);
  draw::polyOutline(right, 1.0f, outline);
  // Socks
  float ky = sy + sh * 1.05f, kh = b.y + b.height - ky;
  Color socks = theme::fromRgb(kit.socks), band = theme::fromRgb(kit.socks == kit.secondary ? kit.primary : kit.secondary);
  for (float x : {0.29f, 0.57f}) {
    Rectangle s{b.x + x * b.width, ky, b.width * 0.14f, kh};
    draw::rounded(s, b.width * 0.02f, socks);
    draw::rect({s.x, s.y + kh * 0.14f, s.width, kh * 0.1f}, band);
    draw::rect({s.x, s.y + kh * 0.78f, s.width, kh * 0.22f}, Color{0, 0, 0, 40});
    draw::roundedOutline(s, b.width * 0.02f, 1.0f, outline);
  }
}

}  // namespace rsf
