#pragma once
// The scenario creator's screens (official Etapa 3, item 4).
#include <memory>
#include <string>

#include "app/Screen.hpp"

namespace rsf {

// The scenarios of the player: a copy of the game's universe, a blank
// scenario, the saved ones (opened, duplicated or deleted).
std::unique_ptr<Screen> makeScenarioMenuScreen();

enum class ScenarioStart { Open, Game, Blank };

// The editor: a saved scenario (`id`), a copy of the game's universe or a
// blank one. Tabs: 0 Geral, 1 Ligas, 2 Clubes, 3 Competições.
std::unique_ptr<Screen> makeScenarioEditorScreen(ScenarioStart start, const std::string& id = {}, int tab = 0);

}  // namespace rsf
