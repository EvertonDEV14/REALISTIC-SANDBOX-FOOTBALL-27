// Restarts: kick-off, throw-ins, corners (box organisation), goal kicks,
// free kicks (wall) and penalties: positions of both teams and the CPU
// taker's decision.
#include <algorithm>
#include <cmath>

#include "ai/AiCommon.hpp"
#include "match/BallHold.hpp"

namespace rsf::match {

using namespace ai;

namespace {

float sgn(float v) { return v >= 0.0f ? 1.0f : -1.0f; }

constexpr float kWallSpacing = 2.0f * kPlayerRadius + 0.04f;  // shoulder to shoulder
constexpr float kTargetGap = 1.3f;                            // nobody else shares a spot
constexpr float kTargetMargin = 0.5f;                         // targets clear of the restart zones

bool inWall(const RestartState& r, int j) {
  for (int w = 0; w < r.wallCount; ++w)
    if (r.wall[w] == j) return true;
  return false;
}

// Length of the shortest walk from `from` to `to` that keeps out of the disc
// of radius R around c (players must stay 9.15 m from the ball): out of it
// first when he starts inside, then straight or round its edge.
float walkAround(Vector2 c, float R, Vector2 from, Vector2 to) {
  float cost = 0.0f;
  Vector2 d{from.x - c.x, from.y - c.y};
  float df = len(d);
  if (df < R) {
    Vector2 u = df > 1e-3f ? Vector2{d.x / df, d.y / df} : Vector2{1.0f, 0.0f};
    cost += R - df;
    from = Vector2{c.x + u.x * R, c.y + u.y * R};
    df = R;
  }
  if (segmentDistance(c, from, to) >= R - 1e-3f) return cost + dist(from, to);
  float dt = std::max(dist(to, c), R);
  float ang = std::fabs(wrapAngle(angleOf(Vector2{from.x - c.x, from.y - c.y}) - angleOf(Vector2{to.x - c.x, to.y - c.y})));
  float arc = std::max(0.0f, ang - std::acos(clampf(R / df, -1.0f, 1.0f)) - std::acos(clampf(R / dt, -1.0f, 1.0f)));
  return cost + std::sqrt(std::max(0.0f, df * df - R * R)) + std::sqrt(std::max(0.0f, dt * dt - R * R)) + R * arc;
}

// Keeps a position at least `r` metres from the ball spot.
Vector2 keepAway(Vector2 p, Vector2 spot, float r) {
  Vector2 d{p.x - spot.x, p.y - spot.y};
  float l = len(d);
  if (l >= r) return p;
  if (l < 0.01f) d = Vector2{1.0f, 0.0f}, l = 1.0f;
  return Vector2{spot.x + d.x / l * r, spot.y + d.y / l * r};
}

void cpuTake(Match& m) {
  const RestartState& r = m.restart;
  int i = r.taker;
  MatchPlayer& p = m.players[i];
  PlayerCommand& c = m.commands[i];
  int t = p.team;
  float dir = static_cast<float>(m.attackDir(t));
  Vector2 g = m.oppGoal(t);
  Rng& rng = m.rng();
  c.kick = true;
  switch (r.kind) {
    case RestartKind::Kickoff: {
      // first pass to the nearest teammate
      int best = -1;
      float bd = 1e9f;
      for (int k = 0; k < kPlayersPerTeam; ++k) {
        int j = m.first(t) + k;
        if (j == i || !m.players[j].active) continue;
        float d = dist(m.players[j].body.pos, p.body.pos);
        if (d < bd) bd = d, best = j;
      }
      Vector2 tp = best >= 0 ? m.players[best].body.pos : Vector2{-dir * 8.0f, 0.0f};
      c.order = KickOrder{KickType::Pass, tp, 0.35f, best, -1.0f};
      break;
    }
    case RestartKind::Penalty: {
      float side = chance(rng, 0.5f) ? 1.0f : -1.0f;
      float z = chance(rng, 0.12f) ? frand(rng, -0.6f, 0.6f) : side * (kGoalHalfWidth - 0.45f - frand(rng, 0.0f, 1.1f));
      c.order = KickOrder{KickType::Penalty, Vector2{g.x, z}, frand(rng, 0.62f, 0.86f), -1, frand(rng, 0.05f, 0.75f)};
      // the way he decided to take it (Match::beginPenaltyPrep); a cool
      // head strikes it at a better moment (the circle, see Kick.cpp)
      c.order.timing = clampf(0.5f - 0.4f * p.sk.composure + 0.18f * gauss(rng), 0.0f, 1.0f);
      c.order.penStyle = r.penStyle;
      break;
    }
    case RestartKind::Corner: {
      // cross to the best header in the box (near post, spot or far post)
      int best = -1;
      float bq = -1e9f;
      for (int k = 0; k < kPlayersPerTeam; ++k) {
        int j = m.first(t) + k;
        const MatchPlayer& q = m.players[j];
        if (j == i || !q.active || q.keeper) continue;
        if (!inPenaltyArea(q.body.pos, m.attackDir(t))) continue;
        float space;
        nearestOpponent(m, t, q.body.pos, &space);
        float v = q.sk.heading * 2.0f + q.sk.jumping + space * 0.3f + frand(rng, 0.0f, 1.0f);
        if (v > bq) bq = v, best = j;
      }
      if (best >= 0 && chance(rng, 0.88f)) {
        Vector2 tp = m.players[best].body.pos;
        c.order = KickOrder{KickType::Cross, tp, 0.6f, best, -1.0f};
      } else {
        // short corner
        int near = -1;
        float nd = 1e9f;
        for (int k = 0; k < kPlayersPerTeam; ++k) {
          int j = m.first(t) + k;
          if (j == i || !m.players[j].active) continue;
          float d = dist(m.players[j].body.pos, r.spot);
          if (d < nd) nd = d, near = j;
        }
        Vector2 tp = near >= 0 ? m.players[near].body.pos : Vector2{g.x - dir * 16.0f, 0.0f};
        c.order = KickOrder{KickType::Pass, tp, 0.4f, near, -1.0f};
      }
      break;
    }
    case RestartKind::FreeKick: {
      float d = dist(r.spot, g);
      bool central = std::fabs(r.spot.y) < 20.0f;
      if (d < 30.0f && central && chance(rng, 0.75f)) {
        // a shot round or over the wall into the side the keeper leaves
        // open, dipping more the closer the goal: mostly bent with the
        // inside of his foot (across him: to the left for a right-footed
        // taker), now and then with the outside of it towards that side.
        // Where his foot meets the ball (KickOrder::contact): on the side of
        // it that bends it so, above the middle to dip it, never right at
        // the edge of the ball (a strike there goes wider).
        int gk = m.keeperOf(other(t));
        float gz = gk >= 0 ? m.players[gk].body.pos.y : 0.0f;
        float side = gz > 0 ? -1.0f : 1.0f;
        Vector2 target{g.x, side * (kGoalHalfWidth - frand(rng, 0.45f, 1.1f))};
        KickOrder o{KickType::Shot, target, frand(rng, 0.6f, 0.8f), -1, frand(rng, 0.55f, 0.85f)};
        o.shaped = true;
        Vector2 fwd = norm(Vector2{g.x - r.spot.x, g.y - r.spot.y});
        Vector2 right{-fwd.y, fwd.x};
        float lateral = dot(Vector2{target.x - r.spot.x, target.y - r.spot.y}, right);
        float natural = p.info.rightFooted() ? -1.0f : 1.0f;
        float way = chance(rng, 0.8f) ? natural : (lateral >= 0.0f ? 1.0f : -1.0f);
        Vector2 contact{-way * frand(rng, 0.45f, 0.75f), clampf((32.0f - d) / 12.0f, 0.15f, 0.85f) * frand(rng, 0.65f, 1.0f)};
        float cl = len(contact);
        if (cl > 0.8f) contact = Vector2{contact.x * 0.8f / cl, contact.y * 0.8f / cl};
        o.contactSet = true;
        o.contact = contact;
        o.curl = -contact.x;
        o.dip = contact.y;
        c.order = o;
        break;
      }
      [[fallthrough]];
    }
    default: {
      // pass: the best option by space
      int best = -1;
      float bv = -1e9f;
      bool longThrow = false;
      for (int k = 0; k < kPlayersPerTeam; ++k) {
        int j = m.first(t) + k;
        const MatchPlayer& q = m.players[j];
        if (j == i || !q.active) continue;
        float d = dist(q.body.pos, p.body.pos);
        float maxD = r.kind == RestartKind::ThrowIn ? 26.0f : 45.0f;
        if (d < 4.0f || d > maxD) continue;
        if (q.keeper && r.kind != RestartKind::GoalKick) continue;
        float space;
        nearestOpponent(m, t, q.body.pos, &space);
        float safe = laneSafety(m, t, p.body.pos, q.body.pos, 14.0f, r.kind == RestartKind::GoalKick && d > 25.0f);
        float v = space * 0.15f + safe + threat(m, t, q.body.pos) * 1.5f + frand(rng, 0.0f, 0.3f);
        if (v > bv) bv = v, best = j, longThrow = d > 15.0f;
      }
      if (best < 0) {
        c.order = KickOrder{r.kind == RestartKind::ThrowIn ? KickType::ThrowLong : KickType::Lofted,
                            Vector2{p.body.pos.x + dir * 25.0f, p.body.pos.y * 0.5f}, 0.6f, -1, -1.0f};
        break;
      }
      Vector2 tp = m.players[best].body.pos;
      KickType kt = KickType::Pass;
      if (r.kind == RestartKind::ThrowIn) kt = longThrow ? KickType::ThrowLong : KickType::ThrowShort;
      else if (r.kind == RestartKind::GoalKick) kt = dist(tp, p.body.pos) > 25.0f ? KickType::GoalKick : KickType::Pass;
      else if (dist(tp, p.body.pos) > 30.0f) kt = KickType::Lofted;
      c.order = KickOrder{kt, tp, 0.5f, best, -1.0f};
      break;
    }
  }
  face(c, c.order.target);
}

// Target positions for one restart.
void positions(Match& m, std::array<Vector2, 22>& tgt, std::array<bool, 22>& has) {
  const RestartState& r = m.restart;
  int att = r.team, def = other(att);
  float dirAtt = static_cast<float>(m.attackDir(att));
  Vector2 spot = r.spot;
  Vector2 attGoal = m.oppGoal(att);  // goal being attacked
  for (int i = 0; i < 22; ++i) {
    if (!m.players[i].active) continue;
    tgt[i] = m.shapePosition(i);
    has[i] = true;
  }
  auto boxPlayers = [&](int team, int count, std::vector<int>& out, bool excludeTaker) {
    std::vector<std::pair<float, int>> v;
    for (int k = 0; k < kPlayersPerTeam; ++k) {
      int j = m.first(team) + k;
      const MatchPlayer& q = m.players[j];
      if (!q.active || q.keeper || (excludeTaker && j == r.taker)) continue;
      v.push_back({-(q.sk.heading * 2.0f + q.sk.jumping + q.body.height), j});
    }
    std::sort(v.begin(), v.end());
    for (int k = 0; k < count && k < static_cast<int>(v.size()); ++k) out.push_back(v[k].second);
  };
  switch (r.kind) {
    case RestartKind::Corner: {
      std::vector<int> attackers;
      boxPlayers(att, 5, attackers, true);
      const Vector2 slots[5] = {{-3.0f, 2.5f}, {-11.0f, 0.0f}, {-6.0f, -3.5f}, {-7.0f, 4.0f}, {-17.0f, -6.0f}};
      float zs = sgn(spot.y);  // corner side
      for (size_t k = 0; k < attackers.size(); ++k) {
        Vector2 s = slots[k];
        tgt[attackers[k]] = Vector2{attGoal.x + dirAtt * s.x, zs * s.y};
      }
      // defenders: three on the six-yard line (zonal), the rest mark
      int mk = 0;
      std::vector<int> defenders;
      boxPlayers(def, 7, defenders, false);
      for (size_t k = 0; k < defenders.size(); ++k) {
        int j = defenders[k];
        if (k < 3) {
          tgt[j] = Vector2{attGoal.x - dirAtt * 5.8f, zs * (3.5f - 3.5f * static_cast<float>(k))};
        } else if (mk < static_cast<int>(attackers.size())) {
          Vector2 a = tgt[attackers[mk++]];
          tgt[j] = Vector2{a.x + dirAtt * 0.9f, a.y * 0.92f};
        } else {
          tgt[j] = Vector2{attGoal.x - dirAtt * 15.0f, zs * 2.0f};
        }
      }
      break;
    }
    case RestartKind::FreeKick:
    case RestartKind::IndirectFreeKick: {
      float d = dist(spot, attGoal);
      if (d < 36.0f) {
        // wall: size by distance and angle
        int n = d < 22.0f ? 5 : (d < 28.0f ? 4 : 3);
        if (std::fabs(spot.y) > 18.0f) n = 2;
        Vector2 toGoal = norm(Vector2{attGoal.x - spot.x, attGoal.y - spot.y});
        Vector2 center{spot.x + toGoal.x * kWallDistance, spot.y + toGoal.y * kWallDistance};
        Vector2 side = perp(toGoal);
        // shift the wall to cover the near post side
        float shift = -sgn(spot.y) * 0.35f * static_cast<float>(n) * 0.6f;
        if (std::fabs(spot.y) < 3.0f) shift = 0.0f;
        center = Vector2{center.x + side.x * shift, center.y + side.y * shift};
        auto slot = [&](int k, int count) {
          float off = (static_cast<float>(k) - 0.5f * static_cast<float>(count - 1)) * kWallSpacing;
          return Vector2{center.x + side.x * off, center.y + side.y * off};
        };
        // The wall is chosen once and keeps its members: the players with the
        // shortest walk to it (round the 9.15 m the ball demands), each sent to
        // the place that makes the walks shortest, so nobody has to cross the
        // others to reach his own.
        if (m.restart.wallCount == 0) {
          std::vector<std::pair<float, int>> cand;
          for (int k = 0; k < kPlayersPerTeam; ++k) {
            int j = m.first(def) + k;
            const MatchPlayer& q = m.players[j];
            if (!q.active || q.keeper) continue;
            cand.push_back({walkAround(spot, kWallDistance, q.body.pos, center), j});
          }
          std::sort(cand.begin(), cand.end());
          int count = std::min(n, static_cast<int>(cand.size()));
          std::array<int, 6> order{0, 1, 2, 3, 4, 5};
          std::array<int, 6> best = order;
          float bestCost = 1e30f;
          do {
            float cost = 0.0f;
            for (int k = 0; k < count; ++k) {
              float w = walkAround(spot, kWallDistance, m.players[cand[order[k]].second].body.pos, slot(k, count));
              cost += w * w;
            }
            if (cost < bestCost) {
              bestCost = cost;
              best = order;
            }
          } while (std::next_permutation(order.begin(), order.begin() + count));
          for (int k = 0; k < count; ++k) m.restart.wall[m.restart.wallCount++] = cand[best[k]].second;
        }
        int wn = m.restart.wallCount;
        for (int k = 0; k < wn; ++k) tgt[m.restart.wall[k]] = slot(k, wn);
        m.restart.wallCenter = center;
        // attackers into the box
        std::vector<int> attackers;
        boxPlayers(att, 4, attackers, true);
        for (size_t k = 0; k < attackers.size(); ++k) {
          float z = (static_cast<float>(k) - 1.5f) * 5.0f;
          tgt[attackers[k]] = Vector2{attGoal.x - dirAtt * (12.0f + 2.0f * static_cast<float>(k % 2)), z};
        }
      }
      break;
    }
    case RestartKind::Penalty: {
      // everybody outside the area and behind the ball
      float edgeX = attGoal.x - dirAtt * (kPenaltyAreaDepth + 2.0f);
      int a = 0;
      for (int i = 0; i < 22; ++i) {
        if (!m.players[i].active || i == r.taker || m.players[i].keeper) continue;
        float z = (static_cast<float>(a % 10) - 4.5f) * 3.2f;
        float x = edgeX - dirAtt * static_cast<float>(a / 10) * 2.0f;
        if (std::fabs(z) < 9.0f) x -= dirAtt * 1.5f;  // outside the arc
        tgt[i] = Vector2{x, z};
        a++;
      }
      break;
    }
    case RestartKind::GoalKick: {
      // opponents out of the penalty area
      for (int i = 0; i < 22; ++i) {
        if (!m.players[i].active || m.teamOf(i) != def) continue;
        Vector2 p = tgt[i];
        if (inPenaltyArea(p, -m.attackDir(att))) p.x = -m.attackDir(att) * (kHalfLength - kPenaltyAreaDepth - 1.5f);
        tgt[i] = p;
      }
      break;
    }
    case RestartKind::ThrowIn: {
      // two teammates come short to offer
      std::vector<std::pair<float, int>> near;
      for (int k = 0; k < kPlayersPerTeam; ++k) {
        int j = m.first(att) + k;
        if (j == r.taker || !m.players[j].active || m.players[j].keeper) continue;
        near.push_back({dist(m.players[j].body.pos, spot), j});
      }
      std::sort(near.begin(), near.end());
      for (int k = 0; k < 2 && k < static_cast<int>(near.size()); ++k) {
        int j = near[k].second;
        float ax = spot.x + (k == 0 ? 6.0f : -7.0f) * dirAtt;
        float az = spot.y - sgn(spot.y) * (k == 0 ? 7.0f : 12.0f);
        tgt[j] = Vector2{ax, az};
      }
      break;
    }
    default: break;
  }
  // Kick-off: each team in its own half; opponents out of the circle.
  if (r.kind == RestartKind::Kickoff) {
    for (int i = 0; i < 22; ++i) {
      if (!has[i]) continue;
      int t = m.teamOf(i);
      float dir = static_cast<float>(m.attackDir(t));
      Vector2 p = m.players[i].body.pos;  // positioned at the reset
      if (p.x * dir > -0.3f) p.x = -0.3f * dir;
      if (t != att) p = keepAway(p, Vector2{0, 0}, kCircleRadius + 0.5f);
      tgt[i] = p;
    }
  } else {
    // opponents of the taking team keep the distance (except the wall)
    float minD = r.kind == RestartKind::ThrowIn ? 2.5f : kWallDistance;
    for (int k = 0; k < kPlayersPerTeam; ++k) {
      int j = m.first(def) + k;
      if (!has[j]) continue;
      if (!inWall(m.restart, j) && !m.players[j].keeper) tgt[j] = keepAway(tgt[j], spot, minD);
    }
  }
  // taker: behind the ball (a penalty: at the start of his run-up)
  if (r.taker >= 0) {
    if (r.kind == RestartKind::Penalty) {
      tgt[r.taker] = r.mark;
    } else if (r.kind == RestartKind::ThrowIn) {
      tgt[r.taker] = hold::throwInPlace(spot, hold::bodyScale(m.players[r.taker].body.height));
    } else {
      Vector2 toGoal = norm(Vector2{attGoal.x - spot.x, attGoal.y - spot.y});
      if (r.kind == RestartKind::Corner || r.kind == RestartKind::GoalKick) toGoal = norm(Vector2{-spot.x * 0.2f, -spot.y});
      tgt[r.taker] = Vector2{spot.x - toGoal.x * 0.65f, spot.y - toGoal.y * 0.65f};
    }
  }
}

// Final touch on the targets: each one moves out of its player's restriction
// zone (zones::regionFor) to the nearest legal point, and targets that share
// a spot are pushed apart (corner and free-kick slots, marks on the same man,
// the keeper's place). Players positioned by somebody else (keepers, the
// human, the wall and the taker) are obstacles that do not move.
void organise(const Match& m, std::array<Vector2, 22>& tgt, const std::array<bool, 22>& has, int human) {
  // `human`: the player the human moves himself right now (-1 when the AI places him)
  const RestartState& r = m.restart;
  std::array<zones::Region, 22> zr{};
  std::array<bool, 22> fixed{};
  std::array<bool, 22> live{};
  std::array<Vector2, 22> at{};
  for (int i = 0; i < 22; ++i) {
    const MatchPlayer& p = m.players[i];
    if (!p.active) continue;
    live[i] = true;
    zr[i] = zones::regionFor(m, i);
    bool elsewhere = !has[i] || (p.keeper && i != r.taker) || i == human;
    at[i] = elsewhere ? p.body.pos : tgt[i];
    fixed[i] = elsewhere || i == r.taker || inWall(r, i);
    if (inWall(r, i)) at[i] = zones::legalPoint(zr[i], at[i], 0.05f);
    else if (!fixed[i]) at[i] = zones::legalPoint(zr[i], at[i], kTargetMargin);
  }
  for (int it = 0; it < 6; ++it) {
    bool moved = false;
    for (int i = 0; i < 22; ++i) {
      if (!live[i]) continue;
      for (int j = i + 1; j < 22; ++j) {
        if (!live[j] || (fixed[i] && fixed[j])) continue;
        Vector2 d{at[j].x - at[i].x, at[j].y - at[i].y};
        float l = len(d);
        if (l >= kTargetGap) continue;
        // apart along the line between them (sideways when they coincide)
        Vector2 u = l > 1e-3f ? Vector2{d.x / l, d.y / l} : Vector2{0.0f, 1.0f};
        float push = kTargetGap - l;
        float si = fixed[i] ? 0.0f : (fixed[j] ? 1.0f : 0.5f);
        float sj = fixed[j] ? 0.0f : 1.0f - si;
        at[i] = Vector2{at[i].x - u.x * push * si, at[i].y - u.y * push * si};
        at[j] = Vector2{at[j].x + u.x * push * sj, at[j].y + u.y * push * sj};
        moved = true;
      }
    }
    for (int i = 0; i < 22; ++i)
      if (live[i] && !fixed[i]) at[i] = zones::legalPoint(zr[i], at[i], kTargetMargin);
    if (!moved) break;
  }
  for (int i = 0; i < 22; ++i) {
    if (!has[i] || !live[i]) continue;
    if ((m.players[i].keeper && i != r.taker) || i == human) continue;
    tgt[i] = at[i];
  }
}

}  // namespace

namespace {

// A point on the segment a-b inside the box around the goal at `end` (the
// net from the line to the back of it, with room for the body).
bool throughGoal(Vector2 a, Vector2 b, float end) {
  for (int k = 0; k <= 20; ++k) {
    float t = static_cast<float>(k) / 20.0f;
    Vector2 q{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
    float ax = q.x * end;
    if (ax > kHalfLength - 0.45f && ax < kHalfLength + 2.75f && std::fabs(q.y) < kGoalHalfWidth + 0.75f) return true;
  }
  return false;
}

// Where to head for on the way from `from` to `to` without walking through
// the goal at `end`: straight there, or round the net by its front or back
// corner on the side of the target.
Vector2 roundGoal(Vector2 from, Vector2 to, float end) {
  if (!throughGoal(from, to, end)) return to;
  float side = std::fabs(to.y) > 0.5f ? (to.y > 0.0f ? 1.0f : -1.0f) : (from.y >= 0.0f ? 1.0f : -1.0f);
  Vector2 front{end * (kHalfLength - 1.0f), side * (kGoalHalfWidth + 1.2f)};
  Vector2 back{end * (kHalfLength + 3.2f), side * (kGoalHalfWidth + 1.2f)};
  if (!throughGoal(from, front, end) && !throughGoal(front, to, end)) return front;
  if (!throughGoal(from, back, end) && !throughGoal(back, to, end)) return back;
  return from.x * end < kHalfLength ? front : back;
}

// Where to head for on the way to `stand`, right behind a ball at `spot` that
// will be played towards `d`: round it, not over it, for somebody coming from
// in front of it.
Vector2 roundBall(Vector2 from, Vector2 stand, Vector2 spot, Vector2 d) {
  const Vector2 seg{stand.x - from.x, stand.y - from.y};
  const float sl2 = seg.x * seg.x + seg.y * seg.y;
  const float u = sl2 > 1e-6f ? clampf(((spot.x - from.x) * seg.x + (spot.y - from.y) * seg.y) / sl2, 0.0f, 1.0f) : 0.0f;
  const Vector2 near{from.x + seg.x * u, from.y + seg.y * u};
  if (dist(from, stand) <= 0.25f || dist(near, spot) >= 0.3f) return stand;
  const Vector2 side{-d.y, d.x};
  const float s = (from.x - spot.x) * side.x + (from.y - spot.y) * side.y >= 0.0f ? 1.0f : -1.0f;
  return Vector2{spot.x + side.x * s * 0.8f - d.x * 0.6f, spot.y + side.y * s * 0.8f - d.y * 0.6f};
}

// The last steps up to a ball he is going to pick up: braked evenly, to stop
// at `stand` (instead of going ever slower and never quite getting there).
void stepUp(PlayerCommand& c, const MatchPlayer& p, Vector2 stand) {
  const Vector2 d{stand.x - p.body.pos.x, stand.y - p.body.pos.y};
  const float l = len(d);
  if (l > 1.2f || l < 0.005f) return;
  const float v = p.lastSteps(l) / std::max(1.0f, MatchPlayer::kJog * p.maxSpeed());
  c.sprint = false;
  c.move = Vector2{d.x / l * v, d.y / l * v};
}

// The command scaled down to a walk (`k` of the jog).
void walk(PlayerCommand& c, float k) {
  float l = len(c.move);
  if (l > k) c.move = Vector2{c.move.x * k / l, c.move.y * k / l};
  c.sprint = false;
}

}  // namespace

PlayerCommand restartPrepCommand(const Match& m) {
  const RestartState& r = m.restart;
  PlayerCommand c;
  if (r.taker < 0) return c;
  const MatchPlayer& p = m.players[r.taker];
  const Body& b = p.body;
  float end = r.spot.x > 0.0f ? 1.0f : -1.0f;
  Vector2 bp = m.ballGround();
  Vector2 d = r.kickDir;
  switch (r.stage) {
    case PrepStage::Fetch: {
      if (r.stageTime < 0.6f) {  // the ball goes on: he watches where it goes
        look(c, bp);
        break;
      }
      if (r.kind == RestartKind::FreeKick) {
        // up to the ball from behind it, turned the way it will be kicked
        const float ahead = hold::kPickAhead * hold::bodyScale(b.height);
        Vector2 stand{r.spot.x - d.x * ahead, r.spot.y - d.y * ahead};
        const Vector2 go = roundBall(b.pos, stand, r.spot, d);
        float l = dist(b.pos, go);
        moveTo(c, p, roundGoal(b.pos, go, end), 0.45f, 0.08f);
        walk(c, l > 6.0f ? 1.0f : 0.6f);  // the specialist jogs over from wherever he was
        if (len(Vector2{go.x - stand.x, go.y - stand.y}) < 0.01f) stepUp(c, p, stand);
        if (dist(b.pos, stand) < 1.4f) face(c, Vector2{r.spot.x + d.x * 6.0f, r.spot.y + d.y * 6.0f});
        else look(c, r.spot);
        break;
      }
      // to the ball, stopping with it in front of his feet (a penalty: while
      // the defenders are at the referee about it he waits a couple of metres
      // from it)
      const bool waits = r.kind == RestartKind::Penalty && m.ceremony().kind == CeremonyKind::Protest;
      const float off = waits ? 2.4f : hold::kPickAhead * hold::bodyScale(b.height);
      Vector2 to{r.fetchAt.x - b.pos.x, r.fetchAt.y - b.pos.y};
      float l = len(to);
      Vector2 stand = l > (waits ? off : 0.05f) ? Vector2{r.fetchAt.x - to.x / l * off, r.fetchAt.y - to.y / l * off} : b.pos;
      moveTo(c, p, roundGoal(b.pos, stand, end), 0.45f, 0.1f);
      walk(c, l > 6.0f ? 0.85f : 0.6f);  // a jog, slowing down to the ball
      stepUp(c, p, stand);
      if (l < 2.2f) face(c, r.fetchAt);
      else look(c, r.fetchAt);
      break;
    }
    case PrepStage::Carry: {
      // (turned the way he puts it down: a corner's across the pitch)
      const Vector2 pd = r.placeDir;
      float scale = hold::bodyScale(b.height);
      Vector2 stand{r.spot.x - pd.x * hold::kPlaceAhead * scale, r.spot.y - pd.y * hold::kPlaceAhead * scale};
      moveTo(c, p, roundGoal(b.pos, stand, end), 0.3f, 0.2f);
      walk(c, 0.48f);  // a brisk walk with the ball in his hands
      if (dist(b.pos, stand) < 1.6f) face(c, Vector2{r.spot.x + pd.x * 6.0f, r.spot.y + pd.y * 6.0f});
      else look(c, r.spot);
      break;
    }
    case PrepStage::Place: face(c, Vector2{r.spot.x + r.placeDir.x * 6.0f, r.spot.y + r.placeDir.y * 6.0f}); break;
    case PrepStage::Adjust: {
      // a penalty: up from the ball, a short step back, squared up to the
      // goal, the eyes on the keeper
      float scale = hold::bodyScale(b.height);
      Vector2 over{r.spot.x - d.x * 0.85f * scale, r.spot.y - d.y * 0.85f * scale};
      moveTo(c, p, over, 0.2f, 0.12f);
      walk(c, 0.22f);
      face(c, Vector2{r.spot.x + d.x * 11.0f, r.spot.y + d.y * 11.0f});
      break;
    }
    case PrepStage::Signal: {
      // a corner: at his mark, the arm up, turned to the box
      moveTo(c, p, r.mark, 0.2f, 0.3f);
      walk(c, 0.3f);
      face(c, Vector2{end * (kHalfLength - 11.0f), 0.0f});
      break;
    }
    case PrepStage::StepBack:
      // backwards to the start of the run-up, the eyes on the ball (a
      // corner: a few slow steps, composing himself before the arm goes up)
      moveTo(c, p, r.mark, 0.2f, 0.15f);
      walk(c, r.kind == RestartKind::Corner ? 0.22f : 0.3f);
      look(c, bp);
      break;
    case PrepStage::Set:
      moveTo(c, p, r.mark, 0.2f, 0.3f);
      walk(c, 0.3f);
      face(c, bp);
      break;
    case PrepStage::RunUp: {
      // an even pace to just behind the ball along the kick, then on through
      // it (no slowing down on the way: the plant and the swing slow him at
      // the ball); the kick is ordered a stride away and struck in his stride
      Vector2 contact{bp.x - d.x * 0.45f, bp.y - d.y * 0.45f};
      Vector2 aim = dist(b.pos, contact) < 1.2f ? Vector2{bp.x + d.x, bp.y + d.y} : contact;
      Vector2 dir = norm(Vector2{aim.x - b.pos.x, aim.y - b.pos.y});
      float pace = 0.72f;
      bool canKick = true;
      if (r.kind == RestartKind::Penalty) {
        // the pace of his style (a brisk short run, a long fast one, a jog of
        // short steps), and its check before the ball: the stutter, where he
        // all but stops a stride and a half out, eyes on the keeper, or the
        // pause, the last stride held for an instant; then on to the ball
        const PenaltyRun& run = penaltyRun(r.runOrder.penStyle);
        pace = run.pace;
        if (run.holdTo > 0.0f) {
          if (r.stutter >= 0.0f && r.stutter < run.holdTime) pace = run.holdPace;
          else if (r.stutter >= run.holdTime) pace = run.afterPace;
          canKick = r.stutter >= run.holdTime;
        }
      }
      c.move = Vector2{dir.x * pace, dir.y * pace};
      c.sprint = false;
      face(c, bp);
      if (canKick && dist(b.pos, bp) < 1.3f && !p.kickPending) {
        c.kick = true;
        c.order = r.runOrder;
      }
      break;
    }
    case PrepStage::None: break;
  }
  return c;
}

void setPieceTargets(Match& m, std::array<Vector2, 22>& tgt, std::array<bool, 22>& has) {
  tgt.fill(Vector2{0.0f, 0.0f});
  has.fill(false);
  positions(m, tgt, has);
  organise(m, tgt, has, -1);
}

void setPieceCommands(Match& m) {
  const RestartState& r = m.restart;
  std::array<Vector2, 22> tgt{};
  std::array<bool, 22> has{};
  positions(m, tgt, has);
  Vector2 bp = m.phase() == Phase::Restart ? r.spot : Vector2{0, 0};
  int human = m.config().humanTeam >= 0 ? m.controlled() : -1;
  // The human moves his player himself during a restart (Match::step), except
  // the taker walking up to the ball, a wall member, the kick-off and
  // penalties: then the AI places him like the others.
  int humanFree = -1;
  if (human >= 0 && human != r.taker && !inWall(r, human) && m.phase() == Phase::Restart &&
      r.kind != RestartKind::Penalty)
    humanFree = human;
  organise(m, tgt, has, humanFree);
  for (int i = 0; i < 22; ++i) {
    if (!has[i]) continue;
    MatchPlayer& p = m.players[i];
    if (p.keeper && i != r.taker) continue;  // keepers position themselves
    if (i == humanFree) continue;
    PlayerCommand& c = m.commands[i];
    c = PlayerCommand{};
    float urg = dist(p.body.pos, tgt[i]) > 10.0f ? 0.75f : 0.45f;
    if (i == r.taker) urg = 0.7f;
    if (i == r.taker && r.kind == RestartKind::ThrowIn) {
      // off the pitch, round the ball, the last metre turned to the pitch
      // already: he picks the ball up from the line and throws from there
      const Vector2 in{0.0f, -sgn(r.spot.y)};
      moveTo(c, p, roundBall(p.body.pos, tgt[i], r.spot, in), urg, 0.1f);
      if (dist(p.body.pos, tgt[i]) < 1.1f) face(c, Vector2{p.body.pos.x, p.body.pos.y + in.y * 6.0f});
      else look(c, bp);
      continue;
    }
    // the taker and the wall stand exactly on their marks
    moveTo(c, p, tgt[i], urg, i == r.taker || inWall(r, i) ? 0.15f : 0.5f);
    look(c, bp);
  }
  // The CPU taker plays once everything is ready and the players involved
  // (the wall, those placed near the ball and, for a ball into the box, those
  // placed in it) have taken their places; somebody who does not get there in
  // a few seconds does not hold the game up.
  if (r.taker >= 0 && r.ready && r.taker != human) {
    bool intoBox = r.kind == RestartKind::FreeKick || r.kind == RestartKind::IndirectFreeKick || r.kind == RestartKind::Corner;
    bool organised = true;
    for (int i = 0; i < 22 && organised; ++i) {
      const MatchPlayer& q = m.players[i];
      if (!has[i] || !q.active || i == r.taker || (q.keeper && i != r.taker) || i == humanFree) continue;
      bool wall = inWall(r, i);
      bool involved = wall || dist(tgt[i], r.spot) < 18.0f || (intoBox && inPenaltyArea(tgt[i], m.attackDir(r.team)));
      if (!involved) continue;
      if (dist(q.body.pos, tgt[i]) > (wall ? 0.7f : 2.0f)) organised = false;
    }
    float waited = r.timer - r.readyTime;
    if (waited >= r.cpuDelay && (organised || waited > r.cpuDelay + 4.0f)) cpuTake(m);
  }
}

}  // namespace rsf::match
