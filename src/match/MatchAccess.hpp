#pragma once
#include "match/Match.hpp"

namespace rsf::match {

// Direct control of a match outside the rules, for automated checks (tests
// and the screenshot tour): award a restart, end a half, give a player the
// ball or score a goal immediately.
// Never used by normal play.
struct MatchAccess {
  static void startRestart(Match& m, RestartKind kind, int team, Vector2 spot) { m.startRestart(kind, team, spot); }
  static void endHalf(Match& m) { m.endHalf(); }
  // The clock of the half at `seconds` (game time), `added` minutes on the board.
  static void setClock(Match& m, float seconds, int added) {
    m.clock_ = seconds;
    m.addedShown_ = added;
    m.clockRunning_ = true;
  }
  // `i` takes the ball as if it had just come to him: under control, or with
  // a heavy touch that knocks it on.
  static void giveBall(Match& m, int i, bool clean) { m.giveBall(i, clean); }
  // Goal scored by `scorer` (match index): the ball is put in the net as if
  // his shot had just crossed the line, and the rules record it as usual.
  static void scoreGoal(Match& m, int scorer) {
    int team = m.teamOf(scorer);
    int end = m.attackDir(team);
    m.ball.pos = Vector3{static_cast<float>(end) * (kHalfLength + 1.2f), 0.4f, 0.8f};
    m.ball.vel = Vector3{0.0f, 0.0f, 0.0f};
    m.owner = -1;
    m.lastTouch = scorer;
    m.lastTeam = team;
    m.lastKicker = scorer;
    m.lastKickType = KickType::Shot;
    m.onGoal(end);
  }
};

}  // namespace rsf::match
