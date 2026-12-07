#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "raylib.h"

namespace rsf {

// Abstract actions so every screen works with keyboard, mouse and gamepad.
enum class Action : uint8_t {
  Up, Down, Left, Right,
  Confirm, Back,
  PrevTab, NextTab,   // Q / E   - LB / RB
  Option, Special,    // R / F   - X / Y
  PrevPage, NextPage, // PgUp / PgDn - LT / RT
  Menu,               // Tab     - Start
  Count
};
inline constexpr int kActionCount = static_cast<int>(Action::Count);

enum class Device : uint8_t { Keyboard, Mouse, Gamepad };

class Input {
 public:
  void update(float dt);
  bool pressed(Action a) const { return pressed_[idx(a)] && !consumed_[idx(a)]; }
  bool held(Action a) const { return held_[idx(a)]; }
  void consume(Action a) { consumed_[idx(a)] = true; }
  void consumeAll();
  void inject(Action a) { injected_[idx(a)] = true; }  // e.g. clicking a hint

  Device device() const { return device_; }
  bool gamepadConnected() const { return gamepad_ >= 0; }

  Vector2 mouse() const { return mouse_; }
  bool mouseMoved() const { return mouseMoved_; }
  bool mousePressed() const { return mousePressed_ && !mouseConsumed_; }
  bool mouseReleased() const { return mouseReleased_ && !mouseConsumed_; }
  bool mouseDown() const { return mouseDown_; }
  bool rightPressed() const { return rightPressed_ && !mouseConsumed_; }
  void consumeMouse() { mouseConsumed_ = true; }
  float wheel() const { return wheelConsumed_ ? 0.0f : wheel_; }
  void consumeWheel() { wheelConsumed_ = true; }

  // Text entry: while enabled, letters do not trigger actions.
  void setTextMode(bool on) { textModeNext_ = on; }
  bool textMode() const { return textMode_; }
  const std::string& typed() const { return typed_; }
  bool backspace() const { return backspace_; }
  bool enterPressed() const { return enter_; }
  bool escapePressed() const { return escape_; }
  bool pastePressed() const { return paste_; }

  std::vector<std::string> takeDroppedFiles();  // UTF-8 paths

  static const char* keyLabel(Action a);      // "Enter", "Esc", "Q"...
  static const char* gamepadLabel(Action a);  // "A", "B", "LB"...

 private:
  static int idx(Action a) { return static_cast<int>(a); }
  bool rawDown(Action a) const;
  bool rawPressedKey(Action a) const;
  bool rawPressedPad(Action a) const;

  std::array<bool, kActionCount> pressed_{}, held_{}, consumed_{}, injected_{};
  std::array<float, kActionCount> holdTime_{}, repeatTimer_{};
  Device device_ = Device::Keyboard;
  int gamepad_ = -1;
  Vector2 mouse_{0, 0}, lastMouse_{-1, -1};
  bool mouseMoved_ = false, mousePressed_ = false, mouseReleased_ = false, mouseDown_ = false, rightPressed_ = false;
  bool mouseConsumed_ = false, wheelConsumed_ = false;
  float wheel_ = 0;
  bool textMode_ = false, textModeNext_ = false;
  std::string typed_;
  bool backspace_ = false, enter_ = false, escape_ = false, paste_ = false;
  float backspaceHold_ = 0, backspaceRepeat_ = 0;
  std::array<bool, 4> stickPrev_{};
};

}  // namespace rsf
