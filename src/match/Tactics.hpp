#pragma once
// Match tactics (Etapa 3): the team shape that can be dragged during a
// pause, the role of every position and the rules of substitutions.
//
// Shape coordinates are the ones of a formation slot: x 0 (left) .. 1
// (right), y 0 (own goal) .. 1 (opponents' goal), seen by the team itself.
#include <array>
#include <span>

#include "match/MatchTypes.hpp"
#include "players/Position.hpp"

namespace rsf::match {

// What a player is asked to do in his position. Each position has a natural
// role (the first of rolesFor), which plays exactly as the formation slot
// always did; the others move him and change his decisions.
enum class PlayerRole : uint8_t {
  Keeper,               // Goleiro
  SweeperKeeper,        // Goleiro líbero: higher off his line behind a high defence
  CentreBack,           // Zagueiro
  BallPlayingDefender,  // Zagueiro com saída: carries the ball out and plays it forward
  CoveringDefender,     // Zagueiro de cobertura: deeper, covers the space behind
  FullBack,             // Lateral
  AttackingFullBack,    // Lateral ofensivo: goes up the flank, overlaps, crosses
  DefensiveFullBack,    // Lateral defensivo: stays with the back line
  DefensiveMidfielder,  // Volante: screens the defence, no forward runs, safe passes
  CentralMidfielder,    // Meio-campista central: box to box, occasional runs
  AttackingMidfielder,  // Meia ofensivo: between the lines, runs, shoots, through balls
  WideMidfielder,       // Meia aberto: the flank, tracks back
  Winger,               // Ponta: high and wide, takes men on, crosses
  InsideForward,        // Ponta por dentro: cuts inside to shoot
  Striker,              // Centroavante
  Poacher,              // Atacante de área: on the last defender's shoulder, shoots
  FalseNine,            // Falso 9: drops into midfield and links the play
};
inline constexpr int kRoleCount = 17;

const char* roleName(PlayerRole r);         // "Meia ofensivo"
const char* roleDescription(PlayerRole r);  // one sentence, Portuguese
// Roles a position can be given; the first is its natural role.
std::span<const PlayerRole> rolesFor(Pos p);
PlayerRole naturalRole(Pos p);
bool roleFits(Pos p, PlayerRole r);

// How a role changes the play of a slot, relative to the natural role of
// the position (all zero for the natural role).
struct RoleTuning {
  float attackDepth = 0.0f;   // metres further forward in the shape when the team has the ball
  float defendDepth = 0.0f;   // ... when it does not
  float width = 1.0f;         // factor on the slot's distance from the middle
  float runs = 0.0f;          // runs behind the defence: 0 never .. 1 like a forward .. more
  float shoot = 0.0f;         // added to the value of a shot when he has the ball
  float dribble = 0.0f;       // ... of carrying it
  float pass = 0.0f;          // ... of a pass
  float through = 0.0f;       // ... of a through ball
  float cross = 0.0f;         // ... of a cross
  float sweep = 0.0f;         // keepers: how much higher he stands behind a high line (0 .. 1)
};
RoleTuning roleTuning(Pos slotPos, PlayerRole role);

// ---- Shape ----
inline constexpr float kShapeMinX = 0.05f, kShapeMaxX = 0.95f;
inline constexpr float kShapeMinY = 0.12f, kShapeMaxY = 0.90f;
inline constexpr float kShapeMinGap = 0.11f;  // two slots never closer than this

using Shape = std::array<Vector2, 11>;

// Position that a spot of the shape is played as (what a slot dragged
// there becomes): back line, wing-backs and holding midfield, midfield,
// attacking midfield, forward line; wide or central.
Pos posForSpot(Vector2 spot);
// The spot is inside the area outfield slots may use.
Vector2 clampSpot(Vector2 spot);
// A valid spot for `slot` as close as possible to `want`: inside the area
// and at least kShapeMinGap from every other slot in use (`used`; the
// goalkeeper's slot 0 never moves). Returns false, and the slot's current
// spot, when there is no room near `want`.
bool resolveSpot(const Shape& shape, const std::array<bool, 11>& used, int slot, Vector2 want, Vector2* out);

// ---- Substitutions (Law 3, as in most competitions) ----
inline constexpr int kMaxSubstitutions = 5;
inline constexpr int kMaxSubstitutionStops = 3;  // stoppages used to make them (half-time does not count)
inline constexpr float kSubstitutionStoppage = 30.0f;  // seconds added to the half for each one
inline constexpr float kLeaveSpeed = 4.2f;              // the player going off jogs (m/s)
inline constexpr float kLeaveTimeout = 14.0f;           // ... and is off by then in any case
inline constexpr float kSentOffSpeed = 2.9f;            // a player sent off walks (m/s)
// The computer's coach replaces a player whose need of a rest reaches this:
// minutes played / 90 x (1.25 - stamina) + 1.5 x (1 - breath) + 0.15 a yellow card.
inline constexpr float kCpuSubNeed = 0.45f;

}  // namespace rsf::match
