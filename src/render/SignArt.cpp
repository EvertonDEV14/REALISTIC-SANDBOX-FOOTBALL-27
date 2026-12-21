#include "render/SignArt.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "core/ImageType.hpp"
#include "core/Paths.hpp"
#include "core/Strings.hpp"

namespace rsf::render {

namespace {
Color col(Rgb c) { return Color{c.r, c.g, c.b, 255}; }

// Whole texels (ImageDraw truncates), keeping the size at least 1.
Rectangle snapped(Rectangle r) {
  float x = std::round(r.x), y = std::round(r.y);
  float w = std::max(1.0f, std::round(r.x + r.width) - x), h = std::max(1.0f, std::round(r.y + r.height) - y);
  return {x, y, w, h};
}
}  // namespace

FitRects fitPicture(int w, int h, Rectangle box, bool cover, float texelAspect) {
  FitRects r{{0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h)}, box};
  if (w <= 0 || h <= 0 || box.width <= 0.0f || box.height <= 0.0f) return r;
  float ta = texelAspect > 0.0f ? texelAspect : 1.0f;
  // box in world proportions: one texel is `ta` units wide and 1 unit high
  float bw = box.width * ta, bh = box.height;
  float sx = bw / static_cast<float>(w), sy = bh / static_cast<float>(h);
  if (!cover) {
    float s = std::min(sx, sy);
    float dw = static_cast<float>(w) * s / ta, dh = static_cast<float>(h) * s;
    r.dst = {box.x + (box.width - dw) * 0.5f, box.y + (box.height - dh) * 0.5f, dw, dh};
  } else {
    float s = std::max(sx, sy);
    float cw = bw / s, ch = bh / s;  // part of the picture that covers the box
    r.src = {(static_cast<float>(w) - cw) * 0.5f, (static_cast<float>(h) - ch) * 0.5f, cw, ch};
  }
  return r;
}

Image loadPicture(const std::string& path, int maxSide) {
  Image img{};
  if (path.empty()) return img;
  std::vector<unsigned char> bytes;
  if (!readFileBytes(pathFromUtf8(path), bytes) || bytes.empty()) return img;
  std::string ext = str::lowerAscii(pathToUtf8(pathFromUtf8(path).extension()));
  const char* type = imageFileType(bytes.data(), bytes.size(), ext);
  if (!type) return img;
  img = LoadImageFromMemory(type, bytes.data(), static_cast<int>(bytes.size()));
  if (!img.data || img.width <= 0 || img.height <= 0) {
    if (img.data) UnloadImage(img);
    return Image{};
  }
  ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
  if (img.width > maxSide || img.height > maxSide) {
    float s = static_cast<float>(maxSide) / static_cast<float>(std::max(img.width, img.height));
    ImageResize(&img, std::max(1, static_cast<int>(std::lround(img.width * s))), std::max(1, static_cast<int>(std::lround(img.height * s))));
  }
  return img;
}

Rectangle paintSign(Image& dst, Rectangle box, const Sign& s, const Image& picture, const SceneFont& font, float textSize,
                    float texelAspect) {
  ImageDrawRectangleRec(&dst, box, col(s.background));
  bool hasPicture = picture.data != nullptr && picture.width > 0 && picture.height > 0;
  bool hasText = !str::trim(s.text).empty() && font.ok();
  Rectangle pictureBox = box;
  Rectangle textBox{box.x + 16.0f, box.y + 4.0f, box.width - 32.0f, box.height - 8.0f};
  if (hasPicture && hasText) {
    // the picture as a logo at the left (at most 40% of the sign), the text in the rest
    float pad = std::round(box.height * 0.08f);
    float ta = texelAspect > 0.0f ? texelAspect : 1.0f;
    float aspect = static_cast<float>(picture.width) / static_cast<float>(picture.height);
    float logoW = std::min(box.width * 0.4f, (box.height - 2.0f * pad) * aspect / ta);
    pictureBox = {box.x + pad, box.y + pad, logoW, box.height - 2.0f * pad};
    float tx = pictureBox.x + logoW + pad * 1.5f;
    textBox = {tx, box.y + 4.0f, box.x + box.width - 12.0f - tx, box.height - 8.0f};
  }
  Rectangle used{box.x, box.y, 0.0f, 0.0f};
  if (hasPicture) {
    FitRects f = fitPicture(picture.width, picture.height, pictureBox, s.cover && !hasText, texelAspect);
    used = snapped(f.dst);
    ImageDraw(&dst, picture, f.src, used, WHITE);
  }
  if (hasText && textBox.width > 8.0f) font.drawFit(dst, s.text, textBox, textSize, col(s.color), 1.0f);
  return used;
}

}  // namespace rsf::render
