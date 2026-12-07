#include <algorithm>
#include <cmath>

#include "core/Utf8.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/TextureCache.hpp"
#include "graphics/Theme.hpp"

namespace rsf {

namespace {
using draw::Poly;

// Convex outlines in unit space (0..1), slightly taller than wide.
Poly shapeUnit(CrestShape s) {
  switch (s) {
    case CrestShape::Shield: {
      auto bez = [](Vector2 a, Vector2 c, Vector2 b, float t) {
        float u = 1 - t;
        return Vector2{u * u * a.x + 2 * u * t * c.x + t * t * b.x, u * u * a.y + 2 * u * t * c.y + t * t * b.y};
      };
      Poly p{{0.08f, 0.05f}, {0.92f, 0.05f}};
      for (int i = 0; i <= 12; ++i) p.push_back(bez({0.92f, 0.46f}, {0.92f, 0.84f}, {0.5f, 0.97f}, i / 12.0f));
      for (int i = 1; i <= 12; ++i) p.push_back(bez({0.5f, 0.97f}, {0.08f, 0.84f}, {0.08f, 0.46f}, i / 12.0f));
      return p;
    }
    case CrestShape::Round: return draw::circlePoly({0.5f, 0.5f}, 0.46f, 56);
    case CrestShape::Pointed:
      return {{0.1f, 0.04f}, {0.5f, 0.0f}, {0.9f, 0.04f}, {0.9f, 0.6f}, {0.5f, 0.98f}, {0.1f, 0.6f}};
    case CrestShape::Modern:
      return {{0.14f, 0.04f}, {0.86f, 0.04f}, {0.94f, 0.12f}, {0.94f, 0.74f}, {0.72f, 0.96f}, {0.28f, 0.96f}, {0.06f, 0.74f}, {0.06f, 0.12f}};
    case CrestShape::Classic: {
      Poly p{{0.06f, 0.04f}, {0.94f, 0.04f}};
      for (int i = 0; i <= 12; ++i) {
        float a = static_cast<float>(i) / 12.0f * PI * 0.5f;
        p.push_back({0.5f + 0.44f * std::cos(a), 0.36f + 0.6f * std::sin(a)});
      }
      for (int i = 11; i >= 0; --i) {
        float a = static_cast<float>(i) / 12.0f * PI * 0.5f;
        p.push_back({0.5f - 0.44f * std::cos(a), 0.36f + 0.6f * std::sin(a)});
      }
      return p;
    }
    case CrestShape::Badge: {
      Poly p;
      for (int i = 0; i < 8; ++i) {
        float a = (22.5f + i * 45.0f) * DEG2RAD;
        p.push_back({0.5f + std::cos(a) * 0.48f, 0.5f + std::sin(a) * 0.48f});
      }
      return p;
    }
  }
  return draw::rectPoly({0, 0, 1, 1});
}

std::vector<Poly> patternUnit(CrestPattern p) {
  switch (p) {
    case CrestPattern::Plain: return {};
    case CrestPattern::Stripes:
      return {draw::rectPoly({0.22f, 0, 0.14f, 1}), draw::rectPoly({0.5f - 0.07f, 0, 0.14f, 1}),
              draw::rectPoly({0.64f, 0, 0.14f, 1})};
    case CrestPattern::Halves: return {draw::rectPoly({0.5f, 0, 0.5f, 1})};
    case CrestPattern::Sash: return {{{0.0f, 0.18f}, {0.18f, 0.0f}, {1.0f, 0.82f}, {0.82f, 1.0f}}};
    case CrestPattern::Chevron:
      return {{{0.0f, 0.38f}, {0.5f, 0.72f}, {0.5f, 0.9f}, {0.0f, 0.56f}}, {{0.5f, 0.72f}, {1.0f, 0.38f}, {1.0f, 0.56f}, {0.5f, 0.9f}}};
    case CrestPattern::Band: return {draw::rectPoly({0, 0.36f, 1, 0.22f})};
  }
  return {};
}

// Fits a 0.86:1 crest box inside `box`.
Rectangle crestBox(Rectangle box) {
  float h = std::min(box.height, box.width / 0.86f);
  float w = h * 0.86f;
  return draw::center(box, w, h);
}
}  // namespace

void drawCrestSpec(const CrestSpec& spec, Rectangle box) {
  Rectangle b = crestBox(box);
  Poly outer = draw::transform(shapeUnit(spec.shape), b);
  float border = std::max(1.5f, b.width * 0.06f);
  Poly innerShape = draw::inset(outer, border);
  Color primary = theme::fromRgb(spec.primary), secondary = theme::fromRgb(spec.secondary), accent = theme::fromRgb(spec.accent);
  // Drop shadow + accent border
  Poly shadow = outer;
  for (auto& v : shadow) v.y += b.height * 0.03f;
  draw::poly(shadow, Color{0, 0, 0, 90});
  draw::poly(outer, accent);
  draw::poly(innerShape, primary);
  for (const auto& piece : patternUnit(spec.pattern)) draw::polyClipped(draw::transform(piece, b), innerShape, secondary);
  // Subtle top light
  Poly gloss = draw::clipConvex(draw::rectPoly({b.x, b.y, b.width, b.height * 0.42f}), innerShape);
  draw::poly(gloss, Color{255, 255, 255, 22});
  draw::polyOutline(outer, std::max(1.0f, b.width * 0.012f), Color{0, 0, 0, 120});
  // Initials on a contrasting plate so they are always readable.
  std::string text = utf8::upper(spec.text);
  if (utf8::length(text) > 4) text = utf8::encode(utf8::decode(text).substr(0, 4));
  if (!text.empty()) {
    float plateH = b.height * 0.26f;
    Rectangle plate{b.x + b.width * 0.16f, b.y + b.height * 0.40f, b.width * 0.68f, plateH};
    bool primaryLight = spec.primary.isLight();
    Color plateCol = primaryLight ? Color{12, 16, 32, 215} : Color{255, 255, 255, 238};
    Color textCol = WHITE;
    if (!primaryLight) textCol = spec.primary.luminance() < 0.3f && spec.primary.luminance() > 0.015f ? primary : theme::textOnLime;
    Poly platePoly = draw::clipConvex(draw::slantedPoly(plate, plateH * 0.25f), innerShape);
    draw::poly(platePoly, plateCol);
    drawTextBox(text, draw::shrink(plate, plate.width * 0.08f, 0), ts(Face::Display, plateH * 0.92f, textCol), HAlign::Center,
                VAlign::Middle, plateH * 0.5f);
  }
}

void drawClubCrest(const Club& club, Rectangle box) {
  if (!club.crestImage.empty()) {
    if (const Texture2D* t = textures().get(club.crestImage)) {
      draw::textureFit(*t, box);
      return;
    }
  }
  drawCrestSpec(club.crest, box);
}

void drawLeagueBadge(const std::string& shortName, Color primary, Color secondary, const std::string& image, Rectangle box) {
  if (!image.empty()) {
    if (const Texture2D* t = textures().get(image)) {
      draw::textureFit(*t, box);
      return;
    }
  }
  float s = std::min(box.width, box.height);
  Rectangle b = draw::center(box, s, s);
  Vector2 c{b.x + s / 2, b.y + s / 2};
  draw::circle(c, s * 0.5f, secondary);
  draw::circle(c, s * 0.44f, primary);
  draw::ring(c, s * 0.36f, s * 0.38f, theme::withAlpha(secondary, 0.8f));
  draw::star({c.x, c.y - s * 0.2f}, s * 0.09f, s * 0.04f, 0, secondary);
  std::string label = utf8::upper(shortName);
  drawTextBox(label, {b.x + s * 0.14f, c.y - s * 0.06f, s * 0.72f, s * 0.26f}, ts(Face::Display, s * 0.22f, WHITE),
              HAlign::Center, VAlign::Middle, s * 0.1f);
}

}  // namespace rsf
