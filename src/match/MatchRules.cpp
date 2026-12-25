// Laws of the game: goals, ball out of play, fouls, advantage, cards,
// offside, restarts, kick-offs, half time and full time.
#include <algorithm>

#include "match/Match.hpp"
#include "match/BallHold.hpp"

namespace rsf::match {

namespace {
float sgn(float v) { return v >= 0.0f ? 1.0f : -1.0f; }
constexpr float kZoneTolerance = 0.15f;  // metres inside a restart zone still accepted
constexpr float kZoneWait = 6.0f;        // longest wait for the distances (s)
constexpr float kPenaltyWait = 0.9f;     // a penalty taker's moment at his mark before the whistle (s)

// A set piece worth playing before the end of the half: a corner, or a free
// kick or a throw-in in the attacking third. A goal kick, a dropped ball or a
// free kick or throw-in elsewhere is the moment to end it.
bool worthPlaying(RestartKind kind, float depth) {
  switch (kind) {
    case RestartKind::Corner: return true;
    case RestartKind::FreeKick:
    case RestartKind::IndirectFreeKick:
    case RestartKind::ThrowIn: return depth > kHalfLength / 3.0f;
    default: return false;
  }
}
}  // namespace

void Match::checkGoalAndOut() {
  const Vector3& p = ball.pos;
  // Goal: the whole ball crossed the line between the posts, under the bar.
  if (ball.inGoal != 0 && std::fabs(p.x) > kHalfLength + kBallRadius) {
    onGoal(ball.inGoal);
    return;
  }
  if (std::fabs(p.z) > kHalfWidth + kBallRadius) {
    int team = lastTeam >= 0 ? other(lastTeam) : 0;
    Vector2 spot{clampf(p.x, -kHalfLength + 0.6f, kHalfLength - 0.6f), sgn(p.z) * kHalfWidth};
    emit(EventType::Out, team, lastTouch, 0.0f, -1, static_cast<int>(RestartKind::ThrowIn));
    if (shotInFlight) emit(EventType::NearMiss, shotTeam, lastKicker, 0.0f);
    startRestart(RestartKind::ThrowIn, team, spot);
    return;
  }
  if (std::fabs(p.x) > kHalfLength + kBallRadius && ball.inGoal == 0) {
    int end = p.x > 0.0f ? 1 : -1;
    int defending = attackDir(0) == end ? 1 : 0;
    int attacking = other(defending);
    bool nearMiss = shotInFlight && std::fabs(p.z) < kGoalHalfWidth + 3.0f && p.y < kGoalHeight + 2.0f;
    if (nearMiss) emit(EventType::NearMiss, shotTeam, lastKicker, 1.0f);
    if (lastTeam == attacking || lastTeam < 0) {
      Vector2 spot{static_cast<float>(end) * (kHalfLength - 5.0f), sgn(p.z) * 5.5f};
      emit(EventType::Out, defending, lastTouch, 0.0f, -1, static_cast<int>(RestartKind::GoalKick));
      startRestart(RestartKind::GoalKick, defending, spot);
      // a real goal kick: the keeper goes for the ball (MatchPrep.cpp)
      if (phase_ == Phase::Restart && restart.kind == RestartKind::GoalKick) beginGoalKickFetch();
    } else {
      Vector2 spot{static_cast<float>(end) * (kHalfLength - 0.35f), sgn(p.z) * (kHalfWidth - 0.35f)};
      emit(EventType::Out, attacking, lastTouch, 0.0f, -1, static_cast<int>(RestartKind::Corner));
      startRestart(RestartKind::Corner, attacking, spot);
    }
  }
}

void Match::onGoal(int end) {
  int scoring = attackDir(0) == end ? 0 : 1;
  GoalRecord g;
  g.team = scoring;
  g.scorer = lastTouch;
  g.ownGoal = lastTeam >= 0 && lastTeam != scoring;
  // a keeper's parry into his own net after a shot is the shooter's goal
  if (g.ownGoal && lastKicker >= 0 && teamOf(lastKicker) == scoring && isShot(lastKickType) &&
      players[lastTouch].keeper && simTime_ - lastShotTime_ < 1.5f) {
    g.scorer = lastKicker;
    g.ownGoal = false;
  }
  if (!g.ownGoal && g.scorer >= 0) {
    int a = assistFrom[g.scorer];
    if (a >= 0 && a != g.scorer && teamOf(a) == scoring) g.assist = a;
  }
  g.penalty = penaltyInProgress && lastTouch == penaltyKicker && lastKicker == penaltyKicker;
  g.minute = displayMinute();
  g.added = clock_ > 45.0f * 60.0f ? static_cast<int>((clock_ - 45.0f * 60.0f) / 60.0f) + 1 : 0;
  if (g.scorer >= 0) g.scorerId = players[g.scorer].info.id;
  if (g.scorer >= 0) g.scorerName = players[g.scorer].info.shortName.empty() ? players[g.scorer].info.name
                                                                             : players[g.scorer].info.shortName;
  if (g.assist >= 0) g.assistName = players[g.assist].info.shortName.empty() ? players[g.assist].info.name
                                                                             : players[g.assist].info.shortName;
  teams[scoring].score++;
  stats.team[scoring].goals++;
  stats.goals.push_back(g);
  emit(EventType::Goal, scoring, g.scorer, g.ownGoal ? 1.0f : 0.0f, g.assist);
  phase_ = Phase::GoalPause;
  phaseTime_ = 0.0f;
  pendingGoalEnd_ = end;
  loseTime(35.0f, false);  // counted for the board; the celebration runs the clock at 1:1, the kick-off waits stopped
  owner = -1;
  shotInFlight = false;
  passPending = false;
  penaltyInProgress = false;
  penaltyKickLive_ = false;
  offsideArmed = false;
  advantage = false;
  for (auto& pc : pendingCards) giveCard(pc.player, pc.kind);
  pendingCards.clear();
  for (auto& pl : players) {
    pl.kickPending = false;
    pl.body.holdingBall = false;
  }
  // the scorer celebrates, the keeper reacts (MatchCeremony.cpp)
  startGoalCeremony(scoring, g.ownGoal ? -1 : g.scorer, g.assist, end);
}

void Match::callFoul(int offender, int victim, float severity, bool down, Vector2 where) {
  if (phase_ != Phase::Play) return;
  int offTeam = teamOf(offender);
  int vicTeam = other(offTeam);
  stats.team[offTeam].fouls++;
  // (in the box the fouling team defends: a penalty; the event says so, as
  // its type documents: extra 1)
  const bool penalty = inPenaltyArea(where, -attackDir(offTeam));
  emit(EventType::Foul, offTeam, offender, severity, victim, penalty ? 1 : 0);
  MatchPlayer& v = players[victim];
  // the contact he was fouled with: the challenge gave its own, and by it he
  // went down or stumbled on (takeContact); if not, the offender at his hips
  const float length = 0.9f + 0.6f * severity;
  if (v.body.hitAge > 0.05f) {
    knock(victim, offender, 0.35f, 0.4f + 0.8f * severity);
    if (!down) takeContact(victim, stagger::kFoulFooting, false, length);
  }
  if (down && v.body.act != Act::Fall) fall::start(v.body, length);
  v.kickPending = false;
  // a keeper fouled with the ball in his hands keeps it
  if (owner == victim && !v.body.holdingBall) owner = -1;
  loseTime(6.0f, false);

  // Denying an obvious goal-scoring opportunity: last defender, attacker
  // heading to goal in the final third.
  bool dogso = false;
  {
    int dir = attackDir(vicTeam);
    float x = where.x * static_cast<float>(dir);
    if (x > kHalfLength - 32.0f && std::fabs(where.y) < 22.0f) {
      int between = 0;
      for (int k = 0; k < kPlayersPerTeam; ++k) {
        const MatchPlayer& q = players[first(offTeam) + k];
        if (!q.active || q.keeper || first(offTeam) + k == offender) continue;
        if (q.body.pos.x * static_cast<float>(dir) > x) between++;
      }
      dogso = between == 0;
    }
  }
  int card = 0;
  if (severity > kRedFoul) card = 2;
  else if (severity > kYellowFoul) card = 1;
  if (dogso) card = std::max(card, penalty ? 1 : 2);

  // Advantage: the fouled team keeps the ball in a promising position.
  bool keeps = (owner >= 0 && teamOf(owner) == vicTeam) ||
               (owner < 0 && lastTeam == vicTeam && dist(ballGround(), v.body.pos) > 1.5f);
  float ahead = where.x * static_cast<float>(attackDir(vicTeam));
  if (!penalty && keeps && ahead > -8.0f && !dogso && chance(rng_, 0.8f)) {
    advantage = true;
    advantageTime = 0.0f;
    advantageTeam = vicTeam;
    advantageSpot = where;
    if (card) pendingCards.push_back({offender, card});
    emit(EventType::Advantage, vicTeam, victim);
    officials[0].body.act = Act::Signal;
    officials[0].body.actTime = 0.0f;
    officials[0].body.actDur = 1.4f;
    officials[0].body.actDir = Vector2{static_cast<float>(attackDir(vicTeam)), 0.0f};
    return;
  }
  // (a straight red for the foul itself: now and then they square up to each
  // other first, and the card comes at the end of it: MatchClash.cpp)
  const bool clash = card == 2 && !dogso && clashComes(offender, victim, severity);
  if (clash) startClash(offender, victim);
  else if (card) giveCard(offender, card);
  if (penalty) {
    int end = attackDir(vicTeam);
    startRestart(RestartKind::Penalty, vicTeam, Vector2{static_cast<float>(end) * (kHalfLength - kPenaltySpot), 0.0f}, offender,
                 victim);
  } else {
    Vector2 spot = clampToRect(where, kHalfLength - 0.5f, kHalfWidth - 0.5f);
    startRestart(RestartKind::FreeKick, vicTeam, spot, offender, victim);
  }
  if (clash) castClash();
}

void Match::giveCard(int player, int kind) {
  MatchPlayer& p = players[player];
  if (!p.active) return;
  if (kind == 1) {
    p.yellows++;
    if (p.yellows >= 2) kind = 3;
  }
  CardRecord c;
  c.team = p.team;
  c.player = player;
  c.kind = kind;
  c.minute = displayMinute();
  c.name = p.info.shortName.empty() ? p.info.name : p.info.shortName;
  c.playerId = p.info.id;
  stats.cards.push_back(c);
  if (kind == 1) stats.team[p.team].yellow++;
  else stats.team[p.team].red++;
  if (kind == 3) stats.team[p.team].yellow++;
  emit(EventType::Card, p.team, player, static_cast<float>(kind));
  // the referee walks up to him and shows it (MatchCeremony.cpp); without the
  // ceremony (switched off, or another card being shown) he shows it at once
  startCardCeremony(player, kind);
  const bool shown = ceremony_.kind == CeremonyKind::Card && ceremony_.actor == player;
  if (!shown) {
    Official& ref = officials[0];
    ref.body.act = Act::Card;
    ref.body.actTime = 0.0f;
    ref.body.actDur = 1.6f;
    ref.body.actParam = kind == 1 ? 1.0f : 2.0f;
  }
  loseTime(20.0f, true);
  if (kind >= 2) {
    // Sent off: out of the game at once; he walks off the pitch (after the
    // card is shown to him, when there is the ceremony) by the nearest line
    bool wasKeeper = p.keeper;
    p.active = false;
    p.body.holdingBall = false;
    p.kickPending = false;
    if (owner == player) owner = -1;
    if (!shown) sendOff(player, 0.0f);
    if (wasKeeper) {
      // the outfield player with the best goalkeeping attributes goes in goal
      int best = -1;
      float bestV = -1.0f;
      for (int k = 0; k < kPlayersPerTeam; ++k) {
        int i = first(p.team) + k;
        const MatchPlayer& q = players[i];
        if (!q.active) continue;
        float v = q.sk.gkDiving + q.sk.gkHandling + q.sk.gkReflexes + q.sk.gkPositioning;
        if (v > bestV) {
          bestV = v;
          best = i;
        }
      }
      if (best >= 0) {
        players[best].keeper = true;
        players[best].role = Pos::GK;
      }
    }
    if (controlled_ == player) controlled_ = -1;
  }
}

void Match::armOffside(int passer) {
  offsideArmed = true;
  offsideTeam = teamOf(passer);
  offsidePosition.fill(false);
  int t = offsideTeam;
  float dir = static_cast<float>(attackDir(t));
  float line = offsideLine(other(t)) * dir;
  float bx = ball.pos.x * dir;
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    int j = first(t) + k;
    if (j == passer || !players[j].active) continue;
    float x = players[j].body.pos.x * dir;
    offsidePosition[j] = x > 0.0f && x > bx + 0.05f && x > line + 0.12f;
  }
}

void Match::checkOffsideOnTouch(int i) {
  if (!offsideArmed || phase_ != Phase::Play) return;
  if (teamOf(i) != offsideTeam) {
    offsideArmed = false;
    return;
  }
  if (i == lastKicker && i == lastTouch) return;  // the passer himself
  offsideArmed = false;
  if (!offsidePosition[i]) return;
  int t = teamOf(i);
  stats.team[t].offsides++;
  emit(EventType::Offside, t, i);
  // the assistant on that half raises the flag
  Official& a = players[i].body.pos.x < 0.0f ? officials[1] : officials[2];
  a.flagUp = 2.5f;
  a.body.act = Act::Signal;
  a.body.actTime = 0.0f;
  a.body.actDur = 2.0f;
  Vector2 spot = clampToRect(players[i].body.pos, kHalfLength - 0.5f, kHalfWidth - 0.5f);
  startRestart(RestartKind::IndirectFreeKick, other(t), spot);
}

void Match::startRestart(RestartKind kind, int team, Vector2 spot, int offender, int victim) {
  phase_ = Phase::Restart;
  phaseTime_ = 0.0f;
  setPieceKicker_ = -1;  // a dead ball: the last set piece is over
  restart = RestartState{};
  restart.kind = kind;
  restart.team = team;
  restart.spot = spot;
  restart.offender = offender;
  restart.victim = victim;
  restart.cpuDelay = frand(rng_, 0.7f, 1.6f);
  owner = -1;
  passPending = false;
  passReceiver = -1;
  shotInFlight = false;
  offsideArmed = false;
  penaltyInProgress = false;
  penaltyKickLive_ = false;
  penaltyDiveSet_ = false;
  advantage = false;
  for (auto& pl : players) {
    pl.kickPending = false;
    if (pl.body.holdingBall) pl.body.holdingBall = false;
    if (pl.body.act == Act::GkHold) pl.body.act = Act::None;
  }
  for (auto& pc : pendingCards) giveCard(pc.player, pc.kind);
  pendingCards.clear();
  switch (kind) {
    case RestartKind::ThrowIn: loseTime(3.0f, false); break;
    case RestartKind::Corner:
      loseTime(7.0f, false);
      stats.team[team].corners++;
      break;
    case RestartKind::GoalKick: loseTime(7.0f, false); break;
    case RestartKind::FreeKick:
    case RestartKind::IndirectFreeKick: loseTime(9.0f, false); break;
    case RestartKind::Penalty: loseTime(30.0f, true); break;
    default: loseTime(3.0f, false); break;
  }
  chooseTaker();
  // a free kick to shoot from, a corner, a penalty: the taker prepares it
  // (MatchPrep.cpp)
  if (shootingFreeKick(kind, spot, oppGoal(team))) beginFreeKickPrep();
  if (kind == RestartKind::Corner) beginCornerPrep();
  if (kind == RestartKind::Penalty) beginPenaltyPrep();
  emit(EventType::Whistle, team, -1, 0.0f, -1, static_cast<int>(kind));
  Official& ref = officials[0];
  if (ref.body.act == Act::None || ref.body.act == Act::Signal) {
    ref.body.act = Act::Signal;
    ref.body.actTime = 0.0f;
    ref.body.actDur = 1.3f;
    ref.body.actDir = Vector2{static_cast<float>(attackDir(team)), 0.0f};
    if (kind == RestartKind::Penalty) ref.body.actDir = norm(Vector2{spot.x - ref.body.pos.x, spot.y - ref.body.pos.y});
  }
  // a penalty: the defenders at the referee about it (MatchCeremony.cpp)
  if (kind == RestartKind::Penalty) startProtestCeremony();
  // A defending human gets a player who is not in the wall / not the keeper.
  if (cfg_.humanTeam >= 0 && cfg_.humanTeam != team && controlled_ >= 0 && players[controlled_].keeper &&
      kind != RestartKind::Penalty)
    requestSwitch();
}

void Match::chooseTaker() {
  int t = restart.team;
  int best = -1;
  float bestV = -1e9f;
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    int i = first(t) + k;
    const MatchPlayer& p = players[i];
    if (!p.active) continue;
    float d = dist(p.body.pos, restart.spot);
    float v = -d;
    switch (restart.kind) {
      case RestartKind::GoalKick:
        v = p.keeper ? 100.0f : -d;
        break;
      case RestartKind::Corner: {
        if (p.keeper) continue;
        bool boxPlayer = p.role == Pos::CB || p.role == Pos::ST;
        v = p.sk.crossing * 10.0f - d * 0.05f - (boxPlayer ? 6.0f : 0.0f);
        break;
      }
      case RestartKind::Penalty:
        if (p.keeper) continue;
        v = p.sk.finishing * 6.0f + p.sk.composure * 4.0f;
        break;
      case RestartKind::FreeKick: {
        if (p.keeper && dist(restart.spot, ownGoal(t)) > 25.0f) continue;
        float goalD = dist(restart.spot, oppGoal(t));
        if (goalD < 32.0f) v = (p.sk.finishing * 0.3f + p.sk.longShots * 0.3f + p.sk.crossing * 0.4f) * 10.0f - d * 0.03f;
        else v = -d + (p.keeper && dist(restart.spot, ownGoal(t)) < 20.0f ? 5.0f : 0.0f);
        break;
      }
      case RestartKind::IndirectFreeKick:
        v = -d + (p.keeper && dist(restart.spot, ownGoal(t)) < 18.0f ? 6.0f : 0.0f);
        if (p.keeper && dist(restart.spot, ownGoal(t)) >= 18.0f) continue;
        break;
      case RestartKind::ThrowIn: {
        if (p.keeper) continue;
        bool wide = p.role == Pos::LB || p.role == Pos::RB || p.role == Pos::LWB || p.role == Pos::RWB ||
                    p.role == Pos::LM || p.role == Pos::RM;
        v = -d + (wide ? 4.0f : 0.0f);
        break;
      }
      case RestartKind::Kickoff: {
        if (p.keeper) continue;
        // the most advanced player
        v = slotSpot(t, p.slot).y * 10.0f;
        break;
      }
      default:
        if (p.keeper) continue;
        break;
    }
    if (v > bestV) {
      bestV = v;
      best = i;
    }
  }
  restart.taker = best;
}

void Match::updateRestart() {
  if (phase_ != Phase::Restart && phase_ != Phase::Kickoff) return;
  restart.timer += kDt;
  if (ceremonyHolds()) restart.held = restart.timer;
  // Everybody must respect the distances before the ball can be played; a
  // player who cannot get clear does not hold the game up for ever.
  const float since = restart.timer - restart.held;  // (or since a scene that kept it waiting was over)
  const bool waited = since > kZoneWait;
  if (phase_ == Phase::Kickoff) {
    if (!restart.ready && restart.timer > 1.0f && !substitutionUnderway() && !ceremonyHolds() && !presentationHold() &&
        (zones::allClear(*this, kZoneTolerance) || waited)) {
      restart.ready = true;
      restart.readyTime = restart.timer;
    }
    return;
  }
  // The taker prepares it himself (a goal kick: MatchPrep.cpp), or the ball
  // is put on the spot for him.
  const bool prepared = restart.stage != PrepStage::None;
  if (prepared) updatePrep();
  if (!prepared && !restart.placed && restart.timer > 0.9f) {
    restart.placed = true;
    ball.pos = at(restart.spot, kBallRadius);
    ball.vel = ball.spin = Vector3{0, 0, 0};
    ball.inGoal = 0;
  }
  if (!restart.placed || restart.ready) return;
  int tk = restart.taker;
  if (tk < 0 || !players[tk].active) {
    chooseTaker();
    return;
  }
  if (prepared) {
    // ready at the start of his run-up, once the others have cleared the area
    // (a penalty: the keeper on his line, and his moment there first)
    bool set = restart.stage == PrepStage::Set;
    bool clearNow = zones::allClear(*this, kZoneTolerance) || (restart.stageTime >= kZoneWait && waited);
    if (set && restart.kind == RestartKind::Penalty && restart.stageTime < 6.0f) {
      int gk = keeperOf(other(restart.team));
      float lineX = static_cast<float>(attackDir(restart.team)) * (kHalfLength - 0.25f);
      if (restart.stageTime < kPenaltyWait || (gk >= 0 && std::fabs(players[gk].body.pos.x - lineX) > 0.8f)) set = false;
    }
    if (set && clearNow && !substitutionUnderway() && !ceremonyHolds() && !presentationHold()) {
      restart.ready = true;
      restart.readyTime = restart.timer;
    }
    return;
  }
  MatchPlayer& p = players[tk];
  float minTime = 1.2f;
  switch (restart.kind) {
    case RestartKind::Corner: minTime = 2.4f; break;
    case RestartKind::GoalKick: minTime = 2.2f; break;
    case RestartKind::FreeKick: minTime = 2.8f; break;
    case RestartKind::IndirectFreeKick: minTime = 2.2f; break;
    case RestartKind::Penalty: minTime = 3.2f; break;
    default: break;
  }
  const float d = dist(p.body.pos, restart.spot);
  const float scale = hold::bodyScale(p.body.height);
  bool atBall = d < 0.9f;
  if (restart.kind == RestartKind::ThrowIn) {
    // at his place behind the line, still and facing the pitch (held up on
    // his way: from wherever he reaches the ball)
    const bool late = since > 5.5f;
    const float turned = std::fabs(wrapAngle(p.body.facing - hold::throwInFacing(restart.spot)));
    atBall = dist(p.body.pos, hold::throwInPlace(restart.spot, scale)) < (late ? 0.4f : 0.11f) &&
             len(p.body.vel) < (late ? 0.9f : 0.45f) && turned < (late ? 0.6f : 0.25f);
  }
  if (restart.kind == RestartKind::Penalty) {
    atBall = dist(p.body.pos, restart.mark) < 0.5f;  // at the start of his run-up
    int gk = keeperOf(other(restart.team));
    if (gk >= 0) {
      float lineX = static_cast<float>(attackDir(restart.team)) * (kHalfLength - 0.25f);
      if (std::fabs(players[gk].body.pos.x - lineX) > 0.8f && since < 8.0f) atBall = false;
    }
  }
  if (since > 9.0f && !atBall) {
    // safety net: the taker is moved next to the ball (a penalty: to his mark)
    Vector2 dir = norm(Vector2{oppGoal(p.team).x - restart.spot.x, oppGoal(p.team).y - restart.spot.y});
    p.body.pos = restart.kind == RestartKind::Penalty   ? restart.mark
                 : restart.kind == RestartKind::ThrowIn ? hold::throwInPlace(restart.spot, scale)
                                                        : Vector2{restart.spot.x - dir.x * 0.6f, restart.spot.y - dir.y * 0.6f};
    if (restart.kind == RestartKind::ThrowIn) p.body.facing = hold::throwInFacing(restart.spot);
    p.body.vel = Vector2{0, 0};
    atBall = true;
  }
  bool clear = zones::allClear(*this, kZoneTolerance) || (restart.timer >= minTime + kZoneWait && waited);
  if (atBall && restart.timer >= minTime && clear && !substitutionUnderway() && !ceremonyHolds() && !presentationHold()) {
    restart.ready = true;
    restart.readyTime = restart.timer;
    // a penalty: the kick, once ordered, is struck at the end of the run-up
    if (restart.kind == RestartKind::Penalty) {
      restart.stage = PrepStage::Set;
      restart.stageTime = 0.0f;
    }
    if (restart.kind == RestartKind::ThrowIn) {
      // he picks the ball up from the line with both hands (match/BallHold)
      hold::pickUp(p.body, at(restart.spot, kBallRadius), scale);
    }
  }
}

void Match::setupKickoff(int team, bool resetPositions) {
  // what was being celebrated (or shown) is over: nobody is left in it
  if (ceremony_.kind != CeremonyKind::None) skipCeremony();
  phase_ = Phase::Kickoff;
  phaseTime_ = 0.0f;
  kickoffTeam_ = team;
  restart = RestartState{};
  restart.kind = RestartKind::Kickoff;
  restart.team = team;
  restart.spot = Vector2{0.0f, 0.0f};
  restart.placed = true;
  restart.cpuDelay = frand(rng_, 0.6f, 1.4f);
  owner = -1;
  lastTeam = team;
  lastTouch = -1;
  passPending = false;
  passReceiver = -1;
  shotInFlight = false;
  offsideArmed = false;
  penaltyInProgress = false;
  penaltyKickLive_ = false;
  pendingGoalEnd_ = 0;
  assistFrom.fill(-1);
  ball = BallState{};
  ball.pos = Vector3{0.0f, kBallRadius, 0.0f};
  chooseTaker();
  if (resetPositions) {
    for (int i = 0; i < static_cast<int>(players.size()); ++i) {
      MatchPlayer& p = players[i];
      p.kickPending = false;
      p.body.act = Act::None;
      p.body.holdingBall = false;
      p.body.vel = Vector2{0, 0};
      p.recover = 0.0f;
      p.touchCooldown = 0.0f;
      if (!p.active) continue;
      const Vector2 s = slotSpot(p.team, p.slot);
      float dir = static_cast<float>(attackDir(p.team));
      float x = dir * (-kHalfLength + s.y * kHalfLength * 0.98f);
      float z = dir * (s.x - 0.5f) * 2.0f * kHalfWidth * 0.82f;
      if (p.keeper) x = dir * (-kHalfLength + 1.5f), z = 0.0f;
      Vector2 pos{x, z};
      if (p.team != team) {
        // outside the centre circle
        float r = len(pos);
        if (r < kCircleRadius + 0.6f) {
          Vector2 n = r > 0.1f ? norm(pos) : Vector2{-dir, 0.0f};
          if (n.x * dir > 0.0f) n.x = -n.x;
          pos = Vector2{n.x * (kCircleRadius + 0.8f), n.y * (kCircleRadius + 0.8f)};
        }
      }
      if (pos.x * dir > -0.4f) pos.x = -0.4f * dir;
      p.body.pos = pos;
      p.body.facing = dir > 0 ? 0.0f : PI;
    }
    if (restart.taker >= 0) {
      float dir = static_cast<float>(attackDir(team));
      MatchPlayer& tk = players[restart.taker];
      tk.body.pos = Vector2{-0.45f * dir, 0.15f};
      tk.body.facing = dir > 0 ? 0.0f : PI;
      // a partner close by for the first pass
      int partner = -1;
      float bestY = -1.0f;
      for (int k = 0; k < kPlayersPerTeam; ++k) {
        int i = first(team) + k;
        if (i == restart.taker || !players[i].active || players[i].keeper) continue;
        float y = slotSpot(team, players[i].slot).y;
        if (y > bestY) {
          bestY = y;
          partner = i;
        }
      }
      if (partner >= 0) players[partner].body.pos = Vector2{-1.5f * dir, -6.0f};
    }
    for (int r = 0; r < 3; ++r) {
      Official& o = officials[r];
      o.body.act = Act::None;
      o.body.vel = Vector2{0, 0};
    }
    officials[0].body.pos = Vector2{-4.0f * static_cast<float>(attackDir(team)), -9.0f};
  }
  if (cfg_.humanTeam == team && restart.taker >= 0) controlled_ = restart.taker;
  else if (cfg_.humanTeam >= 0) {
    controlled_ = -1;
    requestSwitch();
  }
  emit(EventType::Kickoff, team);
}

void Match::continueAfterBreak() {
  if (phase_ != Phase::HalfTime) return;
  half_ = 2;
  clock_ = 0.0;
  addedShown_ = 0;
  stoppage_ = 0.0f;
  addedLost_ = 0.0f;
  overtime_ = -1.0f;
  playOnUntil_ = 0.0f;
  extendedPenalty_ = false;
  for (auto& t : teams) t.attackDir = -t.attackDir;
  for (auto& p : players) p.halfTime();
  clockRunning_ = false;
  setupKickoff(other(firstHalfKickoff_), true);
}

void Match::endHalf() {
  if (phase_ == Phase::HalfTime || phase_ == Phase::FullTime) return;  // blown once
  // cards held back by an advantage are shown before the whistle: nothing
  // comes after it (no ceremony either: what was being shown is over)
  for (auto& pc : pendingCards) giveCard(pc.player, pc.kind);
  pendingCards.clear();
  if (ceremony_.kind != CeremonyKind::None) skipCeremony();
  // a substitution under way is completed; the ones asked for are made in
  // the dressing room (none after the final whistle)
  for (int i = 0; i < static_cast<int>(players.size()); ++i) {
    MatchPlayer& p = players[i];
    if (!p.leaving) continue;
    if (p.subBench >= 0) bringOn(i, p.subBench);
    else p.leaving = false;
  }
  std::vector<PendingSub> waiting;
  waiting.swap(pendingSubs_);
  MatchEvent e;
  e.type = half_ == 1 ? EventType::HalfTime : EventType::FullTime;
  events.push_back(e);
  emit(EventType::Whistle, -1, -1, 0.0f, -1, half_ == 1 ? 200 : 201);
  phase_ = half_ == 1 ? Phase::HalfTime : Phase::FullTime;
  phaseTime_ = 0.0f;
  clockRunning_ = false;
  owner = -1;
  shotInFlight = false;
  passPending = false;
  penaltyKickLive_ = false;
  advantage = false;
  for (auto& p : players) {
    p.kickPending = false;
    p.body.holdingBall = false;
    if (p.body.act == Act::GkHold) p.body.act = Act::None;
  }
  if (phase_ == Phase::HalfTime)
    for (const PendingSub& w : waiting)
      if (checkSubstitution(w.team, w.out, w.bench) == SubCheck::Ok) bringOn(w.out, w.bench);
  // the ball is not stopped in the air: it goes on as it was (Match::step)
}

// ---------------------------------------------------------------------------
// End of the half (Law 7)
//
// A half lasts 45 minutes plus the added time on the board, which is the
// least that is played: a card or a penalty during the added time adds the
// time it takes (Law 7.3). When the time is up the referee does not blow in
// the middle of a play; he ends the half at the first moment nothing is going
// on:
//   - an attack in the final third, or a break into it, is let finish: the
//     whistle goes when it is over (out of play, the ball won or cleared, in
//     the keeper's hands);
//   - a corner, or a free kick or a throw-in in the attacking third, is taken
//     and played out; a goal kick, a dropped ball, or a free kick or a
//     throw-in elsewhere ends the half;
//   - a penalty is always taken and the half ends when the kick is completed:
//     a goal, the ball out, stopped, held, or played by anyone but the keeper,
//     with no follow-up (Laws 7.4 and 14);
//   - a shot on its way is followed to its outcome; a goal scored once the
//     time is up ends the half after the celebration, without a kick-off.
// The referee does not wait for ever (match/Match.hpp, halfend): an attack
// gets kPlayOn seconds, the play from a set piece kSetPiecePlay, and after
// kOvertimeCap only a shot already struck or a penalty are waited for.
// ---------------------------------------------------------------------------

bool Match::timeUp() const {
  return addedShown_ > 0 && clock_ >= 45.0f * 60.0f + 60.0f * static_cast<float>(addedShown_) + addedLost_;
}

// Time lost to a stoppage: counted for the added time, and played on top of
// the added time when a substantial one (a card, a penalty) happens during it.
void Match::loseTime(float seconds, bool substantial) {
  stoppage_ += seconds;
  if (substantial && addedShown_ > 0 && !timeUp()) addedLost_ += seconds;
}

void Match::updateHalfEnd() {
  // the clock stops for a goal and its kick-off (the end after a goal: step)
  if (phase_ != Phase::Play && phase_ != Phase::Restart) return;
  if (!timeUp()) return;
  if (overtime_ < 0.0f) {
    overtime_ = 0.0f;
    playOnUntil_ = halfend::kPlayOn;
  } else {
    overtime_ += kDt;
  }
  // a penalty kick on its way, or taken now, is completed before the end
  if (penaltyKickOpen()) extendedPenalty_ = true;
  if (!refereeWaits()) endHalf();
}

bool Match::refereeWaits() const {
  // Law 7.4: the half is extended until the penalty kick is completed.
  if (phase_ == Phase::Restart && restart.kind == RestartKind::Penalty) return true;
  // a confrontation is ended and its card shown first
  if (ceremony_.kind == CeremonyKind::Card && ceremony_.clash.rival >= 0) return true;
  // the whistle for the stoppage comes first, the end a moment later
  if (phase_ == Phase::Restart && restart.timer < halfend::kWhistleGap) return true;
  if (extendedPenalty_) return penaltyKickOpen();
  // the outcome of a shot
  if (phase_ == Phase::Play && shotInFlight && simTime_ - lastShotTime_ < halfend::kShotWait) return true;
  if (overtime_ > halfend::kOvertimeCap) return false;
  if (phase_ == Phase::Restart) {
    // a set piece given while the play could still go on is taken
    if (overtime_ - restart.timer > playOnUntil_) return false;
    float depth = restart.spot.x * static_cast<float>(attackDir(restart.team));
    return worthPlaying(restart.kind, depth);
  }
  if (phase_ != Phase::Play || overtime_ > playOnUntil_) return false;
  if (advantage) return true;                                         // will it come?
  if (owner >= 0 && players[owner].body.holdingBall) return false;    // in the keeper's hands
  // a loose ball in or around a penalty area: a cross, a rebound, a scramble
  Vector2 b = ballGround();
  if (owner < 0 && std::fabs(b.x) > kHalfLength - kPenaltyAreaDepth - 2.0f &&
      std::fabs(b.y) < kPenaltyAreaHalfWidth + 2.0f)
    return true;
  int t = possessionTeam();
  return t >= 0 && attackOn(t);
}

// `team` is attacking: the ball in its final third, or carried or passed
// forward at pace in the opponents' half (a break). In midfield or in its own
// half, without a break, there is no attack to wait for.
bool Match::attackOn(int team) const {
  float dir = static_cast<float>(attackDir(team));
  float depth = ball.pos.x * dir;
  if (depth > kHalfLength / 3.0f) return true;
  if (depth <= 0.0f) return false;
  if (owner >= 0) return teamOf(owner) == team && players[owner].body.vel.x * dir > 4.5f;
  return lastTeam == team && passPending && passReceiver >= 0 && ball.vel.x * dir > 6.0f;
}

// A penalty kick not yet completed (Law 14): the ball is moving and has not
// been played by anybody but the defending keeper.
bool Match::penaltyKickOpen() const {
  return penaltyKickLive_ && phase_ == Phase::Play && owner < 0 && ball.speed() > 0.5f &&
         simTime_ - lastShotTime_ < 8.0f;
}

// A set piece the referee let be taken after the time was up: its play goes
// on for a little while.
void Match::playOnAfterRestart(RestartKind kind, int team, Vector2 spot) {
  if (overtime_ < 0.0f || !worthPlaying(kind, spot.x * static_cast<float>(attackDir(team)))) return;
  playOnUntil_ = std::max(playOnUntil_, overtime_ + halfend::kSetPiecePlay);
}

void Match::updateAdvantage() {
  if (!advantage) return;
  advantageTime += kDt;
  if (phase_ != Phase::Play) {
    advantage = false;
    return;
  }
  if (advantageTime < 2.5f) {
    if (owner >= 0 && teamOf(owner) != advantageTeam) {
      // the advantage did not materialise: back to the foul
      advantage = false;
      startRestart(RestartKind::FreeKick, advantageTeam, clampToRect(advantageSpot, kHalfLength - 0.5f, kHalfWidth - 0.5f));
    }
  } else {
    advantage = false;  // played on; cards wait for the next stoppage
  }
}

}  // namespace rsf::match
