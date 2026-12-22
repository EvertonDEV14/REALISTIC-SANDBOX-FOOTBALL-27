#pragma once
// The screens of the tournament mode (official Etapa 3, item 3): its menu
// (the game's competitions, a new tournament, the saved ones), the creator
// and the hub where the tournament is played.
#include <memory>
#include <string>

#include "app/Screen.hpp"

namespace rsf {

std::unique_ptr<Screen> makeTournamentMenuScreen();

// The creator. `presetKey`: a model to start from (tournament::presets),
// "" a tournament made from scratch. `tab` (0..4): the tab it opens on.
std::unique_ptr<Screen> makeTournamentCreatorScreen(const std::string& presetKey = {}, int tab = 0);

// What the hub does on its first frame (the screenshot tour).
enum class TournamentHubAction { None, SimulateRound, SimulateAll };
// The hub of a saved tournament. `tab`: the tab it opens on.
std::unique_ptr<Screen> makeTournamentHubScreen(const std::string& id, int tab = 0,
                                                TournamentHubAction action = TournamentHubAction::None);

}  // namespace rsf
