#pragma once
#include <string>
#include <vector>

#include "core/Date.hpp"
#include "core/Json.hpp"
#include "players/Player.hpp"
#include "teams/Formation.hpp"

namespace rsf {

class Database;

struct Fixture {
  int round = 1;
  Date date;
  std::string homeId, awayId;
  bool played = false;  // matches are played from Etapa 2 on
  int homeGoals = 0, awayGoals = 0;
};

struct StandingRow {
  std::string clubId;
  int played = 0, won = 0, drawn = 0, lost = 0, goalsFor = 0, goalsAgainst = 0, points = 0;
  int goalDifference() const { return goalsFor - goalsAgainst; }
};

struct InboxMessage {
  std::string id;
  Date date;
  std::string from;
  std::string category;  // "board", "staff", "calendar", "system"
  std::string subject;
  std::string body;
  bool read = false;
};

// All money values are RSF27 estimates (not real club finances).
struct CareerFinances {
  std::string currency;  // "R$", "£", "€"
  double transferBudget = 0;
  double wageBudgetWeekly = 0;
  double wagesWeekly = 0;
  double balance = 0;
};

struct CareerSave {
  int saveVersion = 1;
  std::string gameVersion;
  std::string id;
  std::string name;  // save name shown in the load list
  std::string managerName;
  std::string managerNationality = "BRA";
  std::string universeId;
  std::string clubId;
  std::string leagueId;
  std::string season;
  Date seasonStart, seasonEnd, currentDate;
  std::string createdAt, updatedAt;
  int boardStrictness = 2;  // 0..4
  std::string objective;
  std::string formationId = "4-3-3";
  std::vector<Player> squad;  // the managed club's squad (career copy)
  std::vector<Fixture> fixtures;
  std::vector<StandingRow> table;
  std::vector<InboxMessage> inbox;
  CareerFinances finances;

  int unreadCount() const;
  const Fixture* nextFixture() const;                       // first unplayed fixture of the club
  std::vector<const Fixture*> clubFixtures() const;         // fixtures of the managed club
  std::vector<StandingRow> sortedTable(const Database& db) const;
  int clubPosition(const Database& db) const;               // 1-based
};

struct NewCareerOptions {
  std::string saveName;
  std::string managerName;
  std::string managerNationality = "BRA";
  std::string clubId;
  int boardStrictness = 2;
};

// Builds a new career at the start of the club's league season: generated
// calendar (double round robin, not the official fixture list), empty table,
// welcome messages and estimated budgets.
bool createCareer(const Database& db, const NewCareerOptions& opt, CareerSave& out, std::string* err);

// Objective given by the board from the club's strength rank inside the league.
std::string boardObjectiveFor(int strengthRank, int clubs);

// Estimated budgets for a club of a country with a given team overall
// (RSF27 estimates, never presented as real club finances).
CareerFinances estimateFinances(const std::string& country, int teamOvr);

struct ClubStrength {
  std::string clubId;
  TeamRatings ratings;
};
// Strength of every club of a league (best XI in 4-3-3), strongest first.
std::vector<ClubStrength> leagueStrengthTable(const Database& db, const std::string& leagueId);
// 1-based strength rank of a club inside a strength table (0 when absent).
int strengthRank(const std::vector<ClubStrength>& table, const std::string& clubId);

// Board strictness labels (0..4).
const char* boardStrictnessLabel(int level);

Json careerToJson(const CareerSave& c);
bool careerFromJson(const Json& j, CareerSave& out, std::string* err);

}  // namespace rsf
