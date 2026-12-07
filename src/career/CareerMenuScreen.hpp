#pragma once
#include <memory>
#include <string>

#include "app/Screen.hpp"

namespace rsf {

// Career mode entry: new career, continue, load and delete saves.
std::unique_ptr<Screen> makeCareerMenuScreen();

// New career wizard: league -> club -> manager and save options.
// `startStep` (0..2) and `clubId` preselect a step and a club (used by the
// screenshot tour); the defaults start from the league choice.
std::unique_ptr<Screen> makeNewCareerScreen(int startStep = 0, const std::string& clubId = {});

// Hub tabs.
enum class CareerHubTab { Central = 0, Squad, Season, Office, Development };

// Hub of a saved career (loads it from disk).
std::unique_ptr<Screen> makeCareerHubScreen(const std::string& careerId, CareerHubTab tab = CareerHubTab::Central);

}  // namespace rsf
