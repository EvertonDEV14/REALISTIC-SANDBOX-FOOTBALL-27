#include "match/Traffic.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include "match/Match.hpp"

namespace rsf::match::traffic {

namespace {

constexpr float kReach = 9.0f;      // m: whoever is further is no concern yet
constexpr float kTooSlow = 0.7f;    // m/s: arriving, a step or two: nobody goes round anybody
constexpr int kSides = 6;           // ways he may go on each side of straight on
constexpr float kScene = 4.2f;      // m: the room left to a confrontation (match/Clash.hpp)
constexpr float kEase = 3.5f;       // rad/s: how fast he changes his way
// A duel for the ball: those this near to it, or to where it is about to
// come down within their reach.
constexpr float kDuel = 3.5f;
constexpr float kBallReach = 2.4f;  // m up
constexpr int kBallSteps = 12;      // of the predicted path (Match::ballPath)

Vector2 turned(Vector2 v, float a) {
  const float c = std::cos(a), s = std::sin(a);
  return Vector2{v.x * c - v.y * s, v.x * s + v.y * c};
}

// What going at `v` would cost: how close he would come to each of them
// and how soon.
float trouble(Vector2 pos, Vector2 v, std::span<const Walker> others) {
  float sum = 0.0f;
  for (const Walker& o : others) {
    const Vector2 d{o.pos.x - pos.x, o.pos.y - pos.y};
    const Vector2 rv{v.x - o.vel.x, v.y - o.vel.y};
    const float rr = dot(rv, rv);
    const float t = rr > 1e-4f ? clampf(dot(d, rv) / rr, 0.0f, kAhead) : 0.0f;
    const float gap = std::hypot(d.x - rv.x * t, d.y - rv.y * t);
    if (gap < kRoom) sum += (1.0f - gap / kRoom) * (1.0f - 0.5f * t / kAhead);
  }
  return sum;
}

}  // namespace

float bend(Vector2 pos, Vector2 want, std::span<const Walker> others, float now) {
  if (len(want) < kTooSlow || others.empty()) return 0.0f;
  // (the way clear again: straight on)
  const float straight = trouble(pos, want, others);
  if (straight <= 0.0f) return 0.0f;
  float best = 0.0f, least = 1e9f;
  for (int k = -kSides; k <= kSides; ++k) {
    const float a = kBend * static_cast<float>(k) / kSides;
    // (a little cheaper to his right, and to stay on the side he is going)
    const float u = a / kBend;
    const float cost = 1.6f * (k == 0 ? straight : trouble(pos, turned(want, a), others)) + 0.3f * u * u +
                       0.08f * std::fabs(a - now) / kBend + (k < 0 ? 0.03f : 0.0f);
    if (cost < least) {
      least = cost;
      best = a;
    }
  }
  return best;
}

float ease(float now, float target, float dt) { return now + clampf(target - now, -kEase * dt, kEase * dt); }

Vector2 round(const Match& m, int self, Vector2 pos, Vector2 want, float& now, int to, float dt) {
  std::array<Walker, 32> others;
  size_t n = 0;
  for (int j = 0; j < static_cast<int>(m.players.size()) && n < others.size(); ++j) {
    const MatchPlayer& p = m.players[static_cast<size_t>(j)];
    if ((p.active || p.leaving) && j != self && j != to) others[n++] = Walker{p.body.pos, p.body.vel};
  }
  if (self >= 0 && n < others.size()) others[n++] = Walker{m.officials[0].body.pos, m.officials[0].body.vel};
  now = ease(now, bend(pos, want, std::span<const Walker>(others.data(), n), now), dt);
  return turned(want, now);
}

Vector2 past(Vector2 p, Vector2 at, Vector2 c, float room) {
  const Vector2 toC{c.x - p.x, c.y - p.y}, toAt{at.x - p.x, at.y - p.y};
  const float D = len(toC);
  room = std::min(room, dist(at, c));
  if (D < 0.2f || dot(toC, toAt) <= 0.0f || segmentDistance(c, p, at) >= room) return at;
  const float a = angleOf(toC) + (cross(toC, toAt) < 0.0f ? -1.0f : 1.0f) * (D > room ? std::asin(room / D) : 0.55f * PI);
  const float far = std::max(0.8f, std::sqrt(std::max(0.0f, D * D - room * room)));
  return Vector2{p.x + std::cos(a) * far, p.y + std::sin(a) * far};
}

void steer(Match& m) {
  const int n = static_cast<int>(m.players.size());
  // (two of them at each other, their teammates round them: nobody runs
  // through that on his way back to his place)
  const bool clash = m.clashOn();
  const Vector2 there = m.clashSpot();
  // where the ball is being fought for
  std::array<Vector2, kBallSteps + 1> hot;
  size_t hots = 0;
  if (m.phase() == Phase::Play)
    for (int k = 0; k <= kBallSteps; ++k) {
      const Vector3 p = m.ballPath[static_cast<size_t>(k)];
      if (p.y < kBallReach) hot[hots++] = Vector2{p.x, p.z};
    }
  auto duelling = [&](int i) {
    for (size_t k = 0; k < hots; ++k)
      if (dist(m.players[static_cast<size_t>(i)].body.pos, hot[k]) < kDuel) return true;
    return false;
  };
  auto inWall = [&](int i) {
    for (int w = 0; w < m.restart.wallCount; ++w)
      if (m.restart.wall[w] == i) return true;
    return false;
  };
  const bool wall = m.phase() == Phase::Restart && m.restart.wallCount > 0;
  std::array<Walker, 32> others;
  for (int i = 0; i < n; ++i) {
    MatchPlayer& p = m.players[static_cast<size_t>(i)];
    if (p.leaving || m.clashing(i)) continue;  // (moved elsewhere, round the others too: updateLeaving, clashCommands)
    PlayerCommand& c = m.commands[static_cast<size_t>(i)];
    // (the man on the ball, a keeper and the taker of a restart go where
    // they have to; the others make room)
    const bool free = p.active && !p.keeper && i != m.owner && !c.tackle && !c.slide &&
                      !(m.phase() != Phase::Play && i == m.restart.taker);
    const float pace = len(c.move);
    if (!free || pace < 1e-3f) {
      p.bend = ease(p.bend, 0.0f, kDt);
      continue;
    }
    const float cap = (c.sprint ? 1.0f : MatchPlayer::kJog) * p.maxSpeed() / std::max(1.0f, pace);
    if (clash) {
      const Vector2 at{p.body.pos.x + c.move.x * 9.0f / pace, p.body.pos.y + c.move.y * 9.0f / pace};
      const Vector2 by = past(p.body.pos, at, there, kScene);
      if (by.x != at.x || by.y != at.y) {
        const Vector2 u = norm(Vector2{by.x - p.body.pos.x, by.y - p.body.pos.y});
        c.move = Vector2{u.x * pace, u.y * pace};
      }
    }
    const Vector2 want{c.move.x * cap, c.move.y * cap};
    const bool hotHere = duelling(i), wallHere = wall && inWall(i);
    size_t count = 0;
    for (int j = 0; j < n && count < others.size(); ++j) {
      const MatchPlayer& o = m.players[static_cast<size_t>(j)];
      if (j == i || (!o.active && !o.leaving) || dist(o.body.pos, p.body.pos) > kReach) continue;
      if (o.team != p.team && (j == m.owner || (hotHere && duelling(j)))) continue;  // what he runs at
      if (wallHere && inWall(j)) continue;                                           // shoulder to shoulder there
      others[count++] = Walker{o.body.pos, o.body.vel};
    }
    const Body& ref = m.officials[0].body;
    if (count < others.size() && dist(ref.pos, p.body.pos) < kReach) others[count++] = Walker{ref.pos, ref.vel};
    p.bend = ease(p.bend, bend(p.body.pos, want, std::span<const Walker>(others.data(), count), p.bend), kDt);
    if (std::fabs(p.bend) > 1e-3f) c.move = turned(c.move, p.bend);
  }
}

}  // namespace rsf::match::traffic
