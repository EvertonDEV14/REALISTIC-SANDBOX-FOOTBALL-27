#pragma once
// The tournament mode (official Etapa 3, item 3): a competition played on
// its own, outside the career. One of the game's competitions with their
// formats (a league of the data, the national cup of a country, the
// international cup) or one made in the tournament creator: its name,
// colours and trophy, its format (pontos corridos, mata-mata, grupos +
// mata-mata) and rules, its clubs (by league, one by one, the clubs made by
// the player, mixed) and the stadium of its final. The player controls any
// of its clubs, or none (every match simulated or watched); the rounds are
// played one after the other, in 3D or simulated, until the champion.
//
// Pure logic over the competitions' engine (nothing drawn); each tournament
// is saved in saves/tournaments/<id>.json. The game's data is never changed.
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "celebration/ChampionInfo.hpp"
#include "competitions/Competition.hpp"
#include "core/Json.hpp"

namespace rsf {

class Database;
struct MatchOutcome;
struct MatchSetup;
struct Settings;

inline constexpr int kTournamentSaveVersion = 1;

struct TournamentSave {
  std::string id;
  std::string preset;                   // the model it was made from ("" when made from scratch)
  std::vector<std::string> humanClubs;  // the clubs the player controls
  comp::Competition comp;
  bool championSeen = false;  // the champion's screen was shown
  std::string createdAt, updatedAt, gameVersion;
};

Json tournamentToJson(const TournamentSave& t);
bool tournamentFromJson(const Json& j, TournamentSave& out, std::string* err = nullptr);

namespace tournament {

// ---- the models: the game's competitions, with their formats ----
struct Preset {
  std::string key;          // "liga:<league id>", "copa-nacional:<country>", "copa-internacional"
  std::string title;        // as listed
  std::string description;  // its format and clubs, in a line
  comp::Competition comp;   // identity, rules and clubs (not started)
};
std::vector<Preset> presets(const Database& db);
// A tournament made from scratch: a name, colours, a knockout and no clubs.
comp::Competition blank();

// ---- the clubs ----
// The overall of a club's best XI (0 when it has no players).
int clubOverall(const Database& db, const std::string& clubId);
// Strongest first: the seeds of the draw.
std::vector<std::string> bySeed(const Database& db, std::vector<std::string> clubs);
// A club can play when it is in the data with at least 11 players.
bool playable(const Database& db, const std::string& clubId);

// ---- the format ----
// How many matches the rules make for `clubs` clubs (the byes not counted).
int matchCount(const comp::Rules& r, int clubs);
// The format in a sentence: "20 clubes em turno e returno: 38 rodadas e 380 jogos".
std::string formatSummary(const comp::Rules& r, int clubs);

// ---- creating ----
// What keeps the tournament from starting ("" when it can start).
std::string problem(const Database& db, const comp::Competition& c, const std::vector<std::string>& humanClubs = {});
// Starts it: the draw and the fixtures of its first stage (a new id when it
// has none). False with the reason in `err`.
bool create(const Database& db, TournamentSave& t, std::string* err = nullptr);
// The day its first round is played (its dates only order the rounds).
Date startDate(const Database& db);

// ---- playing ----
// The day of the round being played (the earliest fixture still to play);
// none when the tournament is over.
std::optional<Date> roundDate(const TournamentSave& t);
// The fixtures of that day still to play (ids), the player's clubs' first.
std::vector<int> roundFixtures(const TournamentSave& t);
// All the fixtures of that day, played or not.
std::vector<int> roundAllFixtures(const TournamentSave& t);
// The side the player controls in a fixture: 0 home, 1 away, -1 none.
int humanSide(const TournamentSave& t, const comp::Fixture& f);
bool humanPlays(const TournamentSave& t, const comp::Fixture& f);
// "Rodada 3", "Grupo B — 2ª rodada", "Semifinal — jogo de volta", "Final".
std::string fixtureLabel(const TournamentSave& t, const comp::Fixture& f);

// The strength a simulated match uses (the club's best XI in 4-3-3).
comp::SideStrength strength(const Database& db, const std::string& clubId);
// Simulates one fixture and records its result.
bool simulate(const Database& db, TournamentSave& t, int fixtureId, std::string* err = nullptr);
// Simulates the round; `withHuman` false leaves the matches of the player's
// clubs to be played. Returns how many were simulated.
int simulateRound(const Database& db, TournamentSave& t, bool withHuman);
// Simulates every match left, to the champion. Returns how many.
int simulateAll(const Database& db, TournamentSave& t);

// A fixture played in 3D: its setup (`watch`: the computer plays both sides).
std::shared_ptr<MatchSetup> matchSetup(const Database& db, const TournamentSave& t, int fixtureId, const Settings& prefs, bool watch,
                                      std::string* err = nullptr);
// The result of a 3D match recorded. A knockout tie still level gets its
// extra time and penalties simulated (the 3D match has neither yet) and a
// match left before the end its remaining minutes; `notes` says so.
bool recordPlayed(const Database& db, TournamentSave& t, int fixtureId, const MatchOutcome& o, std::vector<std::string>* notes,
                  std::string* err = nullptr);
// The title a 3D match decides (official Etapa 3, item 5.3), worked out on a
// copy of the tournament: its result recorded and, when that is not the
// last match, the round's other matches of the computer simulated (as
// completeTitleRound then simulates them in the real one); the tournament
// then finished with one of the two clubs as the champion.
std::optional<TitleDecision> titleDecidedBy(const Database& db, const TournamentSave& t, int fixtureId, const MatchOutcome& o);
// After the title ceremony of a match recorded with recordPlayed: the
// round's other matches of the computer, which decided it with that match.
// Returns how many were simulated.
int completeTitleRound(const Database& db, TournamentSave& t);

// Matches played and the matches known so far (later knockout rounds are
// added as the stages are drawn).
std::pair<int, int> progress(const comp::Competition& c);
// A player's name for the top scorers ("" when he is not in the data).
std::string playerName(const Database& db, const std::string& playerId);

}  // namespace tournament

struct TournamentSummary {
  std::string id, name, format, champion, updatedAt;
  int played = 0, total = 0;
  bool finished = false;
  bool compatible = true;
  std::string problem;  // why it cannot be opened
};

// The tournaments of the player: saves/tournaments/<id>.json.
class TournamentStore {
 public:
  explicit TournamentStore(std::filesystem::path dir) : dir_(std::move(dir)) {}
  std::vector<TournamentSummary> list() const;  // most recent first
  bool load(const std::string& id, TournamentSave& out, std::string* err = nullptr) const;
  bool save(TournamentSave& t, std::string* err = nullptr) const;  // updates updatedAt
  bool remove(const std::string& id, std::string* err = nullptr) const;
  bool exists(const std::string& id) const;

 private:
  std::filesystem::path fileFor(const std::string& id) const { return dir_ / (id + ".json"); }
  std::filesystem::path dir_;
};

}  // namespace rsf
