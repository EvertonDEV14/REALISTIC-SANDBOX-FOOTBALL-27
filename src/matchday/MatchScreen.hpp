#pragma once
#include <memory>
#include <string_view>

#include "app/Screen.hpp"
#include "quickmatch/MatchSetup.hpp"

namespace rsf {

// Real-time match played with keyboard and mouse: loading, presentation
// (skippable), both halves with the HUD, pause menu, half-time and
// full-time summaries.
std::unique_ptr<Screen> makeMatchScreen(std::shared_ptr<MatchSetup> setup);

// Drives a match screen from the screenshot tour: "skip-intro", "penalty",
// "pause", "resume", "half-time", "full-time". Returns false when `s` is not
// a match screen (or the match is still loading).
bool matchScreenCommand(Screen* s, std::string_view command);
// Asks a match screen about its state, for the tour to wait on: "sub-card"
// (a substitution card is on screen), "sub-card-open" (on screen and fully
// open). False when `s` is not a match screen.
bool matchScreenQuery(Screen* s, std::string_view what);

}  // namespace rsf
