// Goalkeepers: angle positioning, lateral shuffling, coming off the line,
// claiming crosses, saves from the predicted trajectory (reaction time and
// physical dives, never teleporting), penalties and distribution.
#include <algorithm>
#include <cmath>
#include <cstdint>

#include "ai/AiCommon.hpp"

namespace rsf::match {

using namespace ai;

namespace {

void startDive(Match& m, int i, Vector2 dir, float height, float speed) {
  MatchPlayer& p = m.players[i];
  Body& b = p.body;
  b.act = Act::GkDive;
  b.actTime = 0.0f;
  b.actDur = dive::kDuration;
  b.actDir = norm(dir);
  b.actParam = clampf(height, 0.0f, 1.0f);
  b.actSpeed = speed;  // reached at the end of the push-off (Match::movePlayer)
}

// Whom a keeper with the ball in his hands plays it to: a short throw to a
// free defender, otherwise a long kick to the forwards.
struct Outlet {
  int to = -1;
  KickType how = KickType::ThrowShort;
  float power = 0.5f;
};

Outlet outlet(const Match& m, int i) {
  const MatchPlayer& p = m.players[i];
  int t = p.team;
  int best = -1;
  float bestV = -1e9f;
  bool lng = false;
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    int j = m.first(t) + k;
    const MatchPlayer& r = m.players[j];
    if (j == i || !r.active) continue;
    float d = dist(p.body.pos, r.body.pos);
    float space;
    nearestOpponent(m, t, r.body.pos, &space);
    if (d < 35.0f) {
      float safe = laneSafety(m, t, p.body.pos, r.body.pos, 14.0f, false);
      float v = space * 0.12f + safe - d * 0.01f;
      if (v > bestV) {
        bestV = v;
        best = j;
        lng = false;
      }
    } else {
      float v = space * 0.08f + 0.35f * p.sk.gkKicking + 0.1f;
      if (v > bestV) {
        bestV = v;
        best = j;
        lng = true;
      }
    }
  }
  if (best < 0) return Outlet{};
  if (lng) return Outlet{best, KickType::Lofted, 0.7f};
  const bool close = dist(p.body.pos, m.players[best].body.pos) < 28.0f;
  return Outlet{best, close ? KickType::ThrowShort : KickType::ThrowLong, close ? 0.5f : 0.6f};
}

// He looks for somebody, turns to him, and `ready`, plays it.
void distribute(Match& m, int i, bool ready) {
  const Outlet o = outlet(m, i);
  if (o.to < 0) return;
  PlayerCommand& c = m.commands[i];
  const Vector2 at = m.players[o.to].body.pos;
  face(c, at);
  if (!ready) return;
  c.kick = true;
  c.order = KickOrder{o.how, at, o.power, o.to, -1.0f};
}

// Metres in front of the goal line at goalX (positive inside the pitch).
float frontOf(float x, float goalX, float ownEnd) { return (x - goalX) * -ownEnd; }

// How far in front of the goal line the deepest outfield team-mate is.
float defensiveLineDepth(const Match& m, int keeper) {
  const MatchPlayer& k = m.players[keeper];
  float ownEnd = static_cast<float>(-m.attackDir(k.team));
  float goalX = ownEnd * kHalfLength;
  float best = 1e9f;
  for (int j = m.first(k.team); j < m.first(k.team) + kPlayersPerTeam; ++j) {
    const MatchPlayer& q = m.players[j];
    if (j == keeper || !q.active) continue;
    best = std::min(best, frontOf(q.body.pos.x, goalX, ownEnd));
  }
  return best > 1e8f ? 30.0f : best;
}

int attackersInBox(const Match& m, int team) {
  int ownEnd = -m.attackDir(team);
  int n = 0;
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    const MatchPlayer& q = m.players[m.first(other(team)) + k];
    if (q.active && !q.keeper && inPenaltyArea(q.body.pos, ownEnd)) ++n;
  }
  return n;
}

// The bisector of the angle between the ball and the two posts meets the goal
// line at `bis` (angle bisector theorem); `dir` points from there to the ball.
// Anywhere on that line the keeper is as far from a shot at one post as from
// a shot at the other.
struct Bisector {
  Vector2 bis{0.0f, 0.0f};
  Vector2 dir{1.0f, 0.0f};
  float dist = 0.0f;   // from `bis` to the ball
  float front = 0.0f;  // ball in front of the goal line
};

Bisector bisectorOf(Vector2 goal, float ownEnd, Vector2 ref) {
  Bisector r;
  r.front = std::max(0.5f, frontOf(ref.x, goal.x, ownEnd));  // the ball can be behind the line at restarts
  Vector2 ball{goal.x - ownEnd * r.front, ref.y};
  float dL = dist(ball, Vector2{goal.x, -kGoalHalfWidth});
  float dR = dist(ball, Vector2{goal.x, kGoalHalfWidth});
  r.bis = Vector2{goal.x, kGoalHalfWidth * (dL - dR) / std::max(0.01f, dL + dR)};
  r.dir = norm(Vector2{ball.x - r.bis.x, ball.y - r.bis.y});
  r.dist = dist(ball, r.bis);
  return r;
}

// How far along the bisector he can go and still be between the posts (for
// wide balls the bisector runs almost along the goal line).
float maxAlongBisector(const Bisector& b) {
  float side = std::fabs(b.dir.y);
  if (side < 0.05f) return 1e9f;
  float room = kGoalHalfWidth + 0.2f - (b.dir.y > 0.0f ? b.bis.y : -b.bis.y);
  return std::max(0.0f, room / side);
}

// Angle under which the goal is seen from `from` (radians).
float goalAngle(Vector2 from, Vector2 goal) {
  Vector2 a{goal.x - from.x, -kGoalHalfWidth - from.y};
  Vector2 b{goal.x - from.x, kGoalHalfWidth - from.y};
  return std::fabs(wrapAngle(angleOf(b) - angleOf(a)));
}

Vector2 alongBisector(const Bisector& b, Vector2 goal, float ownEnd, float depth) {
  depth = std::min(depth, maxAlongBisector(b));
  Vector2 t{b.bis.x + b.dir.x * depth, b.bis.y + b.dir.y * depth};
  t.y = clampf(t.y, -kGoalHalfWidth - 0.2f, kGoalHalfWidth + 0.2f);
  if (frontOf(t.x, goal.x, ownEnd) < 0.4f) t.x = goal.x - ownEnd * 0.4f;
  return t;
}

// Where the keeper stands while the ball is played: on the bisector, at a
// depth that grows smoothly with the distance of the ball (a metre and a half
// with the ball at the edge of the box, four from 40 m). With the ball far away and
// space behind a high defence he stands a few metres higher to sweep through
// balls, never at the edge of the box. With the ball wide near the byline and
// attackers waiting in the box he gives up a little of the near post and
// steps towards the middle of the goal to come for the cross.
Vector2 keeperSpot(const Match& m, int i, Vector2 ref) {
  const MatchPlayer& p = m.players[i];
  float ownEnd = static_cast<float>(-m.attackDir(p.team));
  Vector2 goal{ownEnd * kHalfLength, 0.0f};
  Bisector bs = bisectorOf(goal, ownEnd, ref);
  float depth = clampf(1.0f + 0.1f * (bs.dist - 10.0f), 0.8f, 4.0f);
  float far = clampf((bs.dist - 28.0f) / 14.0f, 0.0f, 1.0f);
  if (far > 0.0f) {
    float space = defensiveLineDepth(m, i) - 16.0f;
    // a sweeper keeper (role) stands much higher behind a high line
    float sweep = m.tuningOf(i).sweep;
    depth += far * clampf(space * (0.25f + 0.2f * sweep), 0.0f, 3.0f + 4.0f * sweep) * (0.6f + 0.4f * p.sk.gkPositioning);
  }
  Vector2 tgt = alongBisector(bs, goal, ownEnd, depth);
  float wide = clampf((std::fabs(ref.y) - 12.0f) / 10.0f, 0.0f, 1.0f);
  float deep = clampf(1.0f - (bs.front - 8.0f) / 22.0f, 0.0f, 1.0f);
  float cross = wide * deep * clampf(0.35f + 0.25f * static_cast<float>(attackersInBox(m, p.team)), 0.0f, 1.0f);
  if (cross > 0.0f) {
    Vector2 mid{goal.x - ownEnd * (1.2f + 0.6f * p.sk.gkPositioning), 0.0f};
    float k = 0.55f * cross;
    tgt = Vector2{tgt.x + (mid.x - tgt.x) * k, tgt.y + (mid.y - tgt.y) * k};
  }
  return tgt;
}

// Is the carrier through on goal: nobody of the keeper's team inside the
// shooting triangle in front of him, nor close enough to tackle him?
bool throughOnGoal(const Match& m, int keeperTeam, int carrier, Vector2 goal) {
  Vector2 a = m.players[carrier].body.pos;
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    const MatchPlayer& q = m.players[m.first(keeperTeam) + k];
    if (!q.active || q.keeper) continue;
    if (dist(q.body.pos, a) < 2.5f) return false;
    float t;
    float sd = segmentDistance(q.body.pos, a, goal, &t);
    if (t > 0.05f && t < 0.95f && sd < 0.8f + kGoalHalfWidth * t) return false;
  }
  return true;
}

// Metres covered running from a standstill for `t` seconds.
float runDistance(float t, float vmax, float acc) {
  if (t <= 0.0f) return 0.0f;
  float tAcc = vmax / acc;
  if (t <= tAcc) return 0.5f * acc * t * t;
  return 0.5f * vmax * tAcc + vmax * (t - tAcc);
}

// Where and when the predicted flight crosses the plane `front` metres in
// front of the goal line (linear between the 0.1 s samples of the path).
bool crossingAt(const Match& m, float goalX, float ownEnd, float front, float* t, Vector3* at) {
  Vector3 prev = m.ball.pos;
  float tPrev = 0.0f;
  float fPrev = frontOf(prev.x, goalX, ownEnd);
  if (fPrev <= front) return false;  // already past it
  for (int k = 0; k < Match::kPathCount; ++k) {
    const Vector3& q = m.ballPath[k];
    float fq = frontOf(q.x, goalX, ownEnd);
    float tq = Match::kPathDt * static_cast<float>(k + 1);
    if (fq <= front) {
      float f = (fPrev - front) / std::max(1e-4f, fPrev - fq);
      *t = tPrev + (tq - tPrev) * f;
      *at = Vector3Lerp(prev, q, f);
      return true;
    }
    if (fq > fPrev + 0.05f) return false;  // coming back out (post, deflection)
    prev = q;
    tPrev = tq;
    fPrev = fq;
  }
  return false;
}

// Nobody reads a shot perfectly: a small error on where it will reach him,
// larger with weaker reflexes, faster and swerving shots, shrinking as the
// ball comes closer. Fixed for a given strike (hash of its time), so it does
// not jitter from frame to frame and leaves the match random stream alone.
Vector2 misread(const Match& m, int i, float timeLeft) {
  const MatchPlayer& p = m.players[i];
  uint32_t h = static_cast<uint32_t>(m.lastBallTouchTime * 1000.0f + 0.5f) * 2654435761u;
  h ^= static_cast<uint32_t>(i + 1) * 2246822519u;
  auto next = [&h]() {
    h ^= h << 13;
    h ^= h >> 17;
    h ^= h << 5;
    return static_cast<float>(h & 0xFFFFFFu) / 16777216.0f;
  };
  auto gauss = [&next]() { return (next() + next() + next() + next() - 2.0f) * 1.732f; };
  float gz = gauss();
  float gy = gauss();
  float sigma = (0.08f + 0.30f * (1.0f - p.sk.gkReflexes)) * clampf(m.ball.speed() / 25.0f, 0.6f, 1.6f) +
                0.012f * std::fabs(m.ball.spin.y);
  sigma *= clampf(timeLeft / 0.6f, 0.35f, 1.0f);
  return Vector2{gz * sigma, gy * 0.6f * sigma};
}

// Reaction time to a shot: reflexes and difficulty, plus a little more when
// he was caught moving or bodies between him and the ball hid the strike.
float shotReaction(const Match& m, int i) {
  const MatchPlayer& p = m.players[i];
  float reactionScale = 1.15f - 0.45f * p.sk.gkReflexes;
  float r = (0.10f + 0.12f * reactionScale) * (0.8f + m.teams[p.team].brain.reaction);
  r += 0.05f * clampf((len(p.body.vel) - 1.5f) / 3.0f, 0.0f, 1.0f);
  int screens = 0;
  Vector2 bp = m.ballGround();
  for (int j = 0; j < static_cast<int>(m.players.size()); ++j) {
    const MatchPlayer& q = m.players[j];
    if (j == i || j == m.lastTouch || !q.active || m.players[j].keeper) continue;
    float t;
    float sd = segmentDistance(q.body.pos, bp, p.body.pos, &t);
    if (t > 0.1f && t < 0.92f && sd < 0.6f) ++screens;
  }
  return r + 0.07f * static_cast<float>(std::min(screens, 2));
}

// Save attempt against a shot on target, once the keeper has reacted. He
// looks along the predicted flight for the first point he can still get to,
// from just in front of him back to the goal line: with his body behind it for
// a catch, or with a dive. A ball that would go over him (a lob, a dipping
// long shot) makes him retreat towards where it crosses the line. Dives start
// as late as they can and still get there, at the dive speed of his attributes.
void saveShot(Match& m, int i, Vector3 lineHit) {
  MatchPlayer& p = m.players[i];
  PlayerCommand& c = m.commands[i];
  Body& b = p.body;
  float ownEnd = static_cast<float>(-m.attackDir(p.team));
  float goalX = ownEnd * kHalfLength;
  const float catchReach = 0.62f + 0.12f * p.sk.gkHandling;
  const float handReach = dive::handReach(p.sk);
  const float jumpTop = 2.3f + 0.35f + 0.4f * p.sk.jumping;
  const float diveTop = 0.25f + 1.9f + 0.8f * handReach;
  const float diveSpeed = dive::topSpeed(p.sk);
  const float vmax = p.maxSpeed();
  const float acc = p.accel();
  float myFront = frontOf(b.pos.x, goalX, ownEnd);

  bool found = false, dive = false;
  float tq = 0.0f;
  Vector3 at{};
  for (float q = myFront + 0.6f; q >= 0.3f; q -= 0.5f) {
    float tc;
    Vector3 hit;
    if (!crossingAt(m, goalX, ownEnd, q, &tc, &hit) || tc < 0.02f) continue;
    Vector2 err = misread(m, i, tc);
    hit.z += err.x;
    hit.y = std::max(0.1f, hit.y + err.y);
    float need = dist(b.pos, Vector2{hit.x, hit.z});
    if (hit.y <= jumpTop && runDistance(tc - 0.05f, vmax, acc) >= need - catchReach + 0.15f) {
      found = true, dive = false, tq = tc, at = hit;
      break;  // the body behind the ball is the safest save
    }
    if (!found && hit.y <= diveTop) {
      float diveT = std::min(tc, 0.45f);
      float reach = dive::cover(diveSpeed, diveT, handReach) + runDistance(tc - diveT, vmax, acc);
      if (reach >= need) found = true, dive = true, tq = tc, at = hit;
    }
  }
  if (!found) {
    // beyond him: get back towards the goal line and try at the last moment
    float tc;
    Vector3 hit;
    if (crossingAt(m, goalX, ownEnd, 0.3f, &tc, &hit)) {
      Vector2 err = misread(m, i, tc);
      hit.z += err.x;
      found = true, dive = true, tq = tc, at = hit;
    } else {
      at = lineHit;
      tq = 0.3f;
      found = true, dive = true;
    }
  }
  Vector2 spot{at.x, at.z};
  Vector2 bp = m.ballGround();
  Vector2 rel{spot.x - b.pos.x, spot.y - b.pos.y};
  float need = len(rel);
  face(c, bp);
  if (!dive) {
    moveTo(c, p, spot, 1.0f, 0.05f);
    if (b.act == Act::None && tq < 0.32f) {
      b.act = Act::GkCatch;
      b.actTime = 0.0f;
      b.actDur = 0.6f;
      b.actParam = clampf((at.y - 1.0f) / 1.3f, 0.0f, 1.0f);
    }
    return;
  }
  // jumping up to a high ball costs some of the sideways push
  float speed = diveSpeed * (1.0f - 0.15f * clampf((at.y - 1.2f) / 1.0f, 0.0f, 1.0f));
  float tNeed = 0.6f;
  for (float t = 0.0f; t <= 0.6f; t += 0.02f) {
    if (dive::cover(speed, t, handReach) >= need) {
      tNeed = t;
      break;
    }
  }
  bool sideways = std::fabs(rel.y) >= 0.6f * std::fabs(rel.x) || need < 1.0f;
  if (b.act == Act::None && sideways && tq <= std::max(tNeed + 0.06f, 0.22f)) {
    // mostly across the goal, slightly forward to attack the ball
    Vector2 dir = norm(rel);
    float across = dir.y;
    float ahead = clampf(dir.x * -ownEnd, -0.35f * std::fabs(across), 0.3f + 0.2f * std::fabs(across));
    float height = clampf((at.y - 0.25f) / 1.9f, 0.0f, 1.0f);
    startDive(m, i, Vector2{-ownEnd * ahead, across}, height, speed);
    return;
  }
  moveTo(c, p, spot, 1.0f, 0.05f);
}

}  // namespace

void keeperCommand(Match& m, int i) {
  MatchPlayer& p = m.players[i];
  PlayerCommand& c = m.commands[i];
  Body& b = p.body;
  int t = p.team;
  float ownEnd = static_cast<float>(-m.attackDir(t));
  Vector2 goal{ownEnd * kHalfLength, 0.0f};
  Vector2 bp = m.ballGround();

  if (b.act == Act::GkDive || b.act == Act::GetUp || b.act == Act::GkThrow || b.act == Act::GkVolley) return;

  // ---- Ball at his feet (e.g. a back pass): play it like an outfield player ----
  if (m.owner == i && !b.holdingBall) {
    carrierCommand(m, i);
    return;
  }

  // ---- Holding the ball: walk forward a little, then distribute ----
  if (b.holdingBall && m.owner == i) {
    p.aiThink += kDt;
    Vector2 edge{goal.x - ownEnd * 11.0f, clampf(b.pos.y, -8.0f, 8.0f)};
    moveTo(c, p, edge, 0.2f);
    // at a walk (about 1.8 m/s), not a jog, with the ball in his hands
    float ml = len(c.move);
    if (ml > 0.4f) c.move = Vector2{c.move.x * 0.4f / ml, c.move.y * 0.4f / ml};
    constexpr float kTurns = 0.5f;  // s before he plays it, turned to whom he means to
    const float when = 1.3f + 1.2f * (1.0f - m.teams[t].brain.reaction);
    if (p.aiThink > when - kTurns) distribute(m, i, p.aiThink > when);
    if (p.aiThink > when) p.aiThink = 0.0f;
    return;
  }

  // ---- Restarts ----
  if (m.phase() == Phase::Restart || m.phase() == Phase::Kickoff) {
    const RestartState& r = m.restart;
    if (r.kind == RestartKind::Penalty && r.team != t) {
      moveTo(c, p, Vector2{goal.x - ownEnd * 0.2f, 0.0f}, 0.4f, 0.2f);
      face(c, r.spot);
      // the check before the ball (the stutter, the pause): as the taker
      // stops, does he go? Once decided, it holds. A CPU keeper bites more
      // the slower his reflexes (and the longer the stop); the human one
      // goes if he is holding a side as the taker stops.
      const PenaltyRun& run = penaltyRun(r.runOrder.penStyle);
      if (r.stage == PrepStage::RunUp && run.holdTo > 0.0f && r.stutter >= keeperEarlyAt(run.holdTime) &&
          r.keeperEarly < 0 && b.act == Act::None) {
        bool human = m.config().humanTeam == t;
        bool early;
        int side;
        float height;
        if (human) {
          early = m.penaltyDiveHeld() && m.penaltyDiveDir() != 0;
          side = m.penaltyDiveDir() * static_cast<int>(ownEnd);
          height = m.penaltyDiveHeight();
        } else {
          early = chance(m.rng(), (0.5f - 0.3f * p.sk.gkReflexes) * run.keeperEarly);
          side = chance(m.rng(), 0.5f) ? 1 : -1;
          height = frand(m.rng(), 0.05f, 0.7f);
        }
        m.restart.keeperEarly = early ? 1 : 0;
        if (early) startDive(m, i, Vector2{-ownEnd * 0.15f, static_cast<float>(side)}, height, dive::topSpeed(p.sk));
      }
      return;
    }
    if (r.kind == RestartKind::GoalKick && r.team == t) return;  // the set-piece AI moves the taker
    // corners: a step off the line, a little towards the near post; any other
    // restart: the same spot on the bisector as in open play (from where the
    // ball will be put, not from where it went out)
    Vector2 ref = m.phase() == Phase::Restart ? r.spot : bp;
    Vector2 tgt{goal.x - ownEnd * 2.0f, clampf(ref.y * 0.12f, -2.0f, 2.0f)};
    if (r.kind != RestartKind::Corner) tgt = keeperSpot(m, i, ref);
    moveTo(c, p, tgt, 0.3f, 0.3f);
    look(c, ref);
    return;
  }

  // ---- Penalty kick in flight: commit to a dive at the strike ----
  if (m.penaltyInProgress && m.lastKicker == m.penaltyKicker && m.teamOf(m.penaltyKicker) != t &&
      m.simTime() - m.lastBallTouchTime < 0.6f && b.act == Act::None) {
    int dirSide;  // +1: towards +Z
    float height;
    bool human = m.config().humanTeam == t;
    if (human && m.penaltyDiveSet()) {
      dirSide = m.penaltyDiveDir() * static_cast<int>(ownEnd);
      height = m.penaltyDiveHeight();
    } else if (human) {
      dirSide = 0;
      height = 0.3f;
    } else {
      // guess, sometimes reading the kicker's body
      Vector3 hit;
      float tt = m.physics.timeToPlaneX(m.ball, goal.x, 2.0f, &hit);
      // the style: a short run gives him little to read, a pause or a jog
      // of short steps breaks his timing; after a stutter he has had a long
      // look at the taker
      float readP = (0.18f + 0.3f * p.sk.gkReflexes) * penaltyRun(m.penaltyStyle).keeperRead;
      bool read = tt > 0.0f && chance(m.rng(), readP);
      if (read) {
        dirSide = std::fabs(hit.z) < 0.7f ? 0 : (hit.z > 0 ? 1 : -1);
        height = clampf((hit.y - 0.2f) / 1.9f, 0.0f, 1.0f);
      } else {
        float r = static_cast<float>(m.rng().uniform());
        dirSide = r < 0.42f ? -1 : (r < 0.84f ? 1 : 0);
        height = frand(m.rng(), 0.0f, 0.8f);
      }
    }
    if (dirSide == 0) {
      b.act = Act::GkCatch;
      b.actTime = 0.0f;
      b.actDur = 0.7f;
    } else {
      startDive(m, i, Vector2{-ownEnd * 0.15f, static_cast<float>(dirSide)}, height, dive::topSpeed(p.sk));
    }
    return;
  }

  // ---- Shot coming: save attempt from the predicted trajectory ----
  bool incoming = m.owner < 0 && m.ball.vel.x * ownEnd > 4.0f && m.lastTeam >= 0;
  if (incoming && (b.act == Act::None || b.act == Act::GkCatch)) {
    // (from when he could see it: a free kick comes into view over or round the wall)
    float since = m.simTime() - std::max(m.lastBallTouchTime, m.shotHiddenUntil);
    bool onTarget = false;
    Vector3 gl;
    if (m.physics.timeToPlaneX(m.ball, goal.x, 4.0f, &gl) >= 0.0f)
      onTarget = std::fabs(gl.z) < kGoalHalfWidth + 0.6f && gl.y < kGoalHeight + 0.4f;
    if (onTarget && m.ball.speed() > 7.0f && since >= shotReaction(m, i)) {
      saveShot(m, i, gl);
      return;
    }
  }

  // ---- Human asks the keeper to rush out ----
  if (m.humanKeeperRush && m.config().humanTeam == t && fwd(m, t, bp.x) < 0.0f) {
    float tt;
    Vector2 ip = m.owner >= 0 ? bp : m.interceptPoint(i, &tt);
    moveTo(c, p, ip, 1.0f, 0.1f);
    face(c, bp);
    if (dist(b.pos, bp) < 1.8f && b.act == Act::None && m.owner >= 0 && m.teamOf(m.owner) != t)
      startDive(m, i, Vector2{bp.x - b.pos.x, bp.y - b.pos.y}, 0.0f, 3.5f);
    return;
  }

  // ---- Loose ball in the area: come out and claim it ----
  // Only one he can get to while it is in play: a ball on its way over the
  // bar or wide is left to go out (he does not follow it into his net).
  bool myBall = false;
  float tMe = 0.0f;
  Vector2 ip = bp;
  if (m.owner < 0 && inPenaltyArea(bp, static_cast<int>(ownEnd))) ip = m.interceptPoint(i, &tMe, &myBall);
  if (myBall) {
    float tThem = 1e9f;
    for (int k = 0; k < kPlayersPerTeam; ++k) {
      int j = m.first(other(t)) + k;
      if (!m.players[j].active) continue;
      float tj;
      m.interceptPoint(j, &tj);
      tThem = std::min(tThem, tj);
    }
    bool aerialClaim = m.ball.pos.y > 1.2f && dist(ip, goal) < 12.0f;
    if (tMe < tThem - 0.1f || (aerialClaim && tMe < tThem + 0.3f)) {
      moveTo(c, p, ip, 1.0f, 0.1f);
      face(c, bp);
      if (aerialClaim && dist(b.pos, ip) < 1.2f && m.ball.pos.y > 1.6f && b.act == Act::None) {
        b.act = Act::GkCatch;
        b.actTime = 0.0f;
        b.actDur = 0.6f;
      }
      return;
    }
  }

  // ---- One against one: come off the line to narrow the angle ----
  // Only when the carrier is through: with defenders around him or in the
  // shooting triangle the keeper keeps his position on the bisector. From a
  // tight angle there is little goal to narrow and he stays near his post.
  if (m.owner >= 0 && m.teamOf(m.owner) != t) {
    const MatchPlayer& att = m.players[m.owner];
    float d = dist(att.body.pos, goal);
    float open = clampf((goalAngle(att.body.pos, goal) - 0.21f) / 0.25f, 0.0f, 1.0f);  // 12 deg .. 26 deg
    if (d < 18.0f && std::fabs(att.body.pos.y) < 16.0f && open > 0.0f && throughOnGoal(m, t, m.owner, goal)) {
      Bisector bs = bisectorOf(goal, ownEnd, att.body.pos);
      float stay = clampf(1.0f + 0.1f * (bs.dist - 10.0f), 0.8f, 4.0f);
      float out = clampf(0.45f * (18.0f - d) + 2.5f, 2.5f, 6.5f) * (0.75f + 0.25f * p.sk.gkPositioning);
      out = std::max(0.8f, std::min(out, bs.dist - 2.5f));
      out = stay + (out - stay) * open;
      Vector2 tgt = alongBisector(bs, goal, ownEnd, out);
      moveTo(c, p, tgt, 0.95f, 0.2f);
      face(c, att.body.pos);
      // smother at the feet
      if (dist(b.pos, bp) < 1.6f && b.act == Act::None && chance(m.rng(), 0.08f)) {
        startDive(m, i, Vector2{bp.x - b.pos.x, bp.y - b.pos.y}, 0.0f, 3.5f);
      }
      return;
    }
  }

  // ---- Positioning on the bisector of the angle ----
  // A loose ball (a pass, a cross) is followed a little ahead along its path,
  // as far as it stays in play.
  Vector2 ref = bp;
  if (m.owner < 0 && !incoming) {
    int out = m.pathLeavesAt();
    ref = out > 3 ? ground(m.ballPath[3]) : (out > 0 ? ground(m.ballPath[static_cast<size_t>(out - 1)]) : bp);
    ref.x = clampf(ref.x, -kHalfLength, kHalfLength);
    ref.y = clampf(ref.y, -kHalfWidth, kHalfWidth);
  }
  Vector2 tgt = keeperSpot(m, i, ref);
  float far = dist(ref, goal);
  float danger = clampf(1.0f - (far - 16.0f) / 30.0f, 0.0f, 1.0f);
  float urg = dist(b.pos, tgt) > 1.5f ? 0.6f + 0.35f * danger : 0.35f;
  moveTo(c, p, tgt, urg, 0.15f);
  look(c, bp);
}

}  // namespace rsf::match
