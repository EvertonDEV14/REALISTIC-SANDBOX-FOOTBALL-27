#pragma once
// The views of a competition shared by the career's Season tab and the
// tournament mode's hub: a table (a league or a group), the groups of a
// group stage and the knockout bracket (each round, its ties with both legs
// and the aggregate, the byes). The clubs in `mine` are highlighted (the
// managed club of a career, the clubs the player controls in a tournament).
#include <string>
#include <vector>

#include "competitions/Competition.hpp"
#include "raylib.h"
#include "ui/Widgets.hpp"

namespace rsf {
class Database;
}

namespace rsf::compview {

inline constexpr Color kZoneUp{76, 141, 255, 255};
inline constexpr Color kZoneDown{226, 72, 72, 255};

// The rows of a table as shown: in the order of the rules, or alphabetical
// while nobody has played (no draw of lots).
std::vector<comp::Row> shownTable(const Database& db, const comp::Competition& k, int stage, int group);

// A table: position, crest, club and the columns (J V E D GP GC SG PTS when
// it is wide, J SG PTS when slim); the first `up` rows marked blue, the
// last `down` red. `st` null: drawn without a list (no scroll, no focus).
void table(const Database& db, const std::vector<std::string>& mine, Rectangle r, const std::vector<comp::Row>& rows, int up, int down,
           widgets::ListState* st, WidgetId id, float maxRow);

// "2-1", both legs and the aggregate ("1-0  1-2  [2-2]"), the shoot-out, or
// the dates still to come, from the point of view of the tie's first club.
std::string tieScore(const comp::Competition& k, int stage, int tie, const comp::Tie& t);

// The knockout rounds as a list: a header per round (its legs and date),
// its ties and the clubs with a bye.
void knockout(const Database& db, const std::vector<std::string>& mine, const comp::Competition& k, Rectangle r, widgets::ListState& st,
              WidgetId id);

// The groups of the first stage, two per row, the qualifiers marked.
void groups(const Database& db, const std::vector<std::string>& mine, const comp::Competition& k, Rectangle r);

}  // namespace rsf::compview
