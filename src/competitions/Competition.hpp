#pragma once
// Competitions shared by the career, the tournament mode and the scenario
// creator (official Etapa 3, items 2.1, 3 and 4): a league (pontos
// corridos), a knockout (mata-mata: one or two legs, byes when the clubs are
// not a power of two) or groups followed by a knockout. The fixtures and
// their dates, the results, the tables sorted by the tie-breaks of the
// rules, the stages opening one after the other and the champion. Pure
// logic (nothing drawn), saved as JSON, the same for every mode.
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/Color.hpp"
#include "core/Date.hpp"
#include "core/Json.hpp"
#include "core/Random.hpp"

namespace rsf::comp {

enum class Format : uint8_t { League, Knockout, GroupsKnockout };
const char* formatKey(Format f);   // "league", "knockout", "groups-knockout" (as saved)
const char* formatName(Format f);  // "Pontos corridos", "Mata-mata", "Grupos + mata-mata"
std::optional<Format> formatFromKey(std::string_view key);

// What separates clubs level on points, in the order the rules give.
enum class TieBreak : uint8_t { GoalDifference, GoalsFor, Wins, HeadToHead, AwayGoals, Lots };
const char* tieBreakKey(TieBreak t);
const char* tieBreakName(TieBreak t);  // "Saldo de gols", "Confronto direto"...
std::optional<TieBreak> tieBreakFromKey(std::string_view key);

struct Rules {
  Format format = Format::League;
  int legs = 2;          // league / group stage: 1 = each pair once, 2 = home and away
  int groups = 4;        // groups + knockout: how many groups (the clubs shared out evenly)
  int qualifiers = 2;    // groups + knockout: how many go through from each group
  int knockoutLegs = 1;  // the knockout rounds before the final: 1 or 2 legs
  int finalLegs = 1;     // the final: 1 (at the chosen stadium, if any) or 2
  bool awayGoals = false;  // a two-legged tie level on aggregate: away goals first
  bool extraTime = true;   // a tie still level: extra time, then penalties (always)
  int pointsWin = 3, pointsDraw = 1;
  std::vector<TieBreak> tieBreaks{TieBreak::GoalDifference, TieBreak::GoalsFor, TieBreak::Wins, TieBreak::HeadToHead,
                                  TieBreak::Lots};
  // the zones of a league's table: the top places (promoted, or qualified
  // for another competition) and the bottom ones (relegated)
  int promoted = 0, relegated = 0;
};

// "" when `clubs` clubs can play these rules, else what is wrong (Portuguese).
std::string validate(const Rules& r, int clubs);

struct GoalRecord {
  int minute = 0;  // 1..90, 91..120 in extra time
  bool home = true;
  std::string player;  // player id ("" when not known)
  bool ownGoal = false, penalty = false;
};

struct Fixture {
  int id = 0;
  int stage = 0;
  int group = -1;  // a league / group stage: the group
  int round = 1;   // the matchday (league / groups); 1 in a knockout
  int leg = 1;     // a knockout: 1 or 2
  int tie = -1;    // a knockout: the tie
  Date date;
  std::string home, away;
  std::string venue;  // a stadium other than the home club's (a final), else ""
  bool played = false;
  int hg = 0, ag = 0;  // the score (extra time included)
  bool extraTime = false;
  bool penalties = false;
  int hp = 0, ap = 0;  // the shoot-out
  std::vector<GoalRecord> goals;
  bool involves(const std::string& club) const { return home == club || away == club; }
};

enum class StageKind : uint8_t { League, Groups, Knockout };

struct Tie {
  std::string a, b;  // a: the higher seed (at home in a single leg or in the second leg); b "": a bye
  std::string winner;
  bool decided() const { return !winner.empty(); }
  bool bye() const { return b.empty(); }
};

struct Stage {
  StageKind kind = StageKind::League;
  std::string name;
  int legs = 1;
  std::vector<std::vector<std::string>> groups;  // a league: one; a group stage: several
  std::vector<Tie> ties;                          // a knockout round
  std::vector<Date> dates;  // one per matchday (league / groups) or per leg (knockout)
  bool drawn = false;       // its clubs are known and its fixtures exist
  bool finished = false;
};

struct Row {
  std::string club;
  int played = 0, won = 0, drawn = 0, lost = 0, goalsFor = 0, goalsAgainst = 0, points = 0, awayGoals = 0;
  int goalDifference() const { return goalsFor - goalsAgainst; }
};

struct Competition {
  std::string id;
  std::string name, shortName;
  std::string kind = "league";  // "league", "cup", "international", "tournament"
  std::string country;          // a national competition's country
  int tier = 1;
  Rules rules;
  std::vector<std::string> clubs;     // the participants, seeded (strongest first)
  std::vector<std::string> countries; // each participant's country (optional): the group draw keeps them apart
  Rgb primary{40, 60, 160}, secondary{255, 255, 255};
  int trophy = 0;          // the trophy model (0..2)
  std::string finalVenue;  // the final's stadium ("" = the home club's)
  uint64_t seed = 1;
  // ---- state ----
  std::vector<Stage> stages;
  std::vector<Fixture> fixtures;
  std::vector<std::string> knockoutSeeds;  // the knockout's clubs, best seed first
  int nextId = 1;
  std::string champion, runnerUp;
  bool finished = false;

  const Fixture* fixture(int id) const;
  Fixture* fixture(int id);
};

// How many dated rounds the competition takes (its matchdays and legs, in order).
int roundCount(const Rules& r, int clubs);
// The same dates grouped as they are played: a matchday of a league or of
// the groups is a block of 1, a knockout round a block of its legs (1 or 2).
std::vector<int> dateBlocks(const Rules& r, int clubs);
// `count` dates from `from` to `to` on the given weekdays (0 Monday .. 6
// Sunday), at least `minGap` days apart and as evenly spread as the window
// allows (past `to` when it is too short for them).
std::vector<Date> spreadDates(const Date& from, const Date& to, int count, const std::vector<int>& weekdays, int minGap = 3);

// Builds the stages and draws the first one. `dates`: roundCount() dates in
// order (fewer: the rest a week apart after the last).
bool start(Competition& c, const std::vector<Date>& dates, std::string* err = nullptr);

struct Result {
  int hg = 0, ag = 0;
  bool extraTime = false, penalties = false;
  int hp = 0, ap = 0;
  std::vector<GoalRecord> goals;
};

// Whether a fixture must end with a winner (a single-leg knockout tie or
// the second leg of a two-legged one) and, for a second leg, the first
// leg's goals of this fixture's home and away clubs.
struct Decider {
  bool needed = false;
  bool secondLeg = false;
  int firstHome = 0, firstAway = 0;
};
Decider decider(const Competition& c, const Fixture& f);
// Whether a result settles the tie it decides (on aggregate, away goals,
// extra time or the shoot-out): the winner, or "" when it does not.
std::string tieWinner(const Competition& c, const Fixture& f, const Result& r);

// Records a result, updates the stage and opens the next one when it is
// over (the champion after the last). False when the fixture is unknown or
// already played, or a needed winner is missing.
bool record(Competition& c, int fixtureId, const Result& r, std::string* err = nullptr);

// The table of a group of a league / group stage, sorted by the rules.
std::vector<Row> standings(const Competition& c, int stage, int group = 0);
// The stage being played (the first not finished), else the last.
int currentStage(const Competition& c);
// Its unplayed fixtures dated `d` (ids).
std::vector<int> fixturesOn(const Competition& c, const Date& d);
// A club's next unplayed fixture, or nullptr.
const Fixture* nextFixtureOf(const Competition& c, const std::string& club);
// Whether a club is still in it (not knocked out; a league: always).
bool alive(const Competition& c, const std::string& club);
bool takesPart(const Competition& c, const std::string& club);
// "Final", "Semifinal", "Quartas de final"... for a knockout round of `clubs` clubs.
std::string knockoutRoundName(int clubs);
// Whether a fixture belongs to the final (the knockout's last round), and
// whether it is the match that decides it: a single final, or its second leg.
bool isFinal(const Competition& c, const Fixture& f);
bool decidesFinal(const Competition& c, const Fixture& f);
// Whether the competition may end with this match (so that its champion
// may lift the trophy right after it): the match that decides a final, or
// a match of the last matchday of a league that ends the competition.
bool mayDecideTitle(const Competition& c, const Fixture& f);
// Where a club finished or how far it went: "Campeão", "Vice-campeão",
// "3º lugar", "Semifinal"... ("" while it is still in it).
std::string reachedLabel(const Competition& c, const std::string& club);

// ---- simulation ----
struct SideStrength {
  int att = 60, mid = 60, def = 60, ovr = 60;
  std::vector<std::pair<std::string, float>> scorers;  // who may score, and how likely (weights)
  std::string penaltyTaker;                             // who takes the penalties ("": one of the scorers)
};
// A result from the strengths: goals for each side by their attack against
// the other's defence, the home side a little stronger (not at a neutral
// venue), extra time and penalties where a winner is needed.
Result simulate(const Competition& c, const Fixture& f, const SideStrength& home, const SideStrength& away, Rng& rng);
Result simulateMatch(const SideStrength& home, const SideStrength& away, bool neutral, const Decider& d, const Rules& rules,
                     Rng& rng);

// The rest of a match left at `minute` with the score `sofar` (its goals
// kept), then extra time and penalties where a winner is needed.
Result simulateFrom(const Result& sofar, int minute, const SideStrength& home, const SideStrength& away, bool neutral,
                    const Decider& d, const Rules& rules, Rng& rng);
// A result after 90 minutes (played in 3D, or simulated) with the extra time
// and the shoot-out added when the tie needs a winner and is still level.
Result settle(const Result& regular, const SideStrength& home, const SideStrength& away, bool neutral, const Decider& d,
              const Rules& rules, Rng& rng);

// Its top scorers (player id, goals), most first.
std::vector<std::pair<std::string, int>> topScorers(const Competition& c, size_t max = 10);

Json toJson(const Competition& c);
bool fromJson(const Json& j, Competition& out, std::string* err = nullptr);
// The rules alone, as toJson writes them (the scenario creator keeps rules
// of competitions not yet started).
Json rulesToJson(const Rules& r);
Rules rulesFromJson(const Json& j);

}  // namespace rsf::comp
