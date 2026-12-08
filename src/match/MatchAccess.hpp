#pragma once
#include "match/Match.hpp"

namespace rsf::match {

// Direct control of a match outside the rules, for automated checks (tests
// and the screenshot tour): award a restart or end a half immediately.
// Never used by normal play.
struct MatchAccess {
  static void startRestart(Match& m, RestartKind kind, int team, Vector2 spot) { m.startRestart(kind, team, spot); }
  static void endHalf(Match& m) { m.endHalf(); }
};

}  // namespace rsf::match
