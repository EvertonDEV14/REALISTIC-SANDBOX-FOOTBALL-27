#include "career/Universe.hpp"

#include "leagues/Database.hpp"
#include "scenario/Scenario.hpp"

namespace rsf::career {

bool inScenario(const CareerSave& c) { return !c.scenario.empty(); }

std::vector<League> universeLeagues(const Database& db, const CareerSave& c) {
  if (!inScenario(c)) return db.leagues();
  std::vector<League> out;
  out.reserve(c.scenario.leagues.size());
  for (const ScenarioLeague& l : c.scenario.leagues) out.push_back(scenario::asLeague(l));
  return out;
}

std::optional<League> universeLeague(const Database& db, const CareerSave& c, const std::string& leagueId) {
  if (inScenario(c)) {
    if (const ScenarioLeague* l = c.scenario.league(leagueId)) return scenario::asLeague(*l);
    return std::nullopt;
  }
  if (const League* l = db.league(leagueId)) return *l;
  return std::nullopt;
}

std::string universeLeagueOf(const Database& db, const CareerSave& c, const std::string& clubId) {
  if (inScenario(c)) return c.scenario.leagueOf(clubId);
  const Club* cl = db.club(clubId);
  return cl ? cl->leagueId : std::string();
}

std::vector<std::string> universeClubs(const Database& db, const CareerSave& c) {
  std::vector<std::string> out;
  if (inScenario(c)) {
    for (const ScenarioLeague& l : c.scenario.leagues)
      for (const std::string& id : l.clubs) out.push_back(id);
    return out;
  }
  for (const League& l : db.leagues())
    if (l.tier == 1)
      for (const std::string& id : l.clubs) out.push_back(id);
  return out;
}

}  // namespace rsf::career
