// Collective behaviour: team shape from the club formation, pressing,
// covering, marking, support and attacking runs, loose balls and passes.
#include <algorithm>

#include "ai/AiCommon.hpp"

namespace rsf::match {

using namespace ai;

namespace ai {

float laneSafety(const Match& m, int team, Vector2 from, Vector2 to, float ballSpeed, bool lofted) {
  Vector2 d{to.x - from.x, to.y - from.y};
  float L = len(d);
  if (L < 0.5f) return 1.0f;
  float safety = 1.0f;
  int o = other(team);
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    const MatchPlayer& q = m.players[m.first(o) + k];
    if (!q.active) continue;
    float t;
    float sd = segmentDistance(q.body.pos, from, to, &t);
    if (lofted) {
      // a player right in front of the passer blocks the ball as it rises
      Vector2 toQ{q.body.pos.x - from.x, q.body.pos.y - from.y};
      float dq = len(toQ);
      if (dq < 2.8f && dq > 0.01f && dot(toQ, d) / (dq * L) > 0.75f) safety *= 0.25f;
      // only players close to the landing point matter
      float dl = dist(q.body.pos, to);
      float flight = L / std::max(8.0f, ballSpeed);
      float reach = flight * q.maxSpeed() * 0.65f + 1.0f;
      if (dl < reach) safety *= clampf(dl / reach, 0.25f, 1.0f);
      continue;
    }
    float along = t * L;
    float ballTime = along / std::max(4.0f, ballSpeed);
    float reach = 0.7f + q.maxSpeed() * 0.8f * (ballTime + 0.05f) * (0.6f + 0.6f * q.sk.interceptions);
    if (sd < reach) safety *= clampf((sd / reach) * 0.9f, 0.0f, 1.0f);
  }
  return safety;
}

float shotQuality(const Match& m, int shooter, Vector2 pos) {
  int team = m.teamOf(shooter);
  Vector2 g = m.oppGoal(team);
  float d = dist(pos, g);
  if (d > 38.0f) return 0.0f;
  // opening angle of the goal mouth
  Vector2 p1{g.x, -kGoalHalfWidth}, p2{g.x, kGoalHalfWidth};
  float a1 = angleOf(Vector2{p1.x - pos.x, p1.y - pos.y});
  float a2 = angleOf(Vector2{p2.x - pos.x, p2.y - pos.y});
  float open = std::fabs(wrapAngle(a1 - a2));
  float q = clampf(open / 0.55f, 0.0f, 1.0f) * std::exp(-d / 13.0f);
  // blockers in the cone
  int o = other(team);
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    const MatchPlayer& b = m.players[m.first(o) + k];
    if (!b.active || b.keeper) continue;
    float t;
    float sd = segmentDistance(b.body.pos, pos, g, &t);
    if (t > 0.02f && sd < 1.2f + 2.0f * t) q *= 0.55f + 0.45f * clampf(sd / 1.8f, 0.0f, 1.0f);
  }
  int gk = m.keeperOf(o);
  if (gk >= 0) {
    // keeper well positioned on the shooting line
    float sd = segmentDistance(m.players[gk].body.pos, pos, g, nullptr);
    q *= 0.65f + 0.35f * clampf(sd / 2.5f, 0.0f, 1.0f);
  }
  const Skills& s = m.players[shooter].sk;
  float skill = d < 18.0f ? s.finishing : 0.5f * (s.finishing + s.longShots);
  return clampf(q * (0.55f + 0.7f * skill), 0.0f, 1.0f);
}

}  // namespace ai

Vector2 Match::shapePosition(int i) const {
  const MatchPlayer& p = players[i];
  int t = p.team;
  float dir = static_cast<float>(attackDir(t));
  // the slot's spot in the team shape (dragged during a pause, or the
  // formation's) and what its role asks: higher or deeper, wider or narrower
  const Vector2 s = slotSpot(t, p.slot);
  const RoleTuning rt = tuningOf(i);
  int pt = possessionTeam();
  bool attack = pt == t;
  // During a restart the shape is set from where the ball will be put (it is
  // placed on the spot a moment after the whistle), so nobody turns round then.
  Vector2 b = phase_ == Phase::Restart ? restart.spot : ballGround();
  float bx = b.x * dir;  // ball, relative to this team (forward +)

  // Defensive line and depth of the block.
  float defLine, span, width;
  if (attack) {
    defLine = clampf(bx - 30.0f, -36.0f, 8.0f);
    span = 44.0f;
    width = 2.0f * kHalfWidth * 0.86f;
  } else {
    defLine = clampf(bx - 20.0f, -38.0f, -6.0f);
    span = 30.0f;
    width = 2.0f * kHalfWidth * 0.62f;
  }
  float f = (s.y - 0.22f) / (0.82f - 0.22f);
  float x = defLine + f * span + (attack ? rt.attackDepth : rt.defendDepth);
  float z = (s.x - 0.5f) * width * rt.width;
  // shift towards the ball side
  float bz = b.y * dir;  // ball lateral position in team coordinates (right +)
  z += bz * (attack ? 0.18f : 0.38f);

  // Attackers stay (almost) onside when the team has the ball.
  if (attack && (f > 0.6f || rt.attackDepth > 0.0f)) {
    float line = offsideLine(other(t)) * dir;
    float maxX = std::max(line - 0.6f, bx);
    x = std::min(x, maxX);
  }
  // Defenders never go deeper than the edge of the goal area.
  x = clampf(x, -kHalfLength + 6.0f, kHalfLength - 4.0f);
  z = clampf(z, -kHalfWidth + 1.5f, kHalfWidth - 1.5f);
  return Vector2{x * dir, z * dir};
}

namespace {

// Who should go for a loose ball: the quickest player of each team.
int quickestTo(Match& m, int team, float* bestTime, int exclude = -1) {
  int best = -1;
  float bt = 1e9f;
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    int i = m.first(team) + k;
    const MatchPlayer& p = m.players[i];
    if (!p.active || i == exclude) continue;
    if (p.keeper && !inPenaltyArea(m.ballGround(), -m.attackDir(team))) continue;
    float t;
    m.interceptPoint(i, &t);
    if (t < bt) {
      bt = t;
      best = i;
    }
  }
  if (bestTime) *bestTime = bt;
  return best;
}

bool isHuman(const Match& m, int i) { return m.config().humanTeam == m.teamOf(i) && m.controlled() == i; }

void defend(Match& m, int team, std::array<bool, 22>& done) {
  int carrier = m.owner;
  TeamBrain& brain = m.teams[team].brain;
  Vector2 goal = m.ownGoal(team);
  Vector2 bp = m.ballGround();
  // ---- Presser and cover ----
  int presser = -1, cover = -1;
  float best = 1e9f, second = 1e9f;
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    int i = m.first(team) + k;
    const MatchPlayer& p = m.players[i];
    if (!p.active || p.keeper) continue;
    float t = m.timeToReach(i, bp);
    // players goal-side are better pressers
    if (dist(p.body.pos, goal) > dist(bp, goal) + 2.0f) t += 0.8f;
    if (t < best) {
      second = best;
      cover = presser;
      best = t;
      presser = i;
    } else if (t < second) {
      second = t;
      cover = i;
    }
  }
  // A goalkeeper with the ball in his hands may not be challenged (Law 12):
  // nobody presses him; the players mark his short options instead.
  if (carrier >= 0 && m.players[carrier].keeper && m.players[carrier].body.holdingBall) presser = cover = -1;
  brain.presser = presser;
  brain.cover = cover;
  // a human player close to the ball does the pressing himself
  int human = m.config().humanTeam == team ? m.controlled() : -1;
  if (human >= 0 && presser >= 0 && presser != human && m.timeToReach(human, bp) < best + 0.6f) {
    cover = presser;
    presser = human;
  }

  // ---- Presser ----
  if (presser >= 0 && !done[presser] && presser != human) {
    MatchPlayer& p = m.players[presser];
    PlayerCommand& c = m.commands[presser];
    Vector2 target = bp;
    if (carrier >= 0) {
      const Body& cb = m.players[carrier].body;
      // aim slightly goal-side of where the carrier is going
      Vector2 ahead{cb.pos.x + cb.vel.x * 0.35f, cb.pos.y + cb.vel.y * 0.35f};
      Vector2 toGoal = norm(Vector2{goal.x - ahead.x, goal.y - ahead.y});
      target = Vector2{ahead.x + toGoal.x * 0.9f, ahead.y + toGoal.y * 0.9f};
      float d = dist(p.body.pos, cb.pos);
      float press = brain.pressing;
      bool ownHalf = fwd(m, team, cb.pos.x) < 0.0f;
      if (d < 4.0f) c.jockey = d > 1.6f && !ownHalf;
      moveTo(c, p, target, clampf(0.5f + 0.5f * press, 0.0f, 1.0f), 0.3f);
      look(c, cb.pos);
      // tackle timing
      float ballD = dist(m.footPoint(presser), bp);
      float ang = std::fabs(wrapAngle(angleOf(Vector2{bp.x - p.body.pos.x, bp.y - p.body.pos.y}) - p.body.facing));
      if (ballD < 1.25f && ang < 0.9f && p.aiThink <= 0.0f) {
        float pT = (0.10f + 0.35f * p.sk.tackling) * (0.5f + 0.5f * press);
        if (chance(m.rng(), pT)) c.tackle = true;
        p.aiThink = 0.25f + 0.3f * (1.0f - p.sk.tackling);
      } else if (ballD > 1.6f && ballD < 2.6f && p.aiThink <= 0.0f && len(cb.vel) > 3.5f) {
        // slide when the carrier is getting away (riskier)
        float behind = dot(norm(Vector2{p.body.pos.x - cb.pos.x, p.body.pos.y - cb.pos.y}), fromAngle(cb.facing));
        float pS = 0.04f + 0.10f * p.sk.tackling * p.sk.aggression;
        if (behind > -0.2f && chance(m.rng(), pS)) {
          c.slide = true;
          c.move = norm(Vector2{bp.x + cb.vel.x * 0.2f - p.body.pos.x, bp.y + cb.vel.y * 0.2f - p.body.pos.y});
        }
        p.aiThink = 0.3f;
      }
      if (p.aiThink > 0.0f) p.aiThink -= kDt;
    } else {
      float t;
      Vector2 ip = m.interceptPoint(presser, &t);
      moveTo(c, p, ip, 1.0f, 0.2f);
      look(c, bp);
    }
    done[presser] = true;
  }
  // ---- Second presser called by the human ----
  if (m.humanCallsPress && m.config().humanTeam == team && cover >= 0 && !done[cover] && cover != human) {
    MatchPlayer& p = m.players[cover];
    Vector2 tgt = carrier >= 0 ? m.players[carrier].body.pos : bp;
    moveTo(m.commands[cover], p, tgt, 1.0f, 0.4f);
    look(m.commands[cover], bp);
    done[cover] = true;
  }
  // ---- Cover ----
  if (cover >= 0 && !done[cover] && cover != human) {
    MatchPlayer& p = m.players[cover];
    PlayerCommand& c = m.commands[cover];
    Vector2 toGoal = norm(Vector2{goal.x - bp.x, goal.y - bp.y});
    float depth = 7.0f;
    Vector2 target{bp.x + toGoal.x * depth, bp.y + toGoal.y * depth};
    Vector2 shape = m.shapePosition(cover);
    target = Vector2{0.6f * target.x + 0.4f * shape.x, 0.6f * target.y + 0.4f * shape.y};
    moveTo(c, p, target, 0.6f);
    look(c, bp);
    done[cover] = true;
  }
  // ---- Marking (greedy): each remaining defender marks the nearest
  // dangerous opponent in his zone, goal-side. ----
  std::array<bool, 22> marked{};
  if (carrier >= 0) marked[carrier] = true;
  int o = other(team);
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    int i = m.first(team) + k;
    MatchPlayer& p = m.players[i];
    if (!p.active || p.keeper || done[i] || i == human) continue;
    PlayerCommand& c = m.commands[i];
    Vector2 home = m.shapePosition(i);
    int mark = -1;
    float md = 11.0f + 4.0f * p.sk.marking;
    for (int kk = 0; kk < kPlayersPerTeam; ++kk) {
      int j = m.first(o) + kk;
      const MatchPlayer& q = m.players[j];
      if (!q.active || q.keeper || marked[j]) continue;
      // only opponents ahead of the ball line matter less
      float d = dist(q.body.pos, home);
      float danger = threat(m, o, q.body.pos);
      d -= danger * 8.0f;
      if (d < md) {
        md = d;
        mark = j;
      }
    }
    Vector2 target = home;
    if (mark >= 0) {
      marked[mark] = true;
      const MatchPlayer& q = m.players[mark];
      Vector2 toGoal = norm(Vector2{goal.x - q.body.pos.x, goal.y - q.body.pos.y});
      Vector2 toBall = norm(Vector2{bp.x - q.body.pos.x, bp.y - q.body.pos.y});
      float tight = 1.2f + 2.0f * (1.0f - p.sk.marking) + clampf(dist(q.body.pos, bp) / 20.0f, 0.0f, 2.5f);
      target = Vector2{q.body.pos.x + (toGoal.x * 0.75f + toBall.x * 0.25f) * tight,
                       q.body.pos.y + (toGoal.y * 0.75f + toBall.y * 0.25f) * tight};
      // do not get dragged too far out of shape
      float drag = dist(target, home);
      if (drag > 16.0f) {
        float f = 16.0f / drag;
        target = Vector2{home.x + (target.x - home.x) * f, home.y + (target.y - home.y) * f};
      }
      p.aiMark = mark;
    } else {
      p.aiMark = -1;
    }
    float urgency = dist(p.body.pos, target) > 8.0f ? 0.8f : 0.45f;
    moveTo(c, p, target, urgency);
    look(c, bp);
    done[i] = true;
  }
}

void attackSupport(Match& m, int team, std::array<bool, 22>& done) {
  int carrier = m.owner;
  Vector2 bp = m.ballGround();
  float dir = static_cast<float>(m.attackDir(team));
  float line = m.offsideLine(other(team)) * dir;
  int human = m.config().humanTeam == team ? m.controlled() : -1;
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    int i = m.first(team) + k;
    MatchPlayer& p = m.players[i];
    if (!p.active || p.keeper || done[i] || i == carrier || i == human) continue;
    PlayerCommand& c = m.commands[i];
    // intended receiver of a pass: go and meet the ball
    if (m.passReceiver == i && m.owner < 0) {
      float t;
      Vector2 ip = m.interceptPoint(i, &t);
      moveTo(c, p, ip, 0.9f, 0.2f);
      look(c, bp);
      done[i] = true;
      continue;
    }
    Vector2 target = m.shapePosition(i);
    float urgency = 0.4f;
    // attacking runs: forwards and wide players (and whoever's role asks for
    // them) attack the space behind the defence when the carrier can play forward.
    const float runs = m.tuningOf(i).runs;
    bool forward = runs > 0.0f;
    if (carrier >= 0 && forward) {
      const MatchPlayer& cp = m.players[carrier];
      float cx = fwd(m, team, cp.body.pos.x);
      bool facingFwd = std::cos(cp.body.facing) * dir > 0.2f;
      if (p.aiThink <= 0.0f) {
        // decide to start a run (timed with the offside line)
        float px = fwd(m, team, p.body.pos.x);
        bool canRun = facingFwd && cx > -10.0f && px > line - 4.0f && px < line + 0.3f;
        p.aiTarget = Vector2{0, 0};
        if (canRun && chance(m.rng(), std::min(0.95f, (0.35f + 0.3f * p.sk.positioning) * runs))) {
          float depth = clampf(kHalfLength - 8.0f - line, 4.0f, 18.0f);
          float runX = (line + depth) * dir;
          float runZ = clampf(p.body.pos.y + frand(m.rng(), -6.0f, 6.0f) * dir, -kHalfWidth + 3, kHalfWidth - 3);
          p.aiTarget = Vector2{runX, runZ};
        }
        p.aiThink = 1.2f + frand(m.rng(), 0.0f, 1.2f);
      }
      if (len(p.aiTarget) > 0.1f) {
        target = p.aiTarget;
        urgency = 1.0f;
        // abort if the ball went backwards
        if (fwd(m, team, bp.x) < -20.0f) p.aiTarget = Vector2{0, 0};
      }
    } else if (carrier >= 0) {
      // support: offer a short option near the carrier when close
      const MatchPlayer& cp = m.players[carrier];
      float d = dist(p.body.pos, cp.body.pos);
      if (d < 18.0f && d > 6.0f) {
        Vector2 toMe = norm(Vector2{p.body.pos.x - cp.body.pos.x, p.body.pos.y - cp.body.pos.y});
        Vector2 offer{cp.body.pos.x + toMe.x * 11.0f, cp.body.pos.y + toMe.y * 11.0f};
        target = Vector2{0.5f * target.x + 0.5f * offer.x, 0.5f * target.y + 0.5f * offer.y};
      }
    }
    if (p.aiThink > 0.0f) p.aiThink -= kDt;
    // spread out: avoid standing on top of a teammate
    for (int kk = 0; kk < kPlayersPerTeam; ++kk) {
      int j = m.first(team) + kk;
      if (j == i || !m.players[j].active) continue;
      Vector2 d{target.x - m.players[j].body.pos.x, target.y - m.players[j].body.pos.y};
      float l = len(d);
      if (l < 5.0f && l > 0.01f) target = Vector2{target.x + d.x / l * (5.0f - l) * 0.5f, target.y + d.y / l * (5.0f - l) * 0.5f};
    }
    target = clampToRect(target, kHalfLength - 1.0f, kHalfWidth - 1.0f);
    moveTo(c, p, target, urgency);
    look(c, bp);
    done[i] = true;
  }
}

}  // namespace

void teamCommands(Match& m, int team) {
  std::array<bool, 22> done{};
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    int i = m.first(team) + k;
    if (!m.players[i].active) done[i] = true;
    if (isHuman(m, i)) done[i] = true;
  }
  Phase ph = m.phase();
  if (ph != Phase::Play) {
    // positions for restarts are set by the set-piece AI; keepers too
    for (int k = 0; k < kPlayersPerTeam; ++k) {
      int i = m.first(team) + k;
      if (done[i]) continue;
      PlayerCommand& c = m.commands[i];
      MatchPlayer& p = m.players[i];
      if (p.keeper) {
        keeperCommand(m, i);
        continue;
      }
      moveTo(c, p, m.shapePosition(i), 0.4f);
      look(c, m.ballGround());
    }
    return;
  }
  int kp = m.keeperOf(team);
  if (kp >= 0 && !done[kp]) {
    keeperCommand(m, kp);
    done[kp] = true;
  }
  if (m.owner >= 0 && m.teamOf(m.owner) == team && !done[m.owner]) {
    carrierCommand(m, m.owner);
    done[m.owner] = true;
  }
  bool weHaveIt = m.owner >= 0 && m.teamOf(m.owner) == team;
  bool theyHaveIt = m.owner >= 0 && m.teamOf(m.owner) != team;
  if (!weHaveIt && !theyHaveIt) {
    // loose ball: the quickest player (and the pass receiver) go for it
    float t0, t1;
    int mine = quickestTo(m, team, &t0);
    quickestTo(m, other(team), &t1);
    int rec = m.passReceiver;
    for (int i : {mine, rec}) {
      if (i < 0 || done[i] || m.teamOf(i) != team) continue;
      if (i == mine && t0 > t1 + 1.2f && i != rec) continue;  // let the shape players hold
      MatchPlayer& p = m.players[i];
      float t;
      Vector2 ip = m.interceptPoint(i, &t);
      moveTo(m.commands[i], p, ip, 1.0f, 0.15f, true);
      look(m.commands[i], m.ballGround());
      done[i] = true;
    }
    // the team that touched it last keeps an attacking shape
    if (m.lastTeam == team) attackSupport(m, team, done);
    else defend(m, team, done);
    return;
  }
  if (weHaveIt) attackSupport(m, team, done);
  else defend(m, team, done);
}

}  // namespace rsf::match
