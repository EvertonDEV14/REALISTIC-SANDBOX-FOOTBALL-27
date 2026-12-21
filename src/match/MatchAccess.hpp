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
  // A card for `player` (1 yellow, 2 red) with the free kick to `team` at
  // `spot`, the way a foul gives them (the card first, then the restart).
  static void book(Match& m, int player, int kind, int team, Vector2 spot) {
    m.giveCard(player, kind);
    m.startRestart(RestartKind::FreeKick, team, spot);
  }
  // A foul by `offender` on `victim` where the victim is, with the ball loose
  // (no advantage): the referee's decision as in play (severity > 0.74 a
  // yellow, > 1.18 a red; the free kick or the penalty).
  static void foul(Match& m, int offender, int victim, float severity) {
    m.owner = -1;
    m.lastTeam = m.teamOf(offender);
    m.callFoul(offender, victim, severity, false, m.players[static_cast<size_t>(victim)].body.pos);
  }
  static void setScore(Match& m, int home, int away) {
    m.teams[0].score = home;
    m.teams[1].score = away;
  }
  static void setHalf(Match& m, int half) { m.half_ = half; }
  // The reaction to a chance missed by `shooter` (decisive: the special one).
  static void missCeremony(Match& m, int shooter, bool decisive) { m.startMissCeremony(shooter, decisive); }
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
    m.ball.inGoal = end;  // over the line inside the goal: the net holds it from inside
    m.owner = -1;
    m.lastTouch = scorer;
    m.lastTeam = team;
    m.lastKicker = scorer;
    m.lastKickType = KickType::Shot;
    m.onGoal(end);
  }
};

}  // namespace rsf::match
