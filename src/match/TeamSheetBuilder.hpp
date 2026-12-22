#pragma once
#include <map>
#include <vector>

#include "leagues/Database.hpp"
#include "match/Match.hpp"

namespace rsf::match {

// Builds the match sheet of a club: starters in formation order, bench,
// kits and colors (from the saved squad and lineup). `keeperKitId` picks the
// goalkeeper kit (empty = the club's primary goalkeeper kit).
// `squad`: the players to pick from instead of the club's saved squad (a
// career's), `condition`: their physical condition at kick-off (0..1).
TeamSheet makeTeamSheet(const Database& db, const Club& club, const std::string& kitId, const Lineup& lineup,
                        const std::string& keeperKitId = {}, const std::vector<Player>* squad = nullptr,
                        const std::map<std::string, float>* condition = nullptr);

}  // namespace rsf::match
