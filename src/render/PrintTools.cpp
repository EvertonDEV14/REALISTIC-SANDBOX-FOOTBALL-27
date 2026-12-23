#include "render/PrintTools.hpp"

#include <algorithm>
#include <cmath>

#include "render/SceneText.hpp"

namespace rsf::render::print {

Color mixed(Color a, Color b, float t) {
  t = std::clamp(t, 0.0f, 1.0f);
  auto ch = [&](unsigned char x, unsigned char y) { return static_cast<unsigned char>(std::lround(x + (y - x) * t)); };
  return Color{ch(a.r, b.r), ch(a.g, b.g), ch(a.b, b.b), 255};
}

float smooth(float t) {
  t = std::clamp(t, 0.0f, 1.0f);
  return t * t * (3.0f - 2.0f * t);
}

void diamond(Image& img, float cx, float cy, float r, Color col) {
  auto* px = static_cast<Color*>(img.data);
  const int x0 = std::max(0, static_cast<int>(cx - r - 1)), x1 = std::min(img.width - 1, static_cast<int>(cx + r + 1));
  const int y0 = std::max(0, static_cast<int>(cy - r - 1)), y1 = std::min(img.height - 1, static_cast<int>(cy + r + 1));
  for (int y = y0; y <= y1; ++y)
    for (int x = x0; x <= x1; ++x) {
      const float d = r - (std::fabs(x + 0.5f - cx) + std::fabs(y + 0.5f - cy));
      if (d > 0.0f) px[y * img.width + x] = mixed(px[y * img.width + x], col, std::min(1.0f, d));
    }
}

void lay(Image& dst, const Image& src, float x, float y) {
  auto* d = static_cast<Color*>(dst.data);
  const auto* s = static_cast<const Color*>(src.data);
  const int x0 = static_cast<int>(std::lround(x)), y0 = static_cast<int>(std::lround(y));
  for (int j = 0; j < src.height; ++j) {
    const int yy = y0 + j;
    if (yy < 0 || yy >= dst.height) continue;
    for (int i = 0; i < src.width; ++i) {
      const int xx = x0 + i;
      const Color c = s[j * src.width + i];
      if (!c.a || xx < 0 || xx >= dst.width) continue;
      d[yy * dst.width + xx] = mixed(d[yy * dst.width + xx], c, c.a / 255.0f);
    }
  }
}

Lettering::Lettering(const SceneFont& font) : font_(font) {
  if (!font.ok()) return;
  // measured on an H as it is painted
  const int size = std::max(16, font.size());
  Image h = GenImageColor(size * 2, size * 2, BLANK);
  font.draw(h, "H", {0.5f * static_cast<float>(size), 0.0f}, static_cast<float>(size), WHITE);
  const auto* px = static_cast<const Color*>(h.data);
  int top = h.height, low = 0;
  for (int y = 0; y < h.height; ++y)
    for (int x = 0; x < h.width; ++x)
      if (px[y * h.width + x].a > 127) top = std::min(top, y), low = std::max(low, y + 1);
  if (low > top) {
    top_ = static_cast<float>(top) / static_cast<float>(size);
    high_ = static_cast<float>(low - top) / static_cast<float>(size);
  }
  UnloadImage(h);
}

bool Lettering::ok() const { return font_.ok(); }

float Lettering::width(const std::string& text, float cap, float tracking) const {
  if (text.empty()) return 0.0f;
  // (no space after the last letter)
  return std::max(0.0f, font_.measure(text, cap / high_, tracking * cap).x);
}

Image Lettering::line(const std::string& text, float cap, Color ink, float tracking) const {
  const float size = cap / high_, w = width(text, cap, tracking);
  Image img = GenImageColor(std::max(4, static_cast<int>(std::ceil(w)) + 2), std::max(4, static_cast<int>(std::ceil(kHeight * cap))),
                            Color{ink.r, ink.g, ink.b, 0});
  font_.draw(img, text, {1.0f, (kBaseline - 1.0f) * cap - top_ * size}, size, ink, tracking * cap);
  return img;
}

}  // namespace rsf::render::print
