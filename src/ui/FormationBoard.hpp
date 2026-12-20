#pragma once
#include <array>
#include <cstdint>
#include <string>

#include "match/Tactics.hpp"
#include "raylib.h"

// The formation board shared by the lineup before a match and the tactics
// during it (item 3.2): drawn over views::pitch, the slots placed with
// views::slotPosition (the team attacks up the board).
namespace rsf::board {

// Board point of a spot of the shape (x 0 left .. 1 right, y 0 own goal .. 1 opponents' goal).
Vector2 point(Vector2 spot, Rectangle board);

// The lines of a shape in words, back to front: "Defesa 4 · Meio-campo 3 · Ataque 3".
std::string linesText(const match::ShapeLines& lines);
// A shape that leaves the team exposed (it is allowed: the board says so); "" when it does not.
std::string exposedWarning(const match::ShapeLines& lines);

// The header over the opponents' end: the formation, its lines and the warning.
void header(Rectangle board, const std::string& title, Color titleColor, const match::ShapeLines& lines);

// What the zones light while a player is dragged.
struct ZoneLight {
  bool zone = false;  // the zone of `pos` is lit...
  Pos pos = Pos::CM;
  bool warn = false;  // ... in the warning colour (no room there)
  bool goal = false;  // the team's goal is lit: he would go in goal
};
// The zones of the pitch and the position each one makes (the very zones of
// match::posForSpot), each named once, and the team's goal.
void zones(Rectangle board, const ZoneLight& light);

// The lines of a shape: the players of each line joined across the pitch.
// `at`: the board point of each slot; `show`: the slots on the board.
void lines(const match::ShapeLines& lines, const std::array<Vector2, 11>& at, const std::array<bool, 11>& show, Color col);

// The label over a dragged shirt: the position the drop makes him.
void dragLabel(Vector2 shirt, float shirtSize, const std::string& text, Color col);

// ---- Dragging a player on the board ----
inline constexpr float kPickRadius = 34.0f;  // a press this close to a shirt takes it
inline constexpr float kDragStart = 8.0f;    // pixels before a press becomes a drag

// The slots on the board.
struct BoardSlots {
  match::Shape shape{};              // where each slot plays
  std::array<Pos, 11> pos{};         // the position each slot is
  std::array<bool, 11> used{};       // outfield slots in use (slot 0, the goalkeeper's: not counted)
  std::array<Vector2, 11> at{};      // board points (slot 0: the goalkeeper)
  std::array<bool, 11> swappable{};  // the player of the slot may go in goal (on the pitch, not walking off)
};
// What dropping the player being dragged would do where the pointer is.
enum class DropKind : uint8_t {
  None,
  Move,           // his slot goes to `spot`
  NoRoom,         // no free spot near it: nothing changes
  ToGoal,         // dropped in the team's goal: he swaps with the goalkeeper
  KeeperSwap,     // the goalkeeper dropped on the player of `target`: they swap
  KeeperNowhere,  // the goalkeeper dropped on nobody: he stays in goal
};
struct DropPlan {
  DropKind kind = DropKind::None;
  Vector2 want{0, 0};     // the pointer in shape coordinates (not kept inside the area)
  Vector2 spot{0, 0};     // Move: where the slot goes (inside the area, clear of the others)
  Vector2 ghost{0, 0};    // the board point where the dragged shirt is drawn
  Pos pos = Pos::CM;      // the position identified there (KeeperSwap: the one the goalkeeper takes)
  int target = -1;        // ToGoal, KeeperSwap: the slot of the player who goes in goal
  match::Shape shape{};   // the shape the drop leaves
  std::string formation;  // ... and its name
};
// `press`: the slot dragged (0: the goalkeeper).
DropPlan planDrop(const BoardSlots& slots, int press, Vector2 pointer, Rectangle board);
// The lines of the shape a drop leaves (no drag: of the shape as it is).
inline match::ShapeLines planLines(const BoardSlots& slots, const DropPlan& d) {
  return match::shapeLines(d.kind == DropKind::None ? slots.shape : d.shape, slots.used);
}

}  // namespace rsf::board
