#pragma once
#include <memory>
#include <string>

#include "app/Screen.hpp"

namespace rsf {

// Every player of the universe: search by name or club, filter by league or
// players created in the editor, details, edit, new player, remove created.
std::unique_ptr<Screen> makePlayerBrowserScreen();

enum class PlayerEditorTab : int { Data = 0, Attributes, Face, Hair, Body };

// Player editor: personal data and positions, the 28 attributes (with a
// generator by position and level), the face (drawn by the game, an imported
// photo with its framing, or a picture made by an AI provider the player
// configured), hair and beard (styles, colours and painted layers), build,
// boots, gloves and an optional imported miniface, with a 3D preview of the
// match's player model and the miniface the game generates. `playerId`
// empty = new player for `clubId`. Saved in the universe's override layer
// and used automatically by every match.
std::unique_ptr<Screen> makePlayerEditorScreen(std::string clubId, std::string playerId,
                                               PlayerEditorTab tab = PlayerEditorTab::Data);

}  // namespace rsf
