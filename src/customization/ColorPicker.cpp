#include "customization/ColorPicker.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

#include "app/App.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"

namespace rsf {

void rgbToHsv(Rgb c, float& h, float& s, float& v) {
  float r = c.r / 255.0f, g = c.g / 255.0f, b = c.b / 255.0f;
  float mx = std::max({r, g, b}), mn = std::min({r, g, b}), d = mx - mn;
  v = mx;
  s = mx <= 0.0f ? 0.0f : d / mx;
  if (d <= 1e-6f) {
    h = 0.0f;
    return;
  }
  if (mx == r) h = 60.0f * std::fmod((g - b) / d, 6.0f);
  else if (mx == g) h = 60.0f * ((b - r) / d + 2.0f);
  else h = 60.0f * ((r - g) / d + 4.0f);
  if (h < 0.0f) h += 360.0f;
}

Rgb hsvToRgb(float h, float s, float v) {
  h = std::fmod(std::fmod(h, 360.0f) + 360.0f, 360.0f);
  s = std::clamp(s, 0.0f, 1.0f);
  v = std::clamp(v, 0.0f, 1.0f);
  float c = v * s, x = c * (1.0f - std::fabs(std::fmod(h / 60.0f, 2.0f) - 1.0f)), m = v - c;
  float r = 0, g = 0, b = 0;
  if (h < 60) r = c, g = x;
  else if (h < 120) r = x, g = c;
  else if (h < 180) g = c, b = x;
  else if (h < 240) g = x, b = c;
  else if (h < 300) r = x, b = c;
  else r = c, b = x;
  auto to8 = [&](float f) { return static_cast<uint8_t>(std::clamp(std::lround((f + m) * 255.0f), 0L, 255L)); };
  return Rgb{to8(r), to8(g), to8(b)};
}

bool colorField(WidgetId id, Rectangle r, std::string_view label, Rgb value, bool enabled) {
  Ui& u = ui();
  bool focused = u.focusable(id, r);
  bool hit = enabled && u.interactive() && u.activated(id, r);
  draw::rounded(r, theme::radiusSmall, focused ? theme::panelLighter : theme::panelLight);
  draw::roundedOutline(r, theme::radiusSmall, focused ? 2.0f : 1.0f, focused ? theme::lime : theme::panelBorder);
  float sw = std::min(r.height - 20, 46.0f);
  Rectangle swatch{r.x + r.width - sw - 16, r.y + (r.height - sw) / 2, sw, sw};
  float labelW = r.width - sw - 150;
  drawTextBox(utf8::upper(label), {r.x + 20, r.y, labelW - 20, r.height}, ts(Face::Label, 22, enabled ? theme::textSoft : theme::textDisabled),
              HAlign::Left, VAlign::Middle, 14);
  drawTextBox(value.toHex(), {swatch.x - 130, r.y, 118, r.height}, ts(Face::Heading, 22, enabled ? theme::text : theme::textDisabled),
              HAlign::Right);
  draw::rounded(swatch, 6, theme::fromRgb(value, enabled ? 255 : 110));
  draw::roundedOutline(swatch, 6, 1.5f, Color{255, 255, 255, 90});
  if (hit) u.cue(Cue::Confirm);
  return hit;
}

namespace {

const Rgb kPalette[] = {
    {255, 255, 255}, {235, 235, 235}, {170, 172, 178}, {90, 92, 100},  {30, 30, 34},   {0, 0, 0},
    {200, 16, 46},   {150, 20, 40},   {120, 20, 30},   {255, 90, 60},  {240, 120, 20}, {255, 200, 0},
    {255, 230, 80},  {200, 170, 80},  {0, 120, 60},    {0, 160, 80},   {120, 200, 60}, {0, 150, 140},
    {120, 190, 240}, {0, 110, 200},   {0, 60, 150},    {20, 30, 90},   {110, 50, 160}, {230, 90, 160},
};

class ColorPickerDialog : public Dialog {
 public:
  ColorPickerDialog(std::string title, Rgb initial, std::function<void(Rgb)> onApply, std::vector<Rgb> suggestions)
      : title_(std::move(title)), initial_(initial), onApply_(std::move(onApply)), suggestions_(std::move(suggestions)) {
    rgbToHsv(initial, h_, s_, v_);
    hex_ = initial.toHex();
  }

  bool frame(App&) override {
    Ui& u = ui();
    Rectangle c = drawDialogFrame(1180, 760, title_, Icon::Palette, theme::lime);
    bool changed = false;
    // Saturation / value square
    Rectangle sq{c.x, c.y + 4, 400, 400};
    Rgb pure = hsvToRgb(h_, 1.0f, 1.0f);
    DrawRectangleGradientEx(sq, WHITE, WHITE, theme::fromRgb(pure), theme::fromRgb(pure));
    DrawRectangleGradientEx(sq, Color{0, 0, 0, 0}, BLACK, BLACK, Color{0, 0, 0, 0});
    draw::outline(sq, 1.0f, Color{255, 255, 255, 60});
    WidgetId idSq = wid("cp.sq");
    u.pressedOn(idSq, sq);
    if (u.dragging(idSq) && u.interactive()) {
      Vector2 m = u.in().mouse();
      s_ = std::clamp((m.x - sq.x) / sq.width, 0.0f, 1.0f);
      v_ = 1.0f - std::clamp((m.y - sq.y) / sq.height, 0.0f, 1.0f);
      changed = true;
    }
    Vector2 mk{sq.x + s_ * sq.width, sq.y + (1.0f - v_) * sq.height};
    draw::ring(mk, 9, 12, v_ > 0.5f ? BLACK : WHITE);
    draw::ring(mk, 12, 14, Color{0, 0, 0, 90});
    // Hue bar
    Rectangle hb{sq.x + sq.width + 24, sq.y, 44, sq.height};
    for (int i = 0; i < 6; ++i) {
      Rectangle seg{hb.x, hb.y + hb.height * i / 6.0f, hb.width, hb.height / 6.0f + 1};
      Color top = theme::fromRgb(hsvToRgb(60.0f * i, 1, 1)), bottom = theme::fromRgb(hsvToRgb(60.0f * (i + 1), 1, 1));
      draw::gradientV(seg, top, bottom);
    }
    draw::outline(hb, 1.0f, Color{255, 255, 255, 60});
    WidgetId idHue = wid("cp.hue");
    u.pressedOn(idHue, hb);
    if (u.dragging(idHue) && u.interactive()) {
      h_ = std::clamp((u.in().mouse().y - hb.y) / hb.height, 0.0f, 0.9999f) * 360.0f;
      changed = true;
    }
    float hy = hb.y + h_ / 360.0f * hb.height;
    draw::rect({hb.x - 5, hy - 3, hb.width + 10, 6}, WHITE);
    draw::outline({hb.x - 5, hy - 3, hb.width + 10, 6}, 1.0f, BLACK);

    // H / S / V sliders (keyboard and gamepad)
    float x2 = hb.x + hb.width + 40, w2 = c.x + c.width - x2;
    float hv = std::round(h_), sv = std::round(s_ * 100.0f), vv = std::round(v_ * 100.0f);
    WidgetId idH = wid("cp.h"), idS = wid("cp.s"), idV = wid("cp.v");
    if (first_) u.setFocus(idH);
    if (widgets::slider(idH, {x2, c.y + 4, w2, 62}, "Matiz", hv, 0, 359, 5, str::fmt("%d°", static_cast<int>(hv)))) {
      h_ = hv;
      changed = true;
    }
    if (widgets::slider(idS, {x2, c.y + 76, w2, 62}, "Saturação", sv, 0, 100, 5, str::fmt("%d%%", static_cast<int>(sv)))) {
      s_ = sv / 100.0f;
      changed = true;
    }
    if (widgets::slider(idV, {x2, c.y + 148, w2, 62}, "Brilho", vv, 0, 100, 5, str::fmt("%d%%", static_cast<int>(vv)))) {
      v_ = vv / 100.0f;
      changed = true;
    }
    // hex code
    WidgetId idHex = wid("cp.hex");
    drawTextBox("CÓDIGO", {x2, c.y + 222, 130, 58}, ts(Face::Label, 22, theme::textSoft), HAlign::Left);
    if (widgets::textField(idHex, {x2 + 130, c.y + 222, 220, 58}, hex_, "#RRGGBB", 7)) {
      std::string t = hex_;
      if (!t.empty() && t[0] != '#') t = "#" + t;
      bool valid = t.size() == 7 && std::all_of(t.begin() + 1, t.end(), [](char ch) { return std::isxdigit(static_cast<unsigned char>(ch)); });
      if (valid) {
        rgbToHsv(Rgb::hex(t), h_, s_, v_);
        changed = true;
      } else {
        note_ = "Use o formato #RRGGBB (ex.: #C8102E).";
      }
    }
    // old / new preview
    Rgb now = hsvToRgb(h_, s_, v_);
    if (changed) {
      hex_ = now.toHex();
      note_.clear();
    }
    Rectangle prevOld{x2 + 380, c.y + 222, (w2 - 380) / 2, 58}, prevNew{prevOld.x + prevOld.width, prevOld.y, prevOld.width, 58};
    draw::rect(prevOld, theme::fromRgb(initial_));
    draw::rect(prevNew, theme::fromRgb(now));
    draw::outline({prevOld.x, prevOld.y, prevOld.width * 2, 58}, 1.0f, Color{255, 255, 255, 80});
    drawTextBox("antes", {prevOld.x, prevOld.y + 60, prevOld.width, 24}, ts(Face::Body, 18, theme::textMuted), HAlign::Center);
    drawTextBox("nova", {prevNew.x, prevNew.y + 60, prevNew.width, 24}, ts(Face::Body, 18, theme::textMuted), HAlign::Center);
    if (!note_.empty()) drawTextBox(note_, {x2, c.y + 286, w2, 28}, ts(Face::BodySemi, 20, theme::danger), HAlign::Left);

    // swatches
    float sy = c.y + 318;
    auto swatchRow = [&](const char* title, const std::vector<Rgb>& colors, const char* key) {
      if (colors.empty()) return;
      drawTextBox(title, {x2, sy, w2, 26}, ts(Face::Label, 20, theme::textSoft), HAlign::Left);
      sy += 30;
      float size = 42, gap = 8;
      int perRow = std::max(1, static_cast<int>((w2 + gap) / (size + gap)));
      for (size_t i = 0; i < colors.size(); ++i) {
        Rectangle b{x2 + (i % perRow) * (size + gap), sy + (i / perRow) * (size + gap), size, size};
        WidgetId id = wid(key, static_cast<int>(i));
        bool foc = u.focusable(id, b);
        if (u.interactive() && u.activated(id, b)) {
          rgbToHsv(colors[i], h_, s_, v_);
          hex_ = colors[i].toHex();
          note_.clear();
        }
        draw::rounded(b, 5, theme::fromRgb(colors[i]));
        draw::roundedOutline(b, 5, foc ? 3.0f : 1.0f, foc ? theme::lime : Color{255, 255, 255, 70});
      }
      sy += ((colors.size() + perRow - 1) / perRow) * (size + gap) + 10;
    };
    swatchRow("SUGESTÕES", suggestions_, "cp.sug");
    swatchRow("PALETA", std::vector<Rgb>(std::begin(kPalette), std::end(kPalette)), "cp.pal");
    first_ = false;

    // buttons
    widgets::ButtonOpts cancel;
    bool close = widgets::button(wid("cp.cancel"), {c.x + c.width - 560, c.y + c.height - 64, 260, 64}, "Cancelar", cancel);
    widgets::ButtonOpts ok;
    ok.style = widgets::Style::Primary;
    ok.icon = Icon::Check;
    bool apply = widgets::button(wid("cp.ok"), {c.x + c.width - 280, c.y + c.height - 64, 280, 64}, "Aplicar cor", ok);
    if (!widgets::isEditingText() && u.interactive() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      close = true;
    }
    if (apply) {
      if (onApply_) onApply_(hsvToRgb(h_, s_, v_));
      return false;
    }
    return !close;
  }

 private:
  std::string title_;
  Rgb initial_;
  std::function<void(Rgb)> onApply_;
  std::vector<Rgb> suggestions_;
  float h_ = 0, s_ = 0, v_ = 0;
  std::string hex_;
  std::string note_;
  bool first_ = true;
};

}  // namespace

std::unique_ptr<Dialog> makeColorPicker(std::string title, Rgb initial, std::function<void(Rgb)> onApply, std::vector<Rgb> suggestions) {
  return std::make_unique<ColorPickerDialog>(std::move(title), initial, std::move(onApply), std::move(suggestions));
}

}  // namespace rsf
