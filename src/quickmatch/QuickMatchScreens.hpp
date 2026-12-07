#pragma once
#include <memory>

#include "app/Screen.hpp"
#include "quickmatch/MatchSetup.hpp"

namespace rsf {

// Quick match flow: league -> clubs (two panels) -> kits -> lineups -> pre-match.
std::unique_ptr<Screen> makeQuickMatchLeagueScreen();
std::unique_ptr<Screen> makeTeamSelectScreen(std::shared_ptr<MatchSetup> setup);
std::unique_ptr<Screen> makeKitSelectScreen(std::shared_ptr<MatchSetup> setup);
std::unique_ptr<Screen> makeLineupScreen(std::shared_ptr<MatchSetup> setup);
std::unique_ptr<Screen> makePreMatchScreen(std::shared_ptr<MatchSetup> setup);

}  // namespace rsf
