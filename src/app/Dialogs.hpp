#pragma once
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "graphics/Icons.hpp"
#include "raylib.h"
#include "ui/Widgets.hpp"

namespace rsf {

class App;

// Modal window drawn above the current screen in its own UI layer.
class Dialog {
 public:
  virtual ~Dialog() = default;
  // Handles input and draws. Return false to close the dialog.
  virtual bool frame(App& app) = 0;
};

struct DialogChoice {
  std::string label;
  widgets::Style style = widgets::Style::Secondary;
  std::function<void()> action;  // optional
  bool cancel = false;           // triggered by Esc / B
};

// Title, message and buttons (confirmations, errors, information).
class MessageDialog : public Dialog {
 public:
  MessageDialog(std::string title, std::string body, std::vector<DialogChoice> choices, Icon icon, Color accent,
                int defaultChoice = 0);
  bool frame(App& app) override;

  // Optional countdown that triggers the cancel choice (e.g. reverting video settings).
  void setCountdown(float seconds, std::string format) {
    countdown_ = seconds;
    countdownFormat_ = std::move(format);
  }

 private:
  std::string title_, body_;
  std::vector<DialogChoice> choices_;
  Icon icon_;
  Color accent_;
  int default_;
  float countdown_ = 0.0f;
  std::string countdownFormat_;
  bool first_ = true;
  WidgetId base_;
};

// Dims the screen, draws the dialog card and returns its content area.
Rectangle drawDialogFrame(float width, float height, std::string_view title, Icon icon, Color accent);

}  // namespace rsf
