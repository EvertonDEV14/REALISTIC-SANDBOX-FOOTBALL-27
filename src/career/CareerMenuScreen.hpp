#pragma once
#include <memory>
#include <string>

#include "app/Screen.hpp"

namespace rsf {

// Career mode entry: new career, continue, load and delete saves.
std::unique_ptr<Screen> makeCareerMenuScreen();
// Hub of a saved career (loads it from disk).
std::unique_ptr<Screen> makeCareerHubScreen(const std::string& careerId);

}  // namespace rsf
