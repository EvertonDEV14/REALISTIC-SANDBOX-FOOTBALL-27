// Invisible restriction zones (Laws 8, 12, 13-17): the region each player may
// not enter while the ball is dead, and around a goalkeeper who holds the ball
// in his hands. Nothing is drawn and there are no physical walls: the zones
// steer the commands of every player (CPU and human alike), refuse pushes that
// would take a player into his zone, and the restart waits until everybody is
// clear. They vanish the moment the ball is in play.
#pragma once

#include <array>
#include <cstdint>

#include "match/MatchTypes.hpp"

namespace rsf::match {

class Match;

namespace zones {

struct Shape {
  enum Kind : uint8_t { Disc, Box };
  Kind kind = Disc;
  Vector2 c{0.0f, 0.0f};  // disc centre
  float r = 0.0f;         // disc radius
  float x0 = 0.0f, x1 = 0.0f, y0 = 0.0f, y1 = 0.0f;  // box (half-planes use far bounds)
};

// Union of up to four shapes.
struct Region {
  std::array<Shape, 4> s{};
  int n = 0;
  Vector2 vel{0.0f, 0.0f};  // the region moves with a keeper who holds the ball
  bool empty() const { return n == 0; }
  void disc(Vector2 c, float r);
  void box(float x0, float x1, float y0, float y1);
};

inline constexpr float kTeammateRoom = 2.0f;     // the taker's teammates keep off the ball
inline constexpr float kThrowInDistance = 2.0f;  // Law 15
inline constexpr float kDropBallDistance = 4.0f; // Law 8
inline constexpr float kKeeperHoldRoom = 2.0f;   // nobody challenges a keeper holding the ball (Law 12)
inline constexpr float kPitchMargin = 0.3f;      // legal points stay this far inside the lines

// The region forbidden to player i now. Empty while the ball is in play
// (except around a keeper who holds it) and for the taker, the keeper facing a
// penalty and players who are not on the pitch.
Region regionFor(const Match& m, int i);

// Signed distance from p to the region: negative inside. `outward`, when
// given, is the unit direction away from the nearest edge.
float clearance(const Region& r, Vector2 p, Vector2* outward = nullptr);

// The nearest point to p that is at least `margin` clear of the region and on
// the pitch (p itself when it already is).
Vector2 legalPoint(const Region& r, Vector2 p, float margin);

// Player i is inside his region by more than `tolerance` metres.
bool inside(const Match& m, int i, float tolerance);
// Nobody is inside his region (by more than `tolerance`).
bool allClear(const Match& m, float tolerance);

// Before the players move: fills m.zoneRegion / m.zoneClear and steers the
// commands. A player inside his region walks out by the nearest exit (one who
// ran in as the ball went dead brakes first, or runs on through a small one);
// a player outside cannot step in: the inward part of his movement is taken
// away near the edge, so he slides along it (CPU players go round it).
void steer(Match& m);
// Moving player i to p would take him into the region he had cleared.
bool wouldEnter(const Match& m, int i, Vector2 p);
// After movement and collisions (restarts only): a player who had cleared his
// region and slips over its edge (his momentum, a push) is eased back to it.
void settle(Match& m);

}  // namespace zones
}  // namespace rsf::match
