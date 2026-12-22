#pragma once
#include <array>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "celebration/ChampionInfo.hpp"
#include "leagues/Database.hpp"
#include "storage/Settings.hpp"
#include "teams/Formation.hpp"

namespace rsf {

// Collection id that groups the clubs created in the editor.
inline constexpr const char* kCustomCollection = "@custom";

struct TeamSelection {
  std::string collection;  // league id (or kCustomCollection) browsed in the selection panel
  std::string clubId;
  std::string kitId;       // outfield kit
  std::string keeperKitId;       // goalkeeper kit (primary or secondary)
  bool keeperKitChosen = false;  // picked by the player (otherwise chosen automatically)
  Lineup lineup;
  // A career's match (Etapa 3): the players the lineup is picked from (the
  // career's squad without the injured and the suspended) instead of the
  // database's, and their physical condition at kick-off (0..1 by player
  // id; absent: fresh). Empty in a quick match.
  std::vector<Player> squad;
  std::map<std::string, float> condition;
};

// The squad a team picks its lineup from: the selection's own (a career),
// else the club's in the database.
const std::vector<Player>& squadOf(const Database& db, const TeamSelection& t);

// What a match of a competition gives back when it ends (Etapa 3).
struct MatchOutcome {
  int homeGoals = 0, awayGoals = 0;
  struct Goal {
    int minute = 0;  // 1..90 (added time counted in its half's last minute)
    bool home = true;
    std::string playerId;
    bool ownGoal = false, penalty = false;
  };
  std::vector<Goal> goals;
  struct Card {
    bool home = true;
    std::string playerId;
    int kind = 1;  // 1 yellow, 2 red, 3 second yellow
  };
  std::vector<Card> cards;
  std::array<std::vector<std::string>, 2> played;  // who played for each side (starters and substitutes)
  bool abandoned = false;  // left before the end
  int minute = 90;         // the minute it was left
};

// A final (official Etapa 3, items 5.1 and 5.2): the walk-out of a decision
// (the stadium full, smoke, paper and flags in the stands) and, in the match
// that decides it, the competition's trophy on its pedestal by the tunnel.
struct FinalShow {
  bool on = false;           // a final, or one of its legs
  bool trophyOnShow = false; // the match that decides it (a single final, its second leg)
  // the competition may end with this match (trophyOnShow, or a league's
  // last matchday): the scene is ready for the title ceremony
  bool titleAtStake = false;
  int trophy = 0;            // the trophy model (render::TrophyModel, 0..2)
  Rgb primary{40, 60, 160}, secondary{255, 255, 255};  // the competition's colours
};

// A match of a competition (a career, a tournament): its name in the intro
// and on the scoreboard, the side the player cannot change and where the
// result goes. Empty for a quick match (a friendly).
struct MatchContext {
  std::string competitionId;    // the replays' transition shows its mark
  std::string competitionName;  // "Premier League 2026/27", "Copa Nacional"
  std::string stageLabel;       // "Rodada 12", "Semifinal — jogo de volta"
  int lockedSide = -1;          // the computer's side: its lineup is not edited
  // the screen the match goes back to when it is over or left (the one that
  // started it, which then records the result)
  std::string hubScreen = "career-hub";
  FinalShow finalShow;
  // called once when the match ends (or is left: abandoned); the match
  // screen then only offers to continue
  std::function<void(const MatchOutcome&)> onFinished;
  // The title the result decides, if any (item 5.3): asked once at the
  // final whistle, worked out on a copy of the mode's save (the result is
  // recorded as always when the match screen goes back to the hub).
  std::function<std::optional<TitleDecision>(const MatchOutcome&)> titleOf;
  // the title ceremony and the champion's screen were shown (the hub does
  // not show that screen again)
  std::function<void()> onTitleCelebrated;
  bool active() const { return static_cast<bool>(onFinished); }
};

// Everything chosen before a match. Etapa 2 (match engine) starts from this.
struct MatchSetup {
  std::string collection;  // collection picked in the first step
  TeamSelection home, away;
  std::string stadiumId;
  int halfLengthMinutes = 5;
  int difficulty = 2;
  std::string weather = "clear";
  std::string timeOfDay = "night";
  int humanSide = 0;  // team controlled with keyboard + mouse: 0 home, 1 away, -1 none (CPU x CPU)
  MatchContext context;  // a competition's match (empty: a friendly)
  // Clubs the kits/lineups were prepared for (to know when to rebuild them).
  std::string preparedHome, preparedAway;
};

std::vector<std::string> clubCollections(const Database& db);
std::vector<const Club*> clubsInCollection(const Database& db, const std::string& collection);
std::string collectionLabel(const Database& db, const std::string& collection);

// "Premier League 2026/27" when both clubs play in the same registered league, otherwise "Amistoso".
std::string competitionLabel(const Database& db, const MatchSetup& m);
// Id of that competition: the league id, otherwise kFriendlyCompetitionId.
std::string competitionId(const Database& db, const MatchSetup& m);

// Outfield kits a club can choose from (home, away, third, alternatives).
std::vector<const Kit*> selectableKits(const Club& c);
// First kit of the visitor that does not clash with the home kit (falls back to its home kit).
std::string chooseAwayKit(const Club& away, const Kit& homeKit);
// Default kits, lineups and stadium for the chosen clubs.
void prepareMatchDefaults(const Database& db, MatchSetup& m, const Settings& prefs);

const Kit& kitOrHome(const Club& c, const std::string& kitId);

// Goalkeeper kit with this id, else the club's primary goalkeeper kit.
const Kit& keeperKitOr(const Club& c, const std::string& kitId);
// Goalkeeper kit that stands out from both outfield kits (and, for the
// visiting keeper, from the home keeper): the primary one when it does, else
// the secondary one, else the most distinct of them.
std::string chooseKeeperKit(const Club& c, const Kit& ownKit, const Kit& opponentKit, const Kit* opponentKeeper);
// Chooses again the goalkeeper kits the player did not pick (after a club or
// an outfield kit changes); a valid kit picked by the player is kept.
void refreshKeeperKits(const Database& db, MatchSetup& m);
// Kit a player wears in a lineup: the goalkeeper kit in goal, else the outfield one.
inline const Kit& lineupKit(bool inGoal, const Kit& outfield, const Kit& keeper) { return inGoal ? keeper : outfield; }

}  // namespace rsf
