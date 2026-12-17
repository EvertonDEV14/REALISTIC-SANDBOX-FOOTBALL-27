#pragma once
#include <string>
#include <string_view>

#include "core/Date.hpp"
#include "graphics/Fonts.hpp"
#include "leagues/Database.hpp"
#include "raylib.h"
#include "teams/Formation.hpp"

// Football-specific building blocks shared by the menus (club cards, pitch,
// player tokens, player detail panel).
namespace rsf::views {

// Country label with its flag on the right.
void countryBar(const Database& db, const std::string& countryCode, Rectangle r, bool active = false);
// Competition label with the league badge (or a custom text when league is null).
void leagueBar(const League* league, std::string_view fallback, Rectangle r, bool arrows, bool active = false);

// Large selectable card background (lime when focused).
void selectionCard(Rectangle r, bool focused);
// League card: badge, names, country, season, period and promoted clubs.
void leagueCard(const Database& db, const League& l, Rectangle r, bool focused);

// Club card used in the team selection screens: name, crest, stars and ATT/MID/DEF.
void clubCard(const Club& club, const TeamRatings& ratings, Rectangle r, bool active, bool arrows);
// ATT / MID / DEF numbers (optionally OVR) laid out in a row.
void ratingTriplet(const TeamRatings& t, Rectangle r, Color text, Color caption, bool withOverall = false);

// 2D pitch (attack towards the top).
void pitch(Rectangle r);
// Position of a formation slot inside a pitch rectangle.
Vector2 slotPosition(const FormationSlot& s, Rectangle pitchRect);
// The inverse: slot coordinates (x 0 left .. 1 right, y 0 own goal .. 1
// attack) of a point of the pitch rectangle (not clamped).
Vector2 slotFromPosition(Vector2 point, Rectangle pitchRect);
// Player marker on the pitch: shirt with number, name and rating.
void pitchToken(const Player& p, const Kit& kit, Vector2 center, float size, int rating, bool outOfPosition, bool focused,
                bool picked);
// Compact player card (substitutes, reserves).
void benchCard(const Player& p, const Kit* kit, Rectangle r, int rating, bool focused, bool picked);

// Six headline stats as a hexagon chart.
void radar(Vector2 center, float radius, const int values[6], const std::string labels[6], Color fill);
// Detail panel: picture, rating, positions, nationality, age, stats.
void playerDetail(const Database& db, const Player& p, const Kit* kit, Rectangle r, const Date& today, std::string_view clubName);

// Name of the player's age on a date ("24 anos") or "Idade não verificada".
std::string ageLabel(const Player& p, const Date& today);
// Name that fits a width: short name, then "L. Paquetá", then ellipsis.
std::string compactName(const Player& p, float maxWidth, float fontSize, Face face);
// Comma-separated position codes ("CAM/LW").
std::string positionsLabel(const Player& p);

}  // namespace rsf::views
