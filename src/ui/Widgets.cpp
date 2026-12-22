#include "ui/Widgets.hpp"

#include <algorithm>
#include <cmath>

#include "core/Utf8.hpp"
#include "graphics/Canvas.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Fonts.hpp"
#include "graphics/Theme.hpp"

namespace rsf::widgets {

namespace {
bool gGamepadHints = false;
std::function<void(const std::string&)> gNotify;
WidgetId gEditing = 0;
bool gEditingSeen = false;
std::string gEditBackup;

float pulse() { return 0.5f + 0.5f * std::sin(ui().time() * 5.0f); }

void focusGlow(Rectangle r, float radius, Color c) {
  for (int i = 3; i >= 1; --i) {
    Color k = c;
    k.a = static_cast<unsigned char>(28 + 12 * pulse());
    draw::roundedOutline(draw::shrink(r, -static_cast<float>(i) * 2.0f), radius + i * 2.0f, 2.0f, k);
  }
}

void denied(std::string_view reason) {
  ui().cue(Cue::Error);
  if (gNotify && !reason.empty()) gNotify(std::string(reason));
}
}  // namespace

void beginFrame() { gEditingSeen = false; }

void endFrame() {
  // The field being edited disappeared (screen changed): stop text mode.
  if (gEditing != 0 && !gEditingSeen) cancelEditing();
}

void cancelEditing() {
  if (gEditing == 0) return;
  gEditing = 0;
  ui().in().setTextMode(false);
}

void setGamepadHints(bool on) { gGamepadHints = on; }
bool gamepadHints() { return gGamepadHints; }
void setNotifier(std::function<void(const std::string&)> n) { gNotify = std::move(n); }

bool button(WidgetId id, Rectangle r, std::string_view label, const ButtonOpts& o) {
  Ui& u = ui();
  bool focused = u.focusable(id, r);
  bool act = u.activated(id, r);
  Color fill, text, border;
  switch (o.style) {
    case Style::Primary: fill = theme::glowBlue; text = theme::text; border = theme::glowBright; break;
    case Style::Ghost: fill = Color{0, 0, 0, 0}; text = theme::textSoft; border = Color{255, 255, 255, 30}; break;
    case Style::Danger: fill = Color{120, 24, 40, 255}; text = theme::text; border = theme::danger; break;
    default: fill = theme::panelLight; text = theme::text; border = theme::panelBorder; break;
  }
  if (!o.enabled) {
    fill = theme::panelSolid;
    text = theme::textDisabled;
    border = theme::panelBorder;
  }
  float rad = theme::radiusSmall;
  if (focused && o.enabled) {
    if (o.style == Style::Danger) {
      fill = theme::danger;
      text = WHITE;
    } else {
      fill = theme::lime;
      text = theme::textOnLime;
    }
    focusGlow(r, rad, o.style == Style::Danger ? theme::danger : theme::lime);
  }
  draw::rounded(r, rad, fill);
  draw::roundedOutline(r, rad, focused ? 2.0f : 1.0f, focused ? (o.enabled ? fill : theme::lime) : border);
  float pad = 18.0f;
  Rectangle content = draw::shrink(r, pad, 0);
  Icon icon = o.icon;
  if (!o.enabled && icon == Icon::None) icon = Icon::Lock;
  if (icon != Icon::None) {
    float is = std::min(r.height * 0.5f, 30.0f);
    float tw = textWidth(label, ts(Face::Heading, o.textSize, text));
    float total = is + 10.0f + tw;
    float x = o.align == HAlign::Center ? r.x + (r.width - total) * 0.5f : content.x;
    x = std::max(x, content.x);
    drawIcon(icon, {x, r.y + (r.height - is) * 0.5f, is, is}, text);
    content = {x + is + 10.0f, r.y, r.x + r.width - pad - (x + is + 10.0f), r.height};
    drawTextBox(utf8::upper(label), content, ts(Face::Heading, o.textSize, text), HAlign::Left, VAlign::Middle, o.textSize * 0.7f);
  } else {
    drawTextBox(utf8::upper(label), content, ts(Face::Heading, o.textSize, text), o.align, VAlign::Middle, o.textSize * 0.7f);
  }
  if (act && !o.enabled) {
    denied(o.disabledReason);
    return false;
  }
  if (act) u.cue(Cue::Confirm);
  return act && o.enabled;
}

bool flatButton(WidgetId id, Rectangle r, std::string_view label, const ButtonOpts& o) {
  Ui& u = ui();
  bool hov = u.hovered(r);
  bool act = u.interactive() && u.clicked(id, r);
  Color fill = o.style == Style::Primary ? theme::glowBlue : theme::panelLight;
  Color text = theme::text;
  if (!o.enabled) {
    fill = theme::panelSolid;
    text = theme::textDisabled;
  } else if (hov) {
    fill = theme::lime;
    text = theme::textOnLime;
  }
  draw::rounded(r, theme::radiusSmall, fill);
  draw::roundedOutline(r, theme::radiusSmall, 1.0f, hov && o.enabled ? theme::lime : theme::panelBorder);
  Rectangle content = draw::shrink(r, 16, 0);
  if (o.icon != Icon::None) {
    float is = std::min(r.height * 0.5f, 28.0f);
    float tw = textWidth(utf8::upper(label), ts(Face::Heading, o.textSize, text));
    float x = std::max(content.x, r.x + (r.width - is - 10 - tw) * 0.5f);
    drawIcon(o.icon, {x, r.y + (r.height - is) * 0.5f, is, is}, text);
    content = {x + is + 10, r.y, r.x + r.width - 16 - (x + is + 10), r.height};
    drawTextBox(utf8::upper(label), content, ts(Face::Heading, o.textSize, text), HAlign::Left, VAlign::Middle, o.textSize * 0.7f);
  } else {
    drawTextBox(utf8::upper(label), content, ts(Face::Heading, o.textSize, text), HAlign::Center, VAlign::Middle, o.textSize * 0.7f);
  }
  if (act && !o.enabled) {
    denied(o.disabledReason);
    return false;
  }
  if (act) u.cue(Cue::Confirm);
  return act && o.enabled;
}

bool tile(WidgetId id, Rectangle r, std::string_view title, std::string_view subtitle, Icon icon, bool enabled,
          std::string_view badgeText, std::string_view disabledReason) {
  Ui& u = ui();
  bool focused = u.focusable(id, r);
  bool act = u.activated(id, r);
  Rectangle b = r;
  if (focused) b.y -= 6.0f;
  Color fill = focused ? (enabled ? theme::lime : theme::panelLighter) : theme::panel;
  Color text = focused && enabled ? theme::textOnLime : (enabled ? theme::text : theme::textDisabled);
  Color sub = focused && enabled ? Color{20, 28, 50, 220} : theme::textMuted;
  if (focused) focusGlow(b, theme::radius, enabled ? theme::lime : theme::panelBorder);
  draw::shadow(b, theme::radius, 14.0f, Color{0, 0, 0, 160});
  draw::rounded(b, theme::radius, fill);
  if (!focused) {
    draw::gradientV({b.x + 2, b.y + 2, b.width - 4, b.height * 0.5f}, Color{255, 255, 255, 14}, Color{255, 255, 255, 0});
    draw::roundedOutline(b, theme::radius, 1.0f, theme::panelBorder);
  }
  float is = std::min(64.0f, b.height * 0.3f);
  drawIcon(enabled ? icon : Icon::Lock, {b.x + 24, b.y + 24, is, is}, focused && enabled ? theme::textOnLime : (enabled ? theme::limeText : theme::textDisabled));
  float titleSize = std::min(40.0f, b.height * 0.2f);
  drawTextBox(utf8::upper(title), {b.x + 24, b.y + b.height - 30 - titleSize - 34, b.width - 48, titleSize + 6},
              ts(Face::Display, titleSize, text), HAlign::Left, VAlign::Middle, titleSize * 0.65f);
  drawWrapped(subtitle, {b.x + 24, b.y + b.height - 30 - 30, b.width - 48, 44}, ts(Face::BodyMedium, 19, sub), 1.15f);
  if (!badgeText.empty()) {
    float bw = textWidth(utf8::upper(badgeText), ts(Face::Heading, 19, WHITE)) + 26;
    badge({b.x + b.width - bw - 16, b.y + 18, bw, 28}, badgeText, enabled ? theme::tabRed : theme::panelLighter, WHITE);
  }
  if (act && !enabled) {
    denied(disabledReason);
    return false;
  }
  if (act) u.cue(Cue::Confirm);
  return act && enabled;
}

bool menuTile(WidgetId id, Rectangle r, std::string_view title, Icon icon, bool enabled, std::string_view disabledReason) {
  Ui& u = ui();
  bool focused = u.focusable(id, r);
  bool act = u.activated(id, r);
  Color fill = focused ? (enabled ? theme::lime : theme::panelLighter) : Color{24, 30, 46, 236};
  Color text = focused && enabled ? theme::textOnLime : (enabled ? Color{118, 226, 244, 255} : theme::textDisabled);
  if (focused) focusGlow(r, 4, enabled ? theme::lime : theme::panelBorder);
  draw::shadow(r, 4, 12.0f, Color{0, 0, 0, 150});
  draw::rounded(r, 4, fill);
  if (!focused) {
    draw::gradientV({r.x, r.y, r.width, r.height * 0.6f}, Color{255, 255, 255, 12}, Color{255, 255, 255, 0});
    draw::roundedOutline(r, 4, 1.0f, Color{255, 255, 255, 24});
  }
  // Watermark icon (bottom right, partially cut by the tile).
  float is = r.height * 0.78f;
  canvas::pushClip(r);
  Color mark = focused && enabled ? Color{10, 15, 31, 46} : Color{255, 255, 255, 16};
  drawIcon(icon, {r.x + r.width - is * 0.86f, r.y + r.height - is * 0.82f, is, is}, mark);
  canvas::popClip();
  float ts0 = std::min(44.0f, r.height * 0.34f);
  Rectangle tb{r.x + 22, r.y + 14, r.width - 44, r.height - 28};
  const std::string upper = utf8::upper(title);
  // a word wider than the tile: a smaller title instead of a cut one
  float widest = 0;
  for (size_t at = 0; at <= upper.size();) {
    const size_t end = std::min(upper.find(' ', at), upper.size());
    widest = std::max(widest, textWidth(std::string_view(upper).substr(at, end - at), ts(Face::Heading, ts0, text)));
    at = end + 1;
  }
  if (widest > tb.width) ts0 = std::max(24.0f, ts0 * tb.width / widest);
  auto lines = wrapText(upper, tb.width, ts(Face::Heading, ts0, text));
  float y = tb.y;
  for (size_t i = 0; i < lines.size() && i < 2; ++i) {
    drawTextBox(lines[i], {tb.x, y, tb.width, ts0 * 1.02f}, ts(Face::Heading, ts0, text), HAlign::Left, VAlign::Top);
    y += ts0 * 0.98f;
  }
  if (!enabled) drawIcon(Icon::Lock, {r.x + r.width - 40, r.y + 14, 24, 24}, theme::textDisabled);
  if (act && !enabled) {
    denied(disabledReason);
    return false;
  }
  if (act) u.cue(Cue::Confirm);
  return act && enabled;
}

int selector(WidgetId id, Rectangle r, std::string_view label, std::string_view value, bool enabled) {
  Ui& u = ui();
  bool focused = u.focusable(id, r);
  int delta = 0;
  if (focused && enabled && u.interactive()) {
    if (u.in().pressed(Action::Left)) {
      delta = -1;
      u.in().consume(Action::Left);
    } else if (u.in().pressed(Action::Right)) {
      delta = 1;
      u.in().consume(Action::Right);
    }
  }
  draw::rounded(r, theme::radiusSmall, focused ? theme::panelLighter : theme::panelLight);
  draw::roundedOutline(r, theme::radiusSmall, focused ? 2.0f : 1.0f, focused ? theme::lime : theme::panelBorder);
  float labelW = label.empty() ? 0.0f : std::min(r.width * 0.45f, 320.0f);
  if (!label.empty())
    drawTextBox(utf8::upper(label), {r.x + 20, r.y, labelW - 20, r.height}, ts(Face::Label, 22, theme::textSoft), HAlign::Left);
  Rectangle valueArea{r.x + labelW, r.y, r.width - labelW, r.height};
  float ar = std::min(40.0f, r.height);
  Rectangle left{valueArea.x + 6, r.y + (r.height - ar) / 2, ar, ar};
  Rectangle right{valueArea.x + valueArea.width - ar - 6, left.y, ar, ar};
  Color arrow = enabled ? (focused ? theme::lime : theme::textSoft) : theme::textDisabled;
  drawIcon(Icon::ChevronLeft, draw::shrink(left, 6), arrow);
  drawIcon(Icon::ChevronRight, draw::shrink(right, 6), arrow);
  drawTextBox(value, {left.x + ar + 4, r.y, right.x - left.x - ar - 8, r.height},
              ts(Face::BodySemi, 24, enabled ? theme::text : theme::textDisabled), HAlign::Center, VAlign::Middle, 16);
  if (enabled && u.interactive()) {
    if (u.clicked(wid(id, 1), left)) delta = -1;
    if (u.clicked(wid(id, 2), right)) delta = 1;
  }
  if (delta) u.cue(Cue::Toggle);
  return delta;
}

bool toggle(WidgetId id, Rectangle r, std::string_view label, bool& value) {
  Ui& u = ui();
  bool focused = u.focusable(id, r);
  bool changed = false;
  if (u.activated(id, r)) {
    value = !value;
    changed = true;
  } else if (focused && u.interactive() && (u.in().pressed(Action::Left) || u.in().pressed(Action::Right))) {
    bool want = u.in().pressed(Action::Right);
    u.in().consume(Action::Left);
    u.in().consume(Action::Right);
    if (want != value) {
      value = want;
      changed = true;
    }
  }
  draw::rounded(r, theme::radiusSmall, focused ? theme::panelLighter : theme::panelLight);
  draw::roundedOutline(r, theme::radiusSmall, focused ? 2.0f : 1.0f, focused ? theme::lime : theme::panelBorder);
  drawTextBox(utf8::upper(label), {r.x + 20, r.y, r.width - 150, r.height}, ts(Face::Label, 22, theme::textSoft), HAlign::Left);
  Rectangle pill{r.x + r.width - 96, r.y + (r.height - 30) / 2, 72, 30};
  draw::rounded(pill, 15, value ? theme::lime : theme::panelBorder);
  float kx = value ? pill.x + pill.width - 15 : pill.x + 15;
  draw::circle({kx, pill.y + 15}, 11, value ? theme::textOnLime : theme::textSoft);
  drawTextBox(value ? "SIM" : "NÃO", {pill.x - 70, r.y, 60, r.height}, ts(Face::Heading, 20, value ? theme::limeText : theme::textMuted),
              HAlign::Right);
  if (changed) u.cue(Cue::Toggle);
  return changed;
}

bool slider(WidgetId id, Rectangle r, std::string_view label, float& value, float mn, float mx, float step,
            std::string_view valueText) {
  Ui& u = ui();
  bool focused = u.focusable(id, r);
  bool changed = false;
  float old = value;
  if (focused && u.interactive()) {
    if (u.in().pressed(Action::Left)) {
      value -= step;
      u.in().consume(Action::Left);
    } else if (u.in().pressed(Action::Right)) {
      value += step;
      u.in().consume(Action::Right);
    }
  }
  draw::rounded(r, theme::radiusSmall, focused ? theme::panelLighter : theme::panelLight);
  draw::roundedOutline(r, theme::radiusSmall, focused ? 2.0f : 1.0f, focused ? theme::lime : theme::panelBorder);
  float labelW = std::min(r.width * 0.42f, 320.0f);
  drawTextBox(utf8::upper(label), {r.x + 20, r.y, labelW - 20, r.height}, ts(Face::Label, 22, theme::textSoft), HAlign::Left);
  Rectangle track{r.x + labelW, r.y + r.height / 2 - 4, r.width - labelW - 110, 8};
  Rectangle hit{track.x - 8, r.y, track.width + 16, r.height};
  u.pressedOn(id, hit);
  if (u.dragging(id) && u.interactive()) {
    float t = std::clamp((u.in().mouse().x - track.x) / track.width, 0.0f, 1.0f);
    value = mn + std::round(t * (mx - mn) / step) * step;
  }
  value = std::clamp(value, mn, mx);
  float t = (value - mn) / (mx - mn);
  draw::rounded(track, 4, theme::panelBorder);
  draw::rounded({track.x, track.y, track.width * t, track.height}, 4, focused ? theme::lime : theme::limeDeep);
  draw::circle({track.x + track.width * t, track.y + 4}, focused ? 12.0f : 10.0f, focused ? theme::lime : theme::textSoft);
  drawTextBox(valueText, {r.x + r.width - 96, r.y, 80, r.height}, ts(Face::Heading, 24, theme::text), HAlign::Right);
  changed = std::fabs(old - value) > 1e-6f;
  if (changed) u.cue(Cue::Toggle);
  return changed;
}

bool isEditingText() { return gEditing != 0; }

bool textField(WidgetId id, Rectangle r, std::string& text, std::string_view placeholder, size_t maxChars, bool enabled) {
  Ui& u = ui();
  bool focused = u.focusable(id, r);
  bool editing = gEditing == id;
  bool committed = false;
  if (!editing && enabled && u.activated(id, r)) {
    gEditing = id;
    gEditBackup = text;
    editing = true;
    u.in().setTextMode(true);
  } else if (editing) {
    Input& in = u.in();
    in.setTextMode(true);
    std::string add = Fonts::sanitize(in.typed());
    for (size_t i = 0; i < add.size();) {
      size_t start = i;
      utf8::next(add, i);
      if (utf8::length(text) >= maxChars) break;
      text.append(add, start, i - start);
    }
    if (in.pastePressed()) {
      const char* clip = GetClipboardText();
      if (clip) {
        std::string c = Fonts::sanitize(clip);
        for (char& ch : c)
          if (ch == '\n' || ch == '\r' || ch == '\t') ch = ' ';
        for (size_t i = 0; i < c.size() && utf8::length(text) < maxChars;) {
          size_t start = i;
          utf8::next(c, i);
          text.append(c, start, i - start);
        }
      }
    }
    if (in.backspace()) utf8::popBack(text);
    bool clickedOutside = in.mousePressed() && !u.hovered(r);
    if (in.enterPressed() || clickedOutside || !focused) {
      gEditing = 0;
      committed = true;
      in.setTextMode(false);
      in.consume(Action::Confirm);
      u.cue(Cue::Confirm);
    } else if (in.escapePressed()) {
      text = gEditBackup;
      gEditing = 0;
      in.setTextMode(false);
      in.consume(Action::Back);
      u.cue(Cue::Back);
    } else {
      in.consume(Action::Back);
      in.consume(Action::Confirm);
    }
  }
  editing = gEditing == id;
  // Mark the edited field as present this frame, including the frame its edit
  // begins, so widgets::endFrame does not cancel an edit that just started.
  if (editing) gEditingSeen = true;
  Color bg = editing ? Color{10, 14, 30, 255} : (focused ? theme::panelLighter : theme::panelLight);
  draw::rounded(r, theme::radiusSmall, bg);
  draw::roundedOutline(r, theme::radiusSmall, focused || editing ? 2.0f : 1.0f,
                       editing ? theme::cyan : (focused ? theme::lime : theme::panelBorder));
  Rectangle inner = draw::shrink(r, 18, 0);
  TextStyle st = ts(Face::BodyMedium, 24, enabled ? theme::text : theme::textDisabled);
  if (text.empty() && !editing) {
    drawTextBox(placeholder, inner, ts(Face::Body, 24, theme::textMuted), HAlign::Left);
  } else {
    // Show the end of long texts while editing.
    std::string shown = text;
    while (editing && textWidth(shown, st) > inner.width - 14 && !shown.empty()) {
      size_t i = 0;
      utf8::next(shown, i);
      shown.erase(0, i);
    }
    drawTextBox(shown, inner, st, HAlign::Left);
    if (editing && std::fmod(u.time(), 1.0f) < 0.55f) {
      float x = inner.x + std::min(textWidth(shown, st) + 3, inner.width - 4);
      draw::rect({x, r.y + r.height * 0.22f, 2.5f, r.height * 0.56f}, theme::cyan);
    }
  }
  if (!enabled) drawIcon(Icon::Lock, {r.x + r.width - 36, r.y + (r.height - 22) / 2, 22, 22}, theme::textDisabled);
  return committed;
}

bool tabs(WidgetId id, Rectangle r, const std::vector<std::string>& labels, int& active, const std::vector<int>& badges) {
  Ui& u = ui();
  int n = static_cast<int>(labels.size());
  if (n == 0) return false;
  int before = active;
  if (u.interactive() && !isEditingText()) {
    if (u.in().pressed(Action::PrevTab)) {
      active = (active + n - 1) % n;
      u.in().consume(Action::PrevTab);
    } else if (u.in().pressed(Action::NextTab)) {
      active = (active + 1) % n;
      u.in().consume(Action::NextTab);
    }
  }
  bool pad = gamepadHints();
  float glyphW = 46;
  keyGlyph({r.x, r.y + (r.height - 34) / 2, glyphW, 34}, Action::PrevTab, pad);
  float x = r.x + glyphW + 18;
  float avail = r.width - 2 * (glyphW + 18);
  std::vector<float> widths;
  float total = 0;
  for (int i = 0; i < n; ++i) {
    float w = textWidth(utf8::upper(labels[static_cast<size_t>(i)]), ts(Face::Heading, 30, WHITE)) + 44;
    if (i < static_cast<int>(badges.size()) && badges[static_cast<size_t>(i)] > 0) w += 34;
    widths.push_back(w);
    total += w;
  }
  float scale = total > avail ? avail / total : 1.0f;
  for (int i = 0; i < n; ++i) {
    float w = widths[static_cast<size_t>(i)] * scale;
    Rectangle t{x, r.y, w, r.height};
    bool on = i == active;
    if (u.interactive() && u.clicked(wid(id, i), t)) active = i;
    bool hov = u.hovered(t);
    Color c = on ? theme::text : (hov ? theme::textSoft : theme::textMuted);
    float bw = (i < static_cast<int>(badges.size()) && badges[static_cast<size_t>(i)] > 0) ? 34.0f : 0.0f;
    drawTextBox(utf8::upper(labels[static_cast<size_t>(i)]), {t.x + 10, t.y, t.width - 20 - bw, t.height - 6},
                ts(Face::Heading, 30, c), HAlign::Center, VAlign::Middle, 18);
    if (bw > 0) {
      std::string b = std::to_string(badges[static_cast<size_t>(i)]);
      draw::circle({t.x + t.width - 26, t.y + t.height * 0.4f}, 13, theme::tabRed);
      drawTextBox(b, {t.x + t.width - 39, t.y + t.height * 0.4f - 13, 26, 26}, ts(Face::Heading, 18, WHITE), HAlign::Center);
    }
    if (on) draw::rect({t.x + 12, t.y + t.height - 5, t.width - 24, 4}, theme::tabRed);
    x += w;
  }
  keyGlyph({r.x + r.width - glyphW, r.y + (r.height - 34) / 2, glyphW, 34}, Action::NextTab, pad);
  draw::rect({r.x, r.y + r.height - 1, r.width, 1}, Color{255, 255, 255, 26});
  if (before != active) u.cue(Cue::Toggle);
  return before != active;
}

void scrollbar(Rectangle track, float scroll, float content, float view) {
  if (content <= view + 0.5f) return;
  draw::rounded(track, track.width / 2, Color{255, 255, 255, 18});
  float h = std::max(40.0f, track.height * view / content);
  float y = track.y + (track.height - h) * (scroll / (content - view));
  draw::rounded({track.x, y, track.width, h}, track.width / 2, Color{255, 255, 255, 90});
}

ListResult list(WidgetId id, Rectangle r, int count, float rowH, ListState& st,
                const std::function<void(int, Rectangle, bool, bool)>& drawRow, bool) {
  Ui& u = ui();
  ListResult res;
  bool focused = u.focusable(id, r);
  if (count <= 0) {
    st.selected = 0;
    st.scroll = 0;
    return res;
  }
  st.selected = std::clamp(st.selected, 0, count - 1);
  int before = st.selected;
  float content = count * rowH;
  float maxScroll = std::max(0.0f, content - r.height);
  if (focused && u.interactive()) {
    Input& in = u.in();
    if (in.pressed(Action::Up) && st.selected > 0) {
      --st.selected;
      in.consume(Action::Up);
    } else if (in.pressed(Action::Down) && st.selected < count - 1) {
      ++st.selected;
      in.consume(Action::Down);
    } else if (in.pressed(Action::PrevPage)) {
      st.selected = std::max(0, st.selected - static_cast<int>(r.height / rowH));
      in.consume(Action::PrevPage);
    } else if (in.pressed(Action::NextPage)) {
      st.selected = std::min(count - 1, st.selected + static_cast<int>(r.height / rowH));
      in.consume(Action::NextPage);
    }
    if (in.pressed(Action::Confirm)) {
      res.activated = st.selected;
      in.consume(Action::Confirm);
      u.cue(Cue::Confirm);
    }
  }
  if (u.hovered(r) && u.in().wheel() != 0) {
    st.scroll -= u.in().wheel() * rowH * 3;
    u.in().consumeWheel();
  }
  if (st.selected != before) {
    // Keep the selection visible.
    float top = st.selected * rowH;
    if (top < st.scroll) st.scroll = top;
    if (top + rowH > st.scroll + r.height) st.scroll = top + rowH - r.height;
    u.cue(Cue::Navigate);
  }
  st.scroll = std::clamp(st.scroll, 0.0f, maxScroll);
  canvas::pushClip(r);
  u.pushClip(r);
  int first = std::max(0, static_cast<int>(st.scroll / rowH));
  int last = std::min(count - 1, static_cast<int>((st.scroll + r.height) / rowH) + 1);
  for (int i = first; i <= last; ++i) {
    Rectangle row{r.x, r.y + i * rowH - st.scroll, r.width - (content > r.height ? 14.0f : 0.0f), rowH};
    if (u.interactive() && u.hovered(row)) {
      if (u.in().mouseMoved() && focused && st.selected != i) st.selected = i;
      if (u.clicked(wid(id, 100000 + i), row)) {
        u.setFocus(id);
        if (st.selected == i) res.activated = i;
        st.selected = i;
      }
    }
    drawRow(i, row, i == st.selected, focused);
  }
  u.popClip();
  canvas::popClip();
  scrollbar({r.x + r.width - 8, r.y + 4, 6, r.height - 8}, st.scroll, content, r.height);
  res.changed = st.selected != before;
  return res;
}

void panel(Rectangle r, bool highlight) {
  draw::shadow(r, theme::radius, 12.0f, Color{0, 0, 0, 140});
  draw::rounded(r, theme::radius, theme::panel);
  draw::gradientV({r.x + 1, r.y + 1, r.width - 2, std::min(80.0f, r.height * 0.3f)}, Color{255, 255, 255, 10}, Color{255, 255, 255, 0});
  draw::roundedOutline(r, theme::radius, highlight ? 2.0f : 1.0f, highlight ? theme::lime : Color{255, 255, 255, 22});
}

void card(Rectangle r, Color fill, float radius) {
  draw::rounded(r, radius, fill);
  draw::roundedOutline(r, radius, 1.0f, Color{255, 255, 255, 20});
}

void sectionTitle(Rectangle r, std::string_view title, std::string_view right) {
  draw::rect({r.x, r.y + 6, 4, r.height - 12}, theme::lime);
  drawTextBox(utf8::upper(title), {r.x + 16, r.y, r.width * 0.65f - 16, r.height}, ts(Face::Heading, 28, theme::text), HAlign::Left);
  if (!right.empty())
    drawTextBox(right, {r.x + r.width * 0.45f, r.y, r.width * 0.55f, r.height}, ts(Face::Label, 22, theme::textMuted), HAlign::Right);
}

void ratingBox(Rectangle r, int value, std::string_view caption, bool lime) {
  Color fill = lime ? theme::lime : theme::ratingColor(value);
  Color text = theme::textOnLime;
  float skew = r.height * 0.18f;
  draw::slanted(r, skew, fill);
  drawTextBox(std::to_string(value), {r.x, r.y + r.height * 0.02f, r.width, r.height * 0.7f},
              ts(Face::Display, r.height * 0.62f, text), HAlign::Center, VAlign::Middle);
  if (!caption.empty())
    drawTextBox(caption, {r.x, r.y + r.height * 0.66f, r.width, r.height * 0.3f}, ts(Face::Heading, r.height * 0.22f, text),
                HAlign::Center, VAlign::Middle);
}

void ratingPill(Rectangle r, int value) {
  draw::rounded(r, theme::radiusSmall, theme::ratingColor(value));
  drawTextBox(std::to_string(value), r, ts(Face::Display, r.height * 0.78f, theme::textOnLime), HAlign::Center);
}

void statBar(Rectangle r, std::string_view label, int value, bool showValue) {
  float labelW = r.width * 0.48f;
  drawTextBox(label, {r.x, r.y, labelW - 8, r.height * 0.6f}, ts(Face::BodyMedium, std::min(22.0f, r.height * 0.5f), theme::textSoft),
              HAlign::Left, VAlign::Middle, 14);
  float valW = showValue ? 44.0f : 0.0f;
  Rectangle track{r.x + labelW, r.y + r.height * 0.22f, r.width - labelW - valW - 8, std::max(6.0f, r.height * 0.18f)};
  draw::rounded(track, track.height / 2, Color{255, 255, 255, 24});
  draw::rounded({track.x, track.y, track.width * std::clamp(value / 99.0f, 0.0f, 1.0f), track.height}, track.height / 2,
                theme::ratingColor(value));
  if (showValue)
    drawTextBox(std::to_string(value), {r.x + r.width - valW, r.y, valW, r.height * 0.6f},
                ts(Face::Heading, std::min(26.0f, r.height * 0.6f), theme::ratingColor(value)), HAlign::Right);
}

void progressBar(Rectangle r, float t, Color fill, Color back) {
  draw::rounded(r, r.height / 2, back);
  draw::rounded({r.x, r.y, r.width * std::clamp(t, 0.0f, 1.0f), r.height}, r.height / 2, fill);
}

void stars(Rectangle r, float value, Color on, Color off) {
  float s = r.height;
  for (int i = 0; i < 5; ++i) {
    Vector2 c{r.x + s * 0.5f + i * (s + 4), r.y + s * 0.52f};
    draw::star(c, s * 0.5f, s * 0.22f, 0, off);
    float fillAmt = std::clamp(value - i, 0.0f, 1.0f);
    if (fillAmt > 0) {
      canvas::pushClip({c.x - s * 0.5f, r.y, s * fillAmt, s});
      draw::star(c, s * 0.5f, s * 0.22f, 0, on);
      canvas::popClip();
    }
  }
}

void badge(Rectangle r, std::string_view text, Color fill, Color textColor) {
  draw::rounded(r, r.height / 2, fill);
  drawTextBox(utf8::upper(text), draw::shrink(r, 8, 0), ts(Face::Heading, r.height * 0.66f, textColor), HAlign::Center);
}

void keyGlyph(Rectangle r, Action a, bool gamepad) {
  if (gamepad) {
    const char* l = Input::gamepadLabel(a);
    if (*l == 0) gamepad = false;  // directions use the keyboard-style arrows
  }
  if (gamepad) {
    std::string l = Input::gamepadLabel(a);
    if (l.size() == 1) {
      Color c = l == "A" ? Color{60, 200, 90, 255} : l == "B" ? Color{230, 70, 70, 255} : l == "X" ? Color{70, 130, 240, 255} : Color{240, 200, 50, 255};
      float s = std::min(r.width, r.height);
      draw::circle({r.x + r.width / 2, r.y + r.height / 2}, s / 2, Color{20, 24, 38, 255});
      draw::ring({r.x + r.width / 2, r.y + r.height / 2}, s / 2 - 2.5f, s / 2, c);
      drawTextBox(l, r, ts(Face::Heading, s * 0.62f, c), HAlign::Center);
    } else {
      draw::rounded(r, r.height / 2, Color{20, 24, 38, 255});
      draw::roundedOutline(r, r.height / 2, 1.5f, theme::textSoft);
      drawTextBox(l, r, ts(Face::Heading, r.height * 0.55f, theme::text), HAlign::Center);
    }
    return;
  }
  draw::rounded(r, 5, Color{232, 236, 245, 255});
  draw::rect({r.x, r.y + r.height - 4, r.width, 4}, Color{150, 158, 180, 255});
  Icon arrow = a == Action::Up ? Icon::ChevronUp : a == Action::Down ? Icon::ChevronDown : a == Action::Left ? Icon::ChevronLeft
               : a == Action::Right ? Icon::ChevronRight : Icon::None;
  if (arrow != Icon::None) drawIcon(arrow, draw::center(r, r.height * 0.7f, r.height * 0.7f), theme::textOnLime);
  else drawTextBox(Input::keyLabel(a), draw::shrink(r, 4, 0), ts(Face::Heading, r.height * 0.56f, theme::textOnLime), HAlign::Center, VAlign::Middle, 10);
}

void hintBar(const std::vector<Hint>& hints) {
  Rectangle v = canvas::visibleArea();
  float h = theme::hintBarHeight;
  Rectangle bar{v.x, canvas::kHeight - h, v.width, h};
  draw::gradientV(bar, Color{5, 8, 23, 150}, Color{5, 8, 23, 235});
  draw::rect({v.x, bar.y, v.width, 1}, Color{255, 255, 255, 26});
  bool pad = gamepadHints();
  float x = canvas::kWidth - theme::margin;
  Ui& u = ui();
  for (auto it = hints.rbegin(); it != hints.rend(); ++it) {
    TextStyle st = ts(Face::Heading, 24, theme::textSoft);
    float lw = textWidth(utf8::upper(it->label), st);
    std::string keyText = pad && *Input::gamepadLabel(it->action) ? Input::gamepadLabel(it->action) : Input::keyLabel(it->action);
    float gw = (pad && keyText.size() == 1) ? 34.0f : std::max(34.0f, textWidth(keyText, ts(Face::Heading, 19, WHITE)) + 18);
    float total = gw + 10 + lw;
    Rectangle area{x - total - 6, bar.y + 8, total + 12, h - 16};
    bool hov = u.hovered(area);
    if (hov) draw::rounded(area, 6, Color{255, 255, 255, 18});
    keyGlyph({x - total, bar.y + (h - 34) / 2, gw, 34}, it->action, pad);
    drawTextBox(utf8::upper(it->label), {x - lw, bar.y, lw, h}, ts(Face::Heading, 24, hov ? theme::lime : theme::textSoft), HAlign::Left);
    if (u.interactive() && u.clicked(wid("hint", static_cast<int>(it->action)), area)) u.in().inject(it->action);
    x -= total + 40;
  }
}

void header(std::string_view title, std::string_view subtitle, std::string_view right) {
  float x = theme::margin, y = 44;
  draw::slanted({x, y + 6, 14, 74}, 4, theme::lime);
  drawTextBox(utf8::upper(title), {x + 34, y - 4, 1100, 64}, ts(Face::Display, 62, theme::text), HAlign::Left, VAlign::Middle, 40);
  if (!subtitle.empty())
    drawTextBox(utf8::upper(subtitle), {x + 36, y + 58, 1100, 30}, ts(Face::Label, 24, theme::limeText), HAlign::Left);
  if (!right.empty())
    drawTextBox(right, {canvas::kWidth - theme::margin - 700, y + 6, 700, 40}, ts(Face::Heading, 28, theme::textSoft), HAlign::Right);
  draw::glowLine({x, y + 104}, {canvas::kWidth - theme::margin, y + 104}, 1.0f, Color{76, 141, 255, 70}, 0.5f);
}

void loadingSpinner(Vector2 c, float radius, Color col) {
  float t = static_cast<float>(GetTime());
  float start = std::fmod(t * 360.0f, 360.0f);
  draw::ring(c, radius - 4, radius, theme::withAlpha(col, 0.2f));
  draw::ring(c, radius - 4, radius, col, start, start + 100);
}

}  // namespace rsf::widgets
