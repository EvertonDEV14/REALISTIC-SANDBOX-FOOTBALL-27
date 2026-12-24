#include "matchday/Huddle.hpp"

#include <algorithm>
#include <cmath>

#include "match/Hug.hpp"
#include "match/MatchTypes.hpp"
#include "raymath.h"

namespace rsf::matchday::huddle {

namespace {

using match::angleOf;
using match::fromAngle;
using match::wrapAngle;

constexpr float kBeside = 2.0f;              // the pairs beside the first one, from the middle (m)
constexpr float kSoon = 17.0f;               // from farther they get there too late to be a pair (m)
constexpr float kRound = 2.85f, kBehind = 3.1f;  // the others: about as far, nobody's place behind another's
constexpr float kOpen = 1.15f;               // nobody this near the side of the lens (rad)
constexpr float kPairRoom = 0.30f, kRoom = 0.16f;  // half of what they take of the circle (rad)
constexpr float kClear = 0.85f;              // from somebody of the other side who stands there (m)

float nearest(Vector2 p, const std::vector<Vector2>& people) {
  float d = 1e9f;
  for (const Vector2& q : people) d = std::min(d, Vector2Distance(p, q));
  return d;
}

// (where the lens can go round them)
Vector2 onPitch(Vector2 p) { return {std::clamp(p.x, -44.0f, 44.0f), std::clamp(p.y, -24.0f, 26.0f)}; }

float angleFrom(Vector2 centre, Vector2 p) { return angleOf(Vector2Subtract(p, centre)); }

// The middle of the shorter way round from one to the other.
float between(float a, float b) { return wrapAngle(a + 0.5f * wrapAngle(b - a)); }

}  // namespace

Pairs pairUp(const std::vector<Runner>& runners, const std::vector<Vector2>& there) {
  Pairs out;
  const int n = static_cast<int>(runners.size());
  out.partner.assign(runners.size(), -1);
  auto at = [&](int i) { return runners[static_cast<size_t>(i)].body->pos; };
  auto hugs = [&](int i) { return runners[static_cast<size_t>(i)].hugs && out.partner[static_cast<size_t>(i)] < 0; };
  auto join = [&](int p, int q) { out.partner[static_cast<size_t>(p)] = q, out.partner[static_cast<size_t>(q)] = p; };
  int of = 0;
  for (int i = 0; i < n; ++i)
    if (hugs(i)) out.centre = Vector2Add(out.centre, at(i)), ++of;
  out.centre = onPitch(Vector2Scale(out.centre, 1.0f / static_cast<float>(std::max(1, of))));
  // the first two: the soonest in each other's arms, near the middle of the
  // team and clear of whoever stands there
  const Vector2 middle = out.centre;
  float best = 1e9f;
  for (int p = 0; p < n; ++p)
    for (int q = p + 1; q < n; ++q) {
      if (!hugs(p) || !hugs(q)) continue;
      // (halfway; or a step or two to one side, clear of who is there)
      const Vector2 half = Vector2Scale(Vector2Add(at(p), at(q)), 0.5f), way = Vector2Normalize(Vector2Subtract(at(q), at(p)));
      for (const float aside : {0.0f, 1.0f, -1.0f, 2.0f, -2.0f}) {
        const Vector2 meet = onPitch(Vector2Add(half, Vector2Scale({-way.y, way.x}, aside)));
        const float cost = std::max(Vector2Distance(at(p), meet), Vector2Distance(at(q), meet)) + 0.35f * Vector2Distance(meet, middle) +
                           2.5f * std::max(0.0f, 1.6f - nearest(meet, there)) + 0.2f * std::fabs(aside);
        if (cost < best) best = cost, out.first = p, out.second = q, out.centre = meet;
      }
    }
  if (out.first < 0) return out;
  join(out.first, out.second);
  // two more pairs: about as far, coming from either side of where they meet
  float taken = 0.0f;
  for (int pair = 0; pair < 2; ++pair) {
    int a = -1, b = -1;
    float side = 0.0f;
    best = 1e9f;
    for (int p = 0; p < n; ++p)
      for (int q = p + 1; q < n; ++q) {
        if (!hugs(p) || !hugs(q)) continue;
        const float from = angleFrom(out.centre, at(p)), to = angleFrom(out.centre, at(q)), way = between(from, to);
        if (pair > 0 && std::fabs(wrapAngle(way - taken)) < 2.0f * kPairRoom) continue;
        const Vector2 meet = Vector2Add(out.centre, Vector2Scale(fromAngle(way), kBeside));
        const float dp = Vector2Distance(at(p), meet), dq = Vector2Distance(at(q), meet);
        if (std::max(dp, dq) > kSoon) continue;
        const float cost = 1.2f * std::fabs(std::fabs(wrapAngle(to - from)) - 1.7f) + 0.25f * std::fabs(dp - dq) + 0.12f * (dp + dq);
        if (cost < best) best = cost, a = p, b = q, side = way;
      }
    if (a < 0) break;
    join(a, b);
    taken = side;
  }
  return out;
}

std::vector<Place> places(const Pairs& pairs, const std::vector<Runner>& runners, const std::vector<Vector2>& there, float lens) {
  std::vector<Place> out(runners.size());
  auto body = [&](int i) -> const match::Body& { return *runners[static_cast<size_t>(i)].body; };
  // two in each other's arms, each on the side he comes from
  auto stand = [&](int p, int q, Vector2 where) {
    match::Body a = body(p), b = body(q);
    const Vector2 d = Vector2Subtract(b.pos, a.pos);
    const Vector2 half = Vector2Scale(Vector2Length(d) > 0.1f ? Vector2Normalize(d) : Vector2{1.0f, 0.0f}, 0.5f * match::hug::gap(a, b));
    a.pos = Vector2Subtract(where, half), b.pos = Vector2Add(where, half);
    out[static_cast<size_t>(p)] = {a.pos, match::hug::facing(a, b)};
    out[static_cast<size_t>(q)] = {b.pos, match::hug::facing(b, a)};
  };
  if (pairs.first >= 0) stand(pairs.first, pairs.second, pairs.centre);
  // round them, by the angle each comes from (from the lens on)
  struct Group {
    int p = -1, q = -1;
    float way = 0.0f, room = kRoom;
  };
  std::vector<Group> round;
  for (int i = 0; i < static_cast<int>(runners.size()); ++i) {
    const int mate = pairs.partner[static_cast<size_t>(i)];
    if (i == pairs.first || i == pairs.second || (mate >= 0 && mate < i)) continue;
    float way = angleFrom(pairs.centre, body(i).pos);
    if (mate >= 0) way = between(way, angleFrom(pairs.centre, body(mate).pos));
    way = wrapAngle(way - lens);
    round.push_back({i, mate, way < 0.0f ? way + 2.0f * PI : way, mate >= 0 ? kPairRoom : kRoom});
  }
  std::stable_sort(round.begin(), round.end(), [](const Group& a, const Group& b) { return a.way < b.way; });
  float edge = kOpen;
  for (Group& g : round) {
    g.way = std::max(g.way, edge + g.room);
    edge = g.way + g.room;
  }
  edge = 2.0f * PI - kOpen;
  for (size_t k = round.size(); k-- > 0;) {
    round[k].way = std::min(round[k].way, edge - round[k].room);
    edge = round[k].way - round[k].room;
  }
  for (size_t k = 0; k < round.size(); ++k) {
    const Group& g = round[k];
    const Vector2 way = fromAngle(lens + g.way);
    const float usual = g.q >= 0 ? kBeside : k % 2 == 0 ? kRound : kBehind;
    float r = usual;
    // (not where one of the others stands)
    for (const float more : {0.0f, 0.5f, 1.0f, 1.5f, 2.0f}) {
      r = usual + more;
      if (nearest(Vector2Add(pairs.centre, Vector2Scale(way, r)), there) > kClear) break;
    }
    const Vector2 at = Vector2Add(pairs.centre, Vector2Scale(way, r));
    if (g.q >= 0) stand(g.p, g.q, at);
    else out[static_cast<size_t>(g.p)] = {at, angleOf(Vector2Subtract(pairs.centre, at))};
  }
  return out;
}

}  // namespace rsf::matchday::huddle
