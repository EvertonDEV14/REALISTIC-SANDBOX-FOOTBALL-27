#pragma once
#include <string>
#include <vector>

#include "storage/Settings.hpp"

namespace rsf::window {

struct Resolution {
  int width = 1600, height = 900;
};

// Window sizes offered in windowed mode (limited to the current monitor).
std::vector<Resolution> windowedResolutions();
std::string resolutionLabel(int w, int h);  // "1600 × 900"

unsigned int initialFlags(const Settings& s);  // config flags for InitWindow
// Applies window mode/size (only when changed from `previous`, or always when null).
void applyDisplay(const Settings& s, const Settings* previous);
void applyFrameRate(const Settings& s);

}  // namespace rsf::window
