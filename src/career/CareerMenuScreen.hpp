#pragma once
#include <memory>
#include <string>

#include "app/Screen.hpp"

namespace rsf {

// Career mode entry: new career, continue, load and delete saves.
std::unique_ptr<Screen> makeCareerMenuScreen();

// New career wizard: universe and league -> club -> manager and save options.
// The universe is the game's or a saved scenario (`scenarioId` preselects
// one). `startStep` (0..2) and `clubId` preselect a step and a club (used by
// the screenshot tour); the defaults start from the league choice.
std::unique_ptr<Screen> makeNewCareerScreen(int startStep = 0, const std::string& clubId = {}, const std::string& scenarioId = {});

// Hub tabs.
enum class CareerHubTab { Central = 0, Squad, Season, Market, News, Office, Development };

// What the hub does on its first frame (the screenshot tour): AVANÇAR
// (to the match day, or the season's end), today's match simulated, or
// played in 3D (the lineup, or the pre-match screen).
enum class CareerHubAction { None, Advance, SimulateToday, PlayToday, PreMatchToday };
// Hub of a saved career (loads it from disk). `compView`: the competition
// shown in the Season tab (an index into its tabs; past the last: the history).
std::unique_ptr<Screen> makeCareerHubScreen(const std::string& careerId, CareerHubTab tab = CareerHubTab::Central,
                                            CareerHubAction action = CareerHubAction::None, int compView = 0);

}  // namespace rsf
