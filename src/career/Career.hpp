#pragma once
#include <map>
#include <string>
#include <vector>

#include "career/CareerData.hpp"
#include "competitions/Competition.hpp"
#include "core/Date.hpp"
#include "core/Json.hpp"
#include "players/Player.hpp"
#include "scenario/Scenario.hpp"
#include "teams/Formation.hpp"

namespace rsf {

class Database;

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
  // Etapa 3: the club's weekly income besides the sponsors (tickets, TV,
  // commercial), estimated when the career starts; the wages are paid every
  // Monday and the sponsors every month (see career::dailyWorld)
  double incomeWeekly = 0;
};

// How a player of the managed squad is during the season (Etapa 3).
struct SquadStatus {
  std::string playerId;
  int fitness = 100;      // physical condition 0..100: a match takes it down, the days rest it back
  int injuryDays = 0;     // days out injured (0: fit)
  std::string injury;     // what he has
  std::map<std::string, int> bans;     // competition id -> matches suspended
  std::map<std::string, int> yellows;  // competition id -> yellow cards towards a ban
  // this season, all competitions
  int apps = 0, goals = 0, yellowCards = 0, redCards = 0;
  int morale = 70;  // 0..100
  PlayerTraining training;  // the individual plan and the training progress (item 2.3)
};

// A season of the career, for the history.
struct SeasonRecord {
  std::string season;
  std::string clubId, leagueId;
  std::string objective;
  bool objectiveMet = false;
  struct Entry {
    std::string competitionId, name;
    std::string reached;   // "Campeão", "3º lugar", "Semifinal"... (the club's)
    std::string champion;  // club id
    int position = 0;      // a league: the club's final place
  };
  std::vector<Entry> competitions;  // the club's competitions
  std::vector<Entry> otherLeagues;  // the other leagues of the universe (their champions)
  int played = 0, won = 0, drawn = 0, lost = 0, goalsFor = 0, goalsAgainst = 0;  // all competitions
  std::string topScorerId, topScorerName;
  int topScorerGoals = 0;
};

struct CareerSave {
  int saveVersion = 2;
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
  std::vector<InboxMessage> inbox;
  CareerFinances finances;
  // ---- Etapa 3: the playable season (save version 2) ----
  int seasonNumber = 1;
  std::vector<comp::Competition> competitions;  // this season's: the club's league first, then its cups
  std::vector<SquadStatus> status;              // the managed squad's condition, injuries, bans, numbers
  std::vector<SeasonRecord> history;            // the seasons already over
  // the final tables of the season before (league id -> clubs, first to
  // last) and the national cup winners (country -> club): the next
  // international cup comes from them
  std::map<std::string, std::vector<std::string>> lastOrder;
  std::map<std::string, std::string> lastCupWinners;
  int boardConfidence = 60;  // 0..100
  bool needsSetup = false;   // a save of version 1: its cups are created when it is opened
  // ---- Etapa 3, items 2.2 to 2.6 (optional in the save) ----
  CareerWorld world;                  // the transfers, contracts and offers of the career
  TrainingPlan training;              // the squad's training
  std::vector<SponsorDeal> sponsors;  // the deals signed and the offers
  std::vector<NewsItem> news;         // the news centre, the oldest first
  PressState press;                   // the press conferences and the fans' mood
  // ---- Etapa 3, item 2.7 (save version 3, optional) ----
  // The scenario of the Criador de Cenários the career was started in: a
  // copy (its leagues' clubs change with the promotions and relegations;
  // the scenario's file and the game's data never do). Empty: the game's
  // universe. See career/Universe.hpp.
  Scenario scenario;

  int unreadCount() const;
  const comp::Competition* competition(const std::string& id) const;
  comp::Competition* competition(const std::string& id);
  const comp::Competition* league() const;  // the club's league this season
  int clubPosition() const;                 // 1-based place in its league (0: no league)
};

struct NewCareerOptions {
  std::string saveName;
  std::string managerName;
  std::string managerNationality = "BRA";
  std::string clubId;
  int boardStrictness = 2;
  // a career in a scenario of the Criador de Cenários (empty: the game's
  // universe); the club must play in one of its leagues
  Scenario scenario;
};

// Builds a new career at the start of the club's league season: its
// competitions and their generated calendar (not the official fixture
// list), welcome messages and estimated budgets.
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
// The same for a list of clubs (a scenario's league).
std::vector<ClubStrength> leagueStrengthTable(const Database& db, const std::vector<std::string>& clubs);
// 1-based strength rank of a club inside a strength table (0 when absent).
int strengthRank(const std::vector<ClubStrength>& table, const std::string& clubId);

// Board strictness labels (0..4).
const char* boardStrictnessLabel(int level);

Json careerToJson(const CareerSave& c);
bool careerFromJson(const Json& j, CareerSave& out, std::string* err);

}  // namespace rsf
