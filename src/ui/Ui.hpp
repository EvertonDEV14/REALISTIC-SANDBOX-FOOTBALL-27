#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "raylib.h"
#include "ui/Input.hpp"

namespace rsf {

using WidgetId = uint64_t;
WidgetId wid(std::string_view key);
WidgetId wid(std::string_view key, int index);
WidgetId wid(WidgetId parent, int index);

enum class Cue : uint8_t { Navigate, Confirm, Back, Error, Toggle };

// Immediate-mode UI context: focus (shared by mouse, keyboard and gamepad),
// spatial navigation between focusable widgets, modal layers, clipping and
// scroll regions.
class Ui {
 public:
  void beginFrame(Input& input, float dt, float time, int modalDepth);
  void endFrame();

  Input& in() { return *input_; }
  float dt() const { return dt_; }
  float time() const { return time_; }

  // Modal layers: the screen draws in layer 0; dialogs push layers above.
  void pushLayer();
  void popLayer();
  bool interactive() const { return layer_ == topLayer_ && enabled_; }
  void setEnabled(bool on) { enabled_ = on; }  // e.g. during screen transitions

  // Focus
  bool focusable(WidgetId id, Rectangle r, bool navigable = true);  // returns focused
  bool isFocused(WidgetId id) const { return focus() == id; }
  WidgetId focus() const;
  void setFocus(WidgetId id);
  WidgetId focusOf(int layer) const;
  void setFocusOf(int layer, WidgetId id);
  void setDefaultFocus(WidgetId id);  // used when nothing valid is focused
  Rectangle focusRect() const { return focusRect_; }

  // Mouse helpers (respect clipping and modal layers)
  bool hovered(Rectangle r) const;
  bool pressedOn(WidgetId id, Rectangle r);   // mouse button went down on r
  bool clicked(WidgetId id, Rectangle r);     // released on r after pressing on it
  bool activated(WidgetId id, Rectangle r);   // click or Confirm while focused
  bool dragging(WidgetId id) const { return dragId_ == id && input_->mouseDown(); }
  void cancelPress() { pressedId_ = dragId_ = 0; }  // the press became a drag handled by the screen

  // Clipping (mirrors canvas clipping for hit testing)
  void pushClip(Rectangle r);
  void popClip();
  Rectangle clip() const;

  // Scroll regions: keeps the focused widget visible.
  void beginScrollRegion(WidgetId id, Rectangle view, float& scroll, float contentHeight);
  void endScrollRegion();

  void tooltip(std::string text) { tooltip_ = std::move(text); }
  const std::string& pendingTooltip() const { return tooltip_; }

  std::function<void(Cue)> onCue;
  void cue(Cue c) {
    if (onCue) onCue(c);
  }

 private:
  struct Focusable {
    WidgetId id;
    Rectangle rect;
    int layer;
    bool navigable;
    WidgetId region;
  };
  struct Region {
    WidgetId id;
    Rectangle view;
    float* scroll;
    float content;
  };
  Input* input_ = nullptr;
  float dt_ = 0, time_ = 0;
  int layer_ = 0, topLayer_ = 0;
  bool enabled_ = true;
  std::vector<WidgetId> focus_{0};  // per layer
  std::vector<WidgetId> defaultFocus_{0};
  std::vector<Focusable> items_, prevItems_;
  Rectangle focusRect_{0, 0, 0, 0};
  WidgetId pressedId_ = 0, dragId_ = 0;
  std::vector<Rectangle> clips_;
  std::vector<Region> regions_;
  std::vector<WidgetId> regionStack_;
  std::string tooltip_;
};

Ui& ui();

}  // namespace rsf
