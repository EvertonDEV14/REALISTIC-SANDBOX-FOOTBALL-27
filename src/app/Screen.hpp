#pragma once
#include <string_view>

#include "graphics/Background.hpp"
#include "ui/Ui.hpp"

namespace rsf {

class App;

// A full page of the game (menus, editors, hubs). Screens are immediate-mode:
// frame() handles input and draws on the virtual 1920x1080 canvas.
class Screen {
 public:
  virtual ~Screen() = default;
  virtual const char* name() const = 0;
  // Called when the screen becomes the top of the stack (pushed or returned to).
  virtual void onEnter(App&) {}
  // Called when another screen covers it or before it is removed.
  virtual void onLeave(App&) {}
  virtual void frame(App& app) = 0;
  virtual Backdrop backdrop() const { return Backdrop::Menu; }
  // Optional hooks for real-time screens (the match): update() runs every
  // frame before drawing (simulation, camera), drawWorld() draws over the
  // whole window before the 2D canvas (3D scene). Screens that draw a world
  // usually return Backdrop::None.
  virtual void update(App&, float /*dt*/) {}
  virtual void drawWorld(App&) {}
  // Automation hook of the screenshot tour (e.g. "tab", 2): switches views
  // the way the player would. Returns false for unknown commands.
  virtual bool tourCommand(std::string_view /*name*/, int /*value*/) { return false; }

  WidgetId savedFocus = 0;  // restored when returning to this screen
};

}  // namespace rsf
