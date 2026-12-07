#pragma once
#include <functional>
#include <memory>
#include <string>

#include "app/Screen.hpp"

namespace rsf {

// Full-screen progress page for work spread over several frames (data
// loading, career creation). The step function runs with a small time budget
// per frame so the window never freezes.
class LoadingScreen : public Screen {
 public:
  using StepFn = std::function<bool(App&, float& progress, std::string& stage)>;  // true when finished
  using DoneFn = std::function<void(App&)>;

  LoadingScreen(std::string title, StepFn step, DoneFn done, bool bigLogo);
  const char* name() const override { return "loading"; }
  void frame(App& app) override;
  Backdrop backdrop() const override { return Backdrop::Calm; }

 private:
  std::string title_;
  StepFn step_;
  DoneFn done_;
  bool bigLogo_;
  float progress_ = 0.0f, shown_ = 0.0f, elapsed_ = 0.0f;
  std::string stage_;
  bool finished_ = false, handedOver_ = false;
  int tip_ = 0;
};

std::unique_ptr<Screen> makeStartupLoadingScreen();

}  // namespace rsf
