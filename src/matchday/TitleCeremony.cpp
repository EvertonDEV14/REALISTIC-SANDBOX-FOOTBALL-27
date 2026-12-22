#include "matchday/TitleCeremony.hpp"

#include <algorithm>
#include <cmath>

#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "match/MatchTypes.hpp"
#include "render/CrowdMood.hpp"
#include "render/StadiumModel.hpp"

namespace rsf::matchday {

using namespace rsf::match;
namespace pd = render::podium;

namespace {

constexpr float kWalk = 1.35f, kJog = 2.7f, kRun = 4.3f;
constexpr float kFront = PI * 0.5f;   // facing +z: the main stand, the cameras
constexpr float kBack = -PI * 0.5f;   // facing -z
constexpr float kNoFace = 7.0f;       // (Actor::face above it: none)
constexpr int kExtras = render::kSceneFigures;  // the first extra's scene index
constexpr int kAuthority1 = kExtras + render::kExtraAuthority, kAuthority2 = kAuthority1 + 1;
constexpr int kReferee = render::kScenePlayers;

// The stage (render/Ceremony.hpp): the procession walks along it from the
// steps on the left, stops at the first authority for the medal, goes on
// to the right and waits at the back; the trophy is on its plinth at the
// front in the middle.
constexpr float kLineZ = -28.15f;
constexpr Vector2 kMedalSpot{-2.6f, kLineZ};
constexpr Vector2 kAuthoritySpot1{-2.6f, -29.05f};
constexpr Vector2 kAuthoritySpot2{-1.45f, -29.05f};
constexpr Vector2 kAside1{-4.6f, -29.35f}, kAside2{-5.35f, -28.65f};
constexpr Vector2 kStepsFoot{-7.95f, kLineZ};   // on the grass, at the foot of the steps
constexpr Vector2 kStepsTop{-5.6f, kLineZ};     // up on the stage
constexpr Vector2 kBehindPlinth{0.0f, pd::kPlinth.y - 0.72f};
constexpr float kQueueX0 = -8.75f, kQueueGap = 0.92f;
// the box walkers keep out of (the stage, its steps and the backdrop)
constexpr float kBoxX = pd::kHalfLength + pd::kSteps + 1.2f;
constexpr float kBoxZ0 = pd::kBackdropZ - 0.9f, kBoxZ1 = pd::kFront + 1.0f;

constexpr float kStepLen[kCeremonySteps] = {
    3.4f,   // Whistle
    6.0f,   // Joy
    5.0f,   // Sorrow
    5.0f,   // Fans
    6.0f,   // Preparation
    30.0f,  // Medals (ends with the captain's medal; at most this)
    5.4f,   // Trophy
    2.6f,   // Suspense
    6.6f,   // Lift
    7.0f,   // Aerial
    9.0f,   // Lap
    6.8f,   // Photo
};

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

bool inBox(Vector2 p) { return std::fabs(p.x) < kBoxX && p.y > kBoxZ0 && p.y < kBoxZ1; }

// Whether the segment a-b crosses the box (slabs).
bool crossesBox(Vector2 a, Vector2 b) {
  float t0 = 0.0f, t1 = 1.0f;
  const float lo[2] = {-kBoxX, kBoxZ0}, hi[2] = {kBoxX, kBoxZ1};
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
  const float dl = p.x + kBoxX, dr = kBoxX - p.x, db = p.y - kBoxZ0, df = kBoxZ1 - p.y;
  const float m = std::min(std::min(dl, dr), std::min(db, df));
  if (m == dl) return {-kBoxX - 0.2f, p.y};
  if (m == dr) return {kBoxX + 0.2f, p.y};
  if (m == db) return {p.x, kBoxZ0 - 0.2f};
  return {p.x, kBoxZ1 + 0.2f};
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
  b.turn = b.lean = b.lookTurn = 0.0f;
  b.floorY = podium_ ? pd::floorAt(at) : 0.0f;
  a.pathLen = a.pathAt = 0;
  a.face = facing;
  a.wait = 0.0f;
}

void TitleCeremony::walkTo(int i, Vector2 goal, float speed, float face, float wait, bool around) {
  Actor& a = actors_[static_cast<size_t>(i)];
  a.pathLen = a.pathAt = 0;
  a.speed = speed;
  a.face = face;
  a.wait = wait;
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
    const Vector2 corners[4] = {{-kBoxX - 0.3f, kBoxZ1 + 0.3f}, {kBoxX + 0.3f, kBoxZ1 + 0.3f}, {-kBoxX - 0.3f, kBoxZ0 - 0.3f},
                                {kBoxX + 0.3f, kBoxZ0 - 0.3f}};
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
  const bool celebrate = g == Gesture::KneeSlide || g == Gesture::Point || g == Gesture::Jump || g == Gesture::ArmsOpen ||
                         g == Gesture::Hug || g == Gesture::ArmsUp || g == Gesture::Applaud || g == Gesture::BadgeKiss ||
                         g == Gesture::CupEar || g == Gesture::Shush || g == Gesture::SkyPoint || g == Gesture::Trophy;
  b.act = celebrate ? Act::Celebrate : Act::React;
  b.actParam = gestureParam(g);
  b.actTime = 0.0f;
  b.actDur = dur;
  b.actDir = len(dir) > 1e-3f ? dir : Vector2{1.0f, 0.0f};
  b.actSpeed = g == Gesture::Trophy ? lift_ : 0.0f;
  b.holdingBall = b.hasBall = false;
}

void TitleCeremony::move(int i, float dt) {
  Actor& a = actors_[static_cast<size_t>(i)];
  Body& b = bodies_[static_cast<size_t>(i)];
  if (!a.on) return;
  Vector2 want{0.0f, 0.0f};
  bool last = false;
  if (a.wait > 0.0f) {
    a.wait -= dt;
  } else if (a.pathAt < a.pathLen) {
    const Vector2 goal = a.path[static_cast<size_t>(a.pathAt)];
    const Vector2 d = sub(goal, b.pos);
    const float L = len(d);
    last = a.pathAt == a.pathLen - 1;
    if (L < (last ? 0.05f : 0.45f)) {
      ++a.pathAt;
      if (a.pathAt >= a.pathLen && a.vanish) {
        a.on = false;
        return;
      }
    } else {
      float sp = last ? std::min(a.speed, std::max(0.3f, L * 1.5f)) : a.speed;
      want = mul(d, sp / L);
      // a procession: no closer than the gap to the one ahead
      if (a.follow >= 0 && actors_[static_cast<size_t>(a.follow)].on) {
        const Vector2 ahead = sub(bodies_[static_cast<size_t>(a.follow)].pos, b.pos);
        const float dl = len(ahead);
        if (dl < kQueueGap * 1.05f && dot2(ahead, want) > 0.0f)
          want = mul(want, std::clamp((dl - kQueueGap * 0.82f) / (kQueueGap * 0.23f), 0.0f, 1.0f));
      }
    }
  }
  // accelerating and braking like a walker (no sliding stops)
  const Vector2 dv = sub(want, b.vel);
  const float maxDv = (len(want) > 0.01f ? 3.6f : 4.5f) * dt, dvl = len(dv);
  b.vel = dvl > maxDv ? add(b.vel, mul(dv, maxDv / dvl)) : want;
  b.pos = add(b.pos, mul(b.vel, dt));
  const float sp = len(b.vel);
  float target = b.facing;
  if (sp > 0.25f) target = angleOf(b.vel);
  else if (a.face < kNoFace && a.pathAt >= a.pathLen) target = a.face;
  const float rate = sp > 0.25f ? 6.0f : 3.2f;
  const float turn = std::clamp(wrapAngle(target - b.facing), -rate * dt, rate * dt);
  b.facing = wrapAngle(b.facing + turn);
  b.turn = dt > 0.0f ? turn / dt : 0.0f;
  b.stride += sp * dt / (1.05f + 0.10f * sp);
  b.lean *= 0.9f;
  b.lookTurn *= 0.9f;
  b.floorY = podium_ ? pd::floorAt(b.pos) : 0.0f;
}

void TitleCeremony::animate(int i, float dt) {
  Actor& a = actors_[static_cast<size_t>(i)];
  Body& b = bodies_[static_cast<size_t>(i)];
  if (!a.on) return;
  if (b.act != Act::None) {
    b.actTime += dt;
    if (b.act == Act::Celebrate && gestureOf(b.actParam) == Gesture::Trophy) b.actSpeed = lift_;
    if (b.actTime >= b.actDur) {
      b.act = Act::None;
      b.actTime = 0.0f;
      a.moodWait = 0.15f + 0.5f * rnd();
    }
    return;
  }
  if (a.mood == Mood::Still) return;
  a.moodWait -= dt;
  if (a.moodWait <= 0.0f) pickGesture(i);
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
      if (moving) gesture(i, r < 0.5f ? Gesture::ArmsUp : Gesture::ArmsOpen, 2.0f + rnd());
      else if (a.inner && r < 0.55f) gesture(i, Gesture::Hug, 2.6f + rnd());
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
    case Mood::Cheer:
      if (!moving && r < 0.45f) gesture(i, Gesture::Jump, 1.0f + 0.2f * rnd());
      else if (r < 0.8f) gesture(i, Gesture::ArmsUp, 1.8f + rnd());
      else gesture(i, Gesture::Applaud, 2.2f + rnd());
      break;
    case Mood::Fans:
      if (r < 0.45f) gesture(i, Gesture::Applaud, 2.6f + 1.4f * rnd());
      else if (r < 0.7f) gesture(i, Gesture::ArmsUp, 2.0f + rnd());
      else if (r < 0.85f && len(toLook) > 0.5f) gesture(i, Gesture::Point, 2.0f, norm(toLook));
      else gesture(i, Gesture::BadgeKiss, 2.8f);
      break;
    case Mood::Still: break;
  }
}

// ---------------------------------------------------------------------------
// The stage's places
// ---------------------------------------------------------------------------

// After the medal: at the back of the stage on the right, two rows.
Vector2 TitleCeremony::waitingSlot(int k) const {
  const int row = k % 2, col = k / 2;
  return Vector2{(row == 0 ? 1.0f : 1.42f) + 0.85f * static_cast<float>(col), row == 0 ? -28.95f : -29.62f};
}

// For the lift: two rows behind the captain, from the middle out.
Vector2 TitleCeremony::liftSlot(int k) const {
  if (k < 8) {
    const int side = k % 2 == 0 ? -1 : 1, col = k / 2;
    return Vector2{side * (0.78f + 0.76f * static_cast<float>(col)), -28.78f};
  }
  const int j = k - 8, side = j % 2 == 0 ? -1 : 1, col = j / 2;
  return Vector2{side * (0.4f + 0.8f * static_cast<float>(col)), -29.55f};
}

void TitleCeremony::toWaiting(int k, bool snap) {
  if (k < 0 || k >= static_cast<int>(procession_.size())) return;
  const int i = procession_[static_cast<size_t>(k)];
  if (i == captain_) return;
  Actor& a = actors_[static_cast<size_t>(i)];
  const Vector2 slot = waitingSlot(k);
  a.follow = -1;
  a.mood = Mood::Clap;
  a.lookAt = kMedalSpot;
  if (snap) {
    place(i, slot, kFront);
    return;
  }
  walkTo(i, Vector2{-1.2f, kLineZ}, kWalk, kFront, 0.0f, false);
  appendTo(i, Vector2{0.75f, kLineZ - 0.1f}, false);
  appendTo(i, slot, false);
}

void TitleCeremony::toLiftRows(bool snap) {
  int k = 0;
  for (int i : procession_) {
    if (i == captain_) continue;
    const Vector2 s = liftSlot(k++);
    Actor& a = actors_[static_cast<size_t>(i)];
    a.follow = -1;
    a.mood = Mood::Still;
    if (snap || len(sub(bodies_[static_cast<size_t>(i)].pos, s)) > 6.0f) place(i, s, kFront);
    else walkTo(i, s, kWalk, kFront, 0.2f * rnd(), false);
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
      const int row = k % 3, col = k / 3;
      const float lat = (col % 2 == 0 ? -1.0f : 1.0f) * (1.0f + 1.05f * static_cast<float>((col + 1) / 2)) + 0.3f * (rnd() - 0.5f);
      at = add(sub(F, mul(u, 3.4f + 1.0f * static_cast<float>(row) + 0.5f * rnd())), mul(p, lat));
      ++k;
    }
    if (snap) place(i, at, faceFans);
    // a slow walk on to the fans, stopping short of the boards
    walkTo(i, add(at, mul(u, 1.4f + 0.4f * rnd())), 0.55f + 0.2f * rnd(), faceFans, 0.3f * rnd());
    a.follow = -1;
    a.lookAt = Vector2{fans_[static_cast<size_t>(side)].x, fans_[static_cast<size_t>(side)].z};
    a.mood = i == captain_ ? Mood::Still : Mood::Fans;
    a.moodWait = 0.4f + rnd();
    bodies_[static_cast<size_t>(i)].act = i == captain_ ? bodies_[static_cast<size_t>(i)].act : Act::None;
  }
}

void TitleCeremony::toPhoto() {
  // the back row standing (the captain in the middle with the trophy, the
  // staff at its ends), the front row on its knees
  std::vector<int> players, staff;
  for (int i : procession_) {
    if (i == captain_) continue;
    (i >= kExtras ? staff : players).push_back(i);
  }
  const int front = std::min(static_cast<int>(players.size()) / 2, 6);
  std::vector<int> back(players.begin() + front, players.end());
  // the back row: half the players either side of the captain, the staff outside
  std::vector<int> row;
  for (size_t k = 0; k < back.size(); ++k) row.insert(k % 2 == 0 ? row.begin() : row.end(), back[k]);
  row.insert(row.begin() + static_cast<long>(row.size() / 2), captain_);
  if (!staff.empty()) row.insert(row.begin(), staff[0]);
  if (staff.size() > 1) row.push_back(staff[1]);
  const float span = 0.8f;
  for (size_t k = 0; k < row.size(); ++k) {
    const int i = row[k];
    const float x = (static_cast<float>(k) - 0.5f * static_cast<float>(row.size() - 1)) * span;
    place(i, Vector2{x, -29.22f}, kFront);
    actors_[static_cast<size_t>(i)].mood = Mood::Still;
    if (i != captain_) bodies_[static_cast<size_t>(i)].act = Act::None;
  }
  for (int k = 0; k < front; ++k) {
    const int i = players[static_cast<size_t>(k)];
    const float x = (static_cast<float>(k) - 0.5f * static_cast<float>(front - 1)) * 0.92f;
    place(i, Vector2{x, -28.12f}, kFront);
    actors_[static_cast<size_t>(i)].mood = Mood::Still;
    gesture(i, Gesture::PhotoKneel, 1e4f);
  }
}

// ---------------------------------------------------------------------------
// The medals
// ---------------------------------------------------------------------------

void TitleCeremony::giveAllMedals() {
  for (int i : procession_) {
    medal_[static_cast<size_t>(i)] = true;
    medalPhase_[static_cast<size_t>(i)] = 2;
  }
  atSpot_ = -1;
}

// The cut in the middle of the medals: all but the last three have theirs
// and wait at the back (the broadcast shows the first ones and the last).
void TitleCeremony::compressMedals() {
  compressed_ = true;
  const int n = static_cast<int>(procession_.size());
  const int keep = std::min(3, n);
  for (int k = 0; k < n - keep; ++k) {
    const int i = procession_[static_cast<size_t>(k)];
    medal_[static_cast<size_t>(i)] = true;
    medalPhase_[static_cast<size_t>(i)] = 2;
    toWaiting(k, true);
    bodies_[static_cast<size_t>(i)].act = Act::None;
  }
  if (atSpot_ >= 0 && medalPhase_[static_cast<size_t>(atSpot_)] == 2) atSpot_ = -1;
  // the last ones on the stage, one behind the other, on their way to the authority
  for (int j = 0; j < keep; ++j) {
    const int k = n - keep + j;
    const int i = procession_[static_cast<size_t>(k)];
    if (medalPhase_[static_cast<size_t>(i)] != 0) continue;
    const Vector2 at{kMedalSpot.x - 1.0f - kQueueGap * static_cast<float>(j), kLineZ};
    place(i, at, 0.0f);
    walkTo(i, kMedalSpot, kWalk, kBack, 0.0f, false);
    actors_[static_cast<size_t>(i)].follow = k > 0 ? procession_[static_cast<size_t>(k - 1)] : -1;
  }
  if (atSpot_ >= 0) {
    place(atSpot_, kMedalSpot, kBack);
  }
}

void TitleCeremony::updateMedals(float dt) {
  const int n = static_cast<int>(procession_.size());
  // the one at the authority: the medal round his neck, then on
  if (atSpot_ < 0) {
    for (int k = 0; k < n; ++k) {
      const int i = procession_[static_cast<size_t>(k)];
      if (medalPhase_[static_cast<size_t>(i)] != 0 || !arrived(i)) continue;
      if (len(sub(bodies_[static_cast<size_t>(i)].pos, kMedalSpot)) > 0.25f) continue;
      if (std::fabs(wrapAngle(bodies_[static_cast<size_t>(i)].facing - kBack)) > 0.35f) continue;  // still turning to him
      atSpot_ = i;
      medalPhase_[static_cast<size_t>(i)] = 1;
      medalTime_[static_cast<size_t>(i)] = 0.0f;
      gesture(i, Gesture::Medal, 1.15f);
      gesture(kAuthority1, Gesture::Present, 1.15f);
      break;
    }
  }
  if (atSpot_ >= 0) {
    float& t = medalTime_[static_cast<size_t>(atSpot_)];
    t += dt;
    if (t >= 0.55f) medal_[static_cast<size_t>(atSpot_)] = true;
    if (t >= 1.2f) {
      medalPhase_[static_cast<size_t>(atSpot_)] = 2;
      const int k = queueAt_[static_cast<size_t>(atSpot_)];
      if (atSpot_ == captain_) {
        captainDone_ = stepTime_;
        walkTo(captain_, Vector2{-1.0f, kLineZ}, kWalk, kNoFace + 1.0f, 0.2f, false);
        appendTo(captain_, kBehindPlinth, false);
        actors_[static_cast<size_t>(captain_)].face = kFront;
      } else {
        toWaiting(k, false);
      }
      atSpot_ = -1;
    }
  }
}

// ---------------------------------------------------------------------------
// The steps
// ---------------------------------------------------------------------------

void TitleCeremony::start(const render::SceneFrame& f, const CeremonyCast& cast, const render::StadiumModel& stadium) {
  *this = TitleCeremony{};
  cast_ = cast;
  rng_ = mix32(cast.seed | 1u);
  tunnel_ = stadium.tunnelMouth();
  for (int i = 0; i < render::kScenePlayers; ++i) {
    bodies_[static_cast<size_t>(i)] = f.players[static_cast<size_t>(i)];
    actors_[static_cast<size_t>(i)].on = f.active[static_cast<size_t>(i)] && cast.onPitch[static_cast<size_t>(i)];
  }
  for (int k = 0; k < render::kSceneOfficials; ++k) {
    bodies_[static_cast<size_t>(kReferee + k)] = f.officials[static_cast<size_t>(k)];
    actors_[static_cast<size_t>(kReferee + k)].on = f.officialsVisible;
  }
  for (int i = 0; i < render::kSceneCast; ++i) {
    Body& b = bodies_[static_cast<size_t>(i)];
    b.holdingBall = b.hasBall = false;
    b.act = Act::None;
    b.floorY = 0.0f;
    queueAt_[static_cast<size_t>(i)] = -1;
  }
  ball_ = f.ball;
  whistleAt_ = bodies_[kReferee].pos;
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
  // the captain: the lowest captaincy rank on the pitch, else the best
  int bestRank = 99, bestRating = -1;
  for (int i = 0; i < render::kScenePlayers; ++i) {
    if (!actors_[static_cast<size_t>(i)].on || !winner(i)) continue;
    const int r = cast.captainRank[static_cast<size_t>(i)];
    if (r > 0 && r < bestRank) bestRank = r, captain_ = i;
  }
  if (captain_ < 0)
    for (int i = 0; i < render::kScenePlayers; ++i)
      if (actors_[static_cast<size_t>(i)].on && winner(i) && cast.rating[static_cast<size_t>(i)] > bestRating)
        bestRating = cast.rating[static_cast<size_t>(i)], captain_ = i;
  // the beaten side's captain (or best player): the camera's face of the sorrow
  bestRank = 99;
  bestRating = -1;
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
      break;
    }
    case CeremonyStep::Joy: {
      // the champions run to each other: a huddle where most of them are
      Vector2 c{0.0f, 0.0f};
      int n = 0;
      for (int i = 0; i < render::kScenePlayers; ++i)
        if (actors_[static_cast<size_t>(i)].on && winner(i) && !cast_.keeper[static_cast<size_t>(i)]) {
          c = add(c, bodies_[static_cast<size_t>(i)].pos);
          ++n;
        }
      huddle_ = n > 0 ? mul(c, 1.0f / static_cast<float>(n)) : Vector2{0.0f, 0.0f};
      huddle_ = {std::clamp(huddle_.x, -44.0f, 44.0f), std::clamp(huddle_.y, -24.0f, 26.0f)};
      std::vector<std::pair<float, int>> byDist;
      for (int i = 0; i < render::kScenePlayers; ++i)
        if (actors_[static_cast<size_t>(i)].on && winner(i)) byDist.push_back({len(sub(bodies_[static_cast<size_t>(i)].pos, huddle_)), i});
      std::sort(byDist.begin(), byDist.end());
      const float spin = rnd() * 6.28f;
      orbit_ = 1.1f + 0.9f * rnd();  // (the camera from the main stand's side)
      for (size_t k = 0; k < byDist.size(); ++k) {
        const int i = byDist[k].second;
        const bool inner = k < 5;
        const float ang = spin + (inner ? 6.2832f * static_cast<float>(k) / 5.0f : 6.2832f * static_cast<float>(k - 5) / 7.0f + 0.4f);
        const float r = inner ? 0.62f : 1.35f;
        const Vector2 at = add(huddle_, Vector2{std::cos(ang) * r, std::sin(ang) * r});
        walkTo(i, at, kRun * (0.85f + 0.2f * rnd()), angleOf(sub(huddle_, at)), 0.1f * rnd());
        actors_[static_cast<size_t>(i)].inner = inner;
        actors_[static_cast<size_t>(i)].mood = Mood::Joy;
      }
      // the champions' coach and his assistant run on from the bench
      for (int e = 0; e < 2; ++e) {
        const int i = staffW + e;
        actors_[static_cast<size_t>(i)].on = true;
        place(i, Vector2{(champ == 0 ? -5.0f : 5.0f) + 1.2f * e, -36.4f}, kFront);
        const float ang = spin + 2.2f + 0.7f * e;
        walkTo(i, add(huddle_, Vector2{std::cos(ang) * 2.3f, std::sin(ang) * 2.3f}), kJog * 1.15f, kNoFace + 1.0f, 0.3f * e);
        actors_[static_cast<size_t>(i)].mood = Mood::Joy;
      }
      // the beaten side's staff at the bench, hands on the hips
      for (int e = 0; e < 2; ++e) {
        const int i = staffL + e;
        actors_[static_cast<size_t>(i)].on = true;
        place(i, Vector2{(champ == 0 ? 5.0f : -5.0f) + 1.1f * e, -36.2f}, kFront);
        actors_[static_cast<size_t>(i)].mood = Mood::Sorrow;
        actors_[static_cast<size_t>(i)].moodWait = 0.5f * rnd();
      }
      // the referee and his assistants walk to the middle
      for (int k = 0; k < render::kSceneOfficials; ++k) {
        const int i = kReferee + k;
        if (!actors_[static_cast<size_t>(i)].on) continue;
        walkTo(i, Vector2{-1.0f + 1.0f * k, -4.0f}, kWalk, kFront, 0.5f + 0.5f * k);
      }
      break;
    }
    case CeremonyStep::Sorrow: {
      // the beaten side where they stopped: down, a few on the grass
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
          // a few steps, head down
          const float yaw = b.facing + (rnd() - 0.5f);
          walkTo(i, add(b.pos, Vector2{std::cos(yaw) * 3.0f, std::sin(yaw) * 3.0f}), 0.7f, kNoFace + 1.0f);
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
      // the beaten side, the officials and their staff walk off
      for (int i = 0; i < render::kSceneCast; ++i) {
        if (!actors_[static_cast<size_t>(i)].on) continue;
        if (loser(i) || (i >= kReferee && i < kExtras)) {
          walkOff(i, 0.6f * rnd());
          actors_[static_cast<size_t>(i)].mood = loser(i) ? Mood::Sorrow : Mood::Still;
        }
      }
      // the champions line up for the medals at the foot of the steps
      for (size_t k = 0; k < procession_.size(); ++k) {
        const int i = procession_[k];
        Actor& a = actors_[static_cast<size_t>(i)];
        if (!a.on) {
          a.on = true;
          place(i, Vector2{kQueueX0 - 3.0f - kQueueGap * static_cast<float>(k), kLineZ + 3.0f}, 0.0f);
        }
        walkTo(i, Vector2{kQueueX0 - kQueueGap * static_cast<float>(k), kLineZ}, kWalk * 1.1f, 0.0f, 0.15f * static_cast<float>(k));
        a.mood = Mood::Clap;
        a.moodWait = 1.0f + rnd();
        a.lookAt = kMedalSpot;
      }
      // the authorities walk on to the stage
      for (int e = 0; e < 2; ++e) {
        const int i = kAuthority1 + e;
        actors_[static_cast<size_t>(i)].on = true;
        place(i, Vector2{-9.2f - 0.9f * e, -31.4f - 0.4f * e}, kFront);
        walkTo(i, Vector2{-kBoxX - 0.3f, kLineZ - 0.3f}, kWalk, kNoFace + 1.0f, 0.6f * e, false);
        appendTo(i, kStepsFoot, false);
        appendTo(i, kStepsTop, false);
        appendTo(i, e == 0 ? kAuthoritySpot1 : kAuthoritySpot2, false);
        actors_[static_cast<size_t>(i)].face = kFront;
        actors_[static_cast<size_t>(i)].mood = Mood::Still;
      }
      break;
    }
    case CeremonyStep::Medals: {
      podium_ = true;
      ballShown_ = false;
      // (after a cut) the authorities in their places, the queue formed
      for (int e = 0; e < 2; ++e) {
        const int i = kAuthority1 + e;
        actors_[static_cast<size_t>(i)].on = true;
        place(i, e == 0 ? kAuthoritySpot1 : kAuthoritySpot2, kFront);
        actors_[static_cast<size_t>(i)].mood = Mood::Still;
      }
      for (size_t k = 0; k < procession_.size(); ++k) {
        const int i = procession_[k];
        Actor& a = actors_[static_cast<size_t>(i)];
        const Vector2 slot{kQueueX0 - kQueueGap * static_cast<float>(k), kLineZ};
        if (!a.on || len(sub(bodies_[static_cast<size_t>(i)].pos, slot)) > 1.2f) {
          a.on = true;
          place(i, slot, 0.0f);
        }
        // up the steps and along the stage to the authority, one behind the other
        walkTo(i, kStepsFoot, kWalk, kBack, 0.0f, false);
        appendTo(i, kStepsTop, false);
        appendTo(i, kMedalSpot, false);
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
      // the beaten side is gone
      for (int i = 0; i < kExtras + render::kSceneExtras; ++i)
        if (actors_[static_cast<size_t>(i)].on && (loser(i) || (i >= kReferee && i < kExtras)) && actors_[static_cast<size_t>(i)].vanish &&
            bodies_[static_cast<size_t>(i)].pos.y < pd::kBack)
          actors_[static_cast<size_t>(i)].on = false;
      break;
    }
    case CeremonyStep::Trophy: {
      podium_ = true;
      ballShown_ = false;
      for (int i = 0; i < kExtras; ++i)
        if (loser(i) || (i >= kReferee && i < kExtras)) actors_[static_cast<size_t>(i)].on = false;
      for (int e = 0; e < 2; ++e) actors_[static_cast<size_t>(staffL + e)].on = false;
      giveAllMedals();
      // the captain on his way to the trophy (from the authority)
      for (int i : procession_) {
        actors_[static_cast<size_t>(i)].on = true;
        actors_[static_cast<size_t>(i)].follow = -1;
      }
      if (captain_ >= 0) {
        const Body& c = bodies_[static_cast<size_t>(captain_)];
        if (len(sub(c.pos, kBehindPlinth)) > 3.0f || c.floorY < pd::kHeight * 0.9f) place(captain_, Vector2{-1.7f, kLineZ}, 0.0f);
        walkTo(captain_, kBehindPlinth, kWalk * 0.9f, kFront, 0.0f, false);
        actors_[static_cast<size_t>(captain_)].mood = Mood::Still;
        bodies_[static_cast<size_t>(captain_)].act = Act::None;
      }
      // the others to the rows behind him, the authorities aside
      for (size_t k = 0; k < procession_.size(); ++k) {
        const int i = procession_[k];
        if (i == captain_) continue;
        const Body& b = bodies_[static_cast<size_t>(i)];
        if (b.floorY < pd::kHeight * 0.9f) place(i, waitingSlot(static_cast<int>(k)), kFront);
      }
      toLiftRows(false);
      for (int i : procession_)
        if (i != captain_) {
          actors_[static_cast<size_t>(i)].mood = Mood::Clap;
          actors_[static_cast<size_t>(i)].moodWait = 0.3f + rnd();
        }
      for (int e = 0; e < 2; ++e) {
        const int i = kAuthority1 + e;
        actors_[static_cast<size_t>(i)].on = true;
        walkTo(i, e == 0 ? kAside1 : kAside2, kWalk, kFront, 0.3f + 0.4f * e, false);
        actors_[static_cast<size_t>(i)].mood = Mood::Clap;
        actors_[static_cast<size_t>(i)].moodWait = 1.2f;
      }
      holder_ = -1;
      grab_ = 0.0f;
      heldFor_ = 0.0f;
      setLift(0.0f, 2.0f);
      lift_ = 0.0f;
      break;
    }
    case CeremonyStep::Suspense: {
      podium_ = true;
      giveAllMedals();
      if (captain_ >= 0) {
        if (len(sub(bodies_[static_cast<size_t>(captain_)].pos, kBehindPlinth)) > 0.15f) place(captain_, kBehindPlinth, kFront);
        actors_[static_cast<size_t>(captain_)].pathLen = actors_[static_cast<size_t>(captain_)].pathAt = 0;
        if (holder_ < 0) {
          holder_ = captain_;
          grab_ = 1.0f;
        }
        gesture(captain_, Gesture::Trophy, 1e4f, Vector2{gripX_, 0.0f});
        bodies_[static_cast<size_t>(captain_)].actTime = 1.0f;
      }
      toLiftRows(true);
      for (int i : procession_)
        if (i != captain_) {
          gesture(i, Gesture::Anticipate, 1e4f);
          bodies_[static_cast<size_t>(i)].actTime = 0.05f * rnd();
        }
      for (int e = 0; e < 2; ++e) {
        const int i = kAuthority1 + e;
        place(i, e == 0 ? kAside1 : kAside2, kFront);
        actors_[static_cast<size_t>(i)].mood = Mood::Still;
        bodies_[static_cast<size_t>(i)].act = Act::None;
      }
      setLift(0.0f, 2.0f);
      lift_ = 0.0f;
      break;
    }
    case CeremonyStep::Lift:
      setLift(1.0f, 1.0f / 0.75f);
      roared_ = false;
      break;
    case CeremonyStep::Aerial:
      fireworks_ = 0.0f;
      if (confetti_ < 0.0f) confetti_ = 2.0f;
      setLift(1.0f, 2.0f);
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
      if (holder_ < 0 && captain_ >= 0) holder_ = captain_, grab_ = 1.0f;
      for (int i : procession_) actors_[static_cast<size_t>(i)].on = true;
      for (int e = 0; e < 2; ++e) actors_[static_cast<size_t>(kAuthority1 + e)].on = false;
      // (the podium is left behind: nobody stands on it now)
      const bool oldPodium = podium_;
      podium_ = false;
      toFans(true);
      podium_ = oldPodium;
      if (captain_ >= 0) {
        gesture(captain_, Gesture::Trophy, 1e4f, Vector2{gripX_, 0.0f});
        bodies_[static_cast<size_t>(captain_)].actTime = 1.0f;
      }
      lift_ = 0.35f;
      setLift(0.35f, 1.5f);
      flares_ = 0.0f;
      paper_ = 0.0f;
      bothEnds_ = false;
      break;
    }
    case CeremonyStep::Photo: {
      podium_ = true;
      giveAllMedals();
      if (holder_ < 0 && captain_ >= 0) holder_ = captain_, grab_ = 1.0f;
      if (confetti_ < 8.0f) confetti_ = 30.0f;  // (fallen: a carpet on the stage)
      for (int i : procession_) actors_[static_cast<size_t>(i)].on = true;
      for (int e = 0; e < 2; ++e) {
        const int i = kAuthority1 + e;
        actors_[static_cast<size_t>(i)].on = true;
        place(i, e == 0 ? Vector2{-5.3f, -29.4f} : Vector2{-5.3f, -28.5f}, 0.0f);
        actors_[static_cast<size_t>(i)].mood = Mood::Clap;
      }
      toPhoto();
      if (captain_ >= 0) {
        gesture(captain_, Gesture::Trophy, 1e4f, Vector2{gripX_, 0.0f});
        bodies_[static_cast<size_t>(captain_)].actTime = 1.0f;
      }
      lift_ = 0.3f;
      setLift(0.3f, 1.5f);
      flash_ = 0.0f;
      break;
    }
    case CeremonyStep::Done: break;
  }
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
    case CeremonyStep::Trophy:
      if (captain_ >= 0 && holder_ < 0 && arrived(captain_) &&
          len(sub(bodies_[static_cast<size_t>(captain_)].pos, kBehindPlinth)) < 0.2f) {
        holder_ = captain_;
        grab_ = 0.0f;
        gesture(captain_, Gesture::Trophy, 1e4f, Vector2{gripX_, 0.0f});
        crowd.shout(render::CrowdShout::Cheer, champ, 0.7f);
      }
      if (holder_ >= 0) grab_ = std::min(1.0f, grab_ + dt / 0.5f);
      break;
    case CeremonyStep::Lift:
      if (t > 0.3f && t - dt <= 0.3f)
        for (int i : procession_)
          if (i != captain_) {
            bodies_[static_cast<size_t>(i)].act = Act::None;
            actors_[static_cast<size_t>(i)].mood = Mood::Cheer;
            actors_[static_cast<size_t>(i)].moodWait = 0.15f * rnd();
          }
      if (t > 0.42f && confetti_ < 0.0f) confetti_ = 0.0f;
      if (!roared_ && t > 0.42f) {
        roared_ = true;
        crowd.shout(render::CrowdShout::GoalRoar, champ, 1.0f);
      }
      break;
    case CeremonyStep::Aerial:
    case CeremonyStep::Lap: {
      // the trophy up and down to the fans
      liftPump_ += dt;
      const float period = step_ == CeremonyStep::Lap ? 2.9f : 2.4f;
      const float ph = std::fmod(liftPump_, period) / period;
      setLift(ph < 0.55f ? 1.0f : (step_ == CeremonyStep::Lap ? 0.3f : 0.62f), 1.0f / 0.6f);
      if (step_ == CeremonyStep::Lap && t > 0.6f && t - dt <= 0.6f) crowd.shout(render::CrowdShout::Cheer, champ, 0.9f);
      break;
    }
    case CeremonyStep::Photo: {
      if (t > 2.3f && t - dt <= 2.3f) {
        setLift(1.0f, 1.0f / 0.7f);
        for (int i : procession_)
          if (i != captain_ && bodies_[static_cast<size_t>(i)].act == Act::None) gesture(i, Gesture::ArmsUp, 3.4f);
      }
      // the flashes of the photographers
      const bool clicking = t > 2.7f && t < 4.6f;
      const uint32_t h = mix32(static_cast<uint32_t>(t * 12.0f) * 2654435761u + 17u);
      flash_ = clicking && (h & 7u) < 3u ? 1.0f : std::max(0.0f, flash_ - dt * 9.0f);
      break;
    }
    default: break;
  }
  if (confetti_ >= 0.0f) confetti_ += dt;
  if (fireworks_ >= 0.0f) fireworks_ += dt;
  if (holder_ >= 0) heldFor_ += dt;
  if (flares_ >= 0.0f) flares_ += dt;
  if (paper_ >= 0.0f) paper_ += dt;
  // the trophy's lift
  const float dl = liftTarget_ - lift_;
  lift_ += std::clamp(dl, -liftRate_ * dt, liftRate_ * dt);
  // everybody moves and gestures
  for (int i = 0; i < render::kSceneCast; ++i) {
    move(i, dt);
    animate(i, dt);
  }
  // the crowd: the champions' fans on their feet, the others quiet
  const bool lifted = step_ >= CeremonyStep::Lift;
  const bool tense = step_ == CeremonyStep::Suspense;
  crowd.hold(champ, tense ? 0.45f : (lifted ? 1.0f : 0.85f), 0.0f, tense ? 0.9f : (lifted ? 0.8f : 0.4f));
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
  c.holder = holder_;
  c.grab = grab_;
  c.lift = holder_ >= 0 ? bodies_[static_cast<size_t>(holder_)].actSpeed : 0.0f;
  for (int i = 0; i < render::kSceneCast; ++i) c.medal[static_cast<size_t>(i)] = medal_[static_cast<size_t>(i)];
  c.confettiAge = confetti_;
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
  auto bodyAt = [&](int i, float y) {
    const Body& b = bodies_[static_cast<size_t>(std::clamp(i, 0, render::kSceneCast - 1))];
    return Vector3{b.pos.x, b.floorY + y, b.pos.y};
  };
  switch (step_) {
    case CeremonyStep::Whistle: {
      // the referee, from the side of the pitch nearer the middle
      Vector2 r = whistleAt_;
      Vector2 in = len(r) > 3.0f ? norm(mul(r, -1.0f)) : Vector2{0.0f, 1.0f};
      Vector2 side{-in.y, in.x};
      Vector2 at = add(add(r, mul(in, 5.2f - 0.5f * smooth(t / 3.0f))), mul(side, 1.6f));
      pos = v3(at, 1.65f);
      target = bodyAt(kReferee, 1.5f);
      fov = 36.0f;
      rate = 2.0f;
      break;
    }
    case CeremonyStep::Joy: {
      // round the huddle
      const float a = orbit_ + 0.16f * t;
      pos = {huddle_.x + std::cos(a) * 8.5f, 2.2f, huddle_.y + std::sin(a) * 8.5f};
      target = {huddle_.x, 1.25f, huddle_.y};
      fov = 40.0f;
      rate = 2.5f;
      break;
    }
    case CeremonyStep::Sorrow: {
      const int i = focusLoser_ >= 0 ? focusLoser_ : 0;
      const Body& b = bodies_[static_cast<size_t>(i)];
      const Vector2 f{std::cos(b.facing), std::sin(b.facing)};
      const Vector2 side{-f.y, f.x};
      // in front of him, low (his head is down), a little to the side
      const Vector2 at = add(add(b.pos, mul(f, 3.1f)), mul(side, 1.3f + 0.5f * smooth(t / 5.0f)));
      pos = v3(at, 1.12f);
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
      // the stage from high on the right, coming down
      const float k = smooth(t / 6.0f);
      pos = {12.0f - 3.0f * k, 9.5f - 4.5f * k, -13.0f - 1.5f * k};
      target = {-3.0f, 1.2f, -28.4f};
      fov = 44.0f;
      rate = 2.0f;
      break;
    }
    case CeremonyStep::Medals: {
      if (!compressed_ && t < 4.5f) {
        shot += 1;  // the stage from the front on the left
        pos = {-9.5f + 1.2f * smooth(t / 4.5f), 3.0f, -19.0f};
        target = {-3.6f, 1.25f, -28.3f};
        fov = 40.0f;
      } else if (!compressed_) {
        shot += 2;  // beside the authority, the medal put round the neck
        pos = {-0.35f, 1.72f, -26.55f};
        target = {-2.75f, 1.55f, -28.55f};
        fov = 34.0f;
      } else {
        shot += 3;  // from the front on the right: the last ones and the captain
        pos = {2.2f, 1.85f, -23.2f};
        target = {-2.4f, 1.5f, -28.4f};
        fov = 33.0f;
      }
      rate = 2.0f;
      break;
    }
    case CeremonyStep::Trophy: {
      // three-quarters from the side of the plinth, at his height: the
      // captain's face and hands beside the trophy, not behind it
      const float s = smooth(t / 5.0f);
      pos = {2.7f - 0.25f * s, 2.05f, -24.0f - 0.6f * s};
      target = {0.0f, 1.85f, -27.6f};
      fov = 30.0f;
      rate = 2.0f;
      break;
    }
    case CeremonyStep::Suspense: {
      pos = {0.75f, 1.32f, -24.6f + 0.4f * smooth(t / 2.6f)};
      target = {0.0f, 1.8f, -28.0f};
      fov = 30.0f;
      rate = 1.5f;
      break;
    }
    case CeremonyStep::Lift: {
      if (t < 2.5f) {
        shot = static_cast<int>(CeremonyStep::Suspense) * 10;  // the same shot, pulling back as the trophy goes up
        pos = {0.6f, 1.5f, -23.2f};
        target = {0.0f, 2.45f, -28.1f};
        fov = 34.0f;
        rate = 1.6f;
      } else {
        shot += 1;  // wide, the confetti coming down
        const float k = smooth((t - 2.5f) / 4.0f);
        pos = {-7.5f + 2.5f * k, 4.6f - 0.6f * k, -16.8f};
        target = {0.0f, 2.6f, -28.4f};
        fov = 44.0f;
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
      pos = {0.0f, 1.95f, -19.4f + 0.3f * smooth(t / 6.8f)};
      target = {0.0f, 1.65f, -28.7f};
      fov = 40.0f;
      rate = 1.2f;
      break;
    }
    case CeremonyStep::Done: return;
  }
  const bool cut = shot != shotId_;
  shotId_ = shot;
  cam.shot(pos, target, fov, cut ? 0.0f : rate, dt);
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
      c.fade = fadeFor(0.5f, 4.2f);
      break;
    default: break;
  }
  if (c.fade <= 0.0f) c.on = false;
  return c;
}

float TitleCeremony::flash() const { return started_ && step_ == CeremonyStep::Photo ? flash_ * 0.55f : 0.0f; }

}  // namespace rsf::matchday
