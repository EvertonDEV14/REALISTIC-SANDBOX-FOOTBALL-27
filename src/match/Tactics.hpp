#pragma once
// Match tactics (Etapa 3): the team shape that can be dragged during a
// pause, the role of every position and the rules of substitutions.
//
// Shape coordinates are the ones of a formation slot: x 0 (left) .. 1
// (right), y 0 (own goal) .. 1 (opponents' goal), seen by the team itself.
#include <array>
#include <span>
#include <string>
#include <vector>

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

// The zones of the pitch and the position each one makes (item 3.2: the
// board shows them while a player is dragged): a grid over the area outfield
// slots may use, its column edges `xs` (left to right) and row edges `ys`
// (own goal up), from the very edges posForSpot uses; each cell is one
// position. A position may take more than one cell (the wing-back's runs
// up the touchline), never cells apart.
struct PositionZones {
  std::vector<float> xs, ys;
  std::vector<Pos> cells;  // row by row from the own goal, left to right
  int cols() const { return static_cast<int>(xs.size()) - 1; }
  int rows() const { return static_cast<int>(ys.size()) - 1; }
  Pos at(int col, int row) const { return cells[static_cast<size_t>(row * cols() + col)]; }
};
const PositionZones& positionZones();

// The goal of the team itself (item 3.2: "perto do próprio gol: goleiro"):
// an outfield player dropped there goes in goal and the goalkeeper takes
// his place. Shape coordinates as dropped, before they are kept inside the
// outfield area (which ends at kShapeMinY, short of it).
inline constexpr Vector2 kKeeperSpot{0.50f, 0.06f};
inline constexpr float kKeeperZoneTop = 0.095f;
inline constexpr float kKeeperZoneHalfWidth = 0.22f;
bool inKeeperZone(Vector2 spot);

// ---- Lines and the name of the formation ----
// The lines of a shape, back to front: the defence (with the wing-backs of
// a back five, wide and deep), the holding midfield, the midfield (with the
// wing-backs of a back three), the attacking midfield and the attack. The
// bands are the ones of posForSpot.
enum class ShapeLine : uint8_t { Defence, Holding, Midfield, Attacking, Attack };
inline constexpr int kShapeLineCount = 5;
ShapeLine lineForSpot(Vector2 spot);
const char* shapeLineName(ShapeLine l);  // "Defesa", "Volantes", "Meio-campo", "Meias", "Ataque"
struct ShapeLines {
  std::array<int, kShapeLineCount> count{};  // outfield players in each line
  std::array<int, 11> line{};                // each slot's line; -1: the goalkeeper's slot or a slot not in use
};
// How the slots in use (`used`; the goalkeeper's slot 0 is not counted)
// stand in lines. The lines of the midfield standing close together are one
// (a holding player just behind the others: "4-3-3", as it is said, rather
// than "4-1-2-3"), and so is a single holding midfielder, or a midfield of
// one, with no attacking midfield.
ShapeLines shapeLines(const Shape& shape, const std::array<bool, 11>& used);
// The formation as it stands, the players of each line back to front:
// "4-3-3", "5-2-3" (a midfielder taken to the back line), "4-2-3-1".
std::string formationName(const ShapeLines& lines);
inline std::string formationName(const Shape& shape, const std::array<bool, 11>& used) {
  return formationName(shapeLines(shape, used));
}

// ---- Substitutions (Law 3, as in most competitions) ----
inline constexpr int kMaxSubstitutions = 5;
inline constexpr int kMaxSubstitutionStops = 3;  // stoppages used to make them (half-time does not count)
inline constexpr float kSubstitutionStoppage = 30.0f;  // seconds added to the half for each one
inline constexpr float kLeaveSpeed = 4.2f;              // the player going off jogs (m/s)
inline constexpr float kLeaveTimeout = 14.0f;           // ... and is off by then in any case
inline constexpr float kSentOffSpeed = 2.9f;            // a player sent off walks (m/s)
// The computer's coach replaces a player whose need of a rest reaches this:
// what the match has taken from his legs (1 - MatchPlayer::reserve) + 0.1 a
// yellow card. One much weaker than him only comes on if it is this much more.
inline constexpr float kCpuSubNeed = 0.28f;
inline constexpr float kCpuSubSpent = 0.12f;

}  // namespace rsf::match
