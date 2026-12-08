#include "customization/SquadActions.hpp"

#include <algorithm>

#include "core/Strings.hpp"
#include "players/PlayerFactory.hpp"

namespace rsf {

namespace {

constexpr const char* kGenericPrefix = "Genérico ";

// Number after "Genérico " (0 when the name is something else).
int genericIndex(const Player& p) {
  if (!str::startsWith(p.name, kGenericPrefix)) return 0;
  std::string rest = p.name.substr(std::string(kGenericPrefix).size());
  if (rest.empty() || rest.size() > 4) return 0;
  int n = 0;
  for (char c : rest) {
    if (c < '0' || c > '9') return 0;
    n = n * 10 + (c - '0');
  }
  return n;
}

}  // namespace

bool isGenericPlayer(const Player& p) { return p.custom && genericIndex(p) > 0; }

int completeSquad(Database& db, const std::string& clubId, std::string* err) {
  const Club* club = db.club(clubId);
  if (!club) {
    if (err) *err = "Clube inexistente.";
    return -1;
  }
  std::vector<Player> squad = db.squad(clubId);
  std::vector<Pos> need = missingSquadPositions(squad);
  if (need.empty()) return 0;
  int level = squadLevel(squad);
  level = level > 0 ? std::max(45, level - 3) : 62;
  int next = 1;
  for (const Player& p : squad) next = std::max(next, genericIndex(p) + 1);
  for (Pos pos : need) {
    std::string name = kGenericPrefix + std::to_string(next);
    squad.push_back(makeGenericPlayer(db.makePlayerId(name), next, pos, level, club->country, freeShirtNumber(squad, pos)));
    ++next;
  }
  if (!db.saveSquad(clubId, squad, err)) return -1;
  return static_cast<int>(need.size());
}

bool removeCustomPlayer(Database& db, const std::string& playerId, std::string* err) {
  const Player* p = db.player(playerId);
  if (!p) {
    if (err) *err = "Jogador não encontrado.";
    return false;
  }
  if (!p->custom) {
    if (err) *err = "Somente jogadores criados no editor podem ser removidos.";
    return false;
  }
  std::string clubId = p->clubId;
  std::vector<Player> squad = db.squad(clubId);
  squad.erase(std::remove_if(squad.begin(), squad.end(), [&](const Player& q) { return q.id == playerId; }), squad.end());
  return db.saveSquad(clubId, squad, err);
}

}  // namespace rsf
