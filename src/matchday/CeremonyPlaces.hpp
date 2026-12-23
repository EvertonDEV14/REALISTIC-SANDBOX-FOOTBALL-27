#pragma once
// The places of the title ceremony (TitleCeremony) on the stage of
// render/Ceremony.hpp: metres of the pitch (x along it, y towards the main
// stand and its cameras), facings in radians (0 = +x).
//
// The champions come up the steps on the left, one behind the other, and
// stop at the first authority: he and the one getting his medal face each
// other along the stage, so that the cameras in front see both from the
// side. Then past him and by the lane between the trophy and the front row
// to their places, the farthest first: nobody ever crosses anybody. The
// captain, last, stops at the trophy.
#include <algorithm>
#include <cmath>

#include "raylib.h"
#include "render/Ceremony.hpp"

namespace rsf::matchday::places {

namespace pd = render::podium;

inline constexpr float kFront = PI * 0.5f;  // facing +y: the main stand, the cameras
inline constexpr float kBack = -PI * 0.5f;

inline constexpr float kLineZ = -28.6f;   // the queue, the steps, the medals
inline constexpr float kLaneZ = -28.02f;  // the lane behind the trophy
inline constexpr float kQueueX0 = -8.75f, kQueueGap = 1.0f;
inline constexpr Vector2 kStepsFoot{-(pd::kHalfLength + pd::kSteps) - 0.75f, kLineZ};  // on the grass
inline constexpr Vector2 kStepsTop{-pd::kHalfLength + 0.4f, kLineZ};                   // up on the stage
inline constexpr Vector2 kMedalSpot{-5.05f, kLineZ};
inline constexpr float kMedalFace = 0.0f;
inline constexpr Vector2 kAuthority1{-4.2f, -28.72f}, kAuthority2{-3.35f, -28.95f};
inline constexpr Vector2 kPastAuthority{-4.62f, -28.1f};  // round him, into the lane
// The captain at the trophy: as close as the pedestal lets him (a tall one's
// knees come further forward), a little to the left of it: from in front his
// face is seen beside it, not behind it.
inline Vector2 atTrophy(float height) {
  return {pd::kPlinth.x - 0.12f, pd::kPlinth.y - 0.64f - std::clamp(0.25f * (height - 1.80f), -0.04f, 0.05f)};
}
// The referees on the grass at the right end of the stage.
inline Vector2 officialSpot(int k) { return {8.75f + 0.95f * static_cast<float>(k), -27.35f + 0.2f * static_cast<float>(k)}; }
inline constexpr float kOfficialFace = 2.7f;

// The box walkers keep out of: the stage, its steps and the arch.
inline constexpr float kBoxX = pd::kHalfLength + pd::kSteps + 1.2f;
inline constexpr float kBoxZ0 = pd::kStageBack - 0.4f, kBoxZ1 = pd::kFront + 1.0f;

struct Spot {
  Vector2 at{};
  float face = kFront;
};

// The champions behind the trophy, `n` of them without the captain, in the
// order they get their medals: the back row on the riser, then the front
// row, each from the right end to the left one. The middle of the front row
// stays open (the captain).
inline int frontRow(int n) { return std::min(6, 2 * ((n + 2) / 4)); }
inline Spot rowSpot(int k, int n, bool closed) {
  const int front = frontRow(n), back = n - front;
  if (k < back) return {{(0.5f * static_cast<float>(back - 1) - static_cast<float>(k)) * 0.76f, -29.62f}, kFront};
  const int j = k - back, half = front / 2;
  const float side = j < half ? 1.0f : -1.0f;
  const int c = j < half ? half - 1 - j : j - half;  // from the middle out
  if (!closed) return {{side * (0.92f + 0.76f * static_cast<float>(c)), -28.86f}, kFront};
  // round the captain with the trophy, turned to him
  static constexpr float kX[3] = {0.76f, 1.50f, 2.22f}, kZ[3] = {-28.52f, -28.38f, -28.12f}, kTurn[3] = {0.35f, 0.45f, 0.6f};
  const int q = std::min(c, 2);
  return {{side * kX[q], kZ[q]}, kFront + side * kTurn[q]};
}

// The team photo (the pedestal gone): the front row on one knee, the captain
// in the middle of the second with the trophy, the others on the riser
// between the heads, the staff last (at its ends).
struct PhotoRows {
  int kneeling = 0, beside = 0;  // of the players; everybody else on the riser
};
inline PhotoRows photoRows(int players, int staff) {
  PhotoRows r;
  const int n = players + staff;
  r.kneeling = std::min({players, 4, (n + 2) / 3});
  r.beside = std::min({players - r.kneeling, 4, 2 * ((n - r.kneeling + 2) / 4)});
  return r;
}
inline constexpr Vector2 kPhotoCaptain{0.0f, -28.95f};
inline Spot photoKneeling(int k, int of) { return {{(static_cast<float>(k) - 0.5f * static_cast<float>(of - 1)) * 0.9f, -28.15f}, kFront}; }
inline Spot photoBeside(int k) { return {{(k % 2 == 0 ? -1.0f : 1.0f) * (0.76f + 0.76f * static_cast<float>(k / 2)), kPhotoCaptain.y}, kFront}; }
inline Spot photoRiser(int k) { return {{(k % 2 == 0 ? -1.0f : 1.0f) * (0.38f + 0.76f * static_cast<float>(k / 2)), -29.62f}, kFront}; }

}  // namespace rsf::matchday::places
