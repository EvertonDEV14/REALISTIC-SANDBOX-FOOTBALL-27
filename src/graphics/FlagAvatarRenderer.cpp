#include <algorithm>
#include <cmath>

#include "core/Utf8.hpp"
#include "graphics/Canvas.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/TextureCache.hpp"
#include "graphics/Theme.hpp"
#include "render/Minifaces.hpp"

namespace rsf {

namespace {
void drawFlagShape(const FlagShape& s, Rectangle b) {
  auto P = [&](float x, float y) { return Vector2{b.x + x * b.width, b.y + y * b.height}; };
  Color c = theme::fromRgb(s.color);
  using T = FlagShape::Type;
  switch (s.type) {
    case T::Stripes: {
      size_t n = s.colors.size();
      if (n == 0) break;
      float total = 0;
      for (size_t i = 0; i < n; ++i) total += i < s.weights.size() ? s.weights[i] : 1.0f;
      float acc = 0;
      for (size_t i = 0; i < n; ++i) {
        float w = (i < s.weights.size() ? s.weights[i] : 1.0f) / total;
        Rectangle r = s.vertical ? Rectangle{b.x + acc * b.width, b.y, w * b.width + 0.5f, b.height}
                                 : Rectangle{b.x, b.y + acc * b.height, b.width, w * b.height + 0.5f};
        draw::rect(r, theme::fromRgb(s.colors[i]));
        acc += w;
      }
      break;
    }
    case T::Rect: draw::rect({b.x + s.x * b.width, b.y + s.y * b.height, s.w * b.width, s.h * b.height}, c); break;
    case T::Circle: draw::circle(P(s.cx, s.cy), s.r * b.height, c); break;
    case T::HalfCircle: DrawCircleSector(P(s.cx, s.cy), s.r * b.height, 0, 180, 32, c); break;
    case T::Star: draw::star(P(s.cx, s.cy), s.r * b.height, s.r * b.height * 0.42f, 0, c); break;
    case T::Crescent: {
      // Outer disc minus an offset inner disc, drawn as horizontal strips so
      // it works over any background.
      Vector2 center = P(s.cx, s.cy);
      float r = s.r * b.height, r2 = r * 0.82f, cx2 = center.x + s.dx * r;
      int rows = std::clamp(static_cast<int>(r * 2.0f * canvas::scale()), 8, 96);
      float rowH = 2.0f * r / rows;
      for (int i = 0; i < rows; ++i) {
        float y = center.y - r + (i + 0.5f) * rowH;
        float dy = y - center.y;
        float wo = std::sqrt(std::max(0.0f, r * r - dy * dy));
        float x0 = center.x - wo, x1 = center.x + wo;
        float ry = y - rowH * 0.5f;
        if (std::fabs(dy) < r2) {
          float wi = std::sqrt(r2 * r2 - dy * dy);
          float i0 = cx2 - wi, i1 = cx2 + wi;
          if (i0 > x0) draw::rect({x0, ry, std::min(i0, x1) - x0, rowH + 0.4f}, c);
          if (i1 < x1) draw::rect({std::max(i1, x0), ry, x1 - std::max(i1, x0), rowH + 0.4f}, c);
        } else {
          draw::rect({x0, ry, x1 - x0, rowH + 0.4f}, c);
        }
      }
      break;
    }
    case T::Diamond: {
      Vector2 c0 = P(s.cx, s.cy);
      float hw = s.w * b.width * 0.5f, hh = s.h * b.height * 0.5f;
      draw::poly({{c0.x, c0.y - hh}, {c0.x + hw, c0.y}, {c0.x, c0.y + hh}, {c0.x - hw, c0.y}}, c);
      break;
    }
    case T::Cross: {
      Rectangle area = s.hasBox ? Rectangle{b.x + s.bx * b.width, b.y + s.by * b.height, s.bw * b.width, s.bh * b.height} : b;
      float t = s.w * b.height;
      Vector2 c0 = P(s.cx, s.cy);
      draw::rect({area.x, c0.y - t / 2, area.width, t}, c);
      draw::rect({c0.x - t / 2, area.y, t, area.height}, c);
      break;
    }
    case T::Saltire: {
      Rectangle a = s.hasBox ? Rectangle{b.x + s.bx * b.width, b.y + s.by * b.height, s.bw * b.width, s.bh * b.height} : b;
      float t = s.w * b.height;
      canvas::pushClip(a);
      DrawLineEx({a.x, a.y}, {a.x + a.width, a.y + a.height}, t, c);
      DrawLineEx({a.x + a.width, a.y}, {a.x, a.y + a.height}, t, c);
      canvas::popClip();
      break;
    }
    case T::Triangle: {
      if (s.points.size() >= 6)
        draw::poly({P(s.points[0], s.points[1]), P(s.points[2], s.points[3]), P(s.points[4], s.points[5])}, c);
      break;
    }
  }
}
}  // namespace

void drawFlag(const Country* country, Rectangle box) {
  float h = std::min(box.height, box.width / 1.5f);
  Rectangle b = draw::center(box, h * 1.5f, h);
  draw::rect({b.x + 1, b.y + 2, b.width, b.height}, Color{0, 0, 0, 80});
  if (!country || country->flag.empty()) {
    draw::rect(b, theme::panelLighter);
    drawTextBox("?", b, ts(Face::Heading, b.height * 0.7f, theme::textMuted), HAlign::Center);
  } else {
    canvas::pushClip(b);
    for (const auto& s : country->flag) drawFlagShape(s, b);
    canvas::popClip();
  }
  draw::outline(b, 1.0f, Color{255, 255, 255, 40});
}

void drawPlayerAvatar(const Player& p, const Kit* kit, Rectangle box, bool roundedFrame) {
  float rad = roundedFrame ? box.width * 0.12f : 0;
  Rgb shirt = kit ? kit->primary : Rgb{60, 80, 140};
  Rgb trim = kit ? kit->secondary : Rgb{255, 255, 255};
  Color top = theme::lerp(theme::fromRgb(shirt), theme::bgNavy, 0.72f);
  Color bottom = theme::lerp(theme::fromRgb(shirt), theme::bgDeep, 0.88f);
  draw::rounded(box, rad, bottom);
  canvas::pushClip(box);
  draw::gradientV(box, top, bottom);
  bool drewImage = false;
  if (!p.miniface.empty()) {
    if (const Texture2D* t = textures().get(p.miniface, 256)) {
      draw::textureFit(*t, box, WHITE, true);
      drewImage = true;
    }
  }
  if (!drewImage && !p.id.empty()) {
    // miniface generated from the player's look by the match player model
    // (rendered between frames; the silhouette stands in until it is ready)
    render::MinifaceCache& cache = render::minifaces();
    static const Kit kNoKit{};
    const Kit& k = kit ? *kit : kNoKit;
    bool keeper = kit && kit->type == KitType::Goalkeeper;
    Appearance look = p.appearance();
    const render::PersonFacts facts = render::factsOf(p);
    std::string key = render::minifaceKey(p.id, look, k, p.heightCm, facts, keeper, top, bottom);
    Rectangle src{};
    if (cache.find(key, &src)) {
      DrawTexturePro(cache.atlas(), src, box, {0, 0}, 0.0f, WHITE);
      drewImage = true;
    } else if (!cache.queued(key)) {
      render::MinifaceRequest req;
      req.key = std::move(key);
      req.seedKey = p.id;
      req.look = std::move(look);
      req.kit = k;
      req.heightCm = p.heightCm;
      req.facts = facts;
      req.keeper = keeper;
      req.top = top;
      req.bottom = bottom;
      cache.request(std::move(req));
    }
  }
  if (!drewImage) {
    auto P = [&](float x, float y) { return Vector2{box.x + x * box.width, box.y + y * box.height}; };
    float w = box.width;
    Color skin = Color{176, 186, 208, 255};  // neutral stylised silhouette
    Color shade = Color{140, 151, 176, 255};
    // Shoulders wearing the kit
    draw::poly({P(0.08f, 1.02f), P(0.14f, 0.8f), P(0.32f, 0.7f), P(0.68f, 0.7f), P(0.86f, 0.8f), P(0.92f, 1.02f)},
               theme::fromRgb(shirt));
    draw::poly({P(0.38f, 0.7f), P(0.62f, 0.7f), P(0.5f, 0.84f)}, theme::fromRgb(trim));
    draw::poly({P(0.42f, 0.7f), P(0.58f, 0.7f), P(0.5f, 0.78f)}, shade);
    // Neck and head
    draw::rect({box.x + w * 0.42f, box.y + box.height * 0.52f, w * 0.16f, box.height * 0.2f}, shade);
    DrawEllipse(static_cast<int>(P(0.5f, 0.4f).x), static_cast<int>(P(0.5f, 0.4f).y), w * 0.19f, box.height * 0.235f, skin);
    // Hair cap
    DrawCircleSector(P(0.5f, 0.36f), w * 0.195f, 180, 360, 24, Color{70, 78, 98, 255});
    // Number badge
    if (p.number > 0 && box.width >= 48) {
      Rectangle nb{box.x + box.width * 0.04f, box.y + box.height * 0.04f, box.width * 0.3f, box.height * 0.2f};
      draw::rounded(nb, nb.height * 0.3f, Color{0, 0, 0, 110});
      drawTextBox(std::to_string(p.number), nb, ts(Face::Heading, nb.height * 0.85f, WHITE), HAlign::Center);
    }
  }
  // Light rim
  draw::gradientV({box.x, box.y, box.width, box.height * 0.4f}, Color{255, 255, 255, 18}, Color{255, 255, 255, 0});
  canvas::popClip();
  draw::roundedOutline(box, rad, 1.5f, Color{255, 255, 255, 36});
}

}  // namespace rsf
