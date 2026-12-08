#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "players/Player.hpp"

namespace rsf {

// Helpers of the player editor for players created by hand.

// Attributes built from a position and a target overall: the attributes that
// weigh on that position (rating model) above the others, goalkeeping skills
// low for outfield players (and outfield skills low for goalkeepers), a small
// variation from `seed`, and the overall at `pos` as close to `target` as
// the 1..99 limits allow.
Attributes profileAttributes(Pos pos, int targetOverall, uint32_t seed);

// Size of the squad that "Completar elenco" reaches: 2 goalkeepers,
// 6 defenders, 6 midfielders and 4 forwards.
inline constexpr int kFullSquadSize = 18;
// Main positions of the generic players that complete `squad` up to that
// shape (empty when every line already has enough players).
std::vector<Pos> missingSquadPositions(const std::vector<Player>& squad);

// Smallest shirt number nobody in the squad wears (goalkeepers try 1, 12 and
// 23 first). 0 when 1..99 are all taken.
int freeShirtNumber(const std::vector<Player>& squad, Pos pos);

// A clearly fictional player ("Genérico 3", source says so) used to complete
// squads: flagged custom, generated look, no birth date.
Player makeGenericPlayer(const std::string& id, int index, Pos pos, int targetOverall, const std::string& nationality,
                         int number);

// Average overall of the squad's best `count` players (0 when empty).
int squadLevel(const std::vector<Player>& squad, int count = 14);

}  // namespace rsf
