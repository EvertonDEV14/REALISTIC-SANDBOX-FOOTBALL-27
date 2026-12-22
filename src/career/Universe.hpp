#pragma once
// The universe of a career (official Etapa 3, item 2.7): the leagues of the
// scenario the career was started in (the copy kept in its save, changed
// by the promotions and relegations of each season) or, without one, the
// game's leagues. Every part of the career asks here which leagues exist,
// which clubs play in them and where each club plays; the game's data is
// never changed.
#include <optional>
#include <string>
#include <vector>

#include "career/Career.hpp"
#include "leagues/League.hpp"

namespace rsf {

class Database;

namespace career {

bool inScenario(const CareerSave& c);
// The leagues of the universe (a scenario's as the game's League).
std::vector<League> universeLeagues(const Database& db, const CareerSave& c);
std::optional<League> universeLeague(const Database& db, const CareerSave& c, const std::string& leagueId);
// The league a club plays in ("" when none).
std::string universeLeagueOf(const Database& db, const CareerSave& c, const std::string& clubId);
// The clubs of the universe's leagues (the game's: its top divisions).
std::vector<std::string> universeClubs(const Database& db, const CareerSave& c);

}  // namespace career
}  // namespace rsf
