#pragma once
#include <memory>

#include "app/Screen.hpp"

namespace rsf {

// Match controls (keyboard and mouse): every command with its two keys,
// remapping with duplicate/conflict checks, restore defaults and save.
std::unique_ptr<Screen> makeControlsScreen();

}  // namespace rsf
