#pragma once
// The career's season (official Etapa 3, item 2.1): the competitions the
// managed club plays (its league, the national cup and, when it qualifies,
// the international cup), their calendar without clashes, the days going by
// with the other matches of each round simulated, the club's own matches
// (played in 3D or simulated), the squad's condition, injuries and bans,
// and the end of the season (the history and the next season).
//
// The national and international cups are RSF27 formats with generic
// names: the data has no cups and no lower divisions. The other leagues of
// the universe are simulated at the end of each season (their champions go
// into the history and their tables decide the next international cup).
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "career/Career.hpp"
#include "competitions/Competition.hpp"
#include "leagues/League.hpp"

namespace rsf {
class Database;
struct Stadium;
}

namespace rsf::career {

inline constexpr const char* kNationalCupId = "copa-nacional";
inline constexpr const char* kInternationalCupId = "copa-internacional";
inline constexpr const char* kNationalCupName = "Copa Nacional";
inline constexpr const char* kInternationalCupName = "Copa Internacional de Clubes RSF27";

// ---- the competitions' models (the career's and the tournament mode's) ----
// The criteria that separate clubs level on points in a country's league.
std::vector<comp::TieBreak> leagueTieBreaks(const std::string& country);
// The bottom zone shown in a league's table (the data has no lower divisions).
int relegationZone(const std::string& country, int clubs);
// The `rank`-th biggest stadium of a country ("": of the universe), or nullptr.
const Stadium* biggestStadium(const Database& db, const std::string& country, int rank = 0);
// The national cup of a country (its name, colours, trophy, rules and the
// final's stadium); the clubs, the seed and the dates are left to the caller.
void nationalCupModel(const Database& db, const std::string& country, comp::Competition& N);
// The international cup for `clubs` clubs (groups + knockout), its final at
// the `venueRank`-th biggest stadium of the universe.
void internationalCupModel(const Database& db, int clubs, int venueRank, comp::Competition& I);

// ---- strengths ----
// The strength a simulated match uses: the best XI of the squad in the
// formation (attack, midfield, defence) and who in it may score.
comp::SideStrength sideStrength(const std::vector<Player>& squad, const std::string& formationId = "4-3-3");
// A club's squad this season: the managed club's career squad (without the
// injured and the suspended for `competitionId`), the others the database's.
std::vector<Player> squadFor(const Database& db, const CareerSave& c, const std::string& clubId,
                             const std::string& competitionId = "");

// ---- the season ----
// "2026/27" -> "2027/28", "2026" -> "2027".
std::string nextSeasonLabel(const std::string& season);
// The same day a year later (29 Feb -> 28 Feb).
Date addYears(const Date& d, int years);
// The clubs that qualify for the international cup from each league of the
// universe (league id -> clubs, best first), from `order` (league id -> the
// final table of the last season; a league without one: its clubs by
// squad strength).
std::map<std::string, std::vector<std::string>> internationalQualifiers(
    const Database& db, const std::map<std::string, std::vector<std::string>>& order,
    const std::map<std::string, std::string>& cupWinners = {});
// How many clubs of each tier-1 league go to the international cup (empty:
// the universe has no international cup: fewer than two countries).
std::map<std::string, int> internationalQuotas(const Database& db);
// The same for other leagues (a scenario's), the squads of the database.
std::map<std::string, int> internationalQuotas(const Database& db, const std::vector<League>& leagues);

// Builds the competitions of the career's current season (c.season,
// c.seasonStart .. c.seasonEnd): its league (kept when it already exists, as
// in a save migrated from version 1), the national cup and the international
// cup, dated without clashes. `lastOrder`: the final tables of the season
// before (empty for the first season).
bool setupSeason(const Database& db, CareerSave& c, std::string* err = nullptr);
// Fills what a save migrated from version 1 lacks (its league's names and
// rules, the cups) and refreshes the squad status. Call after loading.
void completeLoad(const Database& db, CareerSave& c);
// The career's world when it starts or an older save is opened: the
// contracts of the squad, the money of the other clubs, the sponsors.
void prepareCareerWorld(const Database& db, CareerSave& c);

// Every pair of matches of the same club fewer than `minRest` days apart
// (described in Portuguese); empty when the calendar is clean.
std::vector<std::string> calendarClashes(const CareerSave& c, int minRest = 2);

// ---- the managed club's matches ----
struct MatchRef {
  int comp = -1;
  int fixture = 0;
  bool valid() const { return comp >= 0; }
};
const comp::Fixture* fixtureOf(const CareerSave& c, const MatchRef& m);
const comp::Competition* competitionOf(const CareerSave& c, const MatchRef& m);
// The club's next match to play (any competition, the earliest first).
std::optional<MatchRef> nextMatch(const CareerSave& c);
// All its matches this season, by date.
std::vector<MatchRef> clubMatches(const CareerSave& c);
// Its match today, if it has one still to play.
std::optional<MatchRef> matchToday(const CareerSave& c);
// "Rodada 5", "Grupo B — 2ª rodada", "Semifinal — jogo de volta", "Final".
std::string matchLabel(const comp::Competition& comp, const comp::Fixture& f);

// ---- the days ----
enum class StopReason { None, MatchDay, SeasonOver, Limit };
struct DayResults {
  Date date;
  std::vector<MatchRef> matches;  // played that day (all competitions)
};
struct AdvanceReport {
  StopReason stop = StopReason::None;
  int days = 0;
  std::vector<DayResults> results;
};
// The day ends (its other matches are simulated) and the next begins (the
// squad recovers, injuries heal), until the club's next match day, the end
// of the season or `maxDays`. Nothing moves while today's match is pending.
AdvanceReport advance(const Database& db, CareerSave& c, int maxDays = 400);

// The result of the club's match played in 3D (what the match screen gives).
struct PlayedMatch {
  int hg = 0, ag = 0;
  struct Goal {
    int minute = 0;
    bool home = true;
    std::string playerId;
    bool ownGoal = false, penalty = false;
  };
  std::vector<Goal> goals;
  struct Card {
    std::string playerId;
    int kind = 1;  // 1 yellow, 2 red, 3 second yellow
  };
  std::vector<Card> cards;
  std::vector<std::string> played;  // the club's players who played (fitness)
  bool abandoned = false;           // left before the end: the rest simulated
  int minute = 90;                  // the minute it was left
};
// What happened in the club's match, for the screens after it.
struct MatchReport {
  MatchRef ref;
  comp::Result result;
  bool simulatedDecider = false;  // played in 3D, extra time and penalties simulated
  std::vector<std::string> notes;  // "Fulano lesionado (2 semanas)", "Sicrano suspenso"...
  std::vector<MatchRef> others;    // the other matches of the day
  std::vector<PlayedMatch::Card> cards;  // the managed club's cards
  std::vector<std::string> injured;      // the managed club's players injured in it
};
// Simulates today's match of the club.
std::optional<MatchReport> simulateMyMatch(const Database& db, CareerSave& c);
// Records today's match of the club, played in 3D. A tie that needs a
// winner and ended level gets its extra time and shoot-out simulated.
std::optional<MatchReport> recordMyMatch(const Database& db, CareerSave& c, const PlayedMatch& played,
                                         std::string* err = nullptr);

// ---- the end of the season ----
bool seasonOver(const CareerSave& c);
// Closes the season (history, the board's verdict, the other leagues
// simulated) and starts the next one (dates a year later, the cups drawn
// again from the final tables). False when the season is not over.
bool startNextSeason(const Database& db, CareerSave& c, std::string* err = nullptr);
// Whether the board's objective was met with this position in the league.
bool objectiveMet(const std::string& objective, int position, int clubs, int qualifyingSpots, int relegated);

// The squad status of a player of the managed club (created when missing).
SquadStatus& statusOf(CareerSave& c, const std::string& playerId);
const SquadStatus* findStatus(const CareerSave& c, const std::string& playerId);
// Why a player cannot play in a competition ("" when he can).
std::string unavailableReason(const CareerSave& c, const Player& p, const std::string& competitionId);

}  // namespace rsf::career
