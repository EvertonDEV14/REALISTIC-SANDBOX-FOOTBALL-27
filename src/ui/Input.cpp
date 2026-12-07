#include "ui/Input.hpp"

#include <cmath>

#include "core/Utf8.hpp"
#include "graphics/Canvas.hpp"

namespace rsf {

namespace {
constexpr float kRepeatDelay = 0.35f;
constexpr float kRepeatRate = 0.07f;
bool repeats(Action a) {
  return a == Action::Up || a == Action::Down || a == Action::Left || a == Action::Right || a == Action::PrevPage ||
         a == Action::NextPage;
}
}  // namespace

bool Input::rawPressedKey(Action a) const {
  bool txt = textMode_;
  switch (a) {
    case Action::Up: return IsKeyPressed(KEY_UP) || (!txt && IsKeyPressed(KEY_W));
    case Action::Down: return IsKeyPressed(KEY_DOWN) || (!txt && IsKeyPressed(KEY_S));
    case Action::Left: return (!txt && (IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_A)));
    case Action::Right: return (!txt && (IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_D)));
    case Action::Confirm: return IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) || (!txt && IsKeyPressed(KEY_SPACE));
    case Action::Back: return IsKeyPressed(KEY_ESCAPE) || (!txt && IsKeyPressed(KEY_BACKSPACE));
    case Action::PrevTab: return !txt && IsKeyPressed(KEY_Q);
    case Action::NextTab: return !txt && IsKeyPressed(KEY_E);
    case Action::Option: return !txt && IsKeyPressed(KEY_R);
    case Action::Special: return !txt && IsKeyPressed(KEY_F);
    case Action::PrevPage: return IsKeyPressed(KEY_PAGE_UP);
    case Action::NextPage: return IsKeyPressed(KEY_PAGE_DOWN);
    case Action::Menu: return !txt && IsKeyPressed(KEY_TAB);
    default: return false;
  }
}

bool Input::rawPressedPad(Action a) const {
  if (gamepad_ < 0) return false;
  int g = gamepad_;
  switch (a) {
    case Action::Up: return IsGamepadButtonPressed(g, GAMEPAD_BUTTON_LEFT_FACE_UP);
    case Action::Down: return IsGamepadButtonPressed(g, GAMEPAD_BUTTON_LEFT_FACE_DOWN);
    case Action::Left: return IsGamepadButtonPressed(g, GAMEPAD_BUTTON_LEFT_FACE_LEFT);
    case Action::Right: return IsGamepadButtonPressed(g, GAMEPAD_BUTTON_LEFT_FACE_RIGHT);
    case Action::Confirm: return IsGamepadButtonPressed(g, GAMEPAD_BUTTON_RIGHT_FACE_DOWN);
    case Action::Back: return IsGamepadButtonPressed(g, GAMEPAD_BUTTON_RIGHT_FACE_RIGHT);
    case Action::Option: return IsGamepadButtonPressed(g, GAMEPAD_BUTTON_RIGHT_FACE_LEFT);
    case Action::Special: return IsGamepadButtonPressed(g, GAMEPAD_BUTTON_RIGHT_FACE_UP);
    case Action::PrevTab: return IsGamepadButtonPressed(g, GAMEPAD_BUTTON_LEFT_TRIGGER_1);
    case Action::NextTab: return IsGamepadButtonPressed(g, GAMEPAD_BUTTON_RIGHT_TRIGGER_1);
    case Action::PrevPage: return IsGamepadButtonPressed(g, GAMEPAD_BUTTON_LEFT_TRIGGER_2);
    case Action::NextPage: return IsGamepadButtonPressed(g, GAMEPAD_BUTTON_RIGHT_TRIGGER_2);
    case Action::Menu: return IsGamepadButtonPressed(g, GAMEPAD_BUTTON_MIDDLE_RIGHT);
    default: return false;
  }
}

bool Input::rawDown(Action a) const {
  bool txt = textMode_;
  bool k = false;
  switch (a) {
    case Action::Up: k = IsKeyDown(KEY_UP) || (!txt && IsKeyDown(KEY_W)); break;
    case Action::Down: k = IsKeyDown(KEY_DOWN) || (!txt && IsKeyDown(KEY_S)); break;
    case Action::Left: k = !txt && (IsKeyDown(KEY_LEFT) || IsKeyDown(KEY_A)); break;
    case Action::Right: k = !txt && (IsKeyDown(KEY_RIGHT) || IsKeyDown(KEY_D)); break;
    case Action::PrevPage: k = IsKeyDown(KEY_PAGE_UP); break;
    case Action::NextPage: k = IsKeyDown(KEY_PAGE_DOWN); break;
    default: break;
  }
  if (k) return true;
  if (gamepad_ < 0) return false;
  int g = gamepad_;
  float ax = GetGamepadAxisMovement(g, GAMEPAD_AXIS_LEFT_X), ay = GetGamepadAxisMovement(g, GAMEPAD_AXIS_LEFT_Y);
  switch (a) {
    case Action::Up: return IsGamepadButtonDown(g, GAMEPAD_BUTTON_LEFT_FACE_UP) || ay < -0.55f;
    case Action::Down: return IsGamepadButtonDown(g, GAMEPAD_BUTTON_LEFT_FACE_DOWN) || ay > 0.55f;
    case Action::Left: return IsGamepadButtonDown(g, GAMEPAD_BUTTON_LEFT_FACE_LEFT) || ax < -0.55f;
    case Action::Right: return IsGamepadButtonDown(g, GAMEPAD_BUTTON_LEFT_FACE_RIGHT) || ax > 0.55f;
    case Action::PrevPage: return IsGamepadButtonDown(g, GAMEPAD_BUTTON_LEFT_TRIGGER_2);
    case Action::NextPage: return IsGamepadButtonDown(g, GAMEPAD_BUTTON_RIGHT_TRIGGER_2);
    default: return false;
  }
}

void Input::update(float dt) {
  textMode_ = textModeNext_;
  consumed_.fill(false);
  mouseConsumed_ = false;
  wheelConsumed_ = false;
  gamepad_ = -1;
  for (int i = 0; i < 4; ++i)
    if (IsGamepadAvailable(i)) {
      gamepad_ = i;
      break;
    }

  for (int i = 0; i < kActionCount; ++i) {
    Action a = static_cast<Action>(i);
    bool key = rawPressedKey(a), pad = rawPressedPad(a);
    bool p = key || pad || injected_[i];
    if (key) device_ = Device::Keyboard;
    if (pad) device_ = Device::Gamepad;
    injected_[i] = false;
    bool down = repeats(a) ? rawDown(a) : false;
    // Stick directions behave like buttons (edge detection).
    if (repeats(a) && i < 4 && gamepad_ >= 0) {
      float ax = GetGamepadAxisMovement(gamepad_, GAMEPAD_AXIS_LEFT_X), ay = GetGamepadAxisMovement(gamepad_, GAMEPAD_AXIS_LEFT_Y);
      bool stick = (a == Action::Up && ay < -0.55f) || (a == Action::Down && ay > 0.55f) || (a == Action::Left && ax < -0.55f) ||
                   (a == Action::Right && ax > 0.55f);
      if (stick && !stickPrev_[static_cast<size_t>(i)]) {
        p = true;
        device_ = Device::Gamepad;
      }
      stickPrev_[static_cast<size_t>(i)] = stick;
    }
    if (repeats(a)) {
      if (down) {
        holdTime_[i] += dt;
        if (holdTime_[i] > kRepeatDelay) {
          repeatTimer_[i] += dt;
          if (repeatTimer_[i] >= kRepeatRate) {
            repeatTimer_[i] = 0;
            p = true;
          }
        }
      } else {
        holdTime_[i] = 0;
        repeatTimer_[i] = 0;
      }
    }
    pressed_[i] = p;
    held_[i] = down || p;
  }

  Vector2 m = canvas::toVirtual(GetMousePosition());
  mouseMoved_ = (lastMouse_.x >= 0) && (std::fabs(m.x - lastMouse_.x) > 0.5f || std::fabs(m.y - lastMouse_.y) > 0.5f);
  lastMouse_ = m;
  mouse_ = m;
  mousePressed_ = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
  mouseReleased_ = IsMouseButtonReleased(MOUSE_BUTTON_LEFT);
  mouseDown_ = IsMouseButtonDown(MOUSE_BUTTON_LEFT);
  rightPressed_ = IsMouseButtonPressed(MOUSE_BUTTON_RIGHT);
  wheel_ = GetMouseWheelMove();
  if (mouseMoved_ || mousePressed_ || wheel_ != 0) device_ = Device::Mouse;

  typed_.clear();
  backspace_ = enter_ = escape_ = paste_ = false;
  if (textMode_) {
    for (int c = GetCharPressed(); c > 0; c = GetCharPressed()) utf8::append(typed_, static_cast<char32_t>(c));
    bool bs = IsKeyDown(KEY_BACKSPACE);
    if (IsKeyPressed(KEY_BACKSPACE)) {
      backspace_ = true;
      backspaceHold_ = 0;
      backspaceRepeat_ = 0;
    } else if (bs) {
      backspaceHold_ += dt;
      if (backspaceHold_ > kRepeatDelay && (backspaceRepeat_ += dt) > 0.05f) {
        backspace_ = true;
        backspaceRepeat_ = 0;
      }
    }
    enter_ = IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER);
    escape_ = IsKeyPressed(KEY_ESCAPE);
    paste_ = (IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL)) && IsKeyPressed(KEY_V);
  } else {
    while (GetCharPressed() > 0) {
    }
  }
}

void Input::consumeAll() {
  consumed_.fill(true);
  mouseConsumed_ = true;
  wheelConsumed_ = true;
}

std::vector<std::string> Input::takeDroppedFiles() {
  std::vector<std::string> out;
  if (!IsFileDropped()) return out;
  FilePathList list = LoadDroppedFiles();
  for (unsigned i = 0; i < list.count; ++i) out.emplace_back(list.paths[i]);
  UnloadDroppedFiles(list);
  return out;
}

const char* Input::keyLabel(Action a) {
  switch (a) {
    case Action::Up: return "\xE2\x86\x91";
    case Action::Down: return "\xE2\x86\x93";
    case Action::Left: return "\xE2\x86\x90";
    case Action::Right: return "\xE2\x86\x92";
    case Action::Confirm: return "Enter";
    case Action::Back: return "Esc";
    case Action::PrevTab: return "Q";
    case Action::NextTab: return "E";
    case Action::Option: return "R";
    case Action::Special: return "F";
    case Action::PrevPage: return "PgUp";
    case Action::NextPage: return "PgDn";
    case Action::Menu: return "Tab";
    default: return "";
  }
}

const char* Input::gamepadLabel(Action a) {
  switch (a) {
    case Action::Confirm: return "A";
    case Action::Back: return "B";
    case Action::Option: return "X";
    case Action::Special: return "Y";
    case Action::PrevTab: return "LB";
    case Action::NextTab: return "RB";
    case Action::PrevPage: return "LT";
    case Action::NextPage: return "RT";
    case Action::Menu: return "Start";
    default: return "";
  }
}

}  // namespace rsf
