#pragma once
#include "leagues/Database.hpp"
#include "match/Match.hpp"

namespace rsf::match {

// Builds the match sheet of a club: starters in formation order, bench,
// kits and colors (from the saved squad and lineup).
TeamSheet makeTeamSheet(const Database& db, const Club& club, const std::string& kitId, const Lineup& lineup);

}  // namespace rsf::match
