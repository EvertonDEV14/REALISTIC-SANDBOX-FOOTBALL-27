#pragma once
// One hidden window (and its OpenGL context) shared by every test that draws.

namespace rsftest {

// Opens the window on the first call and keeps it until the program ends: X
// servers such as Xvfb reset when their last client disconnects, so opening a
// new window right after closing one can fail. Returns false when there is no
// display (the test is then skipped).
bool glWindow();

}  // namespace rsftest
