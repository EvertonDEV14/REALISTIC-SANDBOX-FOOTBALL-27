#pragma once
#include <string>

#include "leagues/Database.hpp"

namespace rsf {

// Squad changes made from the editors (saved at once in the universe's
// override layer).

// Adds clearly fictional generic players ("Genérico 1", "Genérico 2"...)
// until the squad has 2 goalkeepers, 6 defenders, 6 midfielders and
// 4 forwards. Their level follows the squad (a little below its best
// players). Returns how many were added, or -1 with `err` on failure.
int completeSquad(Database& db, const std::string& clubId, std::string* err);

// Removes a player created in the editor from his club. Players of the
// original data cannot be removed (only edited, or restored with the club).
bool removeCustomPlayer(Database& db, const std::string& playerId, std::string* err);

// "Genérico 7" and the like, made by completeSquad.
bool isGenericPlayer(const Player& p);

}  // namespace rsf
