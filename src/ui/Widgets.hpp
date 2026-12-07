#pragma once
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "graphics/Icons.hpp"
#include "graphics/Text.hpp"
#include "raylib.h"
#include "ui/Ui.hpp"

namespace rsf::widgets {

// Global presentation hooks set by the application.
void setGamepadHints(bool on);
bool gamepadHints();
void setNotifier(std::function<void(const std::string&)> notify);  // shows a toast
// Called by the application around each frame (text editing bookkeeping).
void beginFrame();
void endFrame();
void cancelEditing();

enum class Style { Primary, Secondary, Ghost, Danger };

struct ButtonOpts {
  Style style = Style::Secondary;
  Icon icon = Icon::None;
  bool enabled = true;
  std::string disabledReason;  // shown when a disabled button is pressed
  float textSize = 26.0f;
  HAlign align = HAlign::Center;
};

// Returns true when activated (click / Enter / A).
bool button(WidgetId id, Rectangle r, std::string_view label, const ButtonOpts& o = {});
// Large menu tile with icon, title and subtitle.
bool tile(WidgetId id, Rectangle r, std::string_view title, std::string_view subtitle, Icon icon, bool enabled = true,
          std::string_view badge = {}, std::string_view disabledReason = {});
// "< value >" selector. Returns -1 / +1 when changed.
// Same look as button() but only reacts to the mouse (never takes keyboard focus).
bool flatButton(WidgetId id, Rectangle r, std::string_view label, const ButtonOpts& o = {});
// Big main-menu tile: title at the top left and a large faded icon.
bool menuTile(WidgetId id, Rectangle r, std::string_view title, Icon icon, bool enabled = true,
              std::string_view disabledReason = {});
int selector(WidgetId id, Rectangle r, std::string_view label, std::string_view value, bool enabled = true);
bool toggle(WidgetId id, Rectangle r, std::string_view label, bool& value);
bool slider(WidgetId id, Rectangle r, std::string_view label, float& value, float min, float max, float step,
            std::string_view valueText);
// Text field: activates editing on click/Enter, commits on Enter, cancels on Esc.
bool textField(WidgetId id, Rectangle r, std::string& text, std::string_view placeholder, size_t maxChars = 40,
               bool enabled = true);
bool isEditingText();
// Tab bar with Q/E (LB/RB) switching. Returns true when the tab changed.
bool tabs(WidgetId id, Rectangle r, const std::vector<std::string>& labels, int& active,
          const std::vector<int>& badges = {});

struct ListState {
  int selected = 0;
  float scroll = 0;
};
struct ListResult {
  bool changed = false;
  int activated = -1;
};
// Virtualized list. `drawRow(index, rowRect, selected, focused)`.
ListResult list(WidgetId id, Rectangle r, int count, float rowHeight, ListState& st,
                const std::function<void(int, Rectangle, bool, bool)>& drawRow, bool wrapSelectionToFocus = true);
void scrollbar(Rectangle track, float scroll, float content, float view);

// Visual helpers
void panel(Rectangle r, bool highlight = false);
void card(Rectangle r, Color fill, float radius = 10.0f);
void sectionTitle(Rectangle r, std::string_view title, std::string_view right = {});
void ratingBox(Rectangle r, int value, std::string_view caption = "OVR", bool lime = false);
void ratingPill(Rectangle r, int value);
void statBar(Rectangle r, std::string_view label, int value, bool showValue = true);
void progressBar(Rectangle r, float t, Color fill, Color back);
void stars(Rectangle r, float value, Color on, Color off);
void badge(Rectangle r, std::string_view text, Color fill, Color textColor);
void keyGlyph(Rectangle r, Action a, bool gamepad);

struct Hint {
  Action action;
  std::string label;
};
// Bottom bar with input hints; clicking a hint triggers its action.
void hintBar(const std::vector<Hint>& hints);
// Standard screen header (title, subtitle, optional right-side info).
void header(std::string_view title, std::string_view subtitle, std::string_view right = {});
void loadingSpinner(Vector2 center, float radius, Color c);

}  // namespace rsf::widgets
