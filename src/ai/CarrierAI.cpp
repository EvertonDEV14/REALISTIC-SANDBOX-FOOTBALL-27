// Decisions of a CPU player with the ball: shoot, pass (short, long,
// through, cross), dribble, clear or protect the ball.
#include <algorithm>

#include "ai/AiCommon.hpp"

namespace rsf::match {

using namespace ai;

namespace {

struct Option {
  float value = -1e9f;
  KickOrder order;
  bool kick = false;
  Vector2 dribbleDir{0, 0};
  bool sprint = false;
  bool shield = false;
};

Option bestShot(Match& m, int i) {
  Option o;
  MatchPlayer& p = m.players[i];
  int t = p.team;
  Vector2 pos = p.body.pos;
  Vector2 g = m.oppGoal(t);
  float d = dist(pos, g);
  float q = shotQuality(m, i, pos);
  if (q <= 0.0f) return o;
  int gk = m.keeperOf(other(t));
  float gkZ = gk >= 0 ? m.players[gk].body.pos.y : 0.0f;
  float gkOff = gk >= 0 ? std::fabs(m.players[gk].body.pos.x - g.x) : 0.0f;
  // aim at the side the keeper covers less
  float side = gkZ > pos.y * 0.15f ? -1.0f : 1.0f;
  if (std::fabs(gkZ) < 0.4f) side = chance(m.rng(), 0.5f) ? 1.0f : -1.0f;
  float z = side * (kGoalHalfWidth - 0.45f - frand(m.rng(), 0.0f, 0.9f));
  o.order.target = Vector2{g.x, z};
  o.order.receiver = -1;
  o.kick = true;
  float wide = std::fabs(pos.y);
  if (gkOff > 7.0f && d < 28.0f && d > 12.0f) {
    o.order.type = KickType::Lob;
    o.order.power = 0.6f;
    o.order.aimHeight = 0.6f;
  } else if (d < 24.0f && wide > 6.0f && p.sk.finishing + p.sk.crossing > 1.2f && chance(m.rng(), 0.45f)) {
    o.order.type = KickType::Finesse;
    o.order.power = 0.55f + 0.2f * static_cast<float>(m.rng().uniform());
    o.order.aimHeight = frand(m.rng(), 0.25f, 0.75f);
    // curl to the far post
    o.order.target.y = (pos.y > 0 ? -1.0f : 1.0f) * (kGoalHalfWidth - 0.5f);
  } else if (d < 14.0f && chance(m.rng(), 0.35f)) {
    o.order.type = KickType::LowShot;
    o.order.power = 0.6f;
    o.order.aimHeight = 0.05f;
  } else {
    o.order.type = KickType::Shot;
    o.order.power = clampf(0.55f + d / 70.0f + frand(m.rng(), -0.05f, 0.12f), 0.45f, 0.88f);
    o.order.aimHeight = frand(m.rng(), 0.1f, 0.65f);
  }
  float willing = 0.75f + 0.5f * m.teams[t].brain.riskTaking;
  o.value = q * 2.4f * willing - (d > 25.0f ? 0.15f : 0.0f) + m.tuningOf(i).shoot;
  return o;
}

Option bestPass(Match& m, int i, float pressure) {
  Option best;
  MatchPlayer& p = m.players[i];
  int t = p.team;
  const RoleTuning rt = m.tuningOf(i);  // what his role asks (zero for the natural role)
  Vector2 pos = p.body.pos;
  float dir = static_cast<float>(m.attackDir(t));
  float line = m.offsideLine(other(t)) * dir;
  float myThreat = threat(m, t, pos);
  float vision = 25.0f + 30.0f * p.sk.vision;
  for (int k = 0; k < kPlayersPerTeam; ++k) {
    int j = m.first(t) + k;
    if (j == i) continue;
    const MatchPlayer& r = m.players[j];
    if (!r.active) continue;
    Vector2 rp = r.body.pos;
    float d = dist(pos, rp);
    if (d < 4.0f || d > vision + 15.0f) continue;
    if (r.keeper && fwd(m, t, pos.x) > -20.0f) continue;
    float rx = fwd(m, t, rp.x);
    bool offside = rx > 0.0f && rx > line + 0.1f && rx > fwd(m, t, pos.x);
    if (offside) continue;
    float space;
    nearestOpponent(m, t, rp, &space);
    // ---- ground pass to feet ----
    {
      // Played into the receiver's path (where he will be when the ball
      // gets there) and judged with the pace the pass will really have (same
      // model as the kick). A contested lane asks for a firmer pass.
      const BallEnvironment& env = m.physics.env;
      auto lane = [&](float power, Vector2* aim) {
        float tt = groundPassTime(env, KickType::Pass, d, power, pressure, p.sk);
        for (int it = 0; it < 2; ++it) {
          *aim = clampToRect(Vector2{rp.x + r.body.vel.x * tt, rp.y + r.body.vel.y * tt}, kHalfLength - 1.5f,
                             kHalfWidth - 1.5f);
          tt = groundPassTime(env, KickType::Pass, dist(pos, *aim), power, pressure, p.sk);
        }
        return laneSafety(m, t, pos, *aim, dist(pos, *aim) / std::max(0.1f, tt), false);
      };
      float power = 0.45f;
      Vector2 aim = rp;
      float safe = lane(power, &aim);
      if (safe < 0.85f) {
        Vector2 firmAim = rp;
        float firm = lane(0.9f, &firmAim);
        if (firm > safe + 0.05f) {
          power = 0.9f;
          safe = firm;
          aim = firmAim;
        }
      }
      // threat() is zero far from the goal, so in the own half the ground
      // gained also counts: without it the build-up only recycles the ball
      // across the back line
      float gain = threat(m, t, rp) - myThreat + 0.01f * (fwd(m, t, aim.x) - fwd(m, t, pos.x));
      float v = 0.25f + gain * 2.2f + clampf(space / 8.0f, 0.0f, 1.0f) * 0.35f - (1.0f - safe) * 1.4f;
      if (safe < 0.35f) v -= 0.6f;
      v -= d > 30.0f ? 0.3f : 0.0f;
      if (r.keeper) v -= 0.35f;
      v += rt.pass;
      if (v > best.value) {
        best.value = v;
        best.kick = true;
        best.order = KickOrder{KickType::Pass, aim, power, j, -1.0f};
      }
    }
    // ---- through ball into space ahead of a runner ----
    bool runner = dot(r.body.vel, Vector2{dir, 0.0f}) > 2.0f || rx > line - 3.0f;
    if (runner && rx > fwd(m, t, pos.x) - 5.0f && !r.keeper) {
      float lead = clampf(5.0f + len(r.body.vel) * 0.5f, 4.0f, 11.0f);
      Vector2 tgt{rp.x + dir * lead, rp.y + r.body.vel.y * 0.4f};
      tgt = clampToRect(tgt, kHalfLength - 3.0f, kHalfWidth - 1.5f);
      float dd = dist(pos, tgt);
      // the runner must get there before the defenders: weighted to arrive
      // with him, or played firmer when the defenders are closer
      float myT = m.timeToReach(j, tgt);
      float theirT = 1e9f;
      for (int kk = 0; kk < kPlayersPerTeam; ++kk) {
        int q = m.first(other(t)) + kk;
        if (!m.players[q].active) continue;
        theirT = std::min(theirT, m.timeToReach(q, tgt));
      }
      float throughPower = 0.5f;
      float ballT = groundPassTime(m.physics.env, KickType::Through, dd, throughPower, pressure, p.sk);
      if (ballT > myT && ballT > theirT - 0.4f) {
        throughPower = 0.9f;
        ballT = groundPassTime(m.physics.env, KickType::Through, dd, throughPower, pressure, p.sk);
      }
      float safe = laneSafety(m, t, pos, tgt, dd / std::max(0.1f, ballT), false);
      float race = theirT - std::max(myT, ballT);
      float gain = threat(m, t, tgt) - myThreat;
      float v = 0.1f + gain * 2.8f + clampf(race, -1.0f, 1.0f) * 0.6f - (1.0f - safe) * 1.6f;
      if (race < 0.2f) v -= 1.0f;
      v *= 0.7f + 0.5f * p.sk.vision;
      v += rt.through;
      if (v > best.value) {
        best.value = v;
        best.kick = true;
        best.order = KickOrder{KickType::Through, tgt, throughPower, j, -1.0f};
      }
    }
    // ---- lofted pass / switch of play ----
    if (d > 18.0f && !r.keeper) {
      float safe = laneSafety(m, t, pos, rp, 18.0f, true);
      float gain = threat(m, t, rp) - myThreat;
      float v = gain * 2.0f + clampf(space / 10.0f, 0.0f, 1.0f) * 0.5f - (1.0f - safe) * 1.4f -
                0.3f * (1.0f - p.sk.longPass) - 0.1f;
      if (v > best.value) {
        best.value = v;
        best.kick = true;
        best.order = KickOrder{KickType::Lofted, rp, 0.5f, j, -1.0f};
      }
    }
  }
  // ---- cross from wide areas into the box ----
  float px = fwd(m, t, pos.x);
  if (px > kHalfLength - 26.0f && std::fabs(pos.y) > 14.0f) {
    int bestR = -1;
    float bestQ = -1.0f;
    for (int k = 0; k < kPlayersPerTeam; ++k) {
      int j = m.first(t) + k;
      const MatchPlayer& r = m.players[j];
      if (j == i || !r.active || r.keeper) continue;
      if (!inPenaltyArea(r.body.pos, m.attackDir(t))) continue;
      float space;
      nearestOpponent(m, t, r.body.pos, &space);
      float q = space + 2.0f * r.sk.heading + (std::fabs(r.body.pos.y) < 8.0f ? 2.0f : 0.0f);
      if (q > bestQ) {
        bestQ = q;
        bestR = j;
      }
    }
    if (bestR >= 0) {
      Vector2 rp = m.players[bestR].body.pos;
      Vector2 tgt{rp.x + dir * 1.0f, rp.y * 0.8f};
      float v = 0.35f + 0.08f * bestQ + 0.3f * p.sk.crossing - pressure * 0.2f + rt.cross;
      if (v > best.value) {
        best.value = v;
        best.kick = true;
        best.order = KickOrder{KickType::Cross, tgt, 0.55f, bestR, -1.0f};
      }
    }
  }
  return best;
}

Option bestDribble(Match& m, int i) {
  Option best;
  MatchPlayer& p = m.players[i];
  const float dribbleBias = m.tuningOf(i).dribble;
  int t = p.team;
  float dir = static_cast<float>(m.attackDir(t));
  Vector2 pos = p.body.pos;
  Vector2 g = m.oppGoal(t);
  for (int k = -4; k <= 4; ++k) {
    float a = (dir > 0 ? 0.0f : PI) + static_cast<float>(k) * 0.38f;
    Vector2 d = fromAngle(a);
    // aim more towards the goal when close
    if (fwd(m, t, pos.x) > 20.0f) {
      Vector2 tg = norm(Vector2{g.x - pos.x, g.y - pos.y});
      d = norm(Vector2{d.x * 0.6f + tg.x * 0.4f, d.y * 0.6f + tg.y * 0.4f});
    }
    Vector2 ahead{pos.x + d.x * 6.0f, pos.y + d.y * 6.0f};
    if (std::fabs(ahead.y) > kHalfWidth - 1.5f || std::fabs(ahead.x) > kHalfLength - 1.0f) continue;
    float space = 1e9f;
    for (int kk = 0; kk < kPlayersPerTeam; ++kk) {
      const MatchPlayer& q = m.players[m.first(other(t)) + kk];
      if (!q.active) continue;
      float sd = segmentDistance(q.body.pos, pos, ahead, nullptr);
      space = std::min(space, sd);
    }
    float gain = threat(m, t, ahead) - threat(m, t, pos);
    float v = gain * 2.0f + clampf(space / 5.0f, 0.0f, 1.2f) * 0.45f - 0.05f * std::fabs(static_cast<float>(k));
    v *= 0.7f + 0.5f * p.sk.dribbling;
    v += dribbleBias;
    if (v > best.value) {
      best.value = v;
      best.dribbleDir = d;
      best.sprint = space > 4.5f;
    }
  }
  return best;
}

}  // namespace

void carrierCommand(Match& m, int i) {
  MatchPlayer& p = m.players[i];
  PlayerCommand& c = m.commands[i];
  int t = p.team;
  TeamBrain& brain = m.teams[t].brain;
  float press;
  nearestOpponent(m, t, p.body.pos, &press);
  float pressure = clampf(1.0f - (press - 1.0f) / 5.0f, 0.0f, 1.0f);

  // Keep the current decision for a short while (reaction time), unless the
  // pressure suddenly increases.
  p.aiThink -= kDt;
  bool rethink = p.aiThink <= 0.0f || (pressure > 0.75f && p.aiThink > 0.12f);
  if (!rethink && len(p.aiTarget) > 0.01f) {
    c.move = p.aiTarget;
    c.sprint = len(p.aiTarget) > 0.99f && pressure < 0.8f;
    return;
  }
  p.aiThink = brain.reaction + frand(m.rng(), 0.05f, 0.2f);
  // first touch: take the ball forward before deciding (unless pressed)
  if (m.simTime() - m.lastBallTouchTime < 0.3f && pressure < 0.55f && !p.keeper) {
    Vector2 f = fromAngle(p.body.facing);
    float dir = static_cast<float>(m.attackDir(t));
    Vector2 d = norm(Vector2{f.x + dir * 0.6f, f.y});
    p.aiTarget = Vector2{d.x * 0.7f, d.y * 0.7f};
    c.move = p.aiTarget;
    p.aiThink = 0.3f;
    return;
  }

  Option shot = p.keeper ? Option{} : bestShot(m, i);
  Option pass = bestPass(m, i, pressure);
  Option drib = bestDribble(m, i);
  if (p.keeper) {
    // keepers release the ball quickly
    pass.value += 0.6f;
    drib.value -= 0.8f;
  }
  float noise = brain.decisionNoise;
  shot.value += frand(m.rng(), -noise, noise);
  pass.value += frand(m.rng(), -noise, noise);
  drib.value += frand(m.rng(), -noise, noise) + 0.05f;
  // under pressure, keeping the ball is harder
  drib.value -= pressure * 0.45f * (1.2f - p.sk.dribbling);
  // time on the ball: release it eventually
  float held = m.simTime() - m.lastBallTouchTime;
  pass.value += clampf(held - 2.0f, 0.0f, 3.0f) * 0.1f;

  // clearances under pressure in the own third
  float px = fwd(m, t, p.body.pos.x);
  if (px < -kHalfLength + 25.0f && pressure > 0.7f && pass.value < 0.2f) {
    Option clr;
    clr.kick = true;
    float side = p.body.pos.y >= 0 ? 1.0f : -1.0f;
    clr.order = KickOrder{KickType::Clear, Vector2{static_cast<float>(m.attackDir(t)) * 5.0f, side * 26.0f}, 0.8f, -1, -1.0f};
    clr.value = 0.5f;
    if (clr.value > pass.value) pass = clr;
  }

  Option* choice = &drib;
  if (pass.value > choice->value) choice = &pass;
  if (shot.value > choice->value && shot.kick) choice = &shot;

  if (choice->kick) {
    c.kick = true;
    c.order = choice->order;
    c.move = Vector2{0, 0};
    p.aiTarget = Vector2{0, 0};
    // face the kick
    face(c, choice->order.target);
    return;
  }
  // shielding when pressed from behind with no forward space
  if (pressure > 0.85f && choice->value < 0.0f && p.sk.strength > 0.55f) {
    c.shield = true;
    c.move = Vector2{0, 0};
    p.aiTarget = Vector2{0, 0};
    return;
  }
  float s = choice->sprint ? 1.0f : 0.75f;
  p.aiTarget = Vector2{choice->dribbleDir.x * s, choice->dribbleDir.y * s};
  c.move = p.aiTarget;
  c.sprint = choice->sprint;
}

}  // namespace rsf::match
