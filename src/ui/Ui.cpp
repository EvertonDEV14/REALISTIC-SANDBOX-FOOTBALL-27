#include "ui/Ui.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "core/Random.hpp"
#include "graphics/Draw.hpp"

namespace rsf {

Ui& ui() {
  static Ui instance;
  return instance;
}

WidgetId wid(std::string_view key) { return hashString(key) | 1ull; }
WidgetId wid(std::string_view key, int index) { return (hashString(key) ^ (0x9E3779B97F4A7C15ull * (index + 1))) | 1ull; }
WidgetId wid(WidgetId parent, int index) { return (parent * 1099511628211ull ^ (0xC2B2AE3D27D4EB4Full * (index + 7))) | 1ull; }

void Ui::beginFrame(Input& input, float dt, float time, int modalDepth) {
  input_ = &input;
  dt_ = dt;
  time_ = time;
  layer_ = 0;
  topLayer_ = modalDepth;
  if (static_cast<int>(focus_.size()) < modalDepth + 1) {
    focus_.resize(static_cast<size_t>(modalDepth) + 1, 0);
    defaultFocus_.resize(static_cast<size_t>(modalDepth) + 1, 0);
  }
  // Forget focus of closed layers so a new dialog starts fresh.
  for (size_t i = static_cast<size_t>(modalDepth) + 1; i < focus_.size(); ++i) {
    focus_[i] = 0;
    defaultFocus_[i] = 0;
  }
  prevItems_.swap(items_);
  items_.clear();
  clips_.clear();
  regions_.clear();
  regionStack_.clear();
  tooltip_.clear();
  if (!input.mouseDown()) dragId_ = 0;
}

WidgetId Ui::focus() const { return focus_[static_cast<size_t>(std::min<int>(topLayer_, static_cast<int>(focus_.size()) - 1))]; }

void Ui::setFocus(WidgetId id) {
  size_t l = static_cast<size_t>(std::min<int>(layer_, topLayer_));
  if (l < focus_.size()) focus_[l] = id;
}

WidgetId Ui::focusOf(int layer) const {
  return layer >= 0 && layer < static_cast<int>(focus_.size()) ? focus_[static_cast<size_t>(layer)] : 0;
}

void Ui::setFocusOf(int layer, WidgetId id) {
  if (layer < 0) return;
  if (static_cast<int>(focus_.size()) <= layer) {
    focus_.resize(static_cast<size_t>(layer) + 1, 0);
    defaultFocus_.resize(static_cast<size_t>(layer) + 1, 0);
  }
  focus_[static_cast<size_t>(layer)] = id;
}

void Ui::setDefaultFocus(WidgetId id) {
  size_t l = static_cast<size_t>(layer_);
  if (l < defaultFocus_.size()) defaultFocus_[l] = id;
}

void Ui::pushLayer() { ++layer_; }
void Ui::popLayer() {
  if (layer_ > 0) --layer_;
}

void Ui::pushClip(Rectangle r) {
  if (!clips_.empty()) {
    Rectangle c = clips_.back();
    float x0 = std::max(r.x, c.x), y0 = std::max(r.y, c.y);
    float x1 = std::min(r.x + r.width, c.x + c.width), y1 = std::min(r.y + r.height, c.y + c.height);
    r = {x0, y0, std::max(0.0f, x1 - x0), std::max(0.0f, y1 - y0)};
  }
  clips_.push_back(r);
}

void Ui::popClip() {
  if (!clips_.empty()) clips_.pop_back();
}

Rectangle Ui::clip() const { return clips_.empty() ? Rectangle{-1e5f, -1e5f, 2e5f, 2e5f} : clips_.back(); }

bool Ui::hovered(Rectangle r) const {
  if (!interactive() || !input_) return false;
  Vector2 m = input_->mouse();
  return draw::inside(m, r) && draw::inside(m, clip());
}

bool Ui::focusable(WidgetId id, Rectangle r, bool navigable) {
  WidgetId region = regionStack_.empty() ? 0 : regionStack_.back();
  // Only the visible part counts for mouse hit testing; navigation uses the full rect.
  items_.push_back({id, r, layer_, navigable, region});
  if (layer_ != topLayer_ || !enabled_) return false;
  // Hovering moves the focus, except while a text field is being edited: the
  // keyboard stays with that field until the user confirms, cancels or clicks
  // somewhere else.
  if (input_->mouseMoved() && !input_->textMode() && hovered(r) && focus() != id) {
    focus_[static_cast<size_t>(layer_)] = id;
  }
  if (focus() == id) focusRect_ = r;
  return focus() == id;
}

bool Ui::pressedOn(WidgetId id, Rectangle r) {
  if (input_->mousePressed() && hovered(r)) {
    pressedId_ = id;
    dragId_ = id;
    setFocus(id);
    return true;
  }
  return false;
}

bool Ui::clicked(WidgetId id, Rectangle r) {
  pressedOn(id, r);
  if (input_->mouseReleased() && pressedId_ == id) {
    pressedId_ = 0;
    if (hovered(r)) {
      input_->consumeMouse();
      return true;
    }
  }
  return false;
}

bool Ui::activated(WidgetId id, Rectangle r) {
  if (!interactive()) return false;
  if (clicked(id, r)) return true;
  if (isFocused(id) && input_->pressed(Action::Confirm)) {
    input_->consume(Action::Confirm);
    return true;
  }
  return false;
}

void Ui::beginScrollRegion(WidgetId id, Rectangle view, float& scroll, float contentHeight) {
  regions_.push_back({id, view, &scroll, contentHeight});
  regionStack_.push_back(id);
  pushClip(view);
  float maxScroll = std::max(0.0f, contentHeight - view.height);
  if (hovered(view) && input_->wheel() != 0) {
    scroll -= input_->wheel() * 80.0f;
    input_->consumeWheel();
  }
  scroll = std::clamp(scroll, 0.0f, maxScroll);
}

void Ui::endScrollRegion() {
  popClip();
  if (!regionStack_.empty()) regionStack_.pop_back();
}

void Ui::endFrame() {
  if (!enabled_ || !input_) return;
  const int layer = topLayer_;
  std::vector<const Focusable*> cands;
  for (const auto& f : items_)
    if (f.layer == layer) cands.push_back(&f);
  size_t li = static_cast<size_t>(layer);
  WidgetId& cur = focus_[li];
  const Focusable* current = nullptr;
  for (auto* c : cands)
    if (c->id == cur) current = c;
  if (!current) {
    // Focus vanished (or first frame): default or first navigable widget.
    for (auto* c : cands)
      if (c->id == defaultFocus_[li]) current = c;
    if (!current)
      for (auto* c : cands)
        if (c->navigable) {
          current = c;
          break;
        }
    cur = current ? current->id : 0;
    if (!current) return;
  }
  // Spatial navigation
  Action dirs[4] = {Action::Up, Action::Down, Action::Left, Action::Right};
  for (Action a : dirs) {
    if (!input_->pressed(a)) continue;
    const Rectangle& r = current->rect;
    float cx = r.x + r.width * 0.5f, cy = r.y + r.height * 0.5f;
    const Focusable* best = nullptr;
    float bestCost = std::numeric_limits<float>::max();
    for (auto* c : cands) {
      if (c == current || !c->navigable) continue;
      const Rectangle& q = c->rect;
      float qx = q.x + q.width * 0.5f, qy = q.y + q.height * 0.5f;
      float primary, ortho;
      if (a == Action::Up || a == Action::Down) {
        primary = (a == Action::Up) ? (r.y - (q.y + q.height)) : (q.y - (r.y + r.height));
        if ((a == Action::Up && qy >= cy - 1) || (a == Action::Down && qy <= cy + 1)) continue;
        float overlap = std::min(r.x + r.width, q.x + q.width) - std::max(r.x, q.x);
        ortho = overlap > 0 ? 0 : std::fabs(qx - cx);
      } else {
        primary = (a == Action::Left) ? (r.x - (q.x + q.width)) : (q.x - (r.x + r.width));
        if ((a == Action::Left && qx >= cx - 1) || (a == Action::Right && qx <= cx + 1)) continue;
        float overlap = std::min(r.y + r.height, q.y + q.height) - std::max(r.y, q.y);
        ortho = overlap > 0 ? 0 : std::fabs(qy - cy);
      }
      float cost = std::max(primary, -20.0f) + ortho * 2.5f;
      if (cost < bestCost) {
        bestCost = cost;
        best = c;
      }
    }
    if (best) {
      cur = best->id;
      focusRect_ = best->rect;
      cue(Cue::Navigate);
      // Bring into view when inside a scroll region.
      for (auto& reg : regions_) {
        if (reg.id != best->region) continue;
        const Rectangle& q = best->rect;
        float margin = 24.0f;
        if (q.y < reg.view.y) *reg.scroll -= (reg.view.y - q.y) + margin;
        else if (q.y + q.height > reg.view.y + reg.view.height)
          *reg.scroll += (q.y + q.height) - (reg.view.y + reg.view.height) + margin;
        *reg.scroll = std::clamp(*reg.scroll, 0.0f, std::max(0.0f, reg.content - reg.view.height));
      }
    }
    input_->consume(a);
    break;
  }
}

}  // namespace rsf
