#pragma once
#include <string>

#include "leagues/Country.hpp"
#include "players/Player.hpp"
#include "raylib.h"
#include "teams/Club.hpp"

namespace rsf {

// Crest of a club: the imported image when available, otherwise the
// provisional crest drawn by the game.
void drawClubCrest(const Club& club, Rectangle box);
void drawCrestSpec(const CrestSpec& spec, Rectangle box);

// Kits
void drawKitFull(const Kit& kit, Rectangle box, bool showImage = true);  // shirt + shorts + socks
void drawShirt(const Kit& kit, Rectangle box, int number = 0, bool showImage = true);
void drawMiniShirt(const Kit& kit, Rectangle box);  // compact icon for pitch views

// Flags (simplified, provisional)
void drawFlag(const Country* country, Rectangle box);

// Player picture: imported miniface or a neutral silhouette wearing the kit.
void drawPlayerAvatar(const Player& player, const Kit* kit, Rectangle box, bool rounded = true);

// League badge (generated from league colors, or imported logo).
void drawLeagueBadge(const std::string& shortName, Color primary, Color secondary, const std::string& image, Rectangle box);

}  // namespace rsf
