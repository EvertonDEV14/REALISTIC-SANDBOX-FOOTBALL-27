#pragma once
#include <array>
#include <string>
#include <string_view>
#include <vector>

#include "players/Player.hpp"

namespace rsf {

// Slot coordinates: x 0 (left) .. 1 (right); y 0 (own goal) .. 1 (opponent goal).
struct FormationSlot {
  Pos pos;
  float x, y;
};

struct Formation {
  std::string id;    // "4-3-3"
  std::string name;  // "4-3-3 (Ofensivo)"
  std::array<FormationSlot, 11> slots;
};

const std::vector<Formation>& formations();
const Formation& formationById(std::string_view id);  // falls back to 4-3-3

// Rating of a player in a slot: the attribute-based rating at that position
// minus a familiarity penalty when it is not one of his positions.
int ratingInSlot(const Player& p, Pos slot);

struct Lineup {
  std::string formationId = "4-3-3";
  std::array<int, 11> starters{};  // indices into the squad (-1 = empty)
  std::vector<int> bench;          // substitutes
  std::vector<int> reserves;       // not in the match-day squad
  // The formation's slots as dragged on the board (item 3.2): where each
  // one plays and the position that spot is. Empty: the formation's own.
  // Slot 0, the goalkeeper's, never moves.
  std::vector<FormationSlot> shape;
};

// The slots a lineup plays: the dragged shape, or its formation's.
std::array<FormationSlot, 11> lineupSlots(const Lineup& l);

// Best XI for the formation (optimal assignment), then the bench (a backup
// goalkeeper first, then the highest rated players).
Lineup autoLineup(const std::vector<Player>& squad, const Formation& f, int benchSize = 9);

struct TeamRatings {
  int att = 0, mid = 0, def = 0, ovr = 0;
  float stars = 0.5f;  // 0.5 .. 5.0
};

// Minimum-cost assignment of `rows` to `cols` >= rows (cost[row][col]): the
// column given to each row.
std::vector<int> minCostAssignment(const std::vector<std::vector<int>>& cost, int rows, int cols);

// Keeps the same starting players and moves them to the best slots of another formation.
Lineup changeFormation(const std::vector<Player>& squad, const Lineup& current, const Formation& f);

TeamRatings teamRatings(const std::vector<Player>& squad, const Lineup& lineup);
float starsForOverall(int ovr);
// Convenience: ratings of the automatically chosen best XI in 4-3-3.
TeamRatings clubStrength(const std::vector<Player>& squad);

}  // namespace rsf
