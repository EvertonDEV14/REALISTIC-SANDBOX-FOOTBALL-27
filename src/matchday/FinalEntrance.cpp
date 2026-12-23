// The entrance of the match that decides a final (MatchIntro with the trophy
// on show): the trophy on its pedestal on the centre spot, the two files
// coming out of the tunnel on either side of its axis with the referee on
// it, a step ahead, and one single camera move from the first step on the
// grass to the last man of the line-up, with the scene of the trophy in it.
//
// Everybody's walk is worked out from the time (no state carried from frame
// to frame): nobody jumps, stops or starts again when the camera goes to the
// trophy or comes back, and the same moment always looks the same.
#include <algorithm>
#include <cmath>
#include <vector>

#include "match/MatchTypes.hpp"
#include "matchday/MatchIntro.hpp"
#include "render/Ceremony.hpp"

namespace rsf::matchday {

using namespace rsf::match;

namespace {

constexpr float kPi = 3.14159265f;
constexpr float kFacing = 0.5f * kPi;  // +Z: towards the main stand

// The pace of a ceremony (m/s): slow when there is time, up to a brisk walk
// in a short presentation. Each one comes to a stop over his last metre.
constexpr float kSlowPace = 1.6f, kBriskPace = 1.88f;
constexpr float kBrake = 1.0f;

// The row behind the pedestal: the players' line, the referee ahead of it on
// the axis, his assistants between the two.
constexpr float kRowZ = -3.0f;
constexpr float kRefereeZ = -2.35f, kAssistantZ = -2.6f, kAssistantX = 0.95f;
constexpr float kFirstX = 1.85f, kGap = 1.05f;  // the first of each team, then one every 1.05 m
// The files: side by side in the tunnel (4 m wide), then as far apart as the
// first men of the row (they walk straight on to it); one man every kSpacing.
constexpr float kTunnelX = 1.15f;
constexpr float kOpenFrom = -38.0f, kOpenTo = -26.0f;
constexpr float kSpacing = 1.25f;
constexpr float kBehindReferee = 1.5f, kBehindAssistant = 0.35f;
// Each man leaves his file at this angle towards his place.
constexpr float kFan = 45.0f * kPi / 180.0f;
constexpr float kTurnReach = 0.9f;  // the turn starts this far before the corner

float smooth01(float t) {
  t = std::clamp(t, 0.0f, 1.0f);
  return t * t * (3.0f - 2.0f * t);
}
float lerpf(float a, float b, float t) { return a + (b - a) * t; }

// How far from his place somebody is `u` seconds before he gets there, and
// how fast he goes.
float distanceLeft(float u, float pace) {
  const float brake = 2.0f * kBrake / pace;  // how long the last metre takes
  if (u <= 0.0f) return 0.0f;
  if (u < brake) return kBrake * (u / brake) * (u / brake);
  return kBrake + pace * (u - brake);
}
float speedAt(float u, float pace) {
  const float brake = 2.0f * kBrake / pace;
  return u <= 0.0f ? 0.0f : u < brake ? pace * u / brake : pace;
}

// A smooth curve through keys (monotone cubic: no overshoot between two keys).
struct Key {
  float t;
  float v[7] = {};
};
void through(const std::vector<Key>& k, float t, float* out) {
  const size_t n = k.size();
  if (t <= k.front().t) {
    std::copy(k.front().v, k.front().v + 7, out);
    return;
  }
  if (t >= k.back().t) {
    std::copy(k.back().v, k.back().v + 7, out);
    return;
  }
  size_t i = 0;
  while (i + 2 < n && t > k[i + 1].t) ++i;
  const float h = k[i + 1].t - k[i].t, s = (t - k[i].t) / h;
  for (int c = 0; c < 7; ++c) {
    auto slope = [&](size_t a) { return (k[a + 1].v[c] - k[a].v[c]) / (k[a + 1].t - k[a].t); };
    auto tangent = [&](size_t a) {
      if (a == 0 || a + 1 == n) return 0.0f;  // (at rest at both ends)
      const float l = slope(a - 1), r = slope(a);
      if (l * r <= 0.0f) return 0.0f;
      const float hl = k[a].t - k[a - 1].t, hr = k[a + 1].t - k[a].t;
      const float w1 = 2.0f * hr + hl, w2 = hr + 2.0f * hl;
      return (w1 + w2) / (w1 / l + w2 / r);
    };
    const float m0 = tangent(i), m1 = tangent(i + 1), s2 = s * s, s3 = s2 * s;
    out[c] = (2.0f * s3 - 3.0f * s2 + 1.0f) * k[i].v[c] + (s3 - 2.0f * s2 + s) * h * m0 + (-2.0f * s3 + 3.0f * s2) * k[i + 1].v[c] +
             (s3 - s2) * h * m1;
  }
}

}  // namespace

float MatchIntro::finalLength(float seconds) {
  if (seconds <= 10.0f) return 22.0f;
  if (seconds <= 18.0f) return 22.0f + 6.0f * (seconds - 10.0f) / 8.0f;
  return std::min(36.0f, 28.0f + 8.0f * (seconds - 18.0f) / 12.0f);
}

void MatchIntro::setFinal(const IntroFinal& f) {
  final_ = f;
  if (trophyOnShow()) planFinal();
}

// How long each part takes and everybody's way.
void MatchIntro::planFinal() {
  total_ = finalLength(configured_);
  stadiumLen_ = std::clamp(0.125f * total_, 2.5f, 4.5f);
  lineupLen_ = std::clamp(0.153f * total_, 4.0f, 5.5f);
  const float after = std::clamp(0.16f * total_, 3.0f, 5.8f);  // the camera back from the trophy, the files opening
  walkLen_ = total_ - stadiumLen_ - 2.0f * lineupLen_;
  sceneAt_ = walkLen_ - after - kTrophyScene;

  auto way = [&](size_t i, float file, float tunnel, Vector2 end) {
    Way& w = way_[i];
    w = Way{};
    w.file = file;
    w.tunnel = tunnel;
    w.end = end;
    const float dx = end.x - file;
    w.turnZ = end.y;
    if (std::fabs(dx) > 0.02f) {
      w.side = dx > 0.0f ? 1.0f : -1.0f;
      const float slant = std::fabs(dx) / std::sin(kFan);
      const float reach = std::min(kTurnReach, 0.45f * slant);
      w.radius = reach / std::tan(0.5f * kFan);
      w.arc = w.radius * kFan;
      w.straight = slant - reach;
      w.turnZ = end.y - std::fabs(dx) / std::tan(kFan) - reach;
    }
  };
  way(render::kScenePlayers, 0.0f, 0.0f, {0.0f, kRefereeZ});
  for (int k = 1; k < render::kSceneOfficials; ++k) {
    const float x = k == 1 ? -kAssistantX : kAssistantX;
    way(static_cast<size_t>(render::kScenePlayers + k), x, x, {x, kAssistantZ});
  }
  std::array<float, render::kSceneFigures> behind{};
  behind.fill(kBehindAssistant);
  behind[render::kScenePlayers] = 0.0f;
  for (int team = 0; team < 2; ++team) {
    // the captain leads his file, then the keeper, then the others
    const int captain = std::clamp(final_.captain[static_cast<size_t>(team)], 0, 10);
    const float side = team == 0 ? -1.0f : 1.0f;
    int rank = 1;
    for (int j = 0; j < 11; ++j) {
      const int r = j == captain ? 0 : rank++;
      const size_t i = static_cast<size_t>(team * 11 + j);
      way(i, side * kFirstX, side * kTunnelX, {side * (kFirstX + kGap * r), kRowZ});
      behind[i] = kBehindReferee + kSpacing * r;
    }
  }
  // The referee gets to his place as the camera comes back from the trophy,
  // the others as far behind him as they walk, the last men by the end of the
  // home team's line-up: the pace that does both (in the shortest
  // presentations he is there a little sooner).
  auto lag = [&](size_t i) {
    const Way& w = way_[i];
    return w.turnZ + w.arc + w.straight - kRefereeZ + behind[i];
  };
  float last = 0.0f;
  for (size_t i = 0; i < way_.size(); ++i) last = std::max(last, lag(i));
  const float back = stadiumLen_ + sceneAt_ + kTrophyScene + 1.0f, end = stadiumLen_ + walkLen_ + lineupLen_ - 0.3f;
  pace_ = std::clamp(last / std::max(0.1f, end - back), kSlowPace, kBriskPace);
  const float referee = std::min(back, end - last / pace_);
  for (size_t i = 0; i < way_.size(); ++i) way_[i].arrive = referee + lag(i) / pace_;
  placeFinal(0.0f);
}

void MatchIntro::placeFinal(float dt) {
  auto at = [&](const Way& w, float t, Vector2* pos, Vector2* dir) {
    const float left = distanceLeft(w.arrive - t, pace_);
    if (left <= w.straight) {  // on his way to his place
      *dir = {w.side * std::sin(kFan), w.side == 0.0f ? 1.0f : std::cos(kFan)};
      *pos = {w.end.x - dir->x * left, w.end.y - dir->y * left};
    } else if (left <= w.straight + w.arc) {  // turning out of the file
      const float a = (w.arc - (left - w.straight)) / w.radius;
      *dir = {w.side * std::sin(a), std::cos(a)};
      *pos = {w.file + w.side * w.radius * (1.0f - std::cos(a)), w.turnZ + w.radius * std::sin(a)};
    } else {  // in the file, which opens as it leaves the tunnel
      const float z = w.turnZ - (left - w.straight - w.arc);
      const float s = std::clamp((z - kOpenFrom) / (kOpenTo - kOpenFrom), 0.0f, 1.0f);
      const float slope = 6.0f * s * (1.0f - s) / (kOpenTo - kOpenFrom) * (w.file - w.tunnel);
      const float l = std::sqrt(1.0f + slope * slope);
      *pos = {lerpf(w.tunnel, w.file, smooth01(s)), z};
      *dir = {slope / l, 1.0f / l};
    }
  };
  auto heading = [&](const Way& w, Vector2 dir, float t) {
    // the way he goes, then (from just before he stops) the main stand
    const float walk = std::atan2(dir.y, dir.x);
    return lerpf(walk, kFacing, smooth01((t - (w.arrive - 0.75f)) / 1.1f));
  };
  auto setBody = [&](Body& b, const Way& w) {
    Vector2 dir{};
    at(w, time_, &b.pos, &dir);
    const float v = speedAt(w.arrive - time_, pace_);
    b.vel = {dir.x * v, dir.y * v};
    const float facing = heading(w, dir, time_);
    b.turn = 0.0f;
    if (dt > 0.0f) {
      b.stride += v * dt / (1.05f + 0.10f * v);
      Vector2 p{}, d{};
      at(w, time_ - dt, &p, &d);
      b.turn = (facing - heading(w, d, time_ - dt)) / dt;
    }
    b.facing = facing;
    b.act = Act::None;
  };
  for (size_t i = 0; i < players_.size(); ++i) setBody(players_[i], way_[i]);
  for (size_t k = 0; k < officials_.size(); ++k) setBody(officials_[k], way_[render::kScenePlayers + k]);
}

// ---------------------------------------------------------------------------
// The camera
// ---------------------------------------------------------------------------

float MatchIntro::trophySceneAmount() const {
  if (!trophyOnShow() || stage_ != IntroStage::WalkOut) return 0.0f;
  const float t = stageTime_ - sceneAt_;
  return smooth01(t / 1.6f) * (1.0f - smooth01((t - kTrophyScene) / 1.4f));
}

render::DofParams MatchIntro::dof() const {
  render::DofParams d;
  const float k = trophySceneAmount();
  if (k <= 0.01f) return d;
  const Shot s = finalShot(stageTime_);
  const Vector3 cup{0.0f, render::podium::kDaisHeight + render::podium::kPlinthHeight + 0.5f * final_.trophyHeight, 0.0f};
  const float dx = s.pos.x - cup.x, dy = s.pos.y - cup.y, dz = s.pos.z - cup.z;
  d.on = true;
  d.focus = std::sqrt(dx * dx + dy * dy + dz * dz);
  d.range = 0.6f;
  d.ramp = 9.0f;
  d.strength = 0.85f * k;
  return d;
}

float MatchIntro::veil() const {
  if (!trophyOnShow()) return 0.0f;
  constexpr float kOut = 0.35f, kIn = 0.45f;
  if (stage_ == IntroStage::Stadium) return smooth01((stageTime_ - (stadiumLen_ - kOut)) / kOut);
  if (stage_ == IntroStage::WalkOut) return 1.0f - smooth01(stageTime_ / kIn);
  return 0.0f;
}

MatchIntro::Shot MatchIntro::finalShot(float t) const {
  // (from the left of the axis: the trophy on the right of the picture, the
  // captions on its left)
  constexpr float s = -1.0f;
  const float h = final_.trophyHeight;
  // the trophy's shot: the trophy and, under it, the pedestal's band with the
  // competition's name fill the picture between the bars, whatever its size
  constexpr float kLens = 25.0f, kBand = 0.15f, kShare = 0.73f;
  const float mid = render::podium::kDaisHeight + render::podium::kPlinthHeight + 0.5f * (h - kBand);
  const float d = (h + kBand) / (kShare * 2.0f * std::tan(0.5f * kLens * kPi / 180.0f));
  const float back = sceneAt_ + kTrophyScene, home = walkLen_, away = walkLen_ + lineupLen_, end = away + lineupLen_;
  const std::vector<Key> keys = {
      // the teams coming out of the tunnel, the trophy waiting in the foreground
      {0.0f, {s * 3.1f, 2.5f, 10.8f, -s * 0.3f, 1.75f, -18.0f, 27.0f}},
      {sceneAt_, {s * 1.4f, 1.8f, 6.6f, 0.0f, 1.5f, -7.0f, 28.0f}},
      // the scene of the trophy: close to it, then drifting in
      {sceneAt_ + 2.3f, {s * 0.42f, mid - 0.06f, d * 1.16f, 0.0f, mid, 0.0f, kLens + 2.0f}},
      {back, {-s * 0.20f, mid - 0.12f, d, 0.0f, mid, 0.0f, kLens}},
      // back to the whole ceremony: the files opening on both sides of it
      {std::min(back + 3.2f, home - 0.3f), {0.0f, 4.6f, 12.6f, 0.0f, 1.15f, -2.4f, 40.0f}},
      {home, {-0.4f, 4.4f, 12.2f, -0.6f, 1.15f, -2.5f, 40.0f}},
      // the home team with the trophy in the foreground, then along its row;
      // across in front of the trophy, and the same with the away team
      {home + 0.36f * lineupLen_, {0.5f, 2.0f, 5.6f, -3.7f, 1.4f, kRowZ, 42.0f}},
      {away - 0.25f, {-4.4f, 1.75f, 3.0f, -8.2f, 1.35f, kRowZ, 42.0f}},
      {away + 0.5f * lineupLen_, {-0.5f, 2.0f, 5.6f, 3.7f, 1.4f, kRowZ, 42.0f}},
      {end, {4.4f, 1.75f, 3.0f, 8.2f, 1.35f, kRowZ, 42.0f}},
  };
  float v[7] = {};
  through(keys, t, v);
  Shot out;
  out.pos = {v[0], v[1], v[2]};
  out.target = {v[3], v[4], v[5]};
  out.fovy = v[6];
  return out;
}

void MatchIntro::driveFinal(render::MatchCamera& cam, float dt) const {
  float t = stageTime_;
  if (stage_ == IntroStage::LineupHome) t += walkLen_;
  if (stage_ == IntroStage::LineupAway) t += walkLen_ + lineupLen_;
  const Shot s = finalShot(t);
  cam.shot(s.pos, s.target, s.fovy, 0.0f, dt);
}

}  // namespace rsf::matchday
