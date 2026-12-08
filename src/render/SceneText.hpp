#pragma once
#include <string>

#include "raylib.h"

namespace rsf::render {

// Font used to paint text into scene textures (LED boards, banners, kit
// names). Keeps a CPU copy of the glyph atlas so painting needs no GPU
// read-back.
class SceneFont {
 public:
  bool load(const std::string& path, int pixelSize);
  void unload();
  bool ok() const { return font_.glyphCount > 0 && atlas_.data != nullptr; }
  int size() const { return size_; }

  Vector2 measure(const std::string& utf8, float size, float spacing = 0.0f) const;
  void draw(Image& dst, const std::string& utf8, Vector2 pos, float size, Color tint, float spacing = 0.0f) const;
  // Centered in `box`, shrunk to fit its width (never larger than maxSize).
  void drawFit(Image& dst, const std::string& utf8, Rectangle box, float maxSize, Color tint, float spacing = 0.0f) const;

 private:
  Font font_{};
  Image atlas_{};
  int size_ = 0;
};

}  // namespace rsf::render
