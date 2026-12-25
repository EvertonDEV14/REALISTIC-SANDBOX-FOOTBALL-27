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
  // (no advantage): he goes down (`down` false: or not, by the contact), and
  // the referee's decision as in play (severity > 0.74 a yellow, > 1.18 a
  // red; the free kick or the penalty). A straight red is shown without the
  // confrontation that now and then comes before it (`clash` 1: with it, if
  // somebody of the victim's team is near enough to come; 0: as the foul has
  // it in play).
  static void foul(Match& m, int offender, int victim, float severity, bool down = true, int clash = -1) {
    m.owner = -1;
    m.lastTeam = m.teamOf(offender);
    m.clashWish_ = clash;
    m.callFoul(offender, victim, severity, down, m.players[static_cast<size_t>(victim)].body.pos);
    m.clashWish_ = 0;
  }
  // The same foul made by a standing tackle: `offender` lunges at `victim`
  // (the tackle's motion, already resolved: the foul is its contact, it
  // wins no ball) and the referee gives it.
  static void tackleFoul(Match& m, int offender, int victim, float severity, int clash = -1) {
    MatchPlayer& o = m.players[static_cast<size_t>(offender)];
    const Vector2 v = m.players[static_cast<size_t>(victim)].body.pos;
    const Vector2 d{v.x - o.body.pos.x, v.y - o.body.pos.y};
    if (len(d) > 0.05f) {
      o.body.actDir = norm(d);
      o.body.facing = angleOf(d);
    }
    o.body.act = Act::Tackle;
    o.body.actTime = 0.0f;
    o.body.actDur = 0.42f;
    o.kickReleased = true;  // resolved: tackleContacts leaves it alone
    foul(m, offender, victim, severity, true, clash);
  }
  // The contact of `by` on `victim` (Match::knock): the push it gives him,
  // as a challenge in play would (a foul called right after keeps it).
  static void knock(Match& m, int victim, int by, float height, float force, float closing = -1.0f) {
    m.knock(victim, by, height, force, closing);
  }
  // ... and what it does to him (Match::takeContact): down (true), or
  // knocked off his stride and up.
  static bool takeContact(Match& m, int i, float ease = 1.0f, bool moved = false) { return m.takeContact(i, ease, moved); }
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
  // `i` strikes the ball at his feet towards `target` (a point on the goal
  // line), the shot ordered the way a player orders one: the swing, then the
  // ball off his foot and the shot recorded (its kick event, its flight).
  static void shoot(Match& m, int i, Vector2 target, float power, float aimHeight, bool exact = false) {
    PlayerCommand c;
    c.order.exact = exact;
    c.kick = true;
    c.order.type = KickType::Shot;
    c.order.target = target;
    c.order.power = power;
    c.order.aimHeight = aimHeight;
    m.applyCommand(i, c);
  }
  // A strike set up to score, in play: `striker` with the ball at his feet
  // `out` metres from the goal line to the left of the goal, the keeper
  // caught at his near post, the defenders near him moved away; he shoots
  // into the far corner, without his error (the ball flies and goes in as any
  // shot would, with its kick and its goal events). False when it cannot be
  // set (not in play, or his shot already on its way).
  static bool strikeToScore(Match& m, int striker, float out = 15.0f) {
    MatchPlayer& sp = m.players[static_cast<size_t>(striker)];
    if (m.phase() != Phase::Play || m.shotInFlight || sp.kickPending || !sp.active) return false;
    const int team = sp.team;
    const float fe = static_cast<float>(m.attackDir(team));
    const Vector2 at{fe * (kHalfLength - out), -5.0f};
    const Vector2 target{fe * kHalfLength, 2.6f};
    Body& sb = sp.body;
    sp.recover = 0.0f;
    sp.touchCooldown = 0.0f;
    sb.act = Act::None;
    sb.pos = at;
    sb.vel = Vector2{0.0f, 0.0f};
    sb.facing = angleOf(Vector2{target.x - at.x, target.y - at.y});
    for (int i = 0; i < static_cast<int>(m.players.size()); ++i) {
      MatchPlayer& q = m.players[static_cast<size_t>(i)];
      if (i == striker || !q.active) continue;
      if (q.keeper && q.team != team) {
        q.body.pos = Vector2{fe * (kHalfLength - 1.2f), -2.9f};
        q.body.vel = Vector2{0.0f, 0.0f};
      } else if (!q.keeper && dist(q.body.pos, at) < 14.0f) {
        q.body.pos = Vector2{fe * (kHalfLength - 32.0f), q.body.pos.y};
      }
    }
    const Vector2 f = fromAngle(sb.facing);
    m.ball = BallState{};
    m.ball.pos = Vector3{at.x + f.x * 0.45f, kBallRadius, at.y + f.y * 0.45f};
    m.offsideArmed = false;
    m.giveBall(striker, true);
    shoot(m, striker, target, 0.85f, 0.3f, true);
    return true;
  }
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
