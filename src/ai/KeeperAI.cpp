// Goalkeepers: angle positioning, lateral shuffling, coming off the line,
// claiming crosses, saves from the predicted trajectory (reaction time and
// physical dives, never teleporting), penalties and distribution.
#include <algorithm>

#include "ai/AiCommon.hpp"

namespace rsf::match {

using namespace ai;

namespace {

void startDive(Match& m, int i, Vector2 dir, float height, float speed) {
  MatchPlayer& p = m.players[i];
  Body& b = p.body;
  b.act = Act::GkDive;
  b.actTime = 0.0f;
  b.actDur = 1.15f;
  b.actDir = norm(dir);
  b.actParam = clampf(height, 0.0f, 1.0f);
  b.vel = Vector2{b.actDir.x * speed, b.actDir.y * speed};
}

void distribute(Match& m, int i) {
  MatchPlayer& p = m.players[i];
  PlayerCommand& c = m.commands[i];
  int t = p.team;
  // short throw to a free defender, otherwise a long kick to the forwards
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
  if (best < 0) return;
  Vector2 rp = m.players[best].body.pos;
  c.kick = true;
  if (!lng && dist(p.body.pos, rp) < 28.0f) c.order = KickOrder{KickType::ThrowShort, rp, 0.5f, best, -1.0f};
  else if (!lng) c.order = KickOrder{KickType::ThrowLong, rp, 0.6f, best, -1.0f};
  else c.order = KickOrder{KickType::Lofted, rp, 0.7f, best, -1.0f};
  face(c, rp);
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
  float reactionScale = 1.15f - 0.45f * p.sk.gkReflexes;

  if (b.act == Act::GkDive || b.act == Act::GetUp || b.act == Act::GkThrow) return;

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
    if (p.aiThink > 1.3f + 1.2f * (1.0f - m.teams[t].brain.reaction)) {
      distribute(m, i);
      p.aiThink = 0.0f;
    }
    return;
  }

  // ---- Restarts ----
  if (m.phase() == Phase::Restart || m.phase() == Phase::Kickoff) {
    const RestartState& r = m.restart;
    if (r.kind == RestartKind::Penalty && r.team != t) {
      moveTo(c, p, Vector2{goal.x - ownEnd * 0.2f, 0.0f}, 0.4f, 0.2f);
      face(c, r.spot);
      return;
    }
    if (r.kind == RestartKind::GoalKick && r.team == t) return;  // the set-piece AI moves the taker
    Vector2 tgt{goal.x - ownEnd * 2.0f, clampf(bp.y * 0.12f, -2.0f, 2.0f)};
    if (dist(bp, goal) > 40.0f) tgt.x = goal.x - ownEnd * 8.0f;
    moveTo(c, p, tgt, 0.3f, 0.3f);
    face(c, bp);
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
      bool read = tt > 0.0f && chance(m.rng(), 0.18f + 0.3f * p.sk.gkReflexes);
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
      startDive(m, i, Vector2{-ownEnd * 0.15f, static_cast<float>(dirSide)}, height, 3.6f + 2.4f * p.sk.gkDiving);
    }
    return;
  }

  // ---- Shot coming: save attempt from the predicted trajectory ----
  bool incoming = m.owner < 0 && m.ball.vel.x * ownEnd > 4.0f && m.lastTeam >= 0;
  if (incoming && b.act == Act::None) {
    float planeX = b.pos.x;
    Vector3 hit;
    float tc = m.physics.timeToPlaneX(m.ball, planeX, 2.5f, &hit);
    float since = m.simTime() - m.lastBallTouchTime;
    float reaction = (0.10f + 0.12f * reactionScale) * (0.8f + m.teams[t].brain.reaction);
    bool onTarget = false;
    Vector3 gl;
    if (m.physics.timeToPlaneX(m.ball, goal.x, 3.0f, &gl) >= 0.0f)
      onTarget = std::fabs(gl.z) < kGoalHalfWidth + 0.6f && gl.y < kGoalHeight + 0.4f;
    if (tc >= 0.0f && onTarget && since >= reaction && m.ball.speed() > 7.0f) {
      float dz = hit.z - b.pos.y;
      float h = hit.y;
      float diveSpeed = 3.4f + 2.6f * p.sk.gkDiving;
      float reachNow = 0.55f + (h < 1.9f ? 0.25f : 0.0f);
      if (std::fabs(dz) < reachNow && h < 2.3f) {
        b.act = Act::GkCatch;
        b.actTime = 0.0f;
        b.actDur = 0.6f;
        c.move = Vector2{0.0f, dz > 0 ? 0.6f : -0.6f};
        face(c, bp);
        return;
      }
      // dive when the time left is about what the dive needs
      float need = (std::fabs(dz) - 0.8f) / diveSpeed;
      if (tc <= need + 0.25f || tc < 0.35f) {
        float height = clampf((h - 0.15f) / 1.9f, 0.0f, 1.0f);
        Vector2 dir{-ownEnd * 0.25f * clampf(1.0f - tc, 0.0f, 1.0f), dz > 0 ? 1.0f : -1.0f};
        startDive(m, i, dir, height, diveSpeed);
        return;
      }
      // shuffle across while the ball travels
      moveTo(c, p, Vector2{b.pos.x, hit.z}, 0.9f, 0.1f);
      face(c, bp);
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
  if (m.owner < 0 && inPenaltyArea(bp, static_cast<int>(ownEnd))) {
    float tMe;
    Vector2 ip = m.interceptPoint(i, &tMe);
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

  // ---- One against one: close the angle ----
  if (m.owner >= 0 && m.teamOf(m.owner) != t) {
    const MatchPlayer& att = m.players[m.owner];
    float d = dist(att.body.pos, goal);
    if (d < 17.0f && std::fabs(att.body.pos.y) < 16.0f) {
      Vector2 toBall = norm(Vector2{att.body.pos.x - goal.x, att.body.pos.y - goal.y});
      float out = clampf(d - 6.0f, 1.5f, 8.0f) * (0.6f + 0.4f * p.sk.gkPositioning);
      Vector2 tgt{goal.x + toBall.x * out, goal.y + toBall.y * out};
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
  float d = dist(bp, goal);
  Vector2 toBall = norm(Vector2{bp.x - goal.x, bp.y - goal.y});
  float depth;
  if (d > 40.0f) depth = 9.0f + 5.0f * p.sk.gkPositioning;  // sweeper when the ball is far
  else depth = clampf(0.6f + d * 0.11f, 0.6f, 4.0f);
  Vector2 tgt{goal.x + toBall.x * depth, goal.y + toBall.y * depth * 0.9f};
  tgt.y = clampf(tgt.y, -kGoalHalfWidth + 0.3f, kGoalHalfWidth - 0.3f);
  float urg = dist(b.pos, tgt) > 3.0f ? 0.7f : 0.35f;
  moveTo(c, p, tgt, urg, 0.15f);
  face(c, bp);
}

}  // namespace rsf::match
