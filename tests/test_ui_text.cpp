// Text fields: selecting a field must start editing and keep it while the
// user types (regression: the edit was cancelled in the same frame it began).
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>

#include "TestFramework.hpp"
#include "graphics/Canvas.hpp"
#include "graphics/Fonts.hpp"
#include "raylib.h"
#include "ui/Input.hpp"
#include "ui/Ui.hpp"
#include "ui/Widgets.hpp"

using namespace rsf;

namespace {

// raylib 5.5 does not stop when it cannot open a window (it crashes right
// after), so only try when there is a display: X11 on Linux; Windows always
// has a desktop (under Wine, run the tests with an X display).
bool displayAvailable() {
#if defined(_WIN32) || defined(__APPLE__)
  return true;
#else
  const char* d = std::getenv("DISPLAY");
  return d && *d;
#endif
}

// Hidden window with the game's fonts, so the real widgets can be drawn. It is
// opened once and shared by every interface test of the run: X servers such as
// Xvfb reset when their last client disconnects, so opening a new window right
// after closing one can fail. Returns false when there is no display (the test
// is then skipped).
enum class UiWindow { NoDisplay, Ready, FontsFailed };

bool openUiWindow() {
  static const UiWindow state = [] {
    if (!displayAvailable()) return UiWindow::NoDisplay;
    SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(960, 540, "rsf27-test-ui");
    if (!IsWindowReady()) return UiWindow::NoDisplay;
    std::string err;
    if (!Fonts::init(rsftest::root() / "assets" / "fonts", &err)) {
      std::printf("    fontes: %s\n", err.c_str());
      CloseWindow();
      return UiWindow::FontsFailed;
    }
    std::atexit([] {
      Fonts::shutdown();
      CloseWindow();
    });
    return UiWindow::Ready;
  }();
  if (state == UiWindow::NoDisplay) std::printf("    (sem tela disponível: teste de interface ignorado)\n");
  bool fontsLoaded = state != UiWindow::FontsFailed;
  CHECK(fontsLoaded);
  return state == UiWindow::Ready;
}

void endUiTest() { widgets::cancelEditing(); }

// One frame in the same order as App::frame.
struct UiFrames {
  Input input;
  float time = 0.0f;
  void run(const std::function<void()>& before, const std::function<void()>& widgetsFn) {
    const float dt = 1.0f / 60.0f;
    time += dt;
    canvas::update();
    input.update(dt);
    BeginDrawing();
    ClearBackground(BLACK);
    canvas::begin();
    Ui& u = ui();
    u.beginFrame(input, dt, time, 0);
    widgets::beginFrame();
    if (before) before();
    widgetsFn();
    widgets::endFrame();
    u.endFrame();
    canvas::end();
    EndDrawing();
  }
};

// Puts the mouse over a point of the virtual 1920x1080 canvas.
void mouseTo(float vx, float vy) {
  Vector2 s = canvas::toScreen({vx, vy});
  SetMousePosition(static_cast<int>(s.x), static_cast<int>(s.y));
}

}  // namespace

TEST_CASE("interface: campo de texto selecionado com Enter continua em edição") {
  if (!openUiWindow()) return;
  UiFrames f;
  std::string name = "Aarón", city;
  const WidgetId nameId = wid("test.name"), cityId = wid("test.city");
  auto fields = [&] {
    widgets::textField(nameId, {100, 100, 700, 62}, name, "Nome", 40);
    widgets::textField(cityId, {100, 300, 700, 62}, city, "Cidade", 40);
  };
  mouseTo(1500, 900);  // away from the fields
  f.run([] { ui().setFocus(wid("test.name")); }, fields);
  f.run(nullptr, fields);
  CHECK(ui().isFocused(nameId));
  CHECK(!widgets::isEditingText());

  // Enter on the focused field (same action as the keyboard Enter / gamepad A).
  f.input.inject(Action::Confirm);
  f.run(nullptr, fields);
  for (int i = 0; i < 5; ++i) {
    f.run(nullptr, fields);
    CHECK(widgets::isEditingText());
    CHECK(ui().isFocused(nameId));
    CHECK(f.input.textMode());  // letters go to the field, not to shortcuts
  }
  CHECK_EQ(name, std::string("Aarón"));

  // Leaving the field (focus moved on purpose) confirms the text and ends text mode.
  f.run([] { ui().setFocus(wid("test.city")); }, fields);
  f.run(nullptr, fields);
  CHECK(!widgets::isEditingText());
  CHECK(!f.input.textMode());
  CHECK_EQ(name, std::string("Aarón"));
  endUiTest();
}

TEST_CASE("interface: mover o mouse sobre outro controle não tira a edição do campo") {
  if (!openUiWindow()) return;
  UiFrames f;
  std::string name, city;
  const WidgetId nameId = wid("test.name"), cityId = wid("test.city");
  auto fields = [&] {
    widgets::textField(nameId, {100, 100, 700, 62}, name, "Nome", 40);
    widgets::textField(cityId, {100, 300, 700, 62}, city, "Cidade", 40);
  };
  mouseTo(1500, 900);
  f.run([] { ui().setFocus(wid("test.name")); }, fields);
  f.input.inject(Action::Confirm);
  f.run(nullptr, fields);
  f.run(nullptr, fields);
  CHECK(widgets::isEditingText());

  // While typing, the mouse passes over the other field.
  float y = 331;
  for (float x = 200; x <= 600; x += 100) {
    mouseTo(x, y);
    f.run(nullptr, fields);
    CHECK(widgets::isEditingText());
    CHECK(ui().isFocused(nameId));
    CHECK(f.input.textMode());
  }

  // Once the edit is over, hovering moves the focus again as before.
  widgets::cancelEditing();
  f.run(nullptr, fields);
  f.run(nullptr, fields);
  mouseTo(450, 331);
  f.run(nullptr, fields);
  mouseTo(460, 331);
  f.run(nullptr, fields);
  CHECK(ui().isFocused(cityId));
  CHECK(!widgets::isEditingText());
  endUiTest();
}
