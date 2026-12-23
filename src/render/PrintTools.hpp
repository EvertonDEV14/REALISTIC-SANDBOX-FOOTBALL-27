#pragma once
// Painting what is printed on the things of a final (the pedestal's band,
// the arch and the fronts of the stage): blended pixels, small diamonds and
// lines of text measured by the height of their capitals.
#include <string>

#include "raylib.h"

namespace rsf::render {

class SceneFont;

namespace print {

// From one colour to another (opaque), t = 0..1; a smooth step of 0..1.
Color mixed(Color a, Color b, float t);
float smooth(float t);

// A small diamond of radius `r` (what separates a name from itself).
void diamond(Image& img, float cx, float cy, float r, Color col);
// `src` over `dst` by its own alpha, its left top corner at (x, y).
void lay(Image& dst, const Image& src, float x, float y);

// Lines of text with capitals of a given height in pixels, whatever the
// font's own metrics are.
class Lettering {
 public:
  explicit Lettering(const SceneFont& font);
  bool ok() const;
  // Its width (`tracking`: space between letters as a share of the capitals' height).
  float width(const std::string& text, float cap, float tracking) const;
  // The line on a clear picture with room for the accents above it and the
  // cedillas below: its baseline is kBaseline * cap from the top. To unload.
  static constexpr float kBaseline = 1.42f, kHeight = 1.80f;
  Image line(const std::string& text, float cap, Color ink, float tracking) const;

 private:
  const SceneFont& font_;
  float top_ = 0.2f, high_ = 0.7f;  // of a capital: from the top of the line, its height (share of the size)
};

}  // namespace print

}  // namespace rsf::render
