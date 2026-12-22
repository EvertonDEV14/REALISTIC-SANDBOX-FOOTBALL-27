#pragma once
// The scenario creator (official Etapa 3, item 4): alternative universes
// for the career, independent of the game's structures.
//
// A scenario has its own leagues: copies of the game's leagues (changed or
// not) and new ones, each with its name, colours, trophy, calendar, clubs,
// turns, points, tie-breaks and divisions (the league below, and how many
// clubs go down to it and come up from it). It has its own competitions:
// copies of the game's cups (the national cup of a country, the
// international cup) or new ones, with their format and rules and their
// clubs taken from its leagues (all of a league, or its best N) or chosen one
// by one. Its clubs are the game's (moving a club to another league moves it
// only inside the scenario), copies of them (new clubs of the player, with
// their own ids and squads, edited in the club editor like any club created
// there) and the clubs created in the club editor.
//
// Each scenario is saved in saves/scenarios/<id>.json. Making or changing a
// scenario never changes the game's leagues and competitions; a career
// started in one keeps a copy of it, and its promotions and relegations
// change that copy, never the file or the game's data.
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "competitions/Competition.hpp"
#include "core/Color.hpp"
#include "core/Date.hpp"
#include "core/Json.hpp"
#include "leagues/League.hpp"

namespace rsf {

class Database;

inline constexpr int kScenarioSaveVersion = 1;

// A league of a scenario: a copy of one of the game's leagues or a new one.
struct ScenarioLeague {
  std::string id;      // unique in the scenario ("cen-...")
  std::string origin;  // the game's league it was copied from ("" = created in the scenario)
  std::string name, shortName;
  std::string country;  // FIFA code
  // its calendar: the season's label and dates (the game's league's when copied)
  std::string season;
  std::optional<Date> seasonStart, seasonEnd;
  Rgb primary{40, 60, 160}, secondary{255, 255, 255};
  int trophy = 0;  // the champion's trophy model (0..2)
  std::vector<std::string> clubs;
  int legs = 2;  // 2: turno e returno; 1: turno único
  int pointsWin = 3;
  std::vector<comp::TieBreak> tieBreaks{comp::TieBreak::GoalDifference, comp::TieBreak::GoalsFor, comp::TieBreak::Wins,
                                        comp::TieBreak::HeadToHead, comp::TieBreak::Lots};
  // the division below: its last `relegated` clubs go down to it and as
  // many of its best come up at the end of each season
  std::string below;
  int relegated = 0;
  int tier = 1;  // derived from the divisions (1: no league above it)
};

// Where a competition of a scenario takes clubs from: a league of the
// scenario, all of it or its best `top` (by its last table; before the
// first season, by the strength of the squads).
struct CupSource {
  std::string league;
  int top = 0;  // 0: every club of the league
};

// A competition of a scenario (a cup): a copy of one of the game's cups or a new one.
struct ScenarioCup {
  std::string id;      // unique in the scenario ("cen-...")
  std::string origin;  // "copa-nacional:<country>", "copa-internacional" or "" (created)
  std::string name, shortName;
  Rgb primary{176, 132, 36}, secondary{18, 54, 40};
  int trophy = 1;
  comp::Rules rules;       // a knockout, groups + knockout or a league
  std::string finalVenue;  // the final's stadium ("" = the home club's)
  std::vector<CupSource> sources;
  std::vector<std::string> clubs;  // chosen one by one (besides the sources)
};

struct Scenario {
  std::string id;
  std::string name;
  std::string description;
  std::string createdAt, updatedAt, gameVersion;
  std::vector<ScenarioLeague> leagues;
  std::vector<ScenarioCup> cups;

  // no scenario at all (a career in the game's universe)
  bool empty() const { return id.empty() && leagues.empty(); }
  const ScenarioLeague* league(const std::string& leagueId) const;
  ScenarioLeague* league(const std::string& leagueId);
  const ScenarioCup* cup(const std::string& cupId) const;
  ScenarioCup* cup(const std::string& cupId);
  // The league a club plays in ("" when it is in none of the scenario's).
  std::string leagueOf(const std::string& clubId) const;
  int clubCount() const;
};

Json scenarioToJson(const Scenario& s);
bool scenarioFromJson(const Json& j, Scenario& out, std::string* err = nullptr);

namespace scenario {

// ---- making ----
// The game's universe as a scenario: its leagues and its cups (the national
// cup of each country, the international cup) with the game's formats.
Scenario fromGame(const Database& db, const std::string& name);
// A scenario with no leagues and no competitions.
Scenario blank(const std::string& name);
// An id free in the scenario ("cen-" and the slug of `base`, numbered when taken).
std::string freeId(const Scenario& s, const std::string& base);
// A copy of one of the game's leagues (its clubs, calendar, colours and its
// tables' criteria). Its clubs that already play in another league of the
// scenario stay there (listed in `kept`).
ScenarioLeague importLeague(const Database& db, const Scenario& s, const std::string& gameLeagueId,
                            std::vector<std::string>* kept = nullptr);
// A new league with no clubs, the calendar of the game's league of the
// country (or of the first one).
ScenarioLeague newLeague(const Database& db, const Scenario& s, const std::string& name, const std::string& country);
// The game's cups that can be copied into the scenario: (origin key,
// title): the national cup of each country of its leagues and the
// international cup.
std::vector<std::pair<std::string, std::string>> gameCups(const Database& db, const Scenario& s);
// A copy of one of them, its clubs taken from the scenario's leagues: the
// national cup, from every league of the country; the international cup,
// the best of each top division by the game's quotas.
ScenarioCup importCup(const Database& db, const Scenario& s, const std::string& origin);
// A new competition: a knockout with no clubs.
ScenarioCup newCup(const Scenario& s, const std::string& name);

// ---- the calendars of the game's leagues (a new league takes one) ----
struct Calendar {
  std::string season;
  Date start, end;
  std::string label;  // "2026 (28/01/2026 a 02/12/2026)"
};
std::vector<Calendar> calendars(const Database& db);

// ---- clubs ----
// Puts a club in a league of the scenario. A club in another of its leagues
// moves (it leaves that one). Returns the league it left ("" when none).
std::string addClub(Scenario& s, const std::string& leagueId, const std::string& clubId);
bool removeClub(Scenario& s, const std::string& leagueId, const std::string& clubId);
// The new club takes the old one's place in the league (the old one leaves
// it); the new one leaves its league if it had one (in `left`).
bool replaceClub(Scenario& s, const std::string& leagueId, const std::string& oldId, const std::string& newId,
                 std::string* left = nullptr);
// A copy of a club as a new club of the player: its own id, its kits,
// crest, stadium and squad, the players with new ids and the same looks,
// feet and penalty styles. The original club is not changed.
std::optional<std::string> copyClub(Database& db, const std::string& clubId, const std::string& name, std::string* err = nullptr);
// Removes a league (it stops being anybody's division below and the
// competitions stop taking clubs from it).
void removeLeague(Scenario& s, const std::string& leagueId);

// ---- divisions ----
// Each league's tier from the divisions (1: no league above it).
void computeTiers(Scenario& s);
// The league that has it as its division below (nullptr: none).
const ScenarioLeague* above(const Scenario& s, const std::string& leagueId);
// The green zone of the league's table: the places going up to the division
// above, or the most a competition takes from it.
int zoneUp(const Scenario& s, const ScenarioLeague& l);

// ---- in competition terms ----
// The league as the game's League (for the career's screens and calendar).
League asLeague(const ScenarioLeague& l);
// Its rules: pontos corridos, its turns, points, criteria and zones.
comp::Rules leagueRules(const Scenario& s, const ScenarioLeague& l);
// A league's clubs ranked (best first): its last table, or the strength.
using Ranking = std::function<std::vector<std::string>(const ScenarioLeague&)>;
// The clubs of a competition: those of its sources, then those chosen; no repeats.
std::vector<std::string> cupClubs(const Scenario& s, const ScenarioCup& cup, const Ranking& rank);
// The clubs ranked by the strength of their squads (no career yet).
Ranking strengthRanking(const Database& db);
// "cup" when all its clubs are from one country (in `country`), else "international".
std::string cupKind(const Database& db, const Scenario& s, const ScenarioCup& cup, std::string* country = nullptr);
// The competition as the engine plays it: identity and rules (not started, no clubs).
comp::Competition cupModel(const Database& db, const Scenario& s, const ScenarioCup& cup);

// ---- checking ----
// What keeps the scenario from a career (empty: ready), in Portuguese.
std::vector<std::string> problems(const Database& db, const Scenario& s);
// "3 ligas • 60 clubes • 4 competições".
std::string summary(const Scenario& s);

}  // namespace scenario

struct ScenarioSummary {
  std::string id, name, description, updatedAt;
  int leagues = 0, clubs = 0, cups = 0;
  bool compatible = true;
  std::string problem;  // why it cannot be opened
};

// The scenarios of the player: saves/scenarios/<id>.json.
class ScenarioStore {
 public:
  explicit ScenarioStore(std::filesystem::path dir) : dir_(std::move(dir)) {}
  std::vector<ScenarioSummary> list() const;  // most recent first
  bool load(const std::string& id, Scenario& out, std::string* err = nullptr) const;
  // A new id when it has none; updates updatedAt.
  bool save(Scenario& s, std::string* err = nullptr) const;
  bool remove(const std::string& id, std::string* err = nullptr) const;
  bool exists(const std::string& id) const;

 private:
  std::filesystem::path fileFor(const std::string& id) const { return dir_ / (id + ".json"); }
  std::filesystem::path dir_;
};

}  // namespace rsf
