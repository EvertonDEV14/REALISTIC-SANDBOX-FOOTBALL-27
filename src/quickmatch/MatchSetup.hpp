#pragma once
#include <string>
#include <vector>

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
