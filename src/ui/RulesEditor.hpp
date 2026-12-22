#pragma once
// The editors of a competition's rules, shared by the tournament creator and
// the scenario creator: the format and its rules as a column of selectors,
// and the criteria of the tables in order.
#include <string>
#include <vector>

#include "competitions/Competition.hpp"
#include "ui/Widgets.hpp"

namespace rsf::rulesui {

// Keeps the groups and the qualifiers inside what n clubs allow.
void fitRules(comp::Rules& r, int n);

// The format and its rules for n clubs, one selector under the other from
// the top of `column` (`zones`: the blue and red zones of a league table
// too; `formats`: the format can be changed). Widget ids "<prefix>.format",
// "<prefix>.legs", ... Returns true when something changed.
bool rulesColumn(const std::string& prefix, Rectangle column, comp::Rules& r, int n, bool zones, bool formats = true);

// The criteria of the tables in order: Enter turns one on or off, "Subir"
// and "Descer" move it; the draw of lots always last. Returns true when changed.
bool tieBreakEditor(const std::string& prefix, Rectangle r, std::vector<comp::TieBreak>& tieBreaks, widgets::ListState& state);

}  // namespace rsf::rulesui
