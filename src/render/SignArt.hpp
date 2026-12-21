#pragma once
#include <string>

#include "core/Color.hpp"
#include "raylib.h"
#include "render/SceneText.hpp"

namespace rsf::render {

// Signs painted into scene textures: the slots of the LED boards and the
// supporters' banners. A sign has a background colour, an optional picture
// and an optional text; pictures are never distorted, whatever their size or
// proportion.

// Where a w×h picture goes in `box` without distortion. Contain shows all of
// it, centred, with bands left in the background; Cover fills the box and
// crops the overflowing part of the picture (centred). `texelAspect` is the
// world width of one texel of the target divided by its world height (the
// texture of a board slot is 8:1 while the board itself is 8.8:1): fitting
// is done in world proportions, so the picture also looks right in 3D.
// src is in picture pixels, dst in target texels.
struct FitRects {
  Rectangle src, dst;
};
FitRects fitPicture(int w, int h, Rectangle box, bool cover, float texelAspect = 1.0f);

// Picture file (absolute UTF-8 path; PNG or JPG as the media library keeps
// them, other readable formats too) decoded on the CPU as RGBA, shrunk so its
// longest side is at most maxSide. data == nullptr when missing or unreadable.
Image loadPicture(const std::string& path, int maxSide = 2048);

struct Sign {
  std::string text;
  Rgb background{18, 22, 30};
  Rgb color{240, 240, 240};
  bool cover = false;  // the picture fills the sign (else the whole picture with bands)
};

// Paints `sign` into dst at `box`: the background, the picture fitted without
// distortion (when picture.data) and the text (up to textSize px high),
// beside the picture when both exist (the picture then sits at the left as a
// logo, never cropped). Returns the rectangle the picture took (zero size
// when there is none).
Rectangle paintSign(Image& dst, Rectangle box, const Sign& sign, const Image& picture, const SceneFont& font, float textSize,
                    float texelAspect = 1.0f);

}  // namespace rsf::render
