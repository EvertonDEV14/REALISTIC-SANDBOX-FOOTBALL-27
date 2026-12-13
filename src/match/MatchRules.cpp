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
  stoppage_ += 35.0f;
  owner = -1;
  shotInFlight = false;
  passPending = false;
  penaltyInProgress = false;
  offsideArmed = false;
  advantage = false;
  for (auto& pc : pendingCards) giveCard(pc.player, pc.kind);
  pendingCards.clear();
  for (auto& pl : players) {
    pl.kickPending = false;
    pl.body.holdingBall = false;
  }
}

void Match::callFoul(int offender, int victim, float severity, bool, Vector2 where) {
  if (phase_ != Phase::Play) return;
  int offTeam = teamOf(offender);
  int vicTeam = other(offTeam);
  stats.team[offTeam].fouls++;
  emit(EventType::Foul, offTeam, offender, severity, victim);
  MatchPlayer& v = players[victim];
  v.body.act = Act::Fall;
  v.body.actTime = 0.0f;
  v.body.actDur = 0.9f + 0.6f * severity;
  v.kickPending = false;
  // a keeper fouled with the ball in his hands keeps it
  if (owner == victim && !v.body.holdingBall) owner = -1;
  stoppage_ += 6.0f;

  bool penalty = inPenaltyArea(where, -attackDir(offTeam));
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
  if (severity > 1.18f) card = 2;
  else if (severity > 0.74f) card = 1;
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
  if (card) giveCard(offender, card);
  if (penalty) {
    int end = attackDir(vicTeam);
    startRestart(RestartKind::Penalty, vicTeam, Vector2{static_cast<float>(end) * (kHalfLength - kPenaltySpot), 0.0f});
  } else {
    Vector2 spot = clampToRect(where, kHalfLength - 0.5f, kHalfWidth - 0.5f);
    startRestart(RestartKind::FreeKick, vicTeam, spot);
  }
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
  stats.cards.push_back(c);
  if (kind == 1) stats.team[p.team].yellow++;
  else stats.team[p.team].red++;
  if (kind == 3) stats.team[p.team].yellow++;
  emit(EventType::Card, p.team, player, static_cast<float>(kind));
  Official& ref = officials[0];
  ref.body.act = Act::Card;
  ref.body.actTime = 0.0f;
  ref.body.actDur = 1.6f;
  ref.body.actParam = kind == 1 ? 1.0f : 2.0f;
  stoppage_ += 20.0f;
  if (kind >= 2) {
    // Sent off: leaves the pitch.
    bool wasKeeper = p.keeper;
    p.active = false;
    p.body.holdingBall = false;
    p.kickPending = false;
    if (owner == player) owner = -1;
    p.body.pos = Vector2{p.body.pos.x, (p.body.pos.y >= 0 ? 1.0f : -1.0f) * (kHalfWidth + 6.0f)};
    p.body.vel = Vector2{0, 0};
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

void Match::startRestart(RestartKind kind, int team, Vector2 spot) {
  phase_ = Phase::Restart;
  phaseTime_ = 0.0f;
  restart = RestartState{};
  restart.kind = kind;
  restart.team = team;
  restart.spot = spot;
  restart.cpuDelay = frand(rng_, 0.7f, 1.6f);
  owner = -1;
  passPending = false;
  passReceiver = -1;
  shotInFlight = false;
  offsideArmed = false;
  penaltyInProgress = false;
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
    case RestartKind::ThrowIn: stoppage_ += 3.0f; break;
    case RestartKind::Corner:
      stoppage_ += 7.0f;
      stats.team[team].corners++;
      break;
    case RestartKind::GoalKick: stoppage_ += 7.0f; break;
    case RestartKind::FreeKick:
    case RestartKind::IndirectFreeKick: stoppage_ += 9.0f; break;
    case RestartKind::Penalty: stoppage_ += 30.0f; break;
    default: stoppage_ += 3.0f; break;
  }
  chooseTaker();
  emit(EventType::Whistle, team, -1, 0.0f, -1, static_cast<int>(kind));
  Official& ref = officials[0];
  if (ref.body.act == Act::None || ref.body.act == Act::Signal) {
    ref.body.act = Act::Signal;
    ref.body.actTime = 0.0f;
    ref.body.actDur = 1.3f;
    ref.body.actDir = Vector2{static_cast<float>(attackDir(team)), 0.0f};
    if (kind == RestartKind::Penalty) ref.body.actDir = norm(Vector2{spot.x - ref.body.pos.x, spot.y - ref.body.pos.y});
  }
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
        v = static_cast<float>(teams[t].formation->slots[p.slot].y) * 10.0f;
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
  // Everybody must respect the distances before the ball can be played; a
  // player who cannot get clear does not hold the game up for ever.
  if (phase_ == Phase::Kickoff) {
    if (!restart.ready && restart.timer > 1.0f && (zones::allClear(*this, kZoneTolerance) || restart.timer > kZoneWait)) {
      restart.ready = true;
      restart.readyTime = restart.timer;
    }
    return;
  }
  if (!restart.placed && restart.timer > 0.9f) {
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
  float d = dist(p.body.pos, restart.spot);
  bool atBall = restart.kind == RestartKind::ThrowIn ? d < 1.1f : d < 0.9f;
  if (restart.kind == RestartKind::Penalty) {
    int gk = keeperOf(other(restart.team));
    if (gk >= 0) {
      float lineX = static_cast<float>(attackDir(restart.team)) * (kHalfLength - 0.25f);
      if (std::fabs(players[gk].body.pos.x - lineX) > 0.8f && restart.timer < 8.0f) atBall = false;
    }
  }
  if (restart.timer > 9.0f && !atBall) {
    // safety net: the taker is moved next to the ball
    Vector2 dir = norm(Vector2{oppGoal(p.team).x - restart.spot.x, oppGoal(p.team).y - restart.spot.y});
    p.body.pos = Vector2{restart.spot.x - dir.x * 0.6f, restart.spot.y - dir.y * 0.6f};
    p.body.vel = Vector2{0, 0};
    atBall = true;
  }
  bool clear = zones::allClear(*this, kZoneTolerance) || restart.timer >= minTime + kZoneWait;
  if (atBall && restart.timer >= minTime && clear) {
    restart.ready = true;
    restart.readyTime = restart.timer;
    if (restart.kind == RestartKind::ThrowIn) {
      p.body.holdingBall = true;
      p.body.vel = Vector2{0, 0};
      // stand just outside the line, facing the pitch
      p.body.pos = Vector2{restart.spot.x, restart.spot.y + sgn(restart.spot.y) * 0.25f};
      p.body.facing = restart.spot.y > 0 ? -PI / 2 : PI / 2;
      // he picks the ball up from the line with both hands (match/BallHold)
      p.body.holdTime = 0.0f;
      p.body.holdFrom = hold::toLocal(p.body, at(restart.spot, kBallRadius), hold::bodyScale(p.body.height));
    }
  }
}

void Match::setupKickoff(int team, bool resetPositions) {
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
      const FormationSlot& s = teams[p.team].formation->slots[p.slot];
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
        float y = teams[team].formation->slots[players[i].slot].y;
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
  clock_ = 0.0f;
  addedShown_ = 0;
  stoppage_ = 0.0f;
  halfEndPending_ = -1.0f;
  for (auto& t : teams) t.attackDir = -t.attackDir;
  for (auto& p : players) p.energy = std::min(1.0f, p.energy + 0.18f);
  clockRunning_ = false;
  setupKickoff(other(firstHalfKickoff_), true);
}

void Match::endHalf() {
  halfEndPending_ = -1.0f;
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
  for (auto& pc : pendingCards) giveCard(pc.player, pc.kind);
  pendingCards.clear();
  for (auto& p : players) {
    p.kickPending = false;
    p.body.holdingBall = false;
    if (p.body.act == Act::GkHold) p.body.act = Act::None;
  }
  ball.vel = Vector3Scale(ball.vel, 0.3f);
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
