// Invisible restriction zones for restarts and for a goalkeeper holding the
// ball: regions by restart kind, distances, legal points and the steering of
// the commands.
#include "match/RestartZones.hpp"

#include <algorithm>
#include <cmath>

#include "match/Match.hpp"

namespace rsf::match::zones {

void Region::disc(Vector2 c, float r) {
  if (n >= static_cast<int>(s.size())) return;
  Shape& sh = s[n++];
  sh = Shape{};
  sh.kind = Shape::Disc;
  sh.c = c;
  sh.r = r;
}

void Region::box(float x0, float x1, float y0, float y1) {
  if (n >= static_cast<int>(s.size())) return;
  Shape& sh = s[n++];
  sh = Shape{};
  sh.kind = Shape::Box;
  sh.x0 = x0;
  sh.x1 = x1;
  sh.y0 = y0;
  sh.y1 = y1;
}

namespace {

constexpr float kFar = 1000.0f;   // bound of a half-plane
constexpr float kBrake = 4.0f;    // m/s^2: inward speed allowed so a player can stop before the edge
constexpr float kEdge = 0.05f;    // where that speed reaches zero
constexpr float kSlip = 0.10f;    // m: carried in no further than this he is held at the edge
constexpr float kRunsIn = 1.0f;   // m/s: faster than this it is no slip
constexpr float kEaseOut = 1.0f;  // m/s: a slip put right
constexpr float kHold = 12.0f;    // m/s^2: ... and what still takes him in taken away

float shapeDist(const Shape& s, Vector2 p, Vector2* out) {
  if (s.kind == Shape::Disc) {
    Vector2 d{p.x - s.c.x, p.y - s.c.y};
    float l = len(d);
    if (out) *out = l > 1e-4f ? Vector2{d.x / l, d.y / l} : Vector2{1.0f, 0.0f};
    return l - s.r;
  }
  float dx = std::max(s.x0 - p.x, p.x - s.x1);  // > 0: outside along x
  float dy = std::max(s.y0 - p.y, p.y - s.y1);
  if (dx > 0.0f || dy > 0.0f) {
    float ox = std::max(dx, 0.0f), oy = std::max(dy, 0.0f);
    float l = std::sqrt(ox * ox + oy * oy);
    if (out) {
      Vector2 nrm{p.x > s.x1 ? ox : -ox, p.y > s.y1 ? oy : -oy};
      *out = Vector2{nrm.x / l, nrm.y / l};
    }
    return l;
  }
  // inside: the nearest side
  if (dx > dy) {
    if (out) *out = Vector2{p.x - s.x1 > s.x0 - p.x ? 1.0f : -1.0f, 0.0f};
    return dx;
  }
  if (out) *out = Vector2{0.0f, p.y - s.y1 > s.y0 - p.y ? 1.0f : -1.0f};
  return dy;
}

bool onPitch(Vector2 p) {
  return std::fabs(p.x) <= kHalfLength - kPitchMargin + 1e-4f && std::fabs(p.y) <= kHalfWidth - kPitchMargin + 1e-4f;
}

Vector2 clampPitch(Vector2 p) { return clampToRect(p, kHalfLength - kPitchMargin, kHalfWidth - kPitchMargin); }

// The penalty area at the end `end` (+1: x = +kHalfLength), carried on behind
// the goal line so that nobody is ever sent out through the goal.
void penaltyArea(Region& r, int end) {
  float inner = kHalfLength - kPenaltyAreaDepth;
  if (end > 0) r.box(inner, kFar, -kPenaltyAreaHalfWidth, kPenaltyAreaHalfWidth);
  else r.box(-kFar, -inner, -kPenaltyAreaHalfWidth, kPenaltyAreaHalfWidth);
}

// The half of the pitch beyond x = at, towards `side` (+1: larger x).
void halfPlane(Region& r, float at, int side) {
  if (side > 0) r.box(at, kFar, -kFar, kFar);
  else r.box(-kFar, at, -kFar, kFar);
}

struct Candidates {
  std::array<Vector2, 640> v{};
  int n = 0;
  void add(Vector2 p) {
    if (n < static_cast<int>(v.size())) v[n++] = p;
  }
};

// Ways out of one shape from p, `margin` beyond its edge.
void exits(const Shape& s, Vector2 p, float margin, Candidates& c) {
  if (s.kind == Shape::Disc) {
    float R = s.r + margin;
    Vector2 d{p.x - s.c.x, p.y - s.c.y};
    float l = len(d);
    if (l > 1e-4f) {
      c.add(Vector2{s.c.x + d.x / l * R, s.c.y + d.y / l * R});
    } else {
      c.add(Vector2{s.c.x + R, s.c.y});
      c.add(Vector2{s.c.x - R, s.c.y});
      c.add(Vector2{s.c.x, s.c.y + R});
      c.add(Vector2{s.c.x, s.c.y - R});
    }
    return;
  }
  c.add(Vector2{s.x0 - margin, p.y});
  c.add(Vector2{s.x1 + margin, p.y});
  c.add(Vector2{p.x, s.y0 - margin});
  c.add(Vector2{p.x, s.y1 + margin});
}

}  // namespace

Region regionFor(const Match& m, int i) {
  Region r;
  if (i < 0 || i >= static_cast<int>(m.players.size())) return r;
  const MatchPlayer& p = m.players[i];
  if (!p.active) return r;
  int team = m.teamOf(i);
  Phase ph = m.phase();
  if (ph == Phase::Play) {
    // a goalkeeper with the ball in his hands may not be challenged
    if (m.owner >= 0 && m.teamOf(m.owner) != team) {
      const MatchPlayer& k = m.players[m.owner];
      if (k.keeper && k.body.holdingBall) {
        r.disc(k.body.pos, kKeeperHoldRoom);
        r.vel = k.body.vel;
      }
    }
    return r;
  }
  if (ph != Phase::Restart && ph != Phase::Kickoff) return r;
  const RestartState& rs = m.restart;
  if (i == rs.taker || rs.team < 0) return r;
  // being booked (and the teammate who stepped in): he stays where the
  // referee shows him the card; once it is over he goes out of the zone
  // like everybody (the restart waits for the ceremony in any case)
  const Ceremony& c = m.ceremony();
  if (c.kind == CeremonyKind::Card && (i == c.actor || i == c.other || m.clashing(i) || m.watchesClash(i))) return r;
  // a penalty contested: nobody is held to the distances until it is over
  // (the group round the referee in the area; the kick waits for it anyway)
  if (c.kind == CeremonyKind::Protest) return r;
  bool opponent = team != rs.team;
  int dir = m.attackDir(rs.team);  // the taking team attacks towards +dir
  Vector2 spot = rs.spot;
  switch (rs.kind) {
    case RestartKind::Kickoff:
      // own half; the opponents also out of the centre circle
      halfPlane(r, 0.0f, m.attackDir(team));
      r.disc(spot, opponent ? kCircleRadius : kTeammateRoom);
      break;
    case RestartKind::ThrowIn:
      r.disc(spot, opponent ? kThrowInDistance : kTeammateRoom);
      break;
    case RestartKind::Corner:
      r.disc(spot, opponent ? kWallDistance : kTeammateRoom);
      break;
    case RestartKind::GoalKick:
      if (opponent) penaltyArea(r, -dir);
      else r.disc(spot, kTeammateRoom);
      break;
    case RestartKind::FreeKick:
    case RestartKind::IndirectFreeKick:
      if (opponent) {
        r.disc(spot, kWallDistance);
        // a free kick inside the taker's own penalty area: opponents out of it
        if (inPenaltyArea(spot, -dir)) penaltyArea(r, -dir);
      } else {
        r.disc(spot, kTeammateRoom);
      }
      break;
    case RestartKind::Penalty:
      if (opponent && p.keeper) return r;  // on his goal line (keeper AI, checked before the kick)
      penaltyArea(r, dir);
      r.disc(spot, kWallDistance);
      halfPlane(r, static_cast<float>(dir) * (kHalfLength - kPenaltySpot), dir);  // behind the penalty mark
      break;
    case RestartKind::DropBall:
      r.disc(spot, kDropBallDistance);
      break;
    default:
      break;
  }
  return r;
}

float clearance(const Region& r, Vector2 p, Vector2* outward) {
  float best = 1e9f;
  Vector2 bestOut{1.0f, 0.0f};
  for (int k = 0; k < r.n; ++k) {
    Vector2 o;
    float d = shapeDist(r.s[k], p, &o);
    if (d < best) {
      best = d;
      bestOut = o;
    }
  }
  if (outward) *outward = bestOut;
  return best;
}

Vector2 legalPoint(const Region& r, Vector2 p, float margin) {
  if (r.empty() || clearance(r, p) >= margin - 1e-4f) return p;
  auto legal = [&](Vector2 q) { return onPitch(q) && clearance(r, q) >= margin - 1e-3f; };
  Candidates c;
  // straight out of each shape, then out of whatever shape that lands in
  for (int k = 0; k < r.n; ++k) exits(r.s[k], p, margin, c);
  int first = c.n;
  for (int a = 0; a < first; ++a) {
    Vector2 q = c.v[a];
    for (int k = 0; k < r.n; ++k)
      if (shapeDist(r.s[k], q, nullptr) < margin - 1e-3f) exits(r.s[k], q, margin, c);
  }
  // corners of the region: where its edges (and the pitch lines) cross
  std::array<float, 12> vx{}, hy{};
  int nvx = 0, nhy = 0;
  auto addX = [&](float x) {
    if (std::fabs(x) <= kHalfLength && nvx < static_cast<int>(vx.size())) vx[nvx++] = x;
  };
  auto addY = [&](float y) {
    if (std::fabs(y) <= kHalfWidth && nhy < static_cast<int>(hy.size())) hy[nhy++] = y;
  };
  for (int k = 0; k < r.n; ++k) {
    const Shape& s = r.s[k];
    if (s.kind != Shape::Box) continue;
    addX(s.x0 - margin);
    addX(s.x1 + margin);
    addY(s.y0 - margin);
    addY(s.y1 + margin);
  }
  addX(kHalfLength - kPitchMargin);
  addX(-(kHalfLength - kPitchMargin));
  addY(kHalfWidth - kPitchMargin);
  addY(-(kHalfWidth - kPitchMargin));
  for (int k = 0; k < r.n; ++k) {
    const Shape& s = r.s[k];
    if (s.kind != Shape::Disc) continue;
    float R = s.r + margin;
    for (int a = 0; a < nvx; ++a) {
      float dx = vx[a] - s.c.x;
      if (std::fabs(dx) > R) continue;
      float dy = std::sqrt(R * R - dx * dx);
      c.add(Vector2{vx[a], s.c.y + dy});
      c.add(Vector2{vx[a], s.c.y - dy});
    }
    for (int a = 0; a < nhy; ++a) {
      float dy = hy[a] - s.c.y;
      if (std::fabs(dy) > R) continue;
      float dx = std::sqrt(R * R - dy * dy);
      c.add(Vector2{s.c.x + dx, hy[a]});
      c.add(Vector2{s.c.x - dx, hy[a]});
    }
  }
  for (int a = 0; a < nvx; ++a)
    for (int b = 0; b < nhy; ++b) c.add(Vector2{vx[a], hy[b]});

  Vector2 best = p;
  float bestD = 1e9f;
  for (int k = 0; k < c.n; ++k) {
    Vector2 q = clampPitch(c.v[k]);
    if (!legal(q)) continue;
    float d = dist2(q, p);
    if (d < bestD) {
      bestD = d;
      best = q;
    }
  }
  if (bestD < 1e8f) return best;
  // fallback (not expected): march out along a fan of directions
  for (int k = 0; k < 48; ++k) {
    Vector2 u = fromAngle(static_cast<float>(k) * 2.0f * PI / 48.0f);
    for (float t = 0.25f; t < 90.0f; t += 0.25f) {
      Vector2 q{p.x + u.x * t, p.y + u.y * t};
      if (!onPitch(q)) break;
      if (clearance(r, q) >= margin) {
        if (t * t < bestD) {
          bestD = t * t;
          best = q;
        }
        break;
      }
    }
  }
  return bestD < 1e8f ? best : clampPitch(p);
}

bool inside(const Match& m, int i, float tolerance) {
  Region r = regionFor(m, i);
  return !r.empty() && clearance(r, m.players[i].body.pos) < -tolerance;
}

bool allClear(const Match& m, float tolerance) {
  for (int i = 0; i < static_cast<int>(m.players.size()); ++i)
    if (inside(m, i, tolerance)) return false;
  return true;
}

void steer(Match& m) {
  int me = m.config().humanTeam >= 0 ? m.controlled() : -1;
  const std::array<bool, 22> wasClear = m.zoneClear;
  bool restart = m.phase() == Phase::Restart || m.phase() == Phase::Kickoff;
  m.zoneRestart = restart;
  Vector2 look = restart ? m.restart.spot : m.ballGround();
  for (int i = 0; i < static_cast<int>(m.players.size()); ++i) {
    Region r = regionFor(m, i);
    m.zoneRegion[i] = r;
    m.zoneClear[i] = true;
    if (r.empty()) continue;
    MatchPlayer& p = m.players[i];
    PlayerCommand& c = m.commands[i];
    Vector2 out;
    float sd = clearance(r, p.body.pos, &out);
    // the zone of a keeper holding the ball moves with him: players keep a
    // little room instead of waiting for him to walk into them
    float room = restart ? 0.0f : 0.3f;
    // (a slip over the edge, by a shoulder or a step too long: he is held
    // there, see settle)
    if (sd < room && !(restart && wasClear[i] && sd > -kSlip)) {
      // inside (he was when the ball went dead, or his run took him in): out
      // by the nearest exit from where he can stop, so that a runner goes on
      // through or turns back, whichever is shorter (a CPU player already
      // heading out keeps his own line), at a jog, sprinting when it is far
      m.zoneClear[i] = sd >= 0.0f;
      const float v = len(p.body.vel), stop = restart && v > 1.0f ? p.stopDistance(v) / v : 0.0f;
      Vector2 exit = legalPoint(r, Vector2{p.body.pos.x + p.body.vel.x * stop, p.body.pos.y + p.body.vel.y * stop}, room + 0.5f);
      Vector2 d{exit.x - p.body.pos.x, exit.y - p.body.pos.y};
      float l = len(d);
      Vector2 dir = l > 1e-3f ? Vector2{d.x / l, d.y / l} : out;
      float cl = len(c.move);
      if (i != me && cl > 0.2f) {
        Vector2 cd{c.move.x / cl, c.move.y / cl};
        if (dot(cd, dir) > 0.3f) dir = norm(Vector2{cd.x + dir.x, cd.y + dir.y});
      }
      c.move = dir;
      c.sprint = l > 3.0f;
      c.jockey = c.shield = false;
      c.tackle = c.slide = false;
      if (!c.hasFace) {
        c.hasFace = true;
        c.lookOnly = true;
        c.face = look;
      }
      continue;
    }
    // outside: he may not step in. The speed at which he closes on the zone
    // (which moves with a keeper walking with the ball) is limited so that he
    // can stop at its edge; what is left of his movement slides along it.
    float cap = (c.sprint ? 1.0f : MatchPlayer::kJog) * p.maxSpeed();
    Vector2 mv = c.move;
    float ml = len(mv);
    if (ml > 1.0f) mv = Vector2{mv.x / ml, mv.y / ml};
    Vector2 want{mv.x * cap, mv.y * cap};
    float vin = -dot(Vector2{want.x - r.vel.x, want.y - r.vel.y}, out);
    float allow = std::sqrt(2.0f * kBrake * std::max(0.0f, sd - kEdge));
    if (vin <= allow) continue;
    Vector2 w{want.x + out.x * (vin - allow), want.y + out.y * (vin - allow)};
    float wantL = len(want);
    if (i != me && len(w) < 0.5f * wantL) {
      // a CPU player blocked head-on goes round the zone instead of waiting at its edge
      Vector2 t = perp(out);
      if (dot(t, want) < 0.0f) t = Vector2{-t.x, -t.y};
      w = Vector2{t.x * 0.8f * wantL, t.y * 0.8f * wantL};
    }
    float wl = len(w);
    if (wl > cap) {  // backing off from a keeper who walks at him: as fast as he can
      w = Vector2{w.x / wl * cap, w.y / wl * cap};
      c.sprint = c.sprint || wl > MatchPlayer::kJog * p.maxSpeed();
    }
    c.move = Vector2{w.x / cap, w.y / cap};
  }
}

bool wouldEnter(const Match& m, int i, Vector2 p) {
  if (!m.zoneRestart || i < 0 || i >= static_cast<int>(m.players.size())) return false;
  const Region& r = m.zoneRegion[i];
  return m.zoneClear[i] && !r.empty() && clearance(r, p) < 0.0f;
}

void settle(Match& m) {
  if (!m.zoneRestart || (m.phase() != Phase::Restart && m.phase() != Phase::Kickoff)) return;
  for (int i = 0; i < static_cast<int>(m.players.size()); ++i) {
    const Region& r = m.zoneRegion[i];
    if (!m.zoneClear[i] || r.empty() || !m.players[i].active) continue;
    Body& b = m.players[i].body;
    Vector2 out;
    if (clearance(r, b.pos, &out) >= 0.0f) continue;
    // eased back to the edge, never put there; what still takes him in is
    // held as legs hold it (one who runs in, or is further in than a slip,
    // brakes and walks out: steer)
    const Vector2 q = legalPoint(r, b.pos, 0.0f);
    const float l = dist(q, b.pos);
    if (l > kSlip + 0.05f || dot(b.vel, out) < -kRunsIn) continue;
    const float back = l > 1e-5f ? std::min(1.0f, kEaseOut * kDt / l) : 1.0f;
    b.pos = Vector2{b.pos.x + (q.x - b.pos.x) * back, b.pos.y + (q.y - b.pos.y) * back};
    const float vn = std::max(dot(b.vel, out), -kHold * kDt);
    if (vn < 0.0f) b.vel = Vector2{b.vel.x - out.x * vn, b.vel.y - out.y * vn};
  }
}

}  // namespace rsf::match::zones
