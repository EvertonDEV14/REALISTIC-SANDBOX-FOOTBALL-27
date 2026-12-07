// TEMPORARY development stubs - replaced by the real screens.
#include "app/App.hpp"
#include "career/CareerMenuScreen.hpp"
#include "customization/CustomizeMenuScreen.hpp"
#include "customization/MediaManagerScreen.hpp"
#include "ui/Widgets.hpp"
namespace rsf {
namespace {
class Stub : public Screen {
 public:
  const char* name() const override { return "stub"; }
  void frame(App& app) override {
    widgets::header("Em desenvolvimento", "");
    if (ui().interactive() && ui().in().pressed(Action::Back)) app.pop();
  }
};
}  // namespace
std::unique_ptr<Screen> makeCareerMenuScreen() { return std::make_unique<Stub>(); }
std::unique_ptr<Screen> makeCareerHubScreen(const std::string&) { return std::make_unique<Stub>(); }
std::unique_ptr<Screen> makeCustomizeMenuScreen() { return std::make_unique<Stub>(); }
std::unique_ptr<Screen> makeMediaManagerScreen(MediaManagerTab) { return std::make_unique<Stub>(); }
}  // namespace rsf
