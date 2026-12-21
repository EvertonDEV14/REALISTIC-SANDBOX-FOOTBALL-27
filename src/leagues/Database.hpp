#pragma once
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "ads/AdCatalog.hpp"
#include "core/Paths.hpp"
#include "leagues/Country.hpp"
#include "leagues/League.hpp"
#include "players/Player.hpp"
#include "teams/Club.hpp"
#include "teams/Stadium.hpp"

namespace rsf {

// All game data of one universe: the read-only base files in data/ plus the
// player's edits stored in saves/universes/<id>/ (an override layer: a file
// there replaces the base entity with the same id; clubs marked "custom" are
// new clubs created in the editor). Loading is incremental (step) so the
// loading screen can show progress without threads.
class Database {
 public:
  bool begin(const AppPaths& paths, std::string* err);
  // Processes pending files for up to `budgetSeconds`. Returns true when done.
  bool step(double budgetSeconds);
  bool loadAll(const AppPaths& paths, std::string* err);  // begin + step until done
  bool ready() const { return ready_; }
  float progress() const;
  const std::string& stageLabel() const { return stage_; }
  const std::vector<std::string>& warnings() const { return warnings_; }

  const Universe& universe() const { return universe_; }
  const AppPaths& paths() const { return paths_; }

  // Countries
  const std::vector<Country>& countries() const { return countries_; }
  const Country* country(const std::string& code) const;
  std::string countryName(const std::string& code) const;

  // Leagues
  const std::vector<League>& leagues() const { return leagues_; }
  const League* league(const std::string& id) const;

  // Clubs
  const Club* club(const std::string& id) const;
  std::vector<const Club*> clubsInLeague(const std::string& leagueId) const;  // sorted by name
  std::vector<const Club*> customClubs() const;                              // sorted by name
  std::vector<const Club*> allClubs() const;                                 // sorted by name
  bool isModified(const std::string& clubId) const;  // has saved edits (club or squad)
  bool isCustom(const std::string& clubId) const;

  // Squads and players
  const std::vector<Player>& squad(const std::string& clubId) const;
  const Player* player(const std::string& playerId) const;
  size_t playerCount() const;

  // Stadiums
  const Stadium* stadium(const std::string& id) const;
  std::vector<const Stadium*> stadiums() const;                                   // sorted by name
  std::vector<const Club*> clubsAtStadium(const std::string& stadiumId) const;  // sorted by name
  bool isStadiumModified(const std::string& stadiumId) const;  // original stadium with saved edits

  // ---- Editing (persisted immediately in the override layer) ----
  bool saveClub(const Club& club, std::string* err);
  bool saveSquad(const std::string& clubId, const std::vector<Player>& players, std::string* err);
  bool saveStadium(const Stadium& stadium, std::string* err);
  // Creates a new club outside the registered leagues and saves it.
  std::optional<std::string> createClub(Club club, std::string* err);
  bool deleteCustomClub(const std::string& clubId, std::string* err);
  // Drops the saved edits of a registered club, going back to the original data.
  bool restoreClub(const std::string& clubId, std::string* err);
  // Same for an original stadium.
  bool restoreStadium(const std::string& stadiumId, std::string* err);
  // Removes a stadium created in the editor that no club uses.
  bool deleteCustomStadium(const std::string& stadiumId, std::string* err);

  // Advertising on the LED boards (saves/universes/<id>/ads.json, optional:
  // without it the built-in default list is used).
  const AdCatalog& ads() const { return ads_; }
  bool saveAds(const AdCatalog& ads, std::string* err);
  std::filesystem::path adsFile() const;

  std::string makeClubId(const std::string& name) const;
  std::string makePlayerId(const std::string& name) const;
  std::string makeStadiumId(const std::string& name) const;
  std::string seasonOf(const std::string& clubId) const;

 private:
  enum class TaskKind { League, Stadium, Club, Squad, OverrideLeague, OverrideStadium, OverrideClub, OverrideSquad };
  struct Task {
    TaskKind kind;
    std::filesystem::path path;
  };

  std::filesystem::path overrideDir(const char* sub) const;
  void queueDir(TaskKind kind, const std::filesystem::path& dir);
  void runTask(const Task& t);
  void finish();
  void warn(const std::string& w);
  bool loadSquadFile(const std::filesystem::path& p, std::string* clubIdOut, std::vector<Player>& out,
                     std::string* season, std::string* err) const;

  AppPaths paths_;
  Universe universe_;
  std::vector<Country> countries_;
  std::map<std::string, size_t> countryIndex_;
  std::vector<League> leagues_;
  std::map<std::string, Club> clubs_;
  std::map<std::string, std::vector<Player>> squads_;
  std::map<std::string, std::string> squadSeasons_;
  std::map<std::string, Stadium> stadiums_;
  AdCatalog ads_;
  std::map<std::string, std::filesystem::path> baseClubFiles_, baseSquadFiles_, baseStadiumFiles_;
  std::set<std::string> modifiedClubs_, modifiedSquads_, modifiedStadiums_;
  std::map<std::string, std::pair<std::string, size_t>> playerIndex_;

  std::vector<Task> tasks_;
  size_t nextTask_ = 0;
  bool ready_ = false;
  std::string stage_;
  std::vector<std::string> warnings_;
};

}  // namespace rsf
