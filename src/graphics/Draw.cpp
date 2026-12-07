#include "graphics/Draw.hpp"

#include <algorithm>
#include <cmath>

#include "graphics/Canvas.hpp"

namespace rsf::draw {

namespace {
float roundness(Rectangle r, float radius) {
  float m = std::min(r.width, r.height);
  if (m <= 0) return 0;
  return std::clamp(2.0f * radius / m, 0.0f, 1.0f);
}
int segmentsFor(float radius) { return std::clamp(static_cast<int>(radius * canvas::scale() * 0.6f), 4, 24); }
}  // namespace

void rect(Rectangle r, Color c) { DrawRectangleRec(r, c); }

// raylib 5.5 maps the 3rd/4th colors of DrawRectangleGradientEx to the
// bottom-right/top-right vertices.
void gradientV(Rectangle r, Color top, Color bottom) { DrawRectangleGradientEx(r, top, bottom, bottom, top); }
void gradientH(Rectangle r, Color left, Color right) { DrawRectangleGradientEx(r, left, left, right, right); }

void rounded(Rectangle r, float radius, Color c) {
  if (radius <= 0.5f) DrawRectangleRec(r, c);
  else DrawRectangleRounded(r, roundness(r, radius), segmentsFor(radius), c);
}

void roundedOutline(Rectangle r, float radius, float thick, Color c) {
  if (radius <= 0.5f) DrawRectangleLinesEx(r, thick, c);
  else DrawRectangleRoundedLinesEx(r, roundness(r, radius), segmentsFor(radius), thick, c);
}

void outline(Rectangle r, float thick, Color c) { DrawRectangleLinesEx(r, thick, c); }

void shadow(Rectangle r, float radius, float spread, Color c) {
  const int layers = 6;
  for (int i = layers; i >= 1; --i) {
    float t = static_cast<float>(i) / layers;
    Rectangle s{r.x - spread * t, r.y - spread * t + spread * 0.35f, r.width + 2 * spread * t, r.height + 2 * spread * t};
    Color col = c;
    col.a = static_cast<unsigned char>(c.a * (1.0f - t) * 0.35f);
    rounded(s, radius + spread * t, col);
  }
}

void glowLine(Vector2 a, Vector2 b, float thick, Color c, float glow) {
  for (int i = 3; i >= 1; --i) {
    Color halo = c;
    halo.a = static_cast<unsigned char>(c.a * 0.10f * glow);
    DrawLineEx(a, b, thick * (1.0f + i * 2.2f), halo);
  }
  DrawLineEx(a, b, thick, c);
}

Poly slantedPoly(Rectangle r, float skew) {
  return {{r.x + skew, r.y}, {r.x + r.width, r.y}, {r.x + r.width - skew, r.y + r.height}, {r.x, r.y + r.height}};
}

void slanted(Rectangle r, float skew, Color c) { poly(slantedPoly(r, skew), c); }

void slantedOutline(Rectangle r, float skew, float thick, Color c) { polyOutline(slantedPoly(r, skew), thick, c); }

void poly(const Poly& p, Color c) {
  if (p.size() < 3) return;
  // Triangle fan around the centroid (valid for convex polygons).
  Vector2 ctr{0, 0};
  for (const auto& v : p) {
    ctr.x += v.x;
    ctr.y += v.y;
  }
  ctr.x /= static_cast<float>(p.size());
  ctr.y /= static_cast<float>(p.size());
  for (size_t i = 0; i < p.size(); ++i) {
    const Vector2& a = p[i];
    const Vector2& b = p[(i + 1) % p.size()];
    DrawTriangle(ctr, a, b, c);
  }
}

void polyOutline(const Poly& p, float thick, Color c) {
  if (p.size() < 2) return;
  for (size_t i = 0; i < p.size(); ++i) {
    const Vector2& a = p[i];
    const Vector2& b = p[(i + 1) % p.size()];
    DrawLineEx(a, b, thick, c);
    DrawCircleV(a, thick * 0.5f, c);  // round joins
  }
}

Poly clipConvex(const Poly& subject, const Poly& clip) {
  if (subject.empty() || clip.size() < 3) return {};
  // Orientation of the clip polygon.
  float area = 0;
  for (size_t i = 0; i < clip.size(); ++i) {
    const auto& a = clip[i];
    const auto& b = clip[(i + 1) % clip.size()];
    area += a.x * b.y - b.x * a.y;
  }
  float sign = area >= 0 ? 1.0f : -1.0f;
  Poly out = subject;
  for (size_t i = 0; i < clip.size() && !out.empty(); ++i) {
    Vector2 a = clip[i], b = clip[(i + 1) % clip.size()];
    auto side = [&](Vector2 p) { return sign * ((b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x)); };
    Poly in = std::move(out);
    out.clear();
    for (size_t j = 0; j < in.size(); ++j) {
      Vector2 p = in[j], q = in[(j + 1) % in.size()];
      float sp = side(p), sq = side(q);
      if (sp >= 0) out.push_back(p);
      if ((sp >= 0) != (sq >= 0)) {
        float t = sp / (sp - sq);
        out.push_back({p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t});
      }
    }
  }
  return out;
}

void polyClipped(const Poly& p, const Poly& clip, Color c) { poly(clipConvex(p, clip), c); }

Poly rectPoly(Rectangle r) { return {{r.x, r.y}, {r.x + r.width, r.y}, {r.x + r.width, r.y + r.height}, {r.x, r.y + r.height}}; }

Poly circlePoly(Vector2 c, float radius, int segments) {
  Poly p;
  p.reserve(static_cast<size_t>(segments));
  for (int i = 0; i < segments; ++i) {
    float a = static_cast<float>(i) / segments * 2.0f * PI;
    p.push_back({c.x + std::cos(a) * radius, c.y + std::sin(a) * radius});
  }
  return p;
}

Poly transform(const Poly& unit, Rectangle box) {
  Poly p;
  p.reserve(unit.size());
  for (const auto& v : unit) p.push_back({box.x + v.x * box.width, box.y + v.y * box.height});
  return p;
}

Poly inset(const Poly& convex, float amount) {
  if (convex.empty()) return {};
  Vector2 c{0, 0};
  for (const auto& v : convex) {
    c.x += v.x;
    c.y += v.y;
  }
  c.x /= static_cast<float>(convex.size());
  c.y /= static_cast<float>(convex.size());
  Poly out;
  for (const auto& v : convex) {
    float dx = v.x - c.x, dy = v.y - c.y;
    float len = std::sqrt(dx * dx + dy * dy);
    float k = len > 0 ? std::max(0.0f, (len - amount) / len) : 0;
    out.push_back({c.x + dx * k, c.y + dy * k});
  }
  return out;
}

void star(Vector2 c, float outer, float inner, float rot, Color col) {
  Poly pts;
  for (int i = 0; i < 10; ++i) {
    float r = (i % 2 == 0) ? outer : inner;
    float a = (rot - 90.0f + i * 36.0f) * DEG2RAD;
    pts.push_back({c.x + std::cos(a) * r, c.y + std::sin(a) * r});
  }
  for (int i = 0; i < 10; ++i) DrawTriangle(c, pts[static_cast<size_t>(i)], pts[static_cast<size_t>((i + 1) % 10)], col);
}

void circle(Vector2 c, float r, Color col) { DrawCircleV(c, r, col); }

void ring(Vector2 c, float inner, float outer, Color col, float startDeg, float endDeg) {
  DrawRing(c, inner, outer, startDeg, endDeg, std::clamp(static_cast<int>(outer * canvas::scale()), 24, 96), col);
}

void textureFit(const Texture2D& t, Rectangle box, Color tint, bool cover) {
  if (t.id == 0 || t.width <= 0 || t.height <= 0) return;
  float sx = box.width / t.width, sy = box.height / t.height;
  float s = cover ? std::max(sx, sy) : std::min(sx, sy);
  float w = t.width * s, h = t.height * s;
  Rectangle dst{box.x + (box.width - w) * 0.5f, box.y + (box.height - h) * 0.5f, w, h};
  Rectangle src{0, 0, static_cast<float>(t.width), static_cast<float>(t.height)};
  if (cover) {
    // Crop the source instead of drawing outside the box.
    float cw = box.width / s, ch = box.height / s;
    src = {(t.width - cw) * 0.5f, (t.height - ch) * 0.5f, cw, ch};
    dst = box;
  }
  DrawTexturePro(t, src, dst, {0, 0}, 0, tint);
}

bool inside(Vector2 p, Rectangle r) { return p.x >= r.x && p.y >= r.y && p.x < r.x + r.width && p.y < r.y + r.height; }
Rectangle shrink(Rectangle r, float by) { return {r.x + by, r.y + by, r.width - 2 * by, r.height - 2 * by}; }
Rectangle shrink(Rectangle r, float dx, float dy) { return {r.x + dx, r.y + dy, r.width - 2 * dx, r.height - 2 * dy}; }
Rectangle center(Rectangle o, float w, float h) { return {o.x + (o.width - w) * 0.5f, o.y + (o.height - h) * 0.5f, w, h}; }

}  // namespace rsf::draw
