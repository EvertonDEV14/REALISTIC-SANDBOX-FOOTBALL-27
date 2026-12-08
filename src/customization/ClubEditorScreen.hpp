#pragma once
#include <memory>
#include <string>

#include "app/Screen.hpp"

namespace rsf {

// Clubs of the universe by league (and the clubs created in the editor):
// search, created/edited badges, new club, restore original data and
// delete created clubs.
std::unique_ptr<Screen> makeClubBrowserScreen();

enum class ClubEditorTab : int { Identity = 0, Kits, Stadium, Supporters, Sounds, Squad };

// Club editor: identity and crest, kits (with the 3D player of the match),
// stadium, supporters (3D preview of the crowd, flags and banners), sounds
// and the squad (players created, edited, removed or completed with generic
// players; squad changes are saved at once). `clubId` empty = new club.
// Saved in the universe's override layer (saves/universes/) and used
// automatically by every match.
std::unique_ptr<Screen> makeClubEditorScreen(std::string clubId, ClubEditorTab tab = ClubEditorTab::Identity);

}  // namespace rsf
