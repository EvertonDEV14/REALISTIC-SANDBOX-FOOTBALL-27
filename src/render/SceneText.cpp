#include "render/SceneText.hpp"

#include <algorithm>
#include <vector>

#include "core/Paths.hpp"

namespace rsf::render {

bool SceneFont::load(const std::string& path, int pixelSize) {
  unload();
  std::vector<unsigned char> bytes;
  if (!readFileBytes(pathFromUtf8(path), bytes) || bytes.empty()) return false;
  std::vector<int> cps;
  for (int c = 32; c < 127; ++c) cps.push_back(c);
  for (int c = 0xA0; c <= 0xFF; ++c) cps.push_back(c);
  font_ = LoadFontFromMemory(".ttf", bytes.data(), static_cast<int>(bytes.size()), pixelSize, cps.data(), static_cast<int>(cps.size()));
  if (font_.glyphCount <= 0 || font_.texture.id == 0) {
    unload();
    return false;
  }
  atlas_ = LoadImageFromTexture(font_.texture);
  if (!atlas_.data) {
    unload();
    return false;
  }
  ImageFormat(&atlas_, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
  size_ = pixelSize;
  return true;
}

void SceneFont::unload() {
  if (font_.glyphCount > 0 || font_.texture.id) UnloadFont(font_);
  font_ = Font{};
  if (atlas_.data) UnloadImage(atlas_);
  atlas_ = Image{};
  size_ = 0;
}

Vector2 SceneFont::measure(const std::string& utf8, float size, float spacing) const {
  if (!ok()) return {0, 0};
  return MeasureTextEx(font_, utf8.c_str(), size, spacing);
}

void SceneFont::draw(Image& dst, const std::string& utf8, Vector2 pos, float size, Color tint, float spacing) const {
  if (!ok()) return;
  float scale = size / static_cast<float>(font_.baseSize);
  float x = pos.x;
  const char* s = utf8.c_str();
  int i = 0, n = static_cast<int>(utf8.size());
  while (i < n) {
    int bytes = 0;
    int cp = GetCodepointNext(s + i, &bytes);
    if (bytes <= 0) bytes = 1;
    i += bytes;
    int g = GetGlyphIndex(font_, cp);
    const GlyphInfo& gi = font_.glyphs[g];
    Rectangle src = font_.recs[g];
    if (cp != ' ' && src.width > 0 && src.height > 0) {
      Rectangle d{x + gi.offsetX * scale, pos.y + gi.offsetY * scale, src.width * scale, src.height * scale};
      ImageDraw(&dst, atlas_, src, d, tint);
    }
    float adv = gi.advanceX ? static_cast<float>(gi.advanceX) : src.width;
    x += adv * scale + spacing;
  }
}

void SceneFont::drawFit(Image& dst, const std::string& utf8, Rectangle box, float maxSize, Color tint, float spacing) const {
  if (!ok() || utf8.empty()) return;
  float size = maxSize;
  Vector2 m = measure(utf8, size, spacing);
  if (m.x > box.width && m.x > 0) {
    size *= box.width / m.x;
    m = measure(utf8, size, spacing);
  }
  Vector2 p{box.x + (box.width - m.x) * 0.5f, box.y + (box.height - m.y) * 0.5f};
  draw(dst, utf8, p, size, tint, spacing);
}

}  // namespace rsf::render
