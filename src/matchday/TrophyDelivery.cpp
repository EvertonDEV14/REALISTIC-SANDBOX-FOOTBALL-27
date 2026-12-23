// The title ceremony on the stage (TitleCeremony): the medals, the rows
// behind the trophy, the trophy in the captain's hands and what everybody
// looks at.
#include <algorithm>
#include <cmath>

#include "match/BallHold.hpp"
#include "match/MatchTypes.hpp"
#include "matchday/CeremonyPlaces.hpp"
#include "matchday/TitleCeremony.hpp"
#include "render/PlayerModel.hpp"

namespace rsf::matchday {

using namespace rsf::match;
namespace pd = render::podium;
namespace at = places;

namespace {

constexpr float kWalk = 1.35f;
constexpr float kNoFace = 8.0f;  // (Actor::face: the way it walked)
constexpr int kExtras = render::kSceneFigures;
constexpr int kAuthority1 = kExtras + render::kExtraAuthority, kAuthority2 = kAuthority1 + 1;
constexpr int kReferee = render::kScenePlayers;

Vector2 sub(Vector2 a, Vector2 b) { return {a.x - b.x, a.y - b.y}; }
float smooth(float x) {
  x = std::clamp(x, 0.0f, 1.0f);
  return x * x * (3.0f - 2.0f * x);
}
// 0 before `a`, 1 after `b`; eased.
float ease(float a, float b, float t) { return smooth((t - a) / (b - a)); }
Vector2 mix(Vector2 a, Vector2 b, float k) { return {a.x + (b.x - a.x) * k, a.y + (b.y - a.y) * k}; }
uint32_t mix32(uint32_t x) {
  x ^= x >> 16;
  x *= 0x7feb352du;
  x ^= x >> 15;
  x *= 0x846ca68bu;
  x ^= x >> 16;
  return x;
}

}  // namespace

// ---------------------------------------------------------------------------
// The medals and the rows
// ---------------------------------------------------------------------------

void TitleCeremony::giveAllMedals() {
  for (int i : procession_) {
    medal_[static_cast<size_t>(i)] = true;
    medalPhase_[static_cast<size_t>(i)] = 2;
  }
  atSpot_ = -1;
}

// From the authority to his place, by the lane behind the trophy.
void TitleCeremony::toRow(int k, bool snap) {
  if (k < 0 || k >= others()) return;
  const int i = procession_[static_cast<size_t>(k)];
  Actor& a = actors_[static_cast<size_t>(i)];
  const at::Spot spot = at::rowSpot(k, others(), false);
  a.follow = -1;
  a.mood = Mood::Clap;
  a.moodWait = 0.3f + rnd();
  if (snap) {
    place(i, spot.at, spot.face);
    return;
  }
  walkTo(i, at::kPastAuthority, kWalk, spot.face, 0.0f, false);
  appendTo(i, Vector2{spot.at.x, at::kLaneZ}, false);
  appendTo(i, spot.at, false);
}

// The front row round the captain, turned to him and the trophy.
void TitleCeremony::closeRow(float farther) {
  const int n = others(), back = n - at::frontRow(n);
  for (int k = 0; k < n; ++k) {
    const int i = procession_[static_cast<size_t>(k)];
    const at::Spot spot = at::rowSpot(k, n, true);
    actors_[static_cast<size_t>(i)].follow = -1;
    if (len(sub(bodies_[static_cast<size_t>(i)].pos, spot.at)) > farther) place(i, spot.at, spot.face);
    else if (k >= back) walkTo(i, spot.at, 0.75f, spot.face, 0.5f * rnd(), false);
  }
}

// The captain to the trophy: from the authority, or (the medals skipped)
// from the lane.
void TitleCeremony::captainToTrophy(bool fromMedal) {
  if (captain_ < 0) return;
  if (!fromMedal) place(captain_, Vector2{-2.9f, at::kLaneZ}, 0.0f);
  walkTo(captain_, fromMedal ? at::kPastAuthority : Vector2{-0.7f, at::kLaneZ}, kWalk * 0.95f, at::kFront, 0.0f, false);
  if (fromMedal) appendTo(captain_, Vector2{-0.7f, at::kLaneZ}, false);
  appendTo(captain_, at::atTrophy(bodies_[static_cast<size_t>(captain_)].height), false);
}

// The cut in the middle of the medals: all but the last three have theirs
// and stand in their places (the broadcast shows the first ones and the last).
void TitleCeremony::compressMedals() {
  compressed_ = true;
  const int n = static_cast<int>(procession_.size());
  const int keep = std::min(3, n);
  for (int k = 0; k < n - keep; ++k) {
    const int i = procession_[static_cast<size_t>(k)];
    medal_[static_cast<size_t>(i)] = true;
    medalPhase_[static_cast<size_t>(i)] = 2;
    toRow(k, true);
    bodies_[static_cast<size_t>(i)].act = Act::None;
  }
  if (atSpot_ >= 0 && medalPhase_[static_cast<size_t>(atSpot_)] == 2) atSpot_ = -1;
  // the last ones on the steps, one behind the other, on their way to the authority
  for (int j = 0; j < keep; ++j) {
    const int k = n - keep + j;
    const int i = procession_[static_cast<size_t>(k)];
    if (medalPhase_[static_cast<size_t>(i)] != 0) continue;
    place(i, Vector2{at::kMedalSpot.x - 1.0f - at::kQueueGap * static_cast<float>(j), at::kLineZ}, 0.0f);
    walkTo(i, at::kMedalSpot, kWalk, at::kMedalFace, 0.0f, false);
    actors_[static_cast<size_t>(i)].follow = k > 0 ? procession_[static_cast<size_t>(k - 1)] : -1;
  }
  if (atSpot_ >= 0) place(atSpot_, at::kMedalSpot, at::kMedalFace);
}

void TitleCeremony::updateMedals(float dt) {
  const int n = static_cast<int>(procession_.size());
  // the one at the authority: the medal round his neck, then on
  if (atSpot_ < 0) {
    for (int k = 0; k < n; ++k) {
      const int i = procession_[static_cast<size_t>(k)];
      if (medalPhase_[static_cast<size_t>(i)] != 0 || !arrived(i)) continue;
      if (len(sub(bodies_[static_cast<size_t>(i)].pos, at::kMedalSpot)) > 0.25f) continue;
      if (std::fabs(wrapAngle(bodies_[static_cast<size_t>(i)].facing - at::kMedalFace)) > 0.35f) continue;  // still turning to him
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
      if (atSpot_ == captain_) {
        captainDone_ = stepTime_;
        captainToTrophy(true);
      } else {
        toRow(queueAt_[static_cast<size_t>(atSpot_)], false);
      }
      atSpot_ = -1;
    }
  }
}

// The team photo: everybody in his place, the captain with the trophy up.
void TitleCeremony::toPhoto() {
  std::vector<int> players, staff;
  for (int i : procession_)
    if (i != captain_) (i >= kExtras ? staff : players).push_back(i);
  const at::PhotoRows rows = at::photoRows(static_cast<int>(players.size()), static_cast<int>(staff.size()));
  auto stand = [&](int i, at::Spot spot) {
    place(i, spot.at, spot.face);
    actors_[static_cast<size_t>(i)].mood = Mood::Still;
    actors_[static_cast<size_t>(i)].due = Gesture::Count;
    bodies_[static_cast<size_t>(i)].act = Act::None;
  };
  int riser = 0;
  for (size_t k = 0; k < players.size(); ++k) {
    const int i = players[k], j = static_cast<int>(k);
    if (j < rows.kneeling) {
      const at::Spot spot = at::photoKneeling(j, rows.kneeling);
      stand(i, spot);
      gesture(i, Gesture::PhotoKneel, 1e4f, Vector2{spot.at.x > 0.01f ? -1.0f : 1.0f, 0.0f});
      bodies_[static_cast<size_t>(i)].actTime = 1.0f;
    } else if (j < rows.kneeling + rows.beside) {
      stand(i, at::photoBeside(j - rows.kneeling));
    } else {
      stand(i, at::photoRiser(riser++));
    }
  }
  for (int i : staff) stand(i, at::photoRiser(riser++));
  if (captain_ >= 0) stand(captain_, {at::kPhotoCaptain, at::kFront});
}

// ---------------------------------------------------------------------------
// The trophy
// ---------------------------------------------------------------------------

TitleCeremony::Hold TitleCeremony::hold() const {
  Hold h;
  if (holder_ < 0) return h;
  const render::TrophyHandling& T = cast_.trophy;
  const Body& b = bodies_[static_cast<size_t>(holder_)];
  const float hs = hold::bodyScale(b.height), t = stepTime_;
  // on the pedestal, as he stands
  const Vector3 stand = hold::toLocal(b, {pd::kPlinth.x, pd::kHeight + pd::kPlinthHeight - b.floorY, pd::kPlinth.y}, 1.0f);
  constexpr float kClear = pd::kPlinthHeight + 0.025f;  // (its foot, clear of the pedestal)
  h.foot = stand;
  h.grip = T.handles;
  Vector3 reaching{};       // his hands on their way to it, and how far that still is
  float width = 0.0f, off = 0.0f;
  switch (step_) {
    case CeremonyStep::Trophy: {
      // his hands go to the handles, up to his lips, out in front to both
      // sides (he turns: update), and back on the pedestal
      const float s = heldFor_;
      if (s < kReached) {
        // from where they hang up in front of him, then out over the pedestal
        const float u = smooth(s / kReached), v = 1.0f - u;
        const Vector3 on{stand.x, stand.y + T.handles.y, stand.z};
        const Vector3 p0{0.07f * hs, 0.86f * hs, 0.0f}, p1{0.10f * hs, 1.30f * hs, 0.0f}, p2{0.30f, std::max(on.y, kClear + 0.2f), 0.0f};
        reaching = Vector3Add(Vector3Add(Vector3Scale(p0, v * v * v), Vector3Scale(p1, 3.0f * v * v * u)),
                              Vector3Add(Vector3Scale(p2, 3.0f * v * u * u), Vector3Scale(on, u * u * u)));
        width = 0.25f * hs + (T.handles.x - 0.25f * hs) * u + 0.05f * std::sin(PI * u);
        off = 1.0f;
      }
      const float ck = std::cos(T.kissTilt), sk = std::sin(T.kissTilt);
      const Vector3 kiss{render::kKissLips.x * hs + T.kiss.x * ck + T.kiss.y * sk,
                         std::max(kClear, render::kKissLips.y * hs + T.kiss.x * sk - T.kiss.y * ck), 0.0f};
      const Vector3 show{0.43f * hs, kClear + 0.05f, 0.0f};
      constexpr float kShowTilt = -0.12f;
      if (s < kKissed) {
        // (up off the pedestal first, then to him)
        const float u = std::clamp((s - kReached - 0.05f) / 0.85f, 0.0f, 1.0f);
        const float up = smooth(std::min(1.0f, 1.3f * u)), in = smooth((u - 0.2f) / 0.8f);
        h.foot = {stand.x + (kiss.x - stand.x) * in, stand.y + (kiss.y - stand.y) * up, stand.z * (1.0f - in)};
        h.tilt = T.kissTilt * smooth(u);
      } else if (s < kShown) {
        const float u = ease(kKissed, kKissed + 0.55f, s);
        h.foot = Vector3Lerp(kiss, show, u);
        h.tilt = T.kissTilt + (kShowTilt - T.kissTilt) * u;
      } else {
        // (over its place first, then down)
        const float u = std::clamp((s - kShown) / 0.75f, 0.0f, 1.0f);
        const float out = smooth(std::min(1.0f, 1.35f * u)), down = smooth((u - 0.25f) / 0.75f);
        h.foot = {show.x + (stand.x - show.x) * out, show.y + (stand.y - show.y) * down, stand.z * out};
        h.tilt = kShowTilt * (1.0f - smooth(u));
      }
      h.bow = ease(kReached + 0.4f, kReached + 0.9f, s) * (1.0f - ease(kKissed, kKissed + 0.4f, s));
      h.grab = ease(kReached, kReached + 0.16f, s) * (1.0f - ease(kShown + 0.62f, kShown + 0.78f, s));
      break;
    }
    case CeremonyStep::Suspense: {
      // from the handles down to the base, bent under it, a last breath
      const float u = ease(0.15f, 0.75f, t);
      h.grip = mix(T.handles, T.base, u);
      h.grip.x += 0.045f * std::sin(PI * u);
      h.knees = ease(0.3f, 1.05f, t) * (1.0f - 0.18f * (0.5f - 0.5f * std::cos(2.0f * PI * 1.7f * std::max(0.0f, t - 1.05f))));
      h.grab = ease(kSuspense - 0.3f, kSuspense - 0.05f, t);
      break;
    }
    case CeremonyStep::Lift:
    case CeremonyStep::Aerial:
    case CeremonyStep::Lap:
    case CeremonyStep::Photo:
    case CeremonyStep::Done: {
      h.grip = T.base;
      h.grab = 1.0f;
      // up by the base in front of him, out of the way of his face, to over
      // his head; then up and down with the others' jumps
      constexpr float kTop = 1.975f;
      const Vector3 top{0.06f * hs, kTop * hs, 0.0f};
      const float u = step_ == CeremonyStep::Lift ? ease(0.05f, 0.85f, t) : 1.0f;
      if (u < 1.0f) {
        const Vector3 c1{0.50f, 1.45f * hs, 0.0f}, c2{0.42f * hs, 2.02f * hs, 0.0f};
        const float v = 1.0f - u;
        h.foot = Vector3Add(Vector3Add(Vector3Scale(stand, v * v * v), Vector3Scale(c1, 3.0f * v * v * u)),
                            Vector3Add(Vector3Scale(c2, 3.0f * v * u * u), Vector3Scale(top, u * u * u)));
        h.knees = 1.0f - ease(0.0f, 0.45f, t);
      } else {
        const float deep = step_ == CeremonyStep::Photo ? 0.05f : 0.13f;
        const float low = deep * (0.5f + 0.5f * std::cos(2.0f * PI * (cheer_ - kBeat0 - kBeat) / kBeat));
        h.foot = {top.x + 0.35f * low, top.y - low * hs, 0.0f};
        h.knees = 2.2f * low;
      }
      break;
    }
    default: break;
  }
  h.hands = {h.foot.x - h.grip.y * std::sin(h.tilt), h.foot.y + h.grip.y * std::cos(h.tilt), h.foot.z};
  if (off > 0.0f) h.hands = reaching, h.grip.x = width;
  return h;
}

float TitleCeremony::trophyLift() const {
  if (holder_ < 0) return 0.0f;
  const float hs = hold::bodyScale(bodies_[static_cast<size_t>(holder_)].height);
  return std::clamp((hold().foot.y / hs - 1.2f) / 0.75f, 0.0f, 1.0f);
}

// ---------------------------------------------------------------------------
// What everybody looks at
// ---------------------------------------------------------------------------

Vector3 TitleCeremony::faceOf(int i) const {
  const Body& b = bodies_[static_cast<size_t>(std::clamp(i, 0, render::kSceneCast - 1))];
  return {b.pos.x, b.floorY + 1.64f * hold::bodyScale(b.height), b.pos.y};
}

Vector3 TitleCeremony::trophyMiddle() const {
  const float up = 0.5f * cast_.trophy.height;
  if (holder_ < 0) return {pd::kPlinth.x, pd::kHeight + pd::kPlinthHeight + up, pd::kPlinth.y};
  const Body& b = bodies_[static_cast<size_t>(holder_)];
  const Hold h = hold();
  const Vector3 w = hold::toWorld(b, h.foot, 1.0f);
  return {w.x, b.floorY + w.y + up, w.z};
}

void TitleCeremony::fillGaze(render::CeremonyFrame& c) const {
  using Gaze = render::CeremonyFrame::Gaze;
  const float t = stepTime_;
  auto standing = [&](int i) { return len(bodies_[static_cast<size_t>(i)].vel) < 0.35f; };
  // one of a few things to look at, for a while each: 0..1 by figure and time
  auto turn = [&](int i, float every) {
    const uint32_t who = mix32(static_cast<uint32_t>(i) * 7919u + cast_.seed);
    const float phase = static_cast<float>(who & 1023u) / 1024.0f;
    const uint32_t h = mix32(who + static_cast<uint32_t>(time_ / every + phase) * 2654435761u);
    return static_cast<float>(h & 0xFFFFu) / 65536.0f;
  };
  // the crowd of the main stand, from where he stands
  auto crowd = [&](int i, float high) {
    const Vector2 p = bodies_[static_cast<size_t>(i)].pos;
    return Vector3{1.4f * p.x, high, p.y + 24.0f};
  };
  auto look = [&](int i, Vector3 at, float weight) { c.gaze[static_cast<size_t>(i)] = Gaze{at, weight}; };
  auto everybodyElse = [&](auto&& of) {
    for (int i : procession_)
      if (i != captain_ && actors_[static_cast<size_t>(i)].on) of(i);
    for (int i : {kAuthority1, kAuthority2, kReferee, kReferee + 1, kReferee + 2})
      if (actors_[static_cast<size_t>(i)].on) of(i);
  };
  const Vector3 cup = trophyMiddle();
  switch (step_) {
    case CeremonyStep::Medals: {
      const Vector3 spot{at::kMedalSpot.x, pd::kHeight + 1.55f, at::kMedalSpot.y};
      everybodyElse([&](int i) {
        if (i == kAuthority1 || i == kAuthority2) {
          look(i, atSpot_ >= 0 ? faceOf(atSpot_) : spot, 0.85f);
          return;
        }
        if (i == atSpot_ || !standing(i)) return;  // (his head bowed for it; walking: ahead)
        const float r = turn(i, 2.8f);
        if (r < 0.55f) look(i, spot, 0.9f);
        else if (r < 0.8f) look(i, crowd(i, 9.0f), 0.7f);
        else look(i, cup, 0.85f);
      });
      if (captain_ >= 0 && hasMedal(captain_) && atSpot_ != captain_) look(captain_, cup, 0.8f);
      break;
    }
    case CeremonyStep::Trophy: {
      const Vector3 captain = faceOf(captain_);
      everybodyElse([&](int i) { look(i, holder_ < 0 || turn(i, 1.9f) < 0.35f ? captain : cup, 0.95f); });
      if (captain_ < 0) break;
      const float s = holder_ >= 0 ? heldFor_ : 0.0f;
      const bool showing = s > kKissed + 0.2f && s < kShown;
      if (showing) {
        const Body& b = bodies_[static_cast<size_t>(captain_)];
        const Vector2 f = fromAngle(b.facing);
        look(captain_, {b.pos.x + 20.0f * f.x, 7.0f, b.pos.y + 20.0f * f.y}, 0.85f);
      } else {
        look(captain_, cup, 0.9f * (1.0f - hold().bow));
      }
      break;
    }
    case CeremonyStep::Suspense: {
      const Vector3 captain = faceOf(captain_);
      everybodyElse([&](int i) { look(i, turn(i, 1.3f) < 0.5f ? captain : cup, 0.95f); });
      // round the teammates on both sides (the one the camera is on last),
      // then the stands
      if (captain_ < 0) break;
      const Vector2 p = bodies_[static_cast<size_t>(captain_)].pos;
      if (t < 0.7f) look(captain_, cup, 0.7f);
      else if (t < 1.25f) look(captain_, {p.x - 1.3f, captain.y - 0.15f, p.y + 0.5f}, 0.85f);
      else if (t < 2.05f) look(captain_, {p.x + 1.3f, captain.y - 0.15f, p.y + 0.5f}, 0.85f);
      else look(captain_, crowd(captain_, 5.0f), 0.8f);
      break;
    }
    case CeremonyStep::Lift:
    case CeremonyStep::Aerial:
      everybodyElse([&](int i) {
        if (t < 1.1f || turn(i, 1.7f) < 0.5f) look(i, cup, 0.95f);
        else look(i, crowd(i, 11.0f), 0.7f);
      });
      if (captain_ >= 0) {
        if (turn(captain_, 1.5f) < 0.4f && t > 0.8f) look(captain_, cup, 0.8f);
        else look(captain_, crowd(captain_, 9.0f), 0.8f);
      }
      break;
    case CeremonyStep::Lap: {
      const Vector3 fans = fans_[static_cast<size_t>(cast_.champion)];
      everybodyElse([&](int i) { look(i, turn(i, 2.2f) < 0.3f ? cup : Vector3{fans.x, fans.y + 3.0f, fans.z}, 0.75f); });
      if (captain_ >= 0) look(captain_, {fans.x, fans.y + 4.0f, fans.z}, 0.8f);
      break;
    }
    case CeremonyStep::Photo:
      for (int i : procession_) look(i, Vector3{0.0f, 2.0f, -19.2f}, 0.95f);
      break;
    default: break;
  }
}

}  // namespace rsf::matchday
