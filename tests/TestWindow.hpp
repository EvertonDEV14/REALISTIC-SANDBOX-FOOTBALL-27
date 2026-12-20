#pragma once
// One hidden window (and its OpenGL context) shared by every test that draws.

namespace rsftest {

// Opens the window on the first call and keeps it until the program ends: X
// servers such as Xvfb reset when their last client disconnects, so opening a
// new window right after closing one can fail. Returns false when there is no
// display (the test is then skipped).
bool glWindow();

// The window plus the game's fonts, loaded once for the run (released at
// exit, before the window closes), so the real widgets and HUD can be drawn.
// False when there is no display (skipped) or the fonts cannot be loaded (a
// failure is reported).
bool uiWindow();

}  // namespace rsftest
