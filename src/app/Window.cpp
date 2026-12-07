#include "app/Window.hpp"

#include <algorithm>

#include "core/Log.hpp"
#include "core/Strings.hpp"
#include "raylib.h"

namespace rsf::window {

std::vector<Resolution> windowedResolutions() {
  static const Resolution kAll[] = {{1280, 720}, {1366, 768}, {1600, 900}, {1920, 1080}, {2560, 1440}, {3840, 2160}};
  int mon = GetCurrentMonitor();
  int mw = GetMonitorWidth(mon), mh = GetMonitorHeight(mon);
  std::vector<Resolution> out;
  for (auto r : kAll)
    if (mw <= 0 || mh <= 0 || (r.width <= mw && r.height <= mh)) out.push_back(r);
  if (out.empty()) out.push_back(kAll[0]);
  return out;
}

std::string resolutionLabel(int w, int h) { return str::fmt("%d \xC3\x97 %d", w, h); }

unsigned int initialFlags(const Settings& s) {
  unsigned int f = FLAG_WINDOW_RESIZABLE | FLAG_MSAA_4X_HINT;
  if (s.vsync) f |= FLAG_VSYNC_HINT;
  return f;
}

void applyDisplay(const Settings& s, const Settings* prev) {
  bool modeChanged = !prev || prev->windowMode != s.windowMode;
  bool sizeChanged = !prev || prev->windowWidth != s.windowWidth || prev->windowHeight != s.windowHeight;
  if (!modeChanged && !sizeChanged && prev && prev->vsync == s.vsync) {
    applyFrameRate(s);
    return;
  }
  bool full = IsWindowFullscreen();
  bool borderless = IsWindowState(FLAG_BORDERLESS_WINDOWED_MODE);
  int mon = GetCurrentMonitor();
  int mw = GetMonitorWidth(mon), mh = GetMonitorHeight(mon);
  switch (s.windowMode) {
    case WindowMode::Windowed: {
      if (full) ToggleFullscreen();
      if (borderless) ToggleBorderlessWindowed();
      if (modeChanged || sizeChanged) {
        int w = s.windowWidth, h = s.windowHeight;
        if (mw > 0 && mh > 0) {
          w = std::min(w, mw);
          h = std::min(h, mh);
        }
        SetWindowSize(w, h);
        if (mw > 0 && mh > 0) {
          Vector2 mp = GetMonitorPosition(mon);
          SetWindowPosition(static_cast<int>(mp.x) + (mw - w) / 2, static_cast<int>(mp.y) + std::max(0, (mh - h) / 2));
        }
      }
      break;
    }
    case WindowMode::Borderless:
      if (full) ToggleFullscreen();
      if (!borderless) ToggleBorderlessWindowed();
      break;
    case WindowMode::Fullscreen:
      if (borderless) ToggleBorderlessWindowed();
      if (!full) {
        if (mw > 0 && mh > 0) SetWindowSize(mw, mh);
        ToggleFullscreen();
      }
      break;
  }
  if (s.vsync) SetWindowState(FLAG_VSYNC_HINT);
  else ClearWindowState(FLAG_VSYNC_HINT);
  applyFrameRate(s);
  log::info("Vídeo: modo %s, janela %dx%d, vsync %s, limite %d FPS", windowModeKey(s.windowMode), GetScreenWidth(),
            GetScreenHeight(), s.vsync ? "sim" : "não", s.fpsLimit);
}

void applyFrameRate(const Settings& s) { SetTargetFPS(s.fpsLimit); }

}  // namespace rsf::window
