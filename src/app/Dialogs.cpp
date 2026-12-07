#include "app/Dialogs.hpp"

#include <algorithm>
#include <cmath>

#include "app/App.hpp"
#include "core/Random.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "graphics/Canvas.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"

namespace rsf {

Rectangle drawDialogFrame(float width, float height, std::string_view title, Icon icon, Color accent) {
  Rectangle v = canvas::visibleArea();
  draw::rect(v, Color{2, 4, 12, 200});
  Rectangle r{(canvas::kWidth - width) * 0.5f, (canvas::kHeight - height) * 0.5f, width, height};
  draw::shadow(r, 14, 36, Color{0, 0, 0, 210});
  draw::rounded(r, 14, theme::panelSolid);
  draw::gradientV({r.x + 2, r.y + 2, r.width - 4, 120}, Color{76, 141, 255, 30}, Color{76, 141, 255, 0});
  draw::roundedOutline(r, 14, 1.5f, Color{255, 255, 255, 34});
  draw::slanted({r.x + 40, r.y + 38, 10, 52}, 4, accent);
  float x = r.x + 66;
  if (icon != Icon::None) {
    drawIcon(icon, {x, r.y + 42, 44, 44}, accent);
    x += 60;
  }
  drawTextBox(utf8::upper(title), {x, r.y + 32, r.x + r.width - 40 - x, 64}, ts(Face::Display, 50, theme::text), HAlign::Left,
              VAlign::Middle, 30);
  return {r.x + 48, r.y + 120, r.width - 96, r.height - 160};
}

MessageDialog::MessageDialog(std::string title, std::string body, std::vector<DialogChoice> choices, Icon icon, Color accent,
                             int defaultChoice)
    : title_(std::move(title)), body_(std::move(body)), choices_(std::move(choices)), icon_(icon), accent_(accent),
      default_(defaultChoice) {
  if (choices_.empty()) choices_.push_back({"OK", widgets::Style::Primary, nullptr, true});
  base_ = wid(makeUniqueId("dlg"));
}

bool MessageDialog::frame(App& app) {
  Ui& u = ui();
  const float width = 1000.0f;
  TextStyle bodyStyle = ts(Face::Body, 27, theme::textSoft);
  float bodyH = std::min(520.0f, wrappedHeight(body_, width - 96, bodyStyle, 1.35f));
  float height = 120 + bodyH + 40 + 72 + 48;
  Rectangle c = drawDialogFrame(width, height, title_, icon_, accent_);
  drawWrapped(body_, {c.x, c.y, c.width, bodyH + 4}, bodyStyle, 1.35f);

  int chosen = -1;
  int n = static_cast<int>(choices_.size());
  float bw = std::min(300.0f, (c.width - (n - 1) * 16.0f) / n);
  float x = c.x + c.width - n * bw - (n - 1) * 16.0f;
  float y = c.y + c.height - 72 + 8;
  for (int i = 0; i < n; ++i) {
    WidgetId id = wid(base_, i);
    if (first_ && i == default_) {
      u.setDefaultFocus(id);
      u.setFocus(id);
    }
    widgets::ButtonOpts o;
    o.style = choices_[static_cast<size_t>(i)].style;
    if (widgets::button(id, {x + i * (bw + 16), y, bw, 64}, choices_[static_cast<size_t>(i)].label, o)) chosen = i;
  }
  first_ = false;

  if (countdown_ > 0) {
    countdown_ -= u.dt();
    int secs = static_cast<int>(std::ceil(std::max(0.0f, countdown_)));
    drawTextBox(str::fmt(countdownFormat_.c_str(), secs), {c.x, y, c.width - n * (bw + 16), 64},
                ts(Face::Heading, 26, theme::warning), HAlign::Left);
    if (countdown_ <= 0) {
      for (int i = 0; i < n; ++i)
        if (choices_[static_cast<size_t>(i)].cancel) chosen = i;
      if (chosen < 0) chosen = n - 1;
    }
  }
  if (chosen < 0 && u.interactive() && u.in().pressed(Action::Back)) {
    u.in().consume(Action::Back);
    for (int i = 0; i < n; ++i)
      if (choices_[static_cast<size_t>(i)].cancel) chosen = i;
    if (chosen < 0 && n == 1) chosen = 0;
    if (chosen >= 0) u.cue(Cue::Back);
  }
  if (chosen >= 0) {
    auto action = choices_[static_cast<size_t>(chosen)].action;
    if (action) action();
    (void)app;
    return false;
  }
  return true;
}

}  // namespace rsf
