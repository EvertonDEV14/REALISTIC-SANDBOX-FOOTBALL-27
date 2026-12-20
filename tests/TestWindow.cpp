#include "TestWindow.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>

#include "TestFramework.hpp"
#include "graphics/Fonts.hpp"
#include "raylib.h"

namespace rsftest {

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

}  // namespace

bool glWindow() {
  static const bool ready = [] {
    if (!displayAvailable()) return false;
    SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(960, 540, "rsf27-tests");
    if (!IsWindowReady()) return false;
    std::atexit([] { CloseWindow(); });
    return true;
  }();
  if (!ready) std::printf("    (sem tela disponível: teste gráfico ignorado)\n");
  return ready;
}

bool uiWindow() {
  if (!glWindow()) return false;
  static const bool fontsLoaded = [] {
    std::string err;
    if (!rsf::Fonts::init(root() / "assets" / "fonts", &err)) {
      std::printf("    fontes: %s\n", err.c_str());
      return false;
    }
    std::atexit([] { rsf::Fonts::shutdown(); });
    return true;
  }();
  CHECK(fontsLoaded);
  return fontsLoaded;
}

}  // namespace rsftest
