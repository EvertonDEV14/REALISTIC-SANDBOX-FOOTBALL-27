#pragma once
// The ball in the hands: a goalkeeper catching, carrying, throwing or
// kicking it from the hands, and a throw-in taker picking it up and throwing
// it. The match moves the ball along this path while it is held and releases
// it from it; the renderer puts the hands on the same point. Both sides use
// the same function, so the ball is drawn between the hands and the physics
// takes over exactly where it leaves them.
//
// Points are in the frame of a 1.80 m figure standing at the body position:
// x forward, y up, z towards its left, in metres before scaling with the
// player's height.
#include "match/MatchPlayer.hpp"

namespace rsf::match::hold {

// Ball held in front of the chest (Body::holdFrom starts here: no gather).
inline constexpr Vector3 kChest{0.29f, 1.15f, 0.0f};
// A throw, and a kick from the hands, of somebody who is turned to where it
// goes already (s); it goes on this long after the release (Match::
// updateActions).
inline constexpr float kThrowTime = 0.45f, kVolleyTime = 0.55f;
inline constexpr float kFollow = 0.22f;
// Part of Act::PlaceBall at which the ball is on the grass and let go; the
// hands come back up for the rest of it.
inline constexpr float kPlaceRelease = 0.62f;
// Where Act::PlaceBall puts the ball: on the grass in front of the feet.
inline constexpr float kPlaceAhead = 0.40f;
// Where a throw-in taker has the ball lying when he stops to pick it up: clear
// of his toes, his last step included.
inline constexpr float kPickAhead = 0.47f;

// A ball lying still that somebody goes to pick up (a throw-in, a ball fetched
// for a restart, out of the net after a goal). He stops with it in front of
// his feet, at `kPickAhead`: whether he is there, all but standing and turned
// to it (somebody who has been by it for `kHeldUp` s without getting there
// takes it from where he is); he bends down to it and lifts it, and until it
// is well past his knees he stays where he is (`liftsBall`).
inline constexpr float kHeldUp = 3.0f;
bool overBall(const Body& b, Vector3 ball, float scale, float byIt = 0.0f);
void pickUp(Body& b, Vector3 ball, float scale);
bool liftsBall(const Body& b);

// Where the ball he holds is now (it was at `ball`): with his hands, or on
// the grass where it lies until they have it (Body::holdFrom follows it while
// he comes to a stop).
Vector3 carried(Body& b, bool keeper, Vector3 ball);

// Scale of a figure `heightM` tall relative to the 1.80 m skeleton (the
// renderer uses the same limits).
float bodyScale(float heightM);

// A throw-in from `spot` on the touchline: where its taker stands to pick the
// ball up from the line, just off the pitch, and the way he faces there (into
// the pitch).
Vector2 throwInPlace(Vector2 spot, float scale);
float throwInFacing(Vector2 spot);

struct Point {
  Vector3 local{};       // centre of the ball
  bool inHands = false;  // the hands are on it (false: dropped for the kick, or released)
  float oneHand = 0.0f;  // 0..1: gone over onto the right hand alone (keeper's overarm throw)
  float reach = 1.0f;    // 0..1: hands still going down to a ball that waits low
};

// Where the held ball is for the body's action and time. After a release
// (follow-through of a throw) it is where the hands go on without the ball.
Point path(const Body& b, bool keeper, float scale);
// A kick from the hands: how long the ball has been falling as the foot meets
// it, low in front of him.
float volleyFall(float scale);
// Time from the moment the ball was taken until it rests at the chest.
float gatherTime(const Body& b, bool keeper);

Vector3 toWorld(const Body& b, Vector3 local, float scale);
Vector3 toLocal(const Body& b, Vector3 world, float scale);

// World position of the ball held by `b` (scaled with b.height).
Vector3 ballPoint(const Body& b, bool keeper);
// World position at which the current action lets the ball go (actTime =
// actDur): the throw's release point, or the falling ball at the kick.
Vector3 releasePoint(const Body& b, bool keeper);

}  // namespace rsf::match::hold
