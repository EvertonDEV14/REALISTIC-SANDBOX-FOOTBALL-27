#pragma once
// The confrontation before a straight red card (Etapa 3, item 2.2): rare, and
// only for a foul that is especially violent or needless. A teammate of the
// player who was fouled runs at the offender; they square up to each other,
// one shoves the other in the chest, he comes back at him, they have each
// other by the shirt; the referee and a teammate of each get in among them
// and take them apart; then the offender is shown the red card (it is
// recorded, and he is out of the match, when it is shown).
//
// The match moves and times them by these (MatchClash.cpp); the renderer puts
// their hands on each other from the same places (Gesture::FaceOff, Shove,
// Grab, HoldBack, Part); the presentation frames it (matchday/Cinematics).
#include "match/MatchPlayer.hpp"

namespace rsf::match::clash {

// How likely one is after a straight red for a foul of `severity`
// (Match::kRedFoul and over), the ball `away` metres from the contact as it
// came: the more violent and the less it had to do with the ball the
// likelier. 0 for a foul that is not worth a red by itself.
float likely(float severity, float away);

// Between the two of them, for 1.80 m (m): nose to nose, and holding each
// other's shirt (leaning into it, with room for the steps of both); and
// between somebody held back and who holds him.
inline constexpr float kFaceGap = 0.62f, kGripGap = 0.74f, kHoldGap = 0.60f;
float gap(const Body& a, const Body& b, float of);

// Up to each other they stand a little to one side, both to the same one: the
// feet of the one go between those of the other. Which way one is turned then.
float facing(const Body& me, const Body& mate);

// The shove (s from when it begins): the hands drawn back, both palms on his
// chest, the arms at full stretch; until the arms are down again.
inline constexpr float kShoveHit = 0.24f, kShoveOut = 0.42f, kShove = 0.85f;

// Holding each other's shirt they pull and push, about once every so many s.
inline constexpr float kTug = 1.15f;
// Where one tug is, -1 (pulled to himself) .. 1 (pushed away), `t` s after
// they took hold; the two of them are opposite.
float tug(float t);

}  // namespace rsf::match::clash
