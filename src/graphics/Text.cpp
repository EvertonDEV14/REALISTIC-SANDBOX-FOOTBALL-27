#include "graphics/Text.hpp"

#include <cmath>

#include "core/Utf8.hpp"
#include "graphics/Canvas.hpp"

namespace rsf {

namespace {
// Vertical nudge so that the visual center of capitals/lowercase sits in the
// middle of the box (Barlow line boxes carry extra space above).
float baselineNudge(Face f) {
  switch (f) {
    case Face::Display:
    case Face::Heading:
    case Face::Title:
    case Face::Label: return 0.04f;
    default: return 0.02f;
  }
}

Vector2 snap(Vector2 v) {
  Vector2 s = canvas::toScreen(v);
  s.x = std::round(s.x);
  s.y = std::round(s.y);
  return canvas::toVirtual(s);
}
}  // namespace

float textWidth(std::string_view s, const TextStyle& st) {
  if (s.empty()) return 0.0f;
  std::string tmp(s);
  return MeasureTextEx(Fonts::get(st.face, st.size), tmp.c_str(), st.size, st.spacing).x;
}

void drawText(std::string_view s, Vector2 pos, const TextStyle& st) {
  if (s.empty() || st.color.a == 0) return;
  std::string tmp(s);
  DrawTextEx(Fonts::get(st.face, st.size), tmp.c_str(), snap(pos), st.size, st.spacing, st.color);
}

std::string ellipsize(std::string_view s, float maxWidth, const TextStyle& st) {
  if (textWidth(s, st) <= maxWidth) return std::string(s);
  const std::string dots = "\xE2\x80\xA6";
  std::u32string u = utf8::decode(s);
  // Binary search on the number of codepoints kept.
  size_t lo = 0, hi = u.size();
  while (lo < hi) {
    size_t mid = (lo + hi + 1) / 2;
    std::string candidate = utf8::encode(std::u32string_view(u).substr(0, mid));
    while (!candidate.empty() && candidate.back() == ' ') candidate.pop_back();
    if (textWidth(candidate + dots, st) <= maxWidth) lo = mid;
    else hi = mid - 1;
  }
  std::string out = utf8::encode(std::u32string_view(u).substr(0, lo));
  while (!out.empty() && out.back() == ' ') out.pop_back();
  return out.empty() ? std::string() : out + dots;
}

void drawTextBox(std::string_view s, Rectangle box, TextStyle st, HAlign h, VAlign v, float minSize) {
  if (s.empty()) return;
  float w = textWidth(s, st);
  if (minSize > 0 && w > box.width && box.width > 0) {
    // Width grows linearly with the size: jump straight to the size that fits.
    for (int tries = 0; tries < 3 && w > box.width && st.size > minSize; ++tries) {
      st.size = std::max(minSize, std::floor(st.size * box.width / w * 0.995f));
      w = textWidth(s, st);
    }
  }
  std::string text = w > box.width ? ellipsize(s, box.width, st) : std::string(s);
  if (text.empty()) return;
  w = textWidth(text, st);
  float x = box.x;
  if (h == HAlign::Center) x = box.x + (box.width - w) * 0.5f;
  else if (h == HAlign::Right) x = box.x + box.width - w;
  float y = box.y;
  float nudge = st.size * baselineNudge(st.face);
  if (v == VAlign::Middle) y = box.y + (box.height - st.size) * 0.5f + nudge;
  else if (v == VAlign::Bottom) y = box.y + box.height - st.size;
  drawText(text, {x, y}, st);
}

std::vector<std::string> wrapText(std::string_view s, float maxWidth, const TextStyle& st) {
  std::vector<std::string> lines;
  size_t start = 0;
  while (start <= s.size()) {
    size_t nl = s.find('\n', start);
    std::string_view para = s.substr(start, nl == std::string_view::npos ? std::string_view::npos : nl - start);
    std::string line;
    size_t i = 0;
    while (i < para.size()) {
      size_t sp = para.find(' ', i);
      std::string word(para.substr(i, sp == std::string_view::npos ? std::string_view::npos : sp - i));
      std::string candidate = line.empty() ? word : line + " " + word;
      if (!line.empty() && textWidth(candidate, st) > maxWidth) {
        lines.push_back(line);
        line = word;
      } else {
        line = candidate;
      }
      // A single word wider than the box is shortened.
      if (textWidth(line, st) > maxWidth) line = ellipsize(line, maxWidth, st);
      if (sp == std::string_view::npos) break;
      i = sp + 1;
    }
    lines.push_back(line);
    if (nl == std::string_view::npos) break;
    start = nl + 1;
  }
  return lines;
}

float wrappedHeight(std::string_view s, float maxWidth, const TextStyle& st, float lineHeight) {
  return static_cast<float>(wrapText(s, maxWidth, st).size()) * st.size * lineHeight;
}

float drawWrapped(std::string_view s, Rectangle box, const TextStyle& st, float lineHeight, HAlign h) {
  auto lines = wrapText(s, box.width, st);
  float lh = st.size * lineHeight;
  int maxLines = std::max(1, static_cast<int>(std::floor((box.height + (lh - st.size)) / lh)));
  float y = box.y;
  int count = 0;
  for (size_t i = 0; i < lines.size() && count < maxLines; ++i, ++count) {
    std::string line = lines[i];
    if (count == maxLines - 1 && i + 1 < lines.size()) line = ellipsize(line + " \xE2\x80\xA6", box.width, st);
    drawTextBox(line, {box.x, y, box.width, st.size}, st, h, VAlign::Top);
    y += lh;
  }
  return count * lh;
}

}  // namespace rsf
