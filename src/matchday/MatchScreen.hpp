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

}  // namespace rsf
