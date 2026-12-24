#include "matchday/TitleCeremony.hpp"

#include <algorithm>
#include <cmath>

#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "match/BallHold.hpp"
#include "match/Hug.hpp"
#include "match/MatchTypes.hpp"
#include "matchday/CeremonyPlaces.hpp"
#include "matchday/ClearShot.hpp"
#include "matchday/Huddle.hpp"
#include "raymath.h"
#include "render/CrowdMood.hpp"
#include "render/StadiumModel.hpp"

namespace rsf::matchday {

using namespace rsf::match;
namespace pd = render::podium;
namespace at = places;

namespace {

constexpr float kWalk = 1.35f, kJog = 2.7f, kRun = 4.3f;
constexpr float kBrake = 4.5f;        // stopping (m/s2)
// the cameras of the first moments: how far from the referee, from the one
// of the beaten side they show and from the huddle, and how they move
constexpr float kRefereeFar = 5.4f, kRefereeNear = 4.9f;
constexpr float kLoserNear = 3.36f, kLoserFar = 3.58f, kLoserDrift = 0.13f;
constexpr float kHuddleFar = 8.5f, kHuddleNear = 6.9f, kHuddleTurn = 0.10f;
constexpr float kOpenArms = 2.8f;     // from this near two of them open their arms to each other
constexpr float kInArms = 3.3f;       // how long they stay in them (s)
constexpr float kEasing = 2.3f;       // how each slows down on the way into them (m/s2)
constexpr float kIntoArms = 7.0f;     // ... and turns to the other, slowing down (m/s2)
constexpr float kHuddleRoom = 4.4f;   // the others go round it this far off
constexpr float kLastStep = 0.5f;     // the two of a pair this near: towards each other, wherever they were to meet
constexpr float kPassing = 0.72f;     // from the one he goes round
constexpr int kWaysRound = 10;        // looked at to either side of his way
constexpr float kPastLens = 1.4f;     // the nearest a champion on his way runs past that lens
constexpr float kNoFace = 7.0f;       // (Actor::face above it: none)
constexpr int kExtras = render::kSceneFigures;  // the first extra's scene index
constexpr int kAuthority1 = kExtras + render::kExtraAuthority, kAuthority2 = kAuthority1 + 1;
constexpr int kReferee = render::kScenePlayers;

constexpr float kStepLen[kCeremonySteps] = {
    3.4f,   // Whistle
    6.0f,   // Joy
    5.0f,   // Sorrow
    5.0f,   // Fans
    6.0f,   // Preparation
    34.0f,  // Medals (ends with the captain's medal; at most this)
    14.0f,  // Trophy (ends with the trophy back on the pedestal; at most this)
    TitleCeremony::kSuspense,
    8.4f,   // Lift
    7.0f,   // Aerial
    9.0f,   // Lap
    6.8f,   // Photo
};

// Each authority turned to the one getting his medal.
float authorityFace(int e) {
  const Vector2 from = e == 0 ? at::kAuthority1 : at::kAuthority2;
  return angleOf({at::kMedalSpot.x - from.x, at::kMedalSpot.y - from.y});
}

uint32_t mix32(uint32_t x) {
  x ^= x >> 16;
  x *= 0x7feb352du;
  x ^= x >> 15;
  x *= 0x846ca68bu;
  x ^= x >> 16;
  return x;
}

Vector2 add(Vector2 a, Vector2 b) { return {a.x + b.x, a.y + b.y}; }
Vector2 sub(Vector2 a, Vector2 b) { return {a.x - b.x, a.y - b.y}; }
Vector2 mul(Vector2 a, float k) { return {a.x * k, a.y * k}; }
float dot2(Vector2 a, Vector2 b) { return a.x * b.x + a.y * b.y; }
Vector3 v3(Vector2 p, float y) { return {p.x, y, p.y}; }
float smooth(float x) {
  x = std::clamp(x, 0.0f, 1.0f);
  return x * x * (3.0f - 2.0f * x);
}

bool inBox(Vector2 p) { return std::fabs(p.x) < at::kBoxX && p.y > at::kBoxZ0 && p.y < at::kBoxZ1; }

// Where somebody will have stopped, braking from the speed he has.
Vector2 stopping(const Body& b) { return add(b.pos, mul(b.vel, len(b.vel) / (2.0f * kBrake))); }

// The pace of somebody on his way, `left` metres from where he stops: the
// one he walks or runs at, down to nothing over his last steps (later, when
// it is into somebody's arms).
float lastPace(float speed, float left, bool arms = false) { return std::min(speed, 0.08f + std::sqrt(2.0f * (arms ? kEasing : 1.1f) * left)); }

// The velocity `dt` later of somebody who wants `want`, accelerating and
// braking like a walker (no sliding stops; into somebody's `arms`, whoever
// comes across his way too, with short hard steps).
Vector2 eased(Vector2 vel, Vector2 want, float dt, bool arms = false) {
  const Vector2 dv = sub(want, vel);
  const float most = (arms ? kIntoArms : len(want) > 0.01f ? 3.6f : kBrake) * dt, n = len(dv);
  return n > most ? add(vel, mul(dv, most / n)) : want;
}

// Whether the segment a-b crosses the box (slabs).
bool crossesBox(Vector2 a, Vector2 b) {
  float t0 = 0.0f, t1 = 1.0f;
  const float lo[2] = {-at::kBoxX, at::kBoxZ0}, hi[2] = {at::kBoxX, at::kBoxZ1};
  const float p[2] = {a.x, a.y}, d[2] = {b.x - a.x, b.y - a.y};
  for (int k = 0; k < 2; ++k) {
    if (std::fabs(d[k]) < 1e-6f) {
      if (p[k] <= lo[k] || p[k] >= hi[k]) return false;
      continue;
    }
    float u0 = (lo[k] - p[k]) / d[k], u1 = (hi[k] - p[k]) / d[k];
    if (u0 > u1) std::swap(u0, u1);
    t0 = std::max(t0, u0);
    t1 = std::min(t1, u1);
    if (t0 >= t1) return false;
  }
  return true;
}

// Out of the box, the nearest way.
Vector2 outOfBox(Vector2 p) {
  if (!inBox(p)) return p;
  const float dl = p.x + at::kBoxX, dr = at::kBoxX - p.x, db = p.y - at::kBoxZ0, df = at::kBoxZ1 - p.y;
  const float m = std::min(std::min(dl, dr), std::min(db, df));
  if (m == dl) return {-at::kBoxX - 0.2f, p.y};
  if (m == dr) return {at::kBoxX + 0.2f, p.y};
  if (m == db) return {p.x, at::kBoxZ0 - 0.2f};
  return {p.x, at::kBoxZ1 + 0.2f};
}

}  // namespace

const char* ceremonyStepKey(CeremonyStep s) {
  switch (s) {
    case CeremonyStep::Whistle: return "whistle";
    case CeremonyStep::Joy: return "joy";
    case CeremonyStep::Sorrow: return "sorrow";
    case CeremonyStep::Fans: return "fans";
    case CeremonyStep::Preparation: return "preparation";
    case CeremonyStep::Medals: return "medals";
    case CeremonyStep::Trophy: return "trophy";
    case CeremonyStep::Suspense: return "suspense";
    case CeremonyStep::Lift: return "lift";
    case CeremonyStep::Aerial: return "aerial";
    case CeremonyStep::Lap: return "lap";
    case CeremonyStep::Photo: return "photo";
    case CeremonyStep::Done: return "done";
  }
  return "done";
}

float TitleCeremony::rnd() {
  rng_ = mix32(rng_ + 0x9E3779B9u);
  return static_cast<float>(rng_ & 0xFFFFFFu) / 16777216.0f;
}

bool TitleCeremony::winner(int i) const {
  if (i < render::kScenePlayers) return cast_.team[static_cast<size_t>(i)] == cast_.champion;
  const int e = i - kExtras - render::kExtraStaff;  // the champions' staff
  return e >= 0 && e / 2 == cast_.champion;
}
bool TitleCeremony::loser(int i) const {
  if (i < render::kScenePlayers) return cast_.team[static_cast<size_t>(i)] != cast_.champion;
  const int e = i - kExtras - render::kExtraStaff;
  return e >= 0 && e / 2 != cast_.champion;
}

float TitleCeremony::stepLength() const {
  if (step_ == CeremonyStep::Done) return 0.0f;
  return kStepLen[static_cast<int>(step_)];
}

int TitleCeremony::medalsGiven() const {
  int n = 0;
  for (int i : procession_) n += medal_[static_cast<size_t>(i)] ? 1 : 0;
  return n;
}

// ---------------------------------------------------------------------------
// Moving and gestures
// ---------------------------------------------------------------------------

void TitleCeremony::place(int i, Vector2 at, float facing) {
  Body& b = bodies_[static_cast<size_t>(i)];
  Actor& a = actors_[static_cast<size_t>(i)];
  b.pos = at;
  b.vel = {0.0f, 0.0f};
  b.facing = facing;
  b.turn = b.lookTurn = 0.0f;
  b.floorY = podium_ ? pd::floorAt(at) : 0.0f;
  a.pathLen = a.pathAt = 0;
  a.face = facing;
  a.wait = 0.0f;
  ++placed_[static_cast<size_t>(i)];
}

// Everybody on the grass at least a step from each other (after a cut).
void TitleCeremony::spreadOut() {
  constexpr float kGap = 0.95f;
  std::array<Vector2, render::kSceneCast> before;
  for (size_t i = 0; i < before.size(); ++i) before[i] = bodies_[i].pos;
  for (int pass = 0; pass < 12; ++pass) {
    bool moved = false;
    for (int i = 0; i < render::kSceneCast; ++i)
      for (int j = i + 1; j < render::kSceneCast; ++j) {
        if (!actors_[static_cast<size_t>(i)].on || !actors_[static_cast<size_t>(j)].on) continue;
        Vector2 &p = bodies_[static_cast<size_t>(i)].pos, &q = bodies_[static_cast<size_t>(j)].pos;
        Vector2 d = sub(q, p);
        float dl = len(d);
        if (dl >= kGap) continue;
        if (dl < 1e-3f) d = fromAngle(2.4f * static_cast<float>(i + j)), dl = 1.0f, d = mul(d, 1e-3f);
        const Vector2 half = mul(d, 0.5f * (kGap + 0.02f - len(d)) / std::max(1e-3f, len(d)));
        p = outOfBox(sub(p, half));
        q = outOfBox(add(q, half));
        moved = true;
      }
    if (!moved) break;
  }
  // (their feet go along: a figure keeps its own where they stood)
  for (size_t i = 0; i < before.size(); ++i)
    if (len(sub(bodies_[i].pos, before[i])) > 0.01f) ++placed_[i];
}

void TitleCeremony::walkTo(int i, Vector2 goal, float speed, float face, float wait, bool around) {
  Actor& a = actors_[static_cast<size_t>(i)];
  letGo(i);
  a.pathLen = a.pathAt = 0;
  a.speed = speed;
  a.face = face;
  a.wait = wait;
  a.partner = -1;
  appendTo(i, goal, around);
}

// Adds `goal` to the path, round the stage when it is up and in the way.
void TitleCeremony::appendTo(int i, Vector2 goal, bool around) {
  Actor& a = actors_[static_cast<size_t>(i)];
  const Vector2 from = a.pathLen > 0 ? a.path[static_cast<size_t>(a.pathLen - 1)] : bodies_[static_cast<size_t>(i)].pos;
  auto push = [&](Vector2 p) {
    if (a.pathLen < static_cast<int>(a.path.size())) a.path[static_cast<size_t>(a.pathLen++)] = p;
  };
  if (around && podium_ && crossesBox(from, goal)) {
    // by a corner of the box (or two), the shorter way
    const float bx = at::kBoxX + 0.3f, z0 = at::kBoxZ0 - 0.3f, z1 = at::kBoxZ1 + 0.3f;
    const Vector2 corners[4] = {{-bx, z1}, {bx, z1}, {-bx, z0}, {bx, z0}};
    float best = 1e9f;
    int c1 = -1, c2 = -1;
    for (int p = 0; p < 4; ++p) {
      if (crossesBox(from, corners[p])) continue;
      if (!crossesBox(corners[p], goal)) {
        const float L = len(sub(corners[p], from)) + len(sub(goal, corners[p]));
        if (L < best) best = L, c1 = p, c2 = -1;
      }
      for (int q = 0; q < 4; ++q) {
        if (q == p || crossesBox(corners[p], corners[q]) || crossesBox(corners[q], goal)) continue;
        const float L = len(sub(corners[p], from)) + len(sub(corners[q], corners[p])) + len(sub(goal, corners[q]));
        if (L < best) best = L, c1 = p, c2 = q;
      }
    }
    if (c1 >= 0) push(corners[c1]);
    if (c2 >= 0) push(corners[c2]);
  }
  push(goal);
}

bool TitleCeremony::arrived(int i) const {
  const Actor& a = actors_[static_cast<size_t>(i)];
  return a.pathAt >= a.pathLen && a.wait <= 0.0f;
}

// Off the pitch by the tunnel (round the stage).
void TitleCeremony::walkOff(int i, float wait) {
  const Body& b = bodies_[static_cast<size_t>(i)];
  const float side = b.pos.x < 0.0f ? -1.0f : 1.0f;
  walkTo(i, Vector2{side * 1.0f, tunnel_.z + 1.2f}, kWalk * (0.9f + 0.2f * rnd()), kNoFace + 1.0f, wait);
  appendTo(i, Vector2{side * 0.45f, tunnel_.z - 2.5f}, false);
  actors_[static_cast<size_t>(i)].vanish = true;
}

void TitleCeremony::gesture(int i, Gesture g, float dur, Vector2 dir) {
  Body& b = bodies_[static_cast<size_t>(i)];
  b.mate = -1;
  const bool celebrate = g == Gesture::KneeSlide || g == Gesture::Point || g == Gesture::Jump || g == Gesture::ArmsOpen ||
                         g == Gesture::Hug || g == Gesture::ArmsUp || g == Gesture::Applaud || g == Gesture::BadgeKiss ||
                         g == Gesture::CupEar || g == Gesture::Shush || g == Gesture::SkyPoint || g == Gesture::Trophy;
  b.act = celebrate ? Act::Celebrate : Act::React;
  b.actParam = gestureParam(g);
  b.actTime = 0.0f;
  b.actDur = dur;
  b.actDir = len(dir) > 1e-3f ? dir : Vector2{1.0f, 0.0f};
  b.actSpeed = 0.0f;
  if (g == Gesture::Jump && actors_[static_cast<size_t>(i)].mood == Mood::Cheer) {
    // jumping to the beat, one after the other, an arm up or both
    b.actSpeed = kBeat;
    b.actDir = {rnd() < 0.5f ? -1.0f : 1.0f, rnd() < 0.45f ? 1.0f : 0.0f};
  }
  if (g == Gesture::Applaud) {
    // clapping at the chest, each at a height of his own; to the fans, many
    // over their heads
    const bool fans = actors_[static_cast<size_t>(i)].mood == Mood::Fans;
    b.actSpeed = fans && rnd() < 0.6f ? 0.85f + 0.15f * rnd() : 0.3f * rnd();
  }
  if (g == Gesture::ArmsUp && b.floorY > 0.0f) b.actSpeed = 1.0f;  // (shoulder to shoulder on the stage: straight up)
  b.holdingBall = b.hasBall = false;
}

// `g` for `dur` seconds, `wait` seconds from now; until then he stands.
void TitleCeremony::afterwards(int i, Gesture g, float dur, float wait) {
  Actor& a = actors_[static_cast<size_t>(i)];
  bodies_[static_cast<size_t>(i)].act = Act::None;
  a.due = g;
  a.dueFor = dur;
  a.moodWait = wait;
}

// Walking on the grass, out of each other's way: behind whoever goes the
// same way, round whoever stands there or comes, by the way that turns him
// the least and leaves them all room (between two people only where there is
// room for it). (`left`: how far it still is to where he goes. The ways over
// the stage cross nobody.)
Vector2 TitleCeremony::steerClear(int i, Vector2 want, float left) const {
  const float sp = len(want);
  if (sp < 0.05f) return want;
  const Body& b = bodies_[static_cast<size_t>(i)];
  const Vector2 p = b.pos, dir = mul(want, 1.0f / sp), side{-dir.y, dir.x};
  const float range = 1.0f + 0.7f * sp;
  const Actor& me = actors_[static_cast<size_t>(i)];
  const Vector2* goal = me.pathAt < me.pathLen ? &me.path[static_cast<size_t>(me.pathLen - 1)] : nullptr;
  float slow = 1.0f;
  struct InWay {
    Vector2 d, vel;
    float room;
  };
  std::array<InWay, render::kSceneCast> near;
  size_t n = 0;
  bool comes = false;
  for (int j = 0; j < render::kSceneCast; ++j) {
    // (not round the one he goes to)
    if (j == i || !actors_[static_cast<size_t>(j)].on || j == me.partner || j == b.mate) continue;
    const Body& o = bodies_[static_cast<size_t>(j)];
    const Vector2 d = sub(o.pos, p);
    const float dl = len(d), ahead = dot2(d, dir), lat = dot2(d, side), his = len(o.vel);
    if (dl > range || dl < 1e-3f || ahead < 0.0f) continue;
    const float along = dot2(o.vel, dir);
    if (along > 0.8f * his && his > 0.3f && his > 0.55f * sp) {
      // (the one behind waits; side by side, the one further down the list;
      // somebody much slower he goes round)
      const bool meAhead = dot2(mul(d, -1.0f), o.vel) > 0.0f;
      if ((!meAhead || j < i) && std::fabs(lat) < 0.6f) slow = std::min(slow, std::clamp((dl - 0.62f) / 0.35f, 0.0f, 1.0f));
    } else {
      // (less over the last steps, to get there though he stands by it)
      const float room = std::min(1.0f, goal && len(sub(o.pos, *goal)) > 0.85f ? 4.0f * left : left);
      near[n++] = {d, o.vel, room * std::clamp((range - dl) / 0.6f, 0.0f, 1.0f)};
      comes = comes || along < -0.3f;
    }
  }
  if (n < 1) return mul(want, slow);
  // how near he would pass to each of them on the way he would really go
  // (turning takes him a step or two), at his pace or easing off
  constexpr float kStep = 0.15f;
  const float to = angleOf(dir), now = len(b.vel) > 0.5f ? angleOf(b.vel) : to;
  float least = 1e9f;
  Vector2 best = want;
  for (const float pace : {1.0f, 0.55f})
    for (int k = 0; k <= 2 * kWaysRound; ++k) {
      const float off = (k % 2 == 0 ? 0.12f : -0.12f) * static_cast<float>((k + 1) / 2);
      const Vector2 go = mul(fromAngle(to + off), sp * pace);
      // (two who come towards each other both keep to the same hand)
      float cost = 0.35f * std::fabs(off) + 0.1f * std::fabs(wrapAngle(to + off - now)) + 0.8f * (1.0f - pace) + (comes && off < 0.0f ? 0.1f : 0.0f);
      std::array<float, render::kSceneCast> pass;
      for (size_t q = 0; q < n; ++q) pass[q] = kPassing;
      Vector2 at{0.0f, 0.0f}, v = b.vel;
      float gone = 0.0f;
      for (int m = 1; m <= 10 && gone < left; ++m) {
        v = eased(v, go, kStep, b.mate >= 0);
        const Vector2 was = at;
        at = add(at, mul(v, kStep));
        gone += len(v) * kStep;
        for (size_t q = 0; q < n; ++q) {
          const Vector2 him = add(near[q].d, mul(near[q].vel, kStep * static_cast<float>(m))), before = sub(him, mul(near[q].vel, kStep));
          pass[q] = std::min(pass[q], segmentDistance({0.0f, 0.0f}, sub(before, was), sub(him, at)));
        }
      }
      for (size_t q = 0; q < n; ++q) cost += 3.0f * near[q].room * (kPassing - pass[q]);
      if (cost < least - 1e-4f) least = cost, best = go;
    }
  return mul(best, slow);
}

void TitleCeremony::move(int i, float dt) {
  Actor& a = actors_[static_cast<size_t>(i)];
  Body& b = bodies_[static_cast<size_t>(i)];
  if (!a.on) return;
  Vector2 want{0.0f, 0.0f};
  bool last = false;
  float still = a.pathAt < a.pathLen ? 1e9f : 0.0f;  // (how far it still is to where he stops)
  if (b.mate >= 0) {
    // into his arms: where the two were to meet, clear of everybody else's
    // place (the first one there waits for the other); the last step towards
    // each other, both easing off until they are chest to chest
    const Body& mate = bodies_[static_cast<size_t>(b.mate)];
    const float left = std::max(0.0f, len(sub(mate.pos, b.pos)) - match::hug::gap(b, mate));
    const Vector2 there = a.pathLen > 0 ? sub(a.path[static_cast<size_t>(a.pathLen - 1)], b.pos) : Vector2{0.0f, 0.0f};
    const float L = len(there);
    if (left < kLastStep || a.pathLen < 1) want = steerClear(i, match::hug::approach(b, mate, std::min(a.speed, std::sqrt(kEasing * left))), left);
    else if (L > 0.05f) want = steerClear(i, mul(there, lastPace(a.speed, L, true) / L), L);
  } else if (a.wait > 0.0f) {
    a.wait -= dt;
  } else if (a.pathAt < a.pathLen) {
    const Vector2 goal = a.path[static_cast<size_t>(a.pathAt)];
    const Vector2 d = sub(goal, b.pos);
    const float L = len(d);
    last = a.pathAt == a.pathLen - 1;
    // (on the stage the corners of the way are taken as they are drawn)
    if (L < (last ? 0.05f : b.floorY > 0.3f ? 0.12f : 0.45f)) {
      ++a.pathAt;
      if (last) still = 0.0f;
      if (last && a.vanish) {
        a.on = false;
        return;
      }
    } else {
      float sp = last ? lastPace(a.speed, L, a.partner >= 0) : a.speed;
      if (last) still = L;
      want = mul(d, sp / L);
      // a procession: no closer than the gap to the one ahead
      if (a.follow >= 0 && actors_[static_cast<size_t>(a.follow)].on) {
        const Vector2 ahead = sub(bodies_[static_cast<size_t>(a.follow)].pos, b.pos);
        const float dl = len(ahead);
        if (dl < at::kQueueGap * 1.05f && dot2(ahead, want) > 0.0f)
          want = mul(want, std::clamp((dl - at::kQueueGap * 0.82f) / (at::kQueueGap * 0.23f), 0.0f, 1.0f));
      } else if (b.floorY <= 0.0f) {
        want = steerClear(i, want, last ? L : 9.0f);
      }
    }
  }
  b.vel = eased(b.vel, want, dt, b.mate >= 0);
  b.pos = add(b.pos, mul(b.vel, dt));
  const float sp = len(b.vel);
  float target = b.facing;
  if (b.mate >= 0) {
    target = match::hug::facing(b, bodies_[static_cast<size_t>(b.mate)]);
  } else if (a.pathAt >= a.pathLen && a.face >= kNoFace) {
    // left where the whistle found him: he comes to a stop the way he was
    // going, backwards too (a referee following the play), without turning
  } else if (sp > 0.25f) {
    target = angleOf(b.vel);
    // the last steps already turning to what he is there for (not half round:
    // that he does once he stands)
    const float off = a.face < kNoFace ? wrapAngle(a.face - target) : 9.0f;
    if (std::fabs(off) < 1.9f) target += off * smooth(1.25f - still / 0.72f);
  } else if (a.face < kNoFace && a.pathAt >= a.pathLen) {
    target = a.face;
  }
  const float rate = sp > 0.25f || b.mate >= 0 ? 6.0f : 3.2f;
  const float turn = std::clamp(wrapAngle(target - b.facing), -rate * dt, rate * dt);
  b.facing = wrapAngle(b.facing + turn);
  b.turn = dt > 0.0f ? turn / dt : 0.0f;
  b.stride += sp * dt / (1.05f + 0.10f * sp);
  b.lookTurn *= 0.9f;
  b.floorY = podium_ ? pd::floorAt(b.pos) : 0.0f;
}

void TitleCeremony::animate(int i, float dt) {
  Actor& a = actors_[static_cast<size_t>(i)];
  Body& b = bodies_[static_cast<size_t>(i)];
  if (!a.on) return;
  if (b.act != Act::None) {
    b.actTime += dt;
    if (b.actTime >= b.actDur) {
      if (b.mate >= 0) {
        stepBack(i);
        return;
      }
      b.act = Act::None;
      b.actTime = 0.0f;
      a.moodWait = a.mood == Mood::Cheer ? 0.0f : 0.15f + 0.5f * rnd();
    }
    return;
  }
  if (a.mood == Mood::Still && a.due == Gesture::Count) return;
  a.moodWait -= dt;
  if (a.moodWait > 0.0f) return;
  if (a.due != Gesture::Count) {
    gesture(i, a.due, a.dueFor);
    a.due = Gesture::Count;
  } else {
    pickGesture(i);
  }
}

// What a figure does next in its mood (standing, or walking for the ones
// that can be done on the move).
void TitleCeremony::pickGesture(int i) {
  Actor& a = actors_[static_cast<size_t>(i)];
  const Body& b = bodies_[static_cast<size_t>(i)];
  const bool moving = len(b.vel) > 0.3f || !arrived(i);
  const float r = rnd();
  const Vector2 toLook = sub(a.lookAt, b.pos);
  switch (a.mood) {
    case Mood::Joy:
      // (the arms wide only with room for them)
      if (moving) gesture(i, r < 0.5f || a.pathLen < 1 || len(sub(a.path[static_cast<size_t>(a.pathLen - 1)], b.pos)) < 7.0f ? Gesture::ArmsUp : Gesture::ArmsOpen, 1.4f + 0.6f * rnd());
      else if (r < 0.3f) gesture(i, Gesture::Jump, 1.05f + 0.15f * rnd());
      else if (r < 0.55f) gesture(i, Gesture::ArmsUp, 2.2f + rnd());
      else if (r < 0.7f) gesture(i, Gesture::SkyPoint, 2.4f + 0.6f * rnd());
      else if (r < 0.82f) gesture(i, Gesture::BadgeKiss, 2.8f);
      else gesture(i, Gesture::Applaud, 2.4f + rnd());
      break;
    case Mood::Sorrow:
      if (moving) gesture(i, r < 0.5f ? Gesture::HeadDown : Gesture::HandsOnHips, 3.0f + 1.5f * rnd());
      else if (r < 0.32f) gesture(i, Gesture::HeadDown, 3.5f + 1.5f * rnd());
      else if (r < 0.56f) gesture(i, Gesture::HandsOnHips, 3.0f + 1.5f * rnd());
      else if (r < 0.74f) gesture(i, Gesture::HandsOnHead, 2.6f + rnd());
      else if (r < 0.88f) gesture(i, Gesture::Crouch, 3.2f + rnd());
      else gesture(i, Gesture::LookUp, 2.6f);
      break;
    case Mood::Clap:
      if (r < 0.82f || moving) gesture(i, Gesture::Applaud, 2.6f + 1.6f * rnd());
      else gesture(i, Gesture::ArmsUp, 2.0f + rnd());
      break;
    case Mood::Cheer: {
      // all on the beat of the lift: jumping for two or three of them, or the
      // arms up or clapping for two
      float left = kBeat - std::fmod(cheer_ - kBeat0 + 4.0f * kBeat, kBeat);
      const bool onBeat = left > kBeat - 0.12f;
      if (!onBeat && left < 0.45f) {
        a.moodWait = left;
      } else if (onBeat && !moving && r < 0.6f) {
        gesture(i, Gesture::Jump, r < 0.25f ? 3.0f * kBeat : 2.0f * kBeat);
      } else {
        gesture(i, r < 0.88f ? Gesture::ArmsUp : Gesture::Applaud, left + kBeat);
      }
      break;
    }
    case Mood::Fans:
      if (r < 0.45f) gesture(i, Gesture::Applaud, 2.6f + 1.4f * rnd());
      else if (r < 0.7f) gesture(i, Gesture::ArmsUp, 2.0f + rnd());
      else if (r < 0.85f && len(toLook) > 0.5f) gesture(i, Gesture::Point, 2.0f, norm(toLook));
      else gesture(i, Gesture::BadgeKiss, 2.8f);
      break;
    case Mood::Still: break;
  }
}

void TitleCeremony::toFans(bool snap) {
  const int side = cast_.champion;
  const Vector2 F = fanFront_[static_cast<size_t>(side)], u = fanDir_[static_cast<size_t>(side)];
  const Vector2 p{-u.y, u.x};
  const float faceFans = angleOf(u);
  int k = 0;
  for (int i : procession_) {
    Actor& a = actors_[static_cast<size_t>(i)];
    Vector2 at;
    if (i == captain_) {
      at = sub(F, mul(u, 2.6f));
    } else {
      // (in three loose rows, each looking between the two in front of him)
      const int row = k % 3, col = k / 3;
      const float lat = (col % 2 == 0 ? -1.0f : 1.0f) * (1.0f + 1.2f * static_cast<float>(col / 2)) + (row == 1 ? 0.6f : 0.0f) + 0.15f * (rnd() - 0.5f);
      at = add(sub(F, mul(u, 3.4f + 1.2f * static_cast<float>(row) + 0.15f * rnd())), mul(p, lat));
      ++k;
    }
    if (snap) place(i, at, faceFans);
    // a slow walk on to the fans, stopping short of the boards
    walkTo(i, add(at, mul(u, 1.5f + 0.15f * rnd())), 0.55f + 0.2f * rnd(), faceFans, 0.3f * rnd());
    a.follow = -1;
    a.lookAt = Vector2{fans_[static_cast<size_t>(side)].x, fans_[static_cast<size_t>(side)].z};
    a.mood = i == captain_ ? Mood::Still : Mood::Fans;
    a.moodWait = 0.4f + rnd();
    bodies_[static_cast<size_t>(i)].act = i == captain_ ? bodies_[static_cast<size_t>(i)].act : Act::None;
  }
}

// ---------------------------------------------------------------------------
// The steps
// ---------------------------------------------------------------------------

int captainOf(const CeremonyCast& cast, int team) {
  int captain = -1, bestRank = 99, best = -1, bestRating = -1;
  for (int i = 0; i < render::kScenePlayers; ++i) {
    const size_t k = static_cast<size_t>(i);
    if (!cast.onPitch[k] || cast.team[k] != team) continue;
    const int r = cast.captainRank[k];
    if (r > 0 && r < bestRank) bestRank = r, captain = i;
    if (cast.rating[k] > bestRating) bestRating = cast.rating[k], best = i;
  }
  return captain >= 0 ? captain : best;
}

void TitleCeremony::start(const render::SceneFrame& f, const CeremonyCast& cast, const render::StadiumModel& stadium) {
  *this = TitleCeremony{};
  cast_ = cast;
  rng_ = mix32(cast.seed | 1u);
  tunnel_ = stadium.tunnelMouth();
  for (int i = 0; i < render::kScenePlayers; ++i) {
    bodies_[static_cast<size_t>(i)] = f.players[static_cast<size_t>(i)];
    actors_[static_cast<size_t>(i)].on = f.active[static_cast<size_t>(i)] && cast.onPitch[static_cast<size_t>(i)];
    cast_.onPitch[static_cast<size_t>(i)] = actors_[static_cast<size_t>(i)].on;
  }
  for (int k = 0; k < render::kSceneOfficials; ++k) {
    bodies_[static_cast<size_t>(kReferee + k)] = f.officials[static_cast<size_t>(k)];
    actors_[static_cast<size_t>(kReferee + k)].on = f.officialsVisible;
  }
  for (int i = 0; i < render::kSceneCast; ++i) {
    Body& b = bodies_[static_cast<size_t>(i)];
    b.holdingBall = b.hasBall = false;
    b.act = Act::None;
    b.mate = -1;
    b.floorY = 0.0f;
    queueAt_[static_cast<size_t>(i)] = -1;
  }
  // The whistle finds them running, or on the grass (on their feet by now):
  // they come to a stop beside each other, not one in the other.
  constexpr float kApart = 2.0f * match::kPlayerRadius;
  for (int pass = 0; pass < 8; ++pass)
    for (size_t i = 0; i < bodies_.size(); ++i)
      for (size_t j = i + 1; j < bodies_.size(); ++j) {
        if (!actors_[i].on || !actors_[j].on) continue;
        const Vector2 d = sub(stopping(bodies_[j]), stopping(bodies_[i]));
        const float L = len(d);
        if (L >= kApart) continue;
        const Vector2 half = L > 1e-3f ? mul(d, 0.5f * (kApart - L) / L) : Vector2{0.5f * kApart, 0.0f};
        bodies_[i].pos = sub(bodies_[i].pos, half);
        bodies_[j].pos = add(bodies_[j].pos, half);
      }
  ball_ = f.ball;
  {
    // the bowl, as the stands were built (an imported model only: a guess)
    const render::StandVolumes& vol = stadium.standVolumes();
    Vector3 lo{-80.0f, 0.0f, -60.0f}, hi{80.0f, 25.0f, 60.0f};
    bool any = false;
    for (size_t k = 0; k < vol.box.size(); ++k) {
      if (!vol.present[k]) continue;
      if (!any) lo = vol.box[k].min, hi = vol.box[k].max, any = true;
      lo = Vector3Min(lo, vol.box[k].min);
      hi = Vector3Max(hi, vol.box[k].max);
    }
    bowlRoof_ = std::max(18.0f, hi.y);
    bowlHalf_ = {std::max(60.0f, 0.5f * (hi.x - lo.x)), std::max(45.0f, 0.5f * (hi.z - lo.z))};
  }
  // the ultras of each side and the pitch in front of them
  for (int side = 0; side < 2; ++side) {
    Vector3 sum{0, 0, 0};
    int n = 0;
    for (int pass = 0; pass < 2 && n == 0; ++pass)
      for (const render::Seat& s : stadium.seats())
        if (s.zone == side && s.tier == 0 && (pass == 1 || s.standing)) {
          sum = Vector3{sum.x + s.pos.x, sum.y + s.pos.y, sum.z + s.pos.z};
          ++n;
        }
    Vector3 c = n > 0 ? Vector3{sum.x / n, sum.y / n, sum.z / n} : Vector3{side == 0 ? -62.0f : 62.0f, 4.0f, side == 0 ? 0.0f : -8.0f};
    fans_[static_cast<size_t>(side)] = c;
    // the nearest point of the pitch, a few metres in
    Vector2 edge{std::clamp(c.x, -52.5f, 52.5f), std::clamp(c.z, -34.0f, 34.0f)};
    Vector2 u = norm(sub(Vector2{c.x, c.z}, edge));
    if (len(sub(Vector2{c.x, c.z}, edge)) < 0.5f) u = Vector2{c.x < 0.0f ? -1.0f : 1.0f, 0.0f};
    fanDir_[static_cast<size_t>(side)] = u;
    fanFront_[static_cast<size_t>(side)] = sub(edge, mul(u, 3.0f));
  }
  captain_ = captainOf(cast_, cast.champion);
  // the beaten side's captain (or best player): the camera's face of the sorrow
  int bestRank = 99, bestRating = -1;
  for (int i = 0; i < render::kScenePlayers; ++i) {
    if (!actors_[static_cast<size_t>(i)].on || !loser(i) || cast.keeper[static_cast<size_t>(i)]) continue;
    const int r = cast.captainRank[static_cast<size_t>(i)];
    if (r > 0 && r < bestRank) bestRank = r, focusLoser_ = i;
  }
  if (focusLoser_ < 0)
    for (int i = 0; i < render::kScenePlayers; ++i)
      if (actors_[static_cast<size_t>(i)].on && loser(i) && cast.rating[static_cast<size_t>(i)] > bestRating)
        bestRating = cast.rating[static_cast<size_t>(i)], focusLoser_ = i;
  // the procession of the medals: the staff, the players, the captain last
  const int staff0 = kExtras + render::kExtraStaff + 2 * cast.champion;
  procession_ = {staff0 + 1, staff0};
  for (int i = 0; i < render::kScenePlayers; ++i)
    if (actors_[static_cast<size_t>(i)].on && winner(i) && i != captain_) procession_.push_back(i);
  if (captain_ >= 0) procession_.push_back(captain_);
  for (size_t k = 0; k < procession_.size(); ++k) queueAt_[static_cast<size_t>(procession_[k])] = static_cast<int>(k);
  // the staff and the authorities wait off the pitch until they are needed
  for (int e = 0; e < render::kSceneExtras; ++e) {
    const int i = kExtras + e;
    Body& b = bodies_[static_cast<size_t>(i)];
    b = Body{};
    b.height = e < 2 ? 1.78f : 1.8f;
    actors_[static_cast<size_t>(i)].on = false;
  }
  started_ = true;
  step_ = CeremonyStep::Whistle;
  stepTime_ = time_ = 0.0f;
  enter(CeremonyStep::Whistle);
}

void TitleCeremony::enter(CeremonyStep s) {
  step_ = s;
  stepTime_ = 0.0f;
  const int champ = cast_.champion;
  const int staffW = kExtras + render::kExtraStaff + 2 * champ, staffL = kExtras + render::kExtraStaff + 2 * (1 - champ);
  switch (s) {
    case CeremonyStep::Whistle: {
      // the referee's long whistle; everybody stops where he is
      Body& ref = bodies_[kReferee];
      ref.act = Act::Whistle;
      ref.actTime = 0.0f;
      ref.actDur = 1.6f;
      for (int i = 0; i < render::kSceneFigures; ++i) {
        Actor& a = actors_[static_cast<size_t>(i)];
        if (!a.on) continue;
        a.pathLen = a.pathAt = 0;
        a.face = kNoFace + 1.0f;
        if (i < render::kScenePlayers) {
          a.mood = winner(i) ? Mood::Joy : Mood::Sorrow;
          a.moodWait = 0.15f + 0.6f * rnd();
        }
      }
      // his face, where he comes to a stop, nobody between him and the lens
      whistleAt_ = stopping(ref);
      const float s = rnd() < 0.5f ? 1.0f : -1.0f;
      side_ = openSide(ref.pos, whistleAt_, ref.facing, bystanders([](int i) { return i != kReferee; }),
                       {0.45f * s, -0.45f * s, 0.8f * s, -0.8f * s, 0.15f * s, 1.15f * s, -1.15f * s, 1.5f * s, -1.5f * s, 1.9f * s, -1.9f * s,
                        2.4f * s, -2.4f * s, PI},
                       kRefereeFar, kRefereeNear, 0.0f);
      break;
    }
    case CeremonyStep::Joy: {
      // the champions run into each other's arms; their coach and his
      // assistant run on from the bench
      for (int e = 0; e < 2; ++e) {
        const int i = staffW + e;
        actors_[static_cast<size_t>(i)].on = true;
        place(i, Vector2{(champ == 0 ? -5.0f : 5.0f) + 1.2f * e, -36.4f}, at::kFront);
      }
      // the beaten side's staff at the bench, hands on the hips
      for (int e = 0; e < 2; ++e) {
        const int i = staffL + e;
        actors_[static_cast<size_t>(i)].on = true;
        place(i, Vector2{(champ == 0 ? 5.0f : -5.0f) + 1.1f * e, -36.2f}, at::kFront);
        actors_[static_cast<size_t>(i)].mood = Mood::Sorrow;
        actors_[static_cast<size_t>(i)].moodWait = 0.5f * rnd();
      }
      gather();
      break;
    }
    case CeremonyStep::Sorrow: {
      // the beaten side where they stopped: down, a few on the grass
      filmSorrow();
      const Vector2 him = focusLoser_ >= 0 ? bodies_[static_cast<size_t>(focusLoser_)].pos : Vector2{0.0f, 0.0f};
      const Vector2 lens = add(him, mul(fromAngle(side_.angle), kLoserFar));
      int ground = 0;
      for (int i = 0; i < render::kScenePlayers; ++i) {
        Actor& a = actors_[static_cast<size_t>(i)];
        if (!a.on || !loser(i)) continue;
        a.pathLen = a.pathAt = 0;
        Body& b = bodies_[static_cast<size_t>(i)];
        if (cast_.keeper[static_cast<size_t>(i)]) {
          gesture(i, Gesture::Sit, 5.5f);
        } else if (i == focusLoser_) {
          gesture(i, Gesture::HandsOnHead, 2.6f);
        } else if (ground < 1 && rnd() < 0.5f) {
          gesture(i, Gesture::KneelHead, 4.2f);
          ++ground;
        } else if (rnd() < 0.3f) {
          // a few steps, head down (not in front of the lens)
          const Vector2 to = add(b.pos, mul(fromAngle(b.facing + (rnd() - 0.5f)), 3.0f));
          bool across = false;
          for (float k : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) across = across || segmentDistance(Vector2Lerp(b.pos, to, k), lens, him) < 1.1f;
          if (!across) walkTo(i, to, 0.7f, kNoFace + 1.0f);
        }
        a.mood = Mood::Sorrow;
      }
      break;
    }
    case CeremonyStep::Fans:
      flares_ = 0.0f;
      bothEnds_ = false;
      break;
    case CeremonyStep::Preparation: {
      podium_ = true;
      ballShown_ = false;
      // nobody on the stage's ground
      for (int i = 0; i < render::kSceneCast; ++i) {
        Body& b = bodies_[static_cast<size_t>(i)];
        if (actors_[static_cast<size_t>(i)].on && inBox(b.pos)) place(i, outOfBox(b.pos), b.facing);
      }
      spreadOut();
      // the beaten side and its staff walk off; the referees to the end of
      // the stage, to applaud the champions
      for (int i = 0; i < render::kSceneCast; ++i) {
        if (!actors_[static_cast<size_t>(i)].on) continue;
        if (loser(i)) {
          walkOff(i, 0.6f * rnd());
          actors_[static_cast<size_t>(i)].mood = Mood::Sorrow;
        } else if (i >= kReferee && i < kExtras) {
          walkTo(i, at::officialSpot(i - kReferee), kWalk * 1.1f, at::kOfficialFace, 0.2f * static_cast<float>(i - kReferee));
          actors_[static_cast<size_t>(i)].mood = Mood::Still;
        }
      }
      // the champions line up for the medals at the foot of the steps
      for (size_t k = 0; k < procession_.size(); ++k) {
        const int i = procession_[k];
        Actor& a = actors_[static_cast<size_t>(i)];
        const Vector2 slot{at::kQueueX0 - at::kQueueGap * static_cast<float>(k), at::kLineZ};
        if (!a.on) {
          a.on = true;
          place(i, Vector2{slot.x - 3.0f, slot.y + 3.0f}, 0.0f);
        }
        walkTo(i, slot, kWalk * 1.1f, 0.0f, 0.15f * static_cast<float>(k));
        a.mood = Mood::Clap;
        a.moodWait = 1.0f + rnd();
        a.lookAt = at::kMedalSpot;
      }
      // the authorities along the stage to their places, past the trophy
      for (int e = 0; e < 2; ++e) {
        const int i = kAuthority1 + e;
        const Vector2 spot = e == 0 ? at::kAuthority1 : at::kAuthority2;
        actors_[static_cast<size_t>(i)].on = true;
        actors_[static_cast<size_t>(i)].mood = Mood::Still;
        place(i, Vector2{4.0f + 1.0f * e, at::kLaneZ}, PI);
        walkTo(i, Vector2{spot.x + 0.6f, at::kLaneZ}, kWalk, authorityFace(e), 0.0f, false);
        appendTo(i, spot, false);
      }
      break;
    }
    case CeremonyStep::Medals: {
      podium_ = true;
      ballShown_ = false;
      // (after a cut) the authorities in their places, the queue formed, the
      // referees at the end of the stage, the beaten side gone
      for (int e = 0; e < 2; ++e) {
        const int i = kAuthority1 + e;
        actors_[static_cast<size_t>(i)].on = true;
        place(i, e == 0 ? at::kAuthority1 : at::kAuthority2, authorityFace(e));
        actors_[static_cast<size_t>(i)].mood = e == 0 ? Mood::Still : Mood::Clap;
        actors_[static_cast<size_t>(i)].moodWait = 1.5f;
      }
      for (size_t k = 0; k < procession_.size(); ++k) {
        const int i = procession_[k];
        Actor& a = actors_[static_cast<size_t>(i)];
        const Vector2 slot{at::kQueueX0 - at::kQueueGap * static_cast<float>(k), at::kLineZ};
        if (!a.on || len(sub(bodies_[static_cast<size_t>(i)].pos, slot)) > 1.2f) {
          a.on = true;
          place(i, slot, 0.0f);
        }
        // up the steps to the authority, one behind the other
        walkTo(i, at::kStepsFoot, kWalk, at::kMedalFace, 0.0f, false);
        appendTo(i, at::kStepsTop, false);
        appendTo(i, at::kMedalSpot, false);
        a.follow = k == 0 ? -1 : procession_[k - 1];
        a.mood = Mood::Clap;
        a.moodWait = 0.5f + 2.0f * rnd();
        bodies_[static_cast<size_t>(i)].act = Act::None;
        medalPhase_[static_cast<size_t>(i)] = 0;
        medal_[static_cast<size_t>(i)] = false;
      }
      atSpot_ = -1;
      compressed_ = false;
      captainDone_ = -1.0f;
      onStageOnly(true);
      break;
    }
    case CeremonyStep::Trophy: {
      podium_ = true;
      ballShown_ = false;
      onStageOnly(true);
      giveAllMedals();
      for (int i : procession_) {
        actors_[static_cast<size_t>(i)].on = true;
        actors_[static_cast<size_t>(i)].follow = -1;
      }
      // the captain on his way to the trophy (he left the authority a moment
      // ago; the medals skipped, from the lane), the others in their places
      const bool skipped = captainDone_ < 0.0f;
      if (captain_ >= 0) {
        Actor& c = actors_[static_cast<size_t>(captain_)];
        const Body& b = bodies_[static_cast<size_t>(captain_)];
        if (skipped || c.pathAt >= c.pathLen || b.floorY < pd::kHeight * 0.9f) captainToTrophy(false);
        c.mood = Mood::Still;
        c.due = Gesture::Count;
        bodies_[static_cast<size_t>(captain_)].act = Act::None;
      }
      for (int k = 0; k < others(); ++k) {
        const int i = procession_[static_cast<size_t>(k)];
        const at::Spot spot = at::rowSpot(k, others(), false);
        if (skipped || len(sub(bodies_[static_cast<size_t>(i)].pos, spot.at)) > 1.6f) toRow(k, true);
        actors_[static_cast<size_t>(i)].mood = Mood::Clap;
        actors_[static_cast<size_t>(i)].moodWait = 0.3f + rnd();
      }
      for (int e = 0; e < 2; ++e) {
        const int i = kAuthority1 + e;
        actors_[static_cast<size_t>(i)].face = e == 0 ? 0.9f : 0.75f;  // (to the trophy, half to the front)
        actors_[static_cast<size_t>(i)].mood = Mood::Clap;
        actors_[static_cast<size_t>(i)].moodWait = 0.8f + 0.6f * static_cast<float>(e);
      }
      holder_ = -1;
      heldFor_ = 0.0f;
      break;
    }
    case CeremonyStep::Suspense: {
      podium_ = true;
      giveAllMedals();
      if (captain_ >= 0) captainHolds(at::atTrophy(bodies_[static_cast<size_t>(captain_)].height));
      closeRow(0.35f);
      // everybody down on his knees' height, one after the other
      for (int i : procession_)
        if (i != captain_) {
          actors_[static_cast<size_t>(i)].mood = Mood::Still;
          afterwards(i, Gesture::Anticipate, 1e4f, 0.45f * rnd());
        }
      break;
    }
    case CeremonyStep::Lift:
      cheer_ = 0.0f;
      roared_ = false;
      // up with the trophy, all of them, and on the beat from then on
      for (int i : procession_)
        if (i != captain_) {
          actors_[static_cast<size_t>(i)].mood = Mood::Cheer;
          afterwards(i, Gesture::Jump, rnd() < 0.5f ? 2.0f * kBeat : 3.0f * kBeat, kBeat0 - 0.1f + 0.14f * rnd());
        }
      break;
    case CeremonyStep::Aerial:
      fireworks_ = 0.0f;
      if (confetti_ < 0.0f) confetti_ = 2.0f;
      if (jets_ < 0.0f) jets_ = 8.0f;  // (out by now)
      for (int i : procession_)
        if (i != captain_) {
          actors_[static_cast<size_t>(i)].mood = Mood::Cheer;
          if (bodies_[static_cast<size_t>(i)].act == Act::React) bodies_[static_cast<size_t>(i)].act = Act::None;
        }
      break;
    case CeremonyStep::Lap: {
      // (after a cut) at the champions' end, in front of their fans
      podium_ = true;
      giveAllMedals();
      for (int i : procession_) actors_[static_cast<size_t>(i)].on = true;
      onStageOnly(false);
      // (the podium is left behind: nobody stands on it now)
      podium_ = false;
      toFans(true);
      if (captain_ >= 0) captainHolds(bodies_[static_cast<size_t>(captain_)].pos);
      podium_ = true;
      flares_ = 0.0f;
      paper_ = 0.0f;
      bothEnds_ = false;
      break;
    }
    case CeremonyStep::Photo: {
      podium_ = true;
      giveAllMedals();
      if (confetti_ < 8.0f) confetti_ = 30.0f;  // (fallen: a carpet on the stage)
      for (int i : procession_) actors_[static_cast<size_t>(i)].on = true;
      onStageOnly(false);
      toPhoto();
      captainHolds(at::kPhotoCaptain);
      flash_ = 0.0f;
      break;
    }
    case CeremonyStep::Done: break;
  }
}

// ---------------------------------------------------------------------------
// The side the first moments are filmed from
// ---------------------------------------------------------------------------

// Whoever `counts` and could stand in front of a lens: where each one is,
// where he will have stopped and, if he is on his way somewhere, along it.
std::vector<Vector2> TitleCeremony::bystanders(const std::function<bool(int)>& counts) const {
  std::vector<Vector2> all;
  for (int i = 0; i < render::kSceneCast; ++i) {
    const Actor& a = actors_[static_cast<size_t>(i)];
    if (!a.on || !counts(i)) continue;
    const Body& b = bodies_[static_cast<size_t>(i)];
    Vector2 at = b.pos;
    all.push_back(at);
    auto along = [&](Vector2 to) {
      const float L = len(sub(to, at));
      for (float d = 1.0f; d < L; d += 1.0f) all.push_back(Vector2Lerp(at, to, d / L));
      all.push_back(to);
      at = to;
    };
    if (len(b.vel) > 0.5f) along(stopping(b));
    for (int k = a.pathAt; k < a.pathLen; ++k) along(a.path[static_cast<size_t>(k)]);
  }
  return all;
}

// The first of `angles` (from the way he faces, the best view first) with
// the fewest people in the way, at the start of the shot (the subject still
// coming to a stop, `now`) and at its end: from `near` to `far` metres,
// `drift` radians farther round him.
TitleCeremony::Side TitleCeremony::openSide(Vector2 now, Vector2 subject, float facing, const std::vector<Vector2>& people,
                                            std::initializer_list<float> angles, float near, float far, float drift) const {
  Side best;
  best.blocked = 1 << 20;
  for (const float a : angles) {
    const float way = a < 0.0f ? -1.0f : 1.0f;
    int n = 0;
    for (float s : {0.0f, 0.5f, 1.0f}) {
      const Vector2 lens = add(subject, mul(fromAngle(facing + a + way * drift * s), near + (far - near) * s));
      // (outside the boards or in a goal: as bad as somebody in the way)
      if (len(sub(insideBoards(lens), lens)) > 0.01f || inGoal(lens)) ++n;
      n += blockers(lens, s > 0.0f ? subject : now, people, 0.75f);
    }
    if (n < best.blocked) best = {wrapAngle(facing + a), way, n};
  }
  return best;
}

// The one of the beaten side to show: their captain (or best player), another
// if somebody hides him from everywhere.
void TitleCeremony::filmSorrow() {
  std::vector<int> who;
  for (int i = 0; i < render::kScenePlayers; ++i)
    if (actors_[static_cast<size_t>(i)].on && loser(i) && i != focusLoser_ && !cast_.keeper[static_cast<size_t>(i)]) who.push_back(i);
  std::stable_sort(who.begin(), who.end(), [&](int a, int b) { return cast_.rating[static_cast<size_t>(a)] > cast_.rating[static_cast<size_t>(b)]; });
  if (focusLoser_ >= 0) who.insert(who.begin(), focusLoser_);
  side_ = Side{};
  side_.blocked = 1 << 20;
  const float s = rnd() < 0.5f ? 1.0f : -1.0f;
  for (int i : who) {
    const Body& b = bodies_[static_cast<size_t>(i)];
    const Side o = openSide(b.pos, b.pos, b.facing, bystanders([i](int k) { return k != i; }), {0.4f * s, -0.4f * s, 0.65f * s, -0.65f * s, 0.95f * s, -0.95f * s, 1.25f * s, -1.25f * s},
                            kLoserNear, kLoserFar, kLoserDrift);
    if (o.blocked < side_.blocked) side_ = o, focusLoser_ = i;
    if (side_.blocked == 0) break;
  }
}

// Round the huddle, closing in on it.
Vector2 TitleCeremony::joyLens(float angle, float t) const {
  const float s = smooth(t / kStepLen[static_cast<int>(CeremonyStep::Joy)]);
  return add(huddle_, mul(fromAngle(angle + kHuddleTurn * t), kHuddleFar + (kHuddleNear - kHuddleFar) * s));
}

// The champions run into each other's arms (huddle). Filmed from the main
// stand's side; from another if the two in the middle hide each other from
// there, somebody stands in the way or a champion on his way runs past the
// lens.
void TitleCeremony::gather() {
  std::vector<int> who;
  std::vector<huddle::Runner> runners;
  std::vector<float> pace, wait;
  std::vector<Vector2> standing;
  for (int i = 0; i < render::kSceneCast; ++i) {
    Actor& a = actors_[static_cast<size_t>(i)];
    if (!a.on) continue;
    if (!winner(i)) {
      standing.push_back(bodies_[static_cast<size_t>(i)].pos);
      continue;
    }
    const bool player = i < render::kScenePlayers;
    who.push_back(i);
    runners.push_back({&bodies_[static_cast<size_t>(i)], player && !cast_.keeper[static_cast<size_t>(i)]});
    pace.push_back(player ? kRun * (0.85f + 0.2f * rnd()) : kJog * 1.15f);
    wait.push_back(player ? 0.1f * rnd() : 0.3f * rnd());
    a.mood = Mood::Joy;
  }
  const huddle::Pairs pairs = huddle::pairUp(runners, standing);
  huddle_ = pairs.centre;
  // the referee and his assistants walk to the middle, round the huddle
  for (int k = 0; k < render::kSceneOfficials; ++k) {
    const int i = kReferee + k;
    if (!actors_[static_cast<size_t>(i)].on) continue;
    const Vector2 from = bodies_[static_cast<size_t>(i)].pos;
    auto clear = [&](Vector2 p) {
      const Vector2 d = sub(p, huddle_);
      return len(d) < kHuddleRoom ? add(huddle_, mul(len(d) > 0.1f ? norm(d) : Vector2{0.0f, -1.0f}, kHuddleRoom)) : p;
    };
    const Vector2 to = clear(Vector2{-1.0f + 1.0f * k, -4.0f}), way = sub(to, from);
    walkTo(i, clear(from), kWalk, at::kFront, 0.5f + 0.5f * k);
    if (segmentDistance(huddle_, from, to) < kHuddleRoom - 0.3f && len(way) > 0.1f) {
      const Vector2 side{-way.y / len(way), way.x / len(way)};
      const float left = dot2(sub(from, huddle_), side);
      appendTo(i, add(huddle_, mul(side, (left < 0.0f ? -1.0f : 1.0f) * kHuddleRoom)));
    }
    appendTo(i, to);
  }
  // everybody's way, the lens on the side `lens` halfway through the shot
  auto send = [&](float lens) {
    const std::vector<huddle::Place> to = huddle::places(pairs, runners, standing, lens);
    for (size_t k = 0; k < who.size(); ++k) walkTo(who[k], to[k].at, pace[k], to[k].face, wait[k]);
    for (size_t k = 0; k < who.size(); ++k)
      if (pairs.partner[k] >= 0) actors_[static_cast<size_t>(who[k])].partner = who[static_cast<size_t>(pairs.partner[k])];
  };

  const std::vector<Vector2> others = bystanders([this](int i) { return !winner(i); });
  constexpr float kEvery = 0.25f;
  const size_t moments = static_cast<size_t>(kStepLen[static_cast<int>(CeremonyStep::Joy)] / kEvery) + 1;
  // how bad the shot is from there
  auto cost = [&](float angle) {
    float bad = 0.0f;
    for (size_t moment = 0; moment < moments; ++moment) {
      const Vector2 lens = joyLens(angle, kEvery * static_cast<float>(moment));
      if (len(sub(insideBoards(lens), lens)) > 0.01f || inGoal(lens)) bad += 1.0f;
      bad += static_cast<float>(blockers(lens, huddle_, others, 0.75f, 2.6f));
      bad += 0.5f * static_cast<float>(blockers(lens, huddle_, others, 0.6f, 0.4f));  // (one who stands close by, before the two)
      for (const Vector2& q : others) bad += len(sub(q, lens)) < 1.9f ? 1.0f : 0.0f;  // (somebody else's way past the lens)
      if (moment > 5 && pairs.first >= 0) {
        // (one of the two before the other)
        const Vector2 way = sub(runners[static_cast<size_t>(pairs.second)].body->pos, runners[static_cast<size_t>(pairs.first)].body->pos);
        const float in = dot2(norm(way), norm(sub(lens, huddle_)));
        bad += 0.25f * in * in;
      }
    }
    // where every champion will be, moment by moment (as move() takes him there)
    for (size_t g = 0; g < who.size(); ++g) {
      const Actor& a = actors_[static_cast<size_t>(who[g])];
      const bool middle = static_cast<int>(g) == pairs.first || static_cast<int>(g) == pairs.second;
      Vector2 p = runners[g].body->pos, v = runners[g].body->vel;
      int k = a.pathAt;
      constexpr int kSteps = 5;
      constexpr float dt = kEvery / kSteps;
      for (size_t moment = 0; moment < moments; ++moment) {
        const Vector2 lens = joyLens(angle, kEvery * static_cast<float>(moment));
        const float off = len(sub(p, lens));
        // (the ones already near the huddle belong to the picture; nobody
        // before the two in each other's arms)
        if (off < kPastLens || (off < 3.4f && blockers(lens, huddle_, std::span(&p, 1)) > 0)) bad += 1.0f;
        else if (!middle && moment > 7 && blockers(lens, huddle_, std::span(&p, 1), 0.7f, 0.6f) > 0) bad += 0.5f;
        for (int j = 0; j < kSteps; ++j) {
          Vector2 want{0.0f, 0.0f};
          if (kEvery * static_cast<float>(moment) + dt * static_cast<float>(j) >= a.wait && k < a.pathLen) {
            const Vector2 d = sub(a.path[static_cast<size_t>(k)], p);
            const float L = len(d);
            const bool last = k == a.pathLen - 1;
            if (L < (last ? 0.05f : 0.45f)) ++k;
            else want = mul(d, (last ? lastPace(a.speed, L, a.partner >= 0) : a.speed) / L);
          }
          v = eased(v, want, dt);
          p = add(p, mul(v, dt));
        }
      }
    }
    return bad;
  };
  const float base = 1.1f + 0.9f * rnd(), turned = 0.5f * kHuddleTurn * kStepLen[static_cast<int>(CeremonyStep::Joy)];
  float least = 1e9f;
  for (int k = 0; k < 24; ++k) {
    const float off = (k % 2 == 0 ? 1.0f : -1.0f) * static_cast<float>((k + 1) / 2) * (2.0f * PI / 24.0f);
    send(base + off + turned);
    const float bad = cost(base + off) + 0.3f * std::fabs(off);
    if (bad < least) least = bad, orbit_ = base + off;
  }
  send(orbit_ + turned);
}

// Two who run to each other open their arms to each other over the last
// steps, and stay in them for a while.
void TitleCeremony::openArms() {
  auto toGo = [&](int k) {
    const Actor& a = actors_[static_cast<size_t>(k)];
    return a.pathLen > 0 ? len(sub(a.path[static_cast<size_t>(a.pathLen - 1)], bodies_[static_cast<size_t>(k)].pos)) : 0.0f;
  };
  for (int i = 0; i < render::kSceneCast; ++i) {
    const int j = actors_[static_cast<size_t>(i)].partner;
    if (j < i || !actors_[static_cast<size_t>(i)].on || !actors_[static_cast<size_t>(j)].on || actors_[static_cast<size_t>(j)].partner != i) continue;
    const Body &b = bodies_[static_cast<size_t>(i)], &m = bodies_[static_cast<size_t>(j)];
    const Vector2 way = sub(m.pos, b.pos);
    const float L = len(way), closing = std::max(0.0f, dot2(sub(b.vel, m.vel), norm(way)));
    // (sooner at a run: as far as they need to slow down)
    const float from = std::max(kOpenArms, match::hug::gap(b, m) + closing * closing / (4.0f * kEasing));
    if (L > from || toGo(i) > 0.5f * from + 0.6f || toGo(j) > 0.5f * from + 0.6f) continue;
    if (actors_[static_cast<size_t>(i)].wait > 0.0f || actors_[static_cast<size_t>(j)].wait > 0.0f) continue;
    const float dur = kInArms + 0.5f * L + 0.5f * rnd();
    gesture(i, Gesture::Hug, dur);
    gesture(j, Gesture::Hug, dur);
    bodies_[static_cast<size_t>(i)].mate = j;
    bodies_[static_cast<size_t>(j)].mate = i;
    for (int k : {i, j}) actors_[static_cast<size_t>(k)].partner = -1;
  }
}

void TitleCeremony::letGo(int i) {
  Body& b = bodies_[static_cast<size_t>(i)];
  const int j = b.mate;
  b.mate = -1;
  if (b.act == Act::Celebrate && gestureOf(b.actParam) == Gesture::Hug) b.act = Act::None, b.actTime = 0.0f;
  if (j >= 0 && bodies_[static_cast<size_t>(j)].mate == i) letGo(j);
}

// Out of each other's arms, a step back each, still looking at each other.
void TitleCeremony::stepBack(int i) {
  const int j = bodies_[static_cast<size_t>(i)].mate;
  letGo(i);
  const Vector2 p = bodies_[static_cast<size_t>(i)].pos, way = mul(norm(sub(p, bodies_[static_cast<size_t>(j)].pos)), 0.35f);
  walkTo(i, add(p, way), 0.24f, kNoFace + 1.0f, 0.0f, false);
  walkTo(j, sub(bodies_[static_cast<size_t>(j)].pos, way), 0.24f, kNoFace + 1.0f, 0.0f, false);
  actors_[static_cast<size_t>(i)].moodWait = 1.3f + 0.5f * rnd();
  actors_[static_cast<size_t>(j)].moodWait = 1.3f + 0.5f * rnd();
}

// The stage without the beaten side; `others`: the authorities and the
// referees still at their places by it.
void TitleCeremony::onStageOnly(bool others) {
  for (int i = 0; i < render::kSceneCast; ++i) {
    Actor& a = actors_[static_cast<size_t>(i)];
    const bool official = i >= kReferee && i < kExtras, authority = i == kAuthority1 || i == kAuthority2;
    if (loser(i)) a.on = false;
    if ((official || authority) && !others) a.on = false;
    if (official && a.on) {
      const Vector2 spot = at::officialSpot(i - kReferee);
      if (len(sub(bodies_[static_cast<size_t>(i)].pos, spot)) > 1.2f) place(i, spot, at::kOfficialFace);
      a.vanish = false;
      if (a.mood != Mood::Clap) a.mood = Mood::Clap, a.moodWait = 0.5f + rnd();
    }
  }
}

// The captain at `where` with his hands on the trophy (hold), at once.
void TitleCeremony::captainHolds(Vector2 where) {
  if (captain_ < 0) return;
  Body& b = bodies_[static_cast<size_t>(captain_)];
  Actor& a = actors_[static_cast<size_t>(captain_)];
  if (len(sub(b.pos, where)) > 0.15f) place(captain_, where, at::kFront);
  if (step_ != CeremonyStep::Lap) a.pathLen = a.pathAt = 0, a.face = at::kFront;
  a.mood = Mood::Still;
  a.due = Gesture::Count;
  if (holder_ == captain_ && b.act == Act::Celebrate && gestureOf(b.actParam) == Gesture::Trophy) return;
  holder_ = captain_;
  gesture(captain_, Gesture::Trophy, 1e4f);
  b.actTime = 1.0f;
}

void TitleCeremony::next() {
  if (!started_ || step_ == CeremonyStep::Done) return;
  advanceStep();
}

void TitleCeremony::skip() {
  if (!started_) return;
  step_ = CeremonyStep::Done;
  // (its last picture stays behind the summary: everybody still)
  for (int i = 0; i < render::kSceneCast; ++i) {
    Body& b = bodies_[static_cast<size_t>(i)];
    b.vel = {0.0f, 0.0f};
    b.turn = 0.0f;
    const Gesture g = gestureOf(b.actParam);
    const bool held = b.act == Act::Celebrate && g == Gesture::Trophy;
    const bool kneel = b.act == Act::React && g == Gesture::PhotoKneel;
    if (!held && !kneel) b.act = Act::None;
  }
}

void TitleCeremony::jumpTo(CeremonyStep s) {
  if (!started_) return;
  while (step_ != CeremonyStep::Done && step_ < s) advanceStep();
}

void TitleCeremony::advanceStep() {
  const int k = static_cast<int>(step_) + 1;
  if (k >= kCeremonySteps) {
    step_ = CeremonyStep::Done;
    return;
  }
  enter(static_cast<CeremonyStep>(k));
}

void TitleCeremony::update(float dt, render::CrowdMoodTracker& crowd) {
  if (!started_ || step_ == CeremonyStep::Done) return;
  dt = std::clamp(dt, 0.0f, 0.1f);
  stepTime_ += dt;
  time_ += dt;
  const float t = stepTime_;
  const int champ = cast_.champion, beaten = 1 - champ;
  // what happens at its moments
  switch (step_) {
    case CeremonyStep::Whistle:
      if (!roared_ && t > 0.25f) {
        roared_ = true;
        crowd.shout(render::CrowdShout::GoalRoar, champ, 0.95f);
        crowd.shout(render::CrowdShout::Groan, beaten, 0.6f);
      }
      if (t > 1.9f && bodies_[kReferee].act == Act::None) gesture(kReferee, Gesture::Point, 1.4f, Vector2{0.0f, -1.0f});
      break;
    case CeremonyStep::Preparation:
    case CeremonyStep::Medals:
      if (step_ == CeremonyStep::Medals) {
        updateMedals(dt);
        if (!compressed_ && t > 9.0f) {
          compressMedals();
          shotId_ = -1;
        }
        if (captainDone_ >= 0.0f && t - captainDone_ > 1.6f) {
          crowd.shout(render::CrowdShout::Applause, champ, 0.8f);
          advanceStep();
          return;
        }
      }
      break;
    case CeremonyStep::Trophy: {
      if (captain_ < 0) break;
      const Body& b = bodies_[static_cast<size_t>(captain_)];
      if (holder_ < 0) {
        // at the trophy, about to face it: his hands go to it
        if (!arrived(captain_) || std::fabs(wrapAngle(b.facing - at::kFront)) > 0.9f) break;
        holder_ = captain_;
        heldFor_ = 0.0f;
        gesture(captain_, Gesture::Trophy, 1e4f);
        crowd.shout(render::CrowdShout::Cheer, champ, 0.6f);
        break;
      }
      const float s = heldFor_, was = s - dt;
      if (s > 0.35f && was <= 0.35f) closeRow(1e9f);
      if (s > 1.35f && was <= 1.35f) crowd.shout(render::CrowdShout::Cheer, champ, 0.8f);  // (the kiss)
      // to one side with it, to the other, to the front again
      actors_[static_cast<size_t>(captain_)].face =
          at::kFront + 0.42f * std::sin(2.0f * PI * smooth((s - kKissed - 0.35f) / (kShown - kKissed - 0.35f)));
      if (s > kDelivered) {
        advanceStep();
        return;
      }
      break;
    }
    case CeremonyStep::Lift:
      if (t > 0.35f && jets_ < 0.0f) jets_ = 0.0f;
      if (t > 0.42f && confetti_ < 0.0f) confetti_ = 0.0f;
      if (!roared_ && t > 0.42f) {
        roared_ = true;
        crowd.shout(render::CrowdShout::GoalRoar, champ, 1.0f);
      }
      break;
    case CeremonyStep::Lap:
      if (t > 0.6f && t - dt <= 0.6f) crowd.shout(render::CrowdShout::Cheer, champ, 0.9f);
      break;
    case CeremonyStep::Photo: {
      // a moment for the picture, then the arms up
      if (t > 1.3f && t - dt <= 1.3f) {
        for (int i : procession_)
          if (i != captain_ && bodies_[static_cast<size_t>(i)].act == Act::None) afterwards(i, Gesture::ArmsUp, 6.0f, 0.35f * rnd());
      }
      // the flashes of the photographers
      // (never more than two a second: they light the whole picture)
      flash_ = std::max(0.0f, flash_ - dt * 7.0f);
      for (float at : {1.95f, 2.55f, 3.05f, 3.8f, 4.35f, 5.1f})
        if (t > at && t - dt <= at) flash_ = 1.0f;
      break;
    }
    default: break;
  }
  if (confetti_ >= 0.0f) confetti_ += dt;
  if (jets_ >= 0.0f) jets_ += dt;
  if (fireworks_ >= 0.0f) fireworks_ += dt;
  if (holder_ >= 0) heldFor_ += dt;
  if (flares_ >= 0.0f) flares_ += dt;
  if (paper_ >= 0.0f) paper_ += dt;
  if (step_ >= CeremonyStep::Lift) cheer_ += dt;
  // everybody moves and gestures
  openArms();
  for (int i = 0; i < render::kSceneCast; ++i) {
    move(i, dt);
    animate(i, dt);
  }
  // the crowd: the champions' fans on their feet, the others quiet
  const bool lifted = step_ >= CeremonyStep::Lift;
  const bool tense = step_ == CeremonyStep::Suspense;
  // (the moment before the lift: the arms down, clapping, fists shaken)
  joy_ += ((tense ? 0.06f : (lifted ? 1.0f : 0.85f)) - joy_) * (1.0f - std::exp(-(lifted ? 9.0f : 5.0f) * dt));
  crowd.hold(champ, joy_, 0.0f, tense ? 0.95f : (lifted ? 0.8f : 0.4f));
  crowd.hold(beaten, 0.0f, step_ <= CeremonyStep::Preparation ? 0.85f : 0.45f, 0.0f);
  if (stepTime_ >= stepLength()) advanceStep();
}

// ---------------------------------------------------------------------------
// The scene, the camera, the HUD
// ---------------------------------------------------------------------------

void TitleCeremony::fillFrame(render::SceneFrame& f) const {
  for (int i = 0; i < render::kScenePlayers; ++i) {
    f.players[static_cast<size_t>(i)] = bodies_[static_cast<size_t>(i)];
    f.active[static_cast<size_t>(i)] = actors_[static_cast<size_t>(i)].on;
  }
  bool officials = false;
  for (int k = 0; k < render::kSceneOfficials; ++k) {
    f.officials[static_cast<size_t>(k)] = bodies_[static_cast<size_t>(kReferee + k)];
    officials = officials || actors_[static_cast<size_t>(kReferee + k)].on;
  }
  // (the officials are shown together: the ones already in the tunnel wait deep in it)
  for (int k = 0; k < render::kSceneOfficials; ++k)
    if (!actors_[static_cast<size_t>(kReferee + k)].on) f.officials[static_cast<size_t>(k)].pos = Vector2{0.0f, tunnel_.z - 6.0f};
  f.officialsVisible = officials;
  for (int e = 0; e < render::kSceneExtras; ++e) {
    f.extras[static_cast<size_t>(e)] = bodies_[static_cast<size_t>(kExtras + e)];
    f.extrasActive[static_cast<size_t>(e)] = actors_[static_cast<size_t>(kExtras + e)].on;
  }
  f.ball = ball_;
  f.ballVisible = ballShown_;
  f.controlled = f.passTarget = -1;
  f.showAim = f.freeKickAim = f.penaltyRing = f.penaltyAim = false;
  f.aimPathCount = 0;
  f.tunnelGateOpen = true;
  render::CeremonyFrame& c = f.ceremony;
  c.podium = podium_;
  // (the plinth is taken away once the trophy has been lifted: not in the photo)
  c.plinth = podium_ && step_ < CeremonyStep::Lap;
  c.ribbons = render::CeremonyFrame::Ribbons::Champions;
  c.holder = holder_;
  if (holder_ >= 0) {
    const Hold h = hold();
    c.grab = h.grab;
    c.gripHeight = h.grip.y;
    c.tilt = h.tilt;
    // his hands on it: the middle between them, in the frame of the pose
    Body& b = f.players[static_cast<size_t>(holder_)];
    b.holdFrom = Vector3Scale(h.hands, 1.0f / hold::bodyScale(b.height));
    b.actDir = {h.grip.x, h.bow};
    b.actSpeed = h.knees;
  }
  c.parade = true;
  c.gaze = {};
  fillGaze(c);
  for (int i = 0; i < render::kSceneCast; ++i) c.placed[static_cast<size_t>(i)] = placed_[static_cast<size_t>(i)];
  for (int i = 0; i < render::kSceneCast; ++i) c.medal[static_cast<size_t>(i)] = medal_[static_cast<size_t>(i)];
  c.confettiAge = confetti_;
  c.jetsAge = jets_;
  c.fireworksAge = fireworks_;
  c.flaresAge = flares_;
  c.paperAge = paper_;
  c.fansSide = cast_.champion;
  c.bothEnds = bothEnds_;
  c.flash = step_ == CeremonyStep::Photo ? flash_ : 0.0f;
  c.colors = {cast_.primary, cast_.secondary, Color{255, 255, 255, 255}};
}

void TitleCeremony::driveCamera(render::MatchCamera& cam, float dt) {
  if (!started_ || step_ == CeremonyStep::Done) return;
  const float t = stepTime_;
  int shot = static_cast<int>(step_) * 10;
  Vector3 pos{0, 10, 20}, target{0, 0, 0};
  float fov = 40.0f, rate = 3.0f;
  // the lens: what is in focus, half the depth that stays sharp round it,
  // how fast it blurs beyond and how much (0: everything sharp)
  Vector3 focus{0, 0, 0};
  float sharp = 1.0f, ramp = 8.0f, blur = 0.0f;
  auto bodyAt = [&](int i, float y) {
    const Body& b = bodies_[static_cast<size_t>(std::clamp(i, 0, render::kSceneCast - 1))];
    return Vector3{b.pos.x, b.floorY + y, b.pos.y};
  };
  switch (step_) {
    case CeremonyStep::Whistle: {
      // the referee, a slow push in; kept in the middle while he runs to a stop
      pos = v3(add(whistleAt_, mul(fromAngle(side_.angle), kRefereeFar + (kRefereeNear - kRefereeFar) * smooth(t / 3.0f))), 1.65f);
      target = bodyAt(kReferee, 1.5f);
      fov = 36.0f;
      rate = 9.0f;
      break;
    }
    case CeremonyStep::Joy: {
      // round the huddle
      pos = v3(joyLens(orbit_, t), 2.2f - 0.35f * smooth(t / 6.0f));
      target = {huddle_.x, 1.25f, huddle_.y};
      fov = 40.0f;
      rate = 2.5f;
      break;
    }
    case CeremonyStep::Sorrow: {
      const int i = focusLoser_ >= 0 ? focusLoser_ : 0;
      const Body& b = bodies_[static_cast<size_t>(i)];
      // in front of him, low (his head is down), a little to the side
      const float s = smooth(t / 5.0f);
      pos = v3(add(b.pos, mul(fromAngle(side_.angle + kLoserDrift * side_.drift * s), kLoserNear + (kLoserFar - kLoserNear) * s)), 1.12f);
      target = bodyAt(i, 1.42f);
      fov = 32.0f;
      rate = 2.0f;
      break;
    }
    case CeremonyStep::Fans: {
      const int s = cast_.champion;
      const Vector3 c = fans_[static_cast<size_t>(s)];
      const Vector2 F = fanFront_[static_cast<size_t>(s)], u = fanDir_[static_cast<size_t>(s)];
      const Vector2 side{-u.y, u.x};
      const Vector2 at = add(sub(F, mul(u, 9.0f)), mul(side, -4.0f + 8.0f * smooth(t / 5.0f)));
      pos = v3(at, 2.4f);
      target = {c.x - u.x * 2.0f, c.y + 2.5f, c.z - u.y * 2.0f};
      fov = 46.0f;
      rate = 2.0f;
      break;
    }
    case CeremonyStep::Preparation: {
      // the stage and its arch from high on the right, coming down to it
      const float k = smooth(t / 6.0f);
      pos = {10.5f - 6.5f * k, 8.2f - 4.8f * k, -12.5f - 2.5f * k};
      target = {-0.6f + 0.6f * k, 1.6f + 0.5f * k, -28.6f};
      fov = 44.0f - 4.0f * k;
      rate = 2.0f;
      break;
    }
    case CeremonyStep::Medals: {
      const Vector3 spot{0.5f * (at::kMedalSpot.x + at::kAuthority1.x), pd::kHeight + 1.45f, at::kMedalSpot.y};
      if (!compressed_ && t < 4.0f) {
        shot += 1;  // the stage from the front on the left, the champions coming up
        pos = {-9.5f + 1.2f * smooth(t / 4.5f), 3.0f, -19.0f};
        target = {-4.2f, 1.45f, -28.3f};
        fov = 40.0f;
      } else if (!compressed_) {
        shot += 2;  // the medal put round the neck, both from the side
        pos = {-4.9f + 0.25f * smooth((t - 4.0f) / 5.0f), 1.8f, -24.7f};
        target = {spot.x, spot.y - 0.1f, spot.z};
        fov = 30.0f;
        focus = spot, sharp = 0.9f, ramp = 5.0f, blur = 0.75f;
      } else {
        shot += 3;  // the last ones and the captain, past the trophy that waits for him
        pos = {1.3f, 1.85f, -25.6f};
        target = {spot.x + 0.2f, 1.6f, spot.z};
        fov = 34.0f;
        focus = captain_ >= 0 && hasMedal(captain_) ? faceOf(captain_) : spot, sharp = 1.1f, ramp = 4.0f, blur = 0.8f;
      }
      rate = 2.0f;
      break;
    }
    case CeremonyStep::Trophy: {
      const float h = cast_.trophy.height, top = pd::kHeight + pd::kPlinthHeight;
      const Vector3 captain = faceOf(captain_);
      if (holder_ < 0 || heldFor_ < 0.5f) {
        // the trophy on its pedestal, as much of the picture whatever its
        // size, the captain coming up behind it; then the lens goes to him
        shot += 1;
        const float d = 2.45f, k = smooth(t / 3.6f), a = 0.12f + 0.42f * k;
        const Vector3 cup{0.0f, top + 0.5f * h, pd::kPlinth.y};
        pos = {d * std::sin(a), top + 0.5f, pd::kPlinth.y + d * std::cos(a)};
        target = {0.17f * k, cup.y, cup.z};
        fov = 2.0f * std::atan(0.5f * h / 0.52f / d) * RAD2DEG;
        const float to = holder_ >= 0 ? 1.0f : smooth((1.2f - std::fabs(captain.x)) / 0.9f);
        focus = Vector3Lerp(cup, captain, to), sharp = 0.3f, ramp = 3.2f, blur = 0.9f;
      } else {
        // beside them, at the height of his face: the kiss, the trophy
        // shown to both sides
        shot += 2;
        const float a = 1.03f - 0.08f * smooth((heldFor_ - 0.5f) / 5.0f);
        pos = {2.85f * std::sin(a), 1.98f, -27.65f + 2.85f * std::cos(a)};
        target = {0.02f, 1.84f, -27.65f};
        fov = 29.0f;
        focus = captain, sharp = 0.6f, ramp = 4.0f, blur = 0.8f;
      }
      rate = 2.0f;
      break;
    }
    case CeremonyStep::Suspense: {
      if (t < kSuspense - 0.7f) {
        // his hands on the base, everybody crouched round him
        const float k = smooth(t / kSuspense);
        pos = {3.3f - 0.6f * k, 1.45f, -24.6f + 0.2f * k};
        target = {0.0f, 1.55f, -27.9f};
        fov = 33.0f;
        rate = 1.5f;
        focus = captain_ >= 0 ? faceOf(captain_) : target, sharp = 1.6f, ramp = 6.0f, blur = 0.6f;
        break;
      }
      [[fallthrough]];  // from in front already, as he goes up with it
    }
    case CeremonyStep::Lift: {
      const float up = step_ == CeremonyStep::Lift ? t : t - kSuspense;
      shot = static_cast<int>(CeremonyStep::Lift) * 10;
      if (up < 2.7f) {
        // straight in front, at the height of their eyes: the trophy goes up
        // inside the arch, the jets behind it
        // (from the side he stands on: until then his face beside it)
        pos = {-0.5f, 2.5f, -22.1f - 0.3f * smooth(up / 2.7f)};
        target = {0.0f, 2.6f, -28.2f};
        fov = 36.0f;
        rate = 1.5f;
      } else if (up < 5.5f) {
        // close, from the side: the captain and the trophy
        shot += 1;
        pos = {2.0f - 0.3f * smooth((up - 2.7f) / 2.8f), 1.35f, -24.3f};
        target = {0.0f, 2.5f, -27.9f};
        fov = 34.0f;
        focus = captain_ >= 0 ? faceOf(captain_) : target, sharp = 1.1f, ramp = 9.0f, blur = 0.55f;
      } else {
        // wide, from a crane: all of them, the confetti coming down
        shot += 2;
        const float k = smooth((up - 5.5f) / 3.0f);
        pos = {-6.0f + 3.4f * k, 3.9f - 0.6f * k, -18.6f + 0.8f * k};
        target = {0.0f, 2.3f, -28.6f};
        fov = 40.0f;
        rate = 2.0f;
      }
      break;
    }
    case CeremonyStep::Aerial: {
      // from the blimp, far and high over the main stand's side (high enough
      // to see the stage over the near roof): first down into the lit bowl,
      // then up to the fireworks bursting over the far roof, the night sky
      const float s = smooth(t / kStepLen[static_cast<int>(CeremonyStep::Aerial)]);
      const float d = std::max(bowlHalf_.x, bowlHalf_.y) + 80.0f;
      const float a = 1.02f + 0.045f * t;
      pos = {std::cos(a) * d, 0.72f * d - 8.0f * s, std::sin(a) * d * 0.96f};
      target = Vector3Lerp(Vector3{0.0f, 2.0f, pd::kZ + 4.0f}, Vector3{0.0f, bowlRoof_ + 12.0f, -0.75f * bowlHalf_.y}, s);
      fov = 34.0f + 8.0f * s;
      rate = 2.0f;
      break;
    }
    case CeremonyStep::Lap: {
      const int s = cast_.champion;
      const Vector2 u = fanDir_[static_cast<size_t>(s)];
      const Vector2 side{-u.y, u.x};
      const Vector2 cap = captain_ >= 0 ? bodies_[static_cast<size_t>(captain_)].pos : fanFront_[static_cast<size_t>(s)];
      if (t < 4.6f) {
        shot += 1;  // behind them: the trophy up to the stand
        pos = v3(add(sub(cap, mul(u, 7.5f)), mul(side, 1.5f)), 1.75f);
        target = {cap.x + u.x * 4.0f, 3.2f, cap.y + u.y * 4.0f};
        fov = 46.0f;
      } else {
        shot += 2;  // from the side, clear of the others: the captain in profile, the fans beyond
        pos = v3(add(cap, add(mul(side, 7.6f), mul(u, 0.6f))), 1.3f);
        target = bodyAt(captain_, 1.9f);
        fov = 34.0f;
      }
      rate = 2.2f;
      break;
    }
    case CeremonyStep::Photo: {
      // the photographers': the team under the whole arch, a slow push in
      const float k = smooth(t / 5.0f);
      pos = {0.0f, 2.0f, -19.2f - 2.0f * k};
      target = {0.0f, 2.35f - 0.1f * k, -28.9f};
      fov = 36.0f;
      rate = 1.2f;
      break;
    }
    case CeremonyStep::Done: return;
  }
  const bool cut = shot != shotId_;
  shotId_ = shot;
  cam.shot(pos, target, fov, cut ? 0.0f : rate, dt);
  const float far = Vector3Distance(cam.camera().position, focus);
  focus_ = cut || blur_ <= 0.0f ? far : focus_ + (far - focus_) * (1.0f - std::exp(-5.0f * dt));
  blur_ = blur, sharp_ = sharp, ramp_ = ramp;
}

render::DofParams TitleCeremony::dof() const {
  render::DofParams d;
  d.on = started_ && step_ != CeremonyStep::Done && blur_ > 0.01f;
  d.focus = focus_;
  d.range = sharp_;
  d.ramp = ramp_;
  d.strength = blur_;
  return d;
}

CeremonyCaption TitleCeremony::caption() const {
  CeremonyCaption c;
  if (!started_ || step_ == CeremonyStep::Done) return c;
  const float t = stepTime_, L = stepLength();
  auto fadeFor = [&](float from, float to) {
    return std::min(std::clamp((t - from) / 0.4f, 0.0f, 1.0f), std::clamp((to - t) / 0.4f, 0.0f, 1.0f));
  };
  const std::string champion = cast_.champion == 0 ? cast_.homeName : cast_.awayName;
  switch (step_) {
    case CeremonyStep::Whistle:
      c.on = true;
      c.title = "FIM DE JOGO";
      c.subtitle = str::fmt("%s %d x %d %s", cast_.homeName.c_str(), cast_.homeGoals, cast_.awayGoals, cast_.awayName.c_str());
      c.note = cast_.decidedBy;
      c.fade = fadeFor(0.3f, L + 10.0f);
      break;
    case CeremonyStep::Joy:
      c.on = true;
      c.title = utf8::upper(champion) + " É CAMPEÃO!";
      c.subtitle = cast_.competition;
      c.note = cast_.decidedBy;
      c.fade = fadeFor(-1.0f, 4.6f);
      break;
    case CeremonyStep::Preparation:
      c.on = true;
      c.title = "CERIMÔNIA DE PREMIAÇÃO";
      c.subtitle = cast_.competition;
      c.fade = fadeFor(0.8f, L - 0.2f);
      break;
    case CeremonyStep::Medals:
      c.on = true;
      c.title = "ENTREGA DAS MEDALHAS";
      c.subtitle = champion;
      c.fade = fadeFor(0.4f, 3.9f);
      break;
    case CeremonyStep::Trophy: {
      // who takes it, as he does
      if (captain_ < 0 || captain_ >= render::kScenePlayers || holder_ < 0) break;
      const size_t k = static_cast<size_t>(captain_);
      const float s = heldFor_;
      c.on = true;
      c.title = "ENTREGA DO TROFÉU";
      c.subtitle = cast_.names[k].empty() ? champion : cast_.names[k];
      c.note = cast_.names[k].empty() ? "" : (cast_.captainRank[k] > 0 ? "Capitão  ·  " + champion : champion);
      c.fade = std::min(std::clamp((s - 0.6f) / 0.4f, 0.0f, 1.0f), std::clamp((4.6f - s) / 0.4f, 0.0f, 1.0f));
      break;
    }
    default: break;
  }
  if (c.fade <= 0.0f) c.on = false;
  return c;
}

float TitleCeremony::flash() const { return started_ && step_ == CeremonyStep::Photo ? flash_ * 0.4f : 0.0f; }

}  // namespace rsf::matchday
