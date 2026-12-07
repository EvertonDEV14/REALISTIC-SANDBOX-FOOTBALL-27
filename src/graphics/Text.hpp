#pragma once
#include <string>
#include <string_view>
#include <vector>

#include "graphics/Fonts.hpp"
#include "raylib.h"

namespace rsf {

struct TextStyle {
  Face face = Face::Body;
  float size = 24.0f;
  Color color = WHITE;
  float spacing = 0.0f;
};

enum class HAlign { Left, Center, Right };
enum class VAlign { Top, Middle, Bottom };

inline TextStyle ts(Face f, float size, Color c, float spacing = 0.0f) { return TextStyle{f, size, c, spacing}; }

float textWidth(std::string_view s, const TextStyle& st);
void drawText(std::string_view s, Vector2 pos, const TextStyle& st);
// Single line inside `box`: shrinks the size down to `minSize` (when > 0) and
// then shortens with "…" so text never overflows its box.
void drawTextBox(std::string_view s, Rectangle box, TextStyle st, HAlign h = HAlign::Left, VAlign v = VAlign::Middle,
                 float minSize = 0.0f);
std::string ellipsize(std::string_view s, float maxWidth, const TextStyle& st);
std::vector<std::string> wrapText(std::string_view s, float maxWidth, const TextStyle& st);
// Multi-line text clipped to the box (last visible line gets "…"). Returns used height.
float drawWrapped(std::string_view s, Rectangle box, const TextStyle& st, float lineHeight = 1.3f, HAlign h = HAlign::Left);
float wrappedHeight(std::string_view s, float maxWidth, const TextStyle& st, float lineHeight = 1.3f);

}  // namespace rsf
