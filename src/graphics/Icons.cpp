#include "graphics/Icons.hpp"

#include <algorithm>
#include <cmath>

#include "graphics/Draw.hpp"

namespace rsf {

namespace {
struct Pen {
  Rectangle b;
  Color c;
  float t;
  Vector2 p(float x, float y) const { return {b.x + x * b.width, b.y + y * b.height}; }
  float s(float v) const { return v * b.width; }
  void line(float x1, float y1, float x2, float y2) const {
    DrawLineEx(p(x1, y1), p(x2, y2), t, c);
    DrawCircleV(p(x1, y1), t * 0.5f, c);
    DrawCircleV(p(x2, y2), t * 0.5f, c);
  }
  void rect(float x, float y, float w, float h) const { DrawRectangleRec({b.x + x * b.width, b.y + y * b.height, w * b.width, h * b.height}, c); }
  void frame(float x, float y, float w, float h, float r = 0.08f) const {
    draw::roundedOutline({b.x + x * b.width, b.y + y * b.height, w * b.width, h * b.height}, r * b.width, t, c);
  }
  void box(float x, float y, float w, float h, float r = 0.06f) const {
    draw::rounded({b.x + x * b.width, b.y + y * b.height, w * b.width, h * b.height}, r * b.width, c);
  }
  void dot(float x, float y, float r) const { DrawCircleV(p(x, y), s(r), c); }
  void ring(float x, float y, float r, float start = 0, float end = 360) const {
    draw::ring(p(x, y), s(r) - t * 0.5f, s(r) + t * 0.5f, c, start, end);
  }
  void tri(float x1, float y1, float x2, float y2, float x3, float y3) const {
    draw::poly({p(x1, y1), p(x2, y2), p(x3, y3)}, c);
  }
  void polygon(std::initializer_list<Vector2> pts) const {
    draw::Poly poly;
    for (auto v : pts) poly.push_back(p(v.x, v.y));
    draw::poly(poly, c);
  }
  void outlinePoly(std::initializer_list<Vector2> pts) const {
    draw::Poly poly;
    for (auto v : pts) poly.push_back(p(v.x, v.y));
    draw::polyOutline(poly, t, c);
  }
};
}  // namespace

void drawIcon(Icon icon, Rectangle box, Color color) {
  Pen d{box, color, std::max(1.5f, box.width * 0.085f)};
  switch (icon) {
    case Icon::None: break;
    case Icon::ChevronLeft: d.line(0.62f, 0.2f, 0.34f, 0.5f); d.line(0.34f, 0.5f, 0.62f, 0.8f); break;
    case Icon::ChevronRight: d.line(0.38f, 0.2f, 0.66f, 0.5f); d.line(0.66f, 0.5f, 0.38f, 0.8f); break;
    case Icon::ChevronUp: d.line(0.2f, 0.62f, 0.5f, 0.34f); d.line(0.5f, 0.34f, 0.8f, 0.62f); break;
    case Icon::ChevronDown: d.line(0.2f, 0.38f, 0.5f, 0.66f); d.line(0.5f, 0.66f, 0.8f, 0.38f); break;
    case Icon::ArrowLeft: d.line(0.8f, 0.5f, 0.2f, 0.5f); d.line(0.2f, 0.5f, 0.45f, 0.25f); d.line(0.2f, 0.5f, 0.45f, 0.75f); break;
    case Icon::ArrowRight: d.line(0.2f, 0.5f, 0.8f, 0.5f); d.line(0.8f, 0.5f, 0.55f, 0.25f); d.line(0.8f, 0.5f, 0.55f, 0.75f); break;
    case Icon::Check: d.line(0.18f, 0.52f, 0.42f, 0.76f); d.line(0.42f, 0.76f, 0.84f, 0.26f); break;
    case Icon::Close: d.line(0.24f, 0.24f, 0.76f, 0.76f); d.line(0.76f, 0.24f, 0.24f, 0.76f); break;
    case Icon::Plus: d.line(0.5f, 0.2f, 0.5f, 0.8f); d.line(0.2f, 0.5f, 0.8f, 0.5f); break;
    case Icon::Minus: d.line(0.2f, 0.5f, 0.8f, 0.5f); break;
    case Icon::Play: d.tri(0.3f, 0.18f, 0.3f, 0.82f, 0.84f, 0.5f); break;
    case Icon::Pause: d.box(0.24f, 0.18f, 0.18f, 0.64f, 0.03f); d.box(0.58f, 0.18f, 0.18f, 0.64f, 0.03f); break;
    case Icon::Stop: d.box(0.24f, 0.24f, 0.52f, 0.52f, 0.05f); break;
    case Icon::Gear: {
      d.ring(0.5f, 0.5f, 0.24f);
      for (int i = 0; i < 8; ++i) {
        float a = i * 45.0f;
        Vector2 c = d.p(0.5f, 0.5f);
        float r = d.s(0.33f);
        Vector2 at{c.x + std::cos(a * DEG2RAD) * r, c.y + std::sin(a * DEG2RAD) * r};
        DrawRectanglePro({at.x, at.y, d.s(0.15f), d.s(0.15f)}, {d.s(0.075f), d.s(0.075f)}, a, color);
      }
      break;
    }
    case Icon::Home:
      d.outlinePoly({{0.5f, 0.16f}, {0.86f, 0.48f}, {0.76f, 0.48f}, {0.76f, 0.84f}, {0.24f, 0.84f}, {0.24f, 0.48f}, {0.14f, 0.48f}});
      d.box(0.42f, 0.6f, 0.16f, 0.24f, 0.02f);
      break;
    case Icon::Trophy:
      d.polygon({{0.26f, 0.16f}, {0.74f, 0.16f}, {0.7f, 0.42f}, {0.5f, 0.56f}, {0.3f, 0.42f}});
      d.ring(0.26f, 0.3f, 0.1f, 90, 270);
      d.ring(0.74f, 0.3f, 0.1f, -90, 90);
      d.rect(0.46f, 0.54f, 0.08f, 0.16f);
      d.box(0.3f, 0.7f, 0.4f, 0.12f, 0.03f);
      break;
    case Icon::Calendar:
      d.frame(0.16f, 0.22f, 0.68f, 0.62f);
      d.rect(0.16f, 0.22f, 0.68f, 0.14f);
      d.line(0.34f, 0.14f, 0.34f, 0.28f);
      d.line(0.66f, 0.14f, 0.66f, 0.28f);
      for (int r = 0; r < 2; ++r)
        for (int k = 0; k < 3; ++k) d.box(0.27f + k * 0.17f, 0.46f + r * 0.16f, 0.1f, 0.09f, 0.01f);
      break;
    case Icon::Users:
      d.dot(0.36f, 0.34f, 0.12f);
      d.dot(0.66f, 0.38f, 0.1f);
      d.polygon({{0.14f, 0.82f}, {0.18f, 0.62f}, {0.36f, 0.52f}, {0.54f, 0.62f}, {0.58f, 0.82f}});
      d.polygon({{0.56f, 0.8f}, {0.58f, 0.62f}, {0.66f, 0.54f}, {0.8f, 0.6f}, {0.86f, 0.8f}});
      break;
    case Icon::User:
      d.dot(0.5f, 0.32f, 0.15f);
      d.polygon({{0.2f, 0.84f}, {0.26f, 0.6f}, {0.5f, 0.5f}, {0.74f, 0.6f}, {0.8f, 0.84f}});
      break;
    case Icon::Shirt:
      d.polygon({{0.36f, 0.16f}, {0.64f, 0.16f}, {0.7f, 0.84f}, {0.3f, 0.84f}});
      d.polygon({{0.36f, 0.16f}, {0.12f, 0.3f}, {0.2f, 0.46f}, {0.34f, 0.4f}});
      d.polygon({{0.64f, 0.16f}, {0.88f, 0.3f}, {0.8f, 0.46f}, {0.66f, 0.4f}});
      break;
    case Icon::Ball: {
      // Classic football seen from a pentagon: centre patch, seams and five
      // rim patches clipped by the outline.
      const Vector2 c = d.p(0.5f, 0.5f);
      const float radius = d.s(0.36f);
      auto pentagon = [](Vector2 at, float r, float rotationDeg) {
        draw::Poly p;
        for (int i = 0; i < 5; ++i) {
          float a = (rotationDeg + i * 72.0f) * DEG2RAD;
          p.push_back({at.x + std::cos(a) * r, at.y + std::sin(a) * r});
        }
        return p;
      };
      const draw::Poly clip = draw::circlePoly(c, radius - d.t * 0.5f, 40);
      draw::poly(pentagon(c, d.s(0.12f), -90.0f), color);
      for (int i = 0; i < 5; ++i) {
        float deg = -90.0f + i * 72.0f;
        Vector2 dir{std::cos(deg * DEG2RAD), std::sin(deg * DEG2RAD)};
        Vector2 from{c.x + dir.x * d.s(0.12f), c.y + dir.y * d.s(0.12f)};
        Vector2 to{c.x + dir.x * d.s(0.235f), c.y + dir.y * d.s(0.235f)};
        DrawLineEx(from, to, d.t * 0.8f, color);
        Vector2 patchAt{c.x + dir.x * radius, c.y + dir.y * radius};
        draw::polyClipped(pentagon(patchAt, d.s(0.13f), deg + 180.0f), clip, color);
      }
      draw::ring(c, radius - d.t * 0.5f, radius + d.t * 0.5f, color);
      break;
    }
    case Icon::Folder:
      d.polygon({{0.12f, 0.26f}, {0.4f, 0.26f}, {0.48f, 0.34f}, {0.88f, 0.34f}, {0.88f, 0.8f}, {0.12f, 0.8f}});
      break;
    case Icon::Image:
      d.frame(0.12f, 0.2f, 0.76f, 0.6f, 0.05f);
      d.tri(0.2f, 0.72f, 0.42f, 0.42f, 0.62f, 0.72f);
      d.tri(0.48f, 0.72f, 0.64f, 0.52f, 0.8f, 0.72f);
      d.dot(0.66f, 0.36f, 0.06f);
      break;
    case Icon::Music:
      d.dot(0.32f, 0.72f, 0.12f);
      d.dot(0.72f, 0.64f, 0.12f);
      d.line(0.42f, 0.72f, 0.42f, 0.22f);
      d.line(0.82f, 0.64f, 0.82f, 0.14f);
      d.polygon({{0.42f, 0.2f}, {0.82f, 0.12f}, {0.82f, 0.24f}, {0.42f, 0.32f}});
      break;
    case Icon::Trash:
      d.line(0.18f, 0.26f, 0.82f, 0.26f);
      d.line(0.4f, 0.16f, 0.6f, 0.16f);
      d.outlinePoly({{0.26f, 0.32f}, {0.74f, 0.32f}, {0.7f, 0.84f}, {0.3f, 0.84f}});
      d.line(0.43f, 0.42f, 0.43f, 0.74f);
      d.line(0.57f, 0.42f, 0.57f, 0.74f);
      break;
    case Icon::Edit:
      d.polygon({{0.22f, 0.66f}, {0.64f, 0.24f}, {0.76f, 0.36f}, {0.34f, 0.78f}});
      d.polygon({{0.68f, 0.2f}, {0.74f, 0.14f}, {0.86f, 0.26f}, {0.8f, 0.32f}});
      d.tri(0.22f, 0.7f, 0.3f, 0.78f, 0.16f, 0.84f);
      break;
    case Icon::Save:
      d.frame(0.16f, 0.16f, 0.68f, 0.68f, 0.06f);
      d.box(0.3f, 0.16f, 0.36f, 0.22f, 0.02f);
      d.box(0.28f, 0.54f, 0.44f, 0.24f, 0.02f);
      break;
    case Icon::Lock:
      d.ring(0.5f, 0.38f, 0.17f, 180, 360);
      d.line(0.33f, 0.38f, 0.33f, 0.46f);
      d.line(0.67f, 0.38f, 0.67f, 0.46f);
      d.box(0.22f, 0.46f, 0.56f, 0.4f, 0.06f);
      break;
    case Icon::Warning:
      d.outlinePoly({{0.5f, 0.14f}, {0.88f, 0.82f}, {0.12f, 0.82f}});
      d.line(0.5f, 0.38f, 0.5f, 0.58f);
      d.dot(0.5f, 0.7f, 0.04f);
      break;
    case Icon::Info:
      d.ring(0.5f, 0.5f, 0.36f);
      d.line(0.5f, 0.46f, 0.5f, 0.7f);
      d.dot(0.5f, 0.32f, 0.045f);
      break;
    case Icon::Star: draw::star(d.p(0.5f, 0.53f), d.s(0.4f), d.s(0.17f), 0, color); break;
    case Icon::Mail:
      d.frame(0.12f, 0.24f, 0.76f, 0.52f, 0.05f);
      d.line(0.14f, 0.28f, 0.5f, 0.54f);
      d.line(0.5f, 0.54f, 0.86f, 0.28f);
      break;
    case Icon::Money:
      d.frame(0.1f, 0.28f, 0.8f, 0.44f, 0.05f);
      d.ring(0.5f, 0.5f, 0.12f);
      d.dot(0.22f, 0.5f, 0.035f);
      d.dot(0.78f, 0.5f, 0.035f);
      break;
    case Icon::Chart:
      d.box(0.18f, 0.52f, 0.14f, 0.3f, 0.02f);
      d.box(0.43f, 0.34f, 0.14f, 0.48f, 0.02f);
      d.box(0.68f, 0.18f, 0.14f, 0.64f, 0.02f);
      break;
    case Icon::Stadium:
      DrawEllipseLines(static_cast<int>(d.p(0.5f, 0.5f).x), static_cast<int>(d.p(0.5f, 0.5f).y), d.s(0.4f), d.s(0.28f), color);
      draw::ring(d.p(0.5f, 0.5f), d.s(0.26f), d.s(0.26f) + d.t, color);
      d.box(0.32f, 0.4f, 0.36f, 0.2f, 0.02f);
      break;
    case Icon::Clock:
      d.ring(0.5f, 0.5f, 0.36f);
      d.line(0.5f, 0.5f, 0.5f, 0.28f);
      d.line(0.5f, 0.5f, 0.66f, 0.6f);
      break;
    case Icon::Power:
      d.ring(0.5f, 0.54f, 0.3f, -50, 230);
      d.line(0.5f, 0.14f, 0.5f, 0.5f);
      break;
    case Icon::Search:
      d.ring(0.44f, 0.42f, 0.24f);
      d.line(0.62f, 0.6f, 0.82f, 0.8f);
      break;
    case Icon::Refresh:
      d.ring(0.5f, 0.5f, 0.3f, 30, 320);
      d.tri(0.72f, 0.18f, 0.84f, 0.42f, 0.6f, 0.4f);
      break;
    case Icon::Swap:
      d.line(0.2f, 0.36f, 0.8f, 0.36f);
      d.line(0.8f, 0.36f, 0.64f, 0.22f);
      d.line(0.8f, 0.64f, 0.2f, 0.64f);
      d.line(0.2f, 0.64f, 0.36f, 0.78f);
      break;
    case Icon::Volume:
      d.polygon({{0.14f, 0.4f}, {0.3f, 0.4f}, {0.5f, 0.22f}, {0.5f, 0.78f}, {0.3f, 0.6f}, {0.14f, 0.6f}});
      d.ring(0.52f, 0.5f, 0.16f, -45, 45);
      d.ring(0.52f, 0.5f, 0.3f, -45, 45);
      break;
    case Icon::Keyboard:
      d.frame(0.08f, 0.28f, 0.84f, 0.44f, 0.05f);
      for (int r = 0; r < 2; ++r)
        for (int k = 0; k < 5; ++k) d.box(0.17f + k * 0.14f, 0.36f + r * 0.12f, 0.08f, 0.07f, 0.01f);
      d.box(0.3f, 0.6f, 0.4f, 0.06f, 0.01f);
      break;
    case Icon::Gamepad:
      d.polygon({{0.2f, 0.34f}, {0.8f, 0.34f}, {0.9f, 0.7f}, {0.74f, 0.74f}, {0.62f, 0.6f}, {0.38f, 0.6f}, {0.26f, 0.74f}, {0.1f, 0.7f}});
      break;
    case Icon::Upload:
      d.line(0.5f, 0.62f, 0.5f, 0.16f);
      d.line(0.5f, 0.16f, 0.32f, 0.34f);
      d.line(0.5f, 0.16f, 0.68f, 0.34f);
      d.line(0.16f, 0.62f, 0.16f, 0.84f);
      d.line(0.16f, 0.84f, 0.84f, 0.84f);
      d.line(0.84f, 0.84f, 0.84f, 0.62f);
      break;
    case Icon::Shield:
      d.outlinePoly({{0.18f, 0.18f}, {0.82f, 0.18f}, {0.8f, 0.56f}, {0.5f, 0.86f}, {0.2f, 0.56f}});
      break;
    case Icon::Briefcase:
      d.box(0.12f, 0.32f, 0.76f, 0.5f, 0.05f);
      d.frame(0.36f, 0.18f, 0.28f, 0.18f, 0.03f);
      break;
    case Icon::Palette:
      d.ring(0.5f, 0.5f, 0.34f, 20, 340);
      d.dot(0.36f, 0.36f, 0.06f);
      d.dot(0.56f, 0.3f, 0.06f);
      d.dot(0.32f, 0.58f, 0.06f);
      d.dot(0.62f, 0.62f, 0.08f);
      break;
    case Icon::Formation:
      d.frame(0.14f, 0.12f, 0.72f, 0.76f, 0.04f);
      d.dot(0.5f, 0.78f, 0.05f);
      d.dot(0.3f, 0.6f, 0.05f);
      d.dot(0.7f, 0.6f, 0.05f);
      d.dot(0.5f, 0.44f, 0.05f);
      d.dot(0.32f, 0.26f, 0.05f);
      d.dot(0.68f, 0.26f, 0.05f);
      break;
    case Icon::Flag:
      d.line(0.24f, 0.14f, 0.24f, 0.88f);
      d.polygon({{0.26f, 0.16f}, {0.8f, 0.24f}, {0.8f, 0.52f}, {0.26f, 0.46f}});
      break;
    case Icon::Bolt:
      d.polygon({{0.56f, 0.1f}, {0.22f, 0.56f}, {0.48f, 0.56f}, {0.44f, 0.9f}});
      d.polygon({{0.44f, 0.9f}, {0.78f, 0.44f}, {0.52f, 0.44f}, {0.56f, 0.1f}});
      break;
    case Icon::List:
      for (int i = 0; i < 3; ++i) {
        d.dot(0.2f, 0.28f + i * 0.22f, 0.05f);
        d.line(0.34f, 0.28f + i * 0.22f, 0.84f, 0.28f + i * 0.22f);
      }
      break;
    case Icon::Grid:
      for (int r = 0; r < 2; ++r)
        for (int k = 0; k < 2; ++k) d.box(0.16f + k * 0.38f, 0.16f + r * 0.38f, 0.3f, 0.3f, 0.04f);
      break;
  }
}

}  // namespace rsf
