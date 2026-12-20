#pragma once
#include <memory>
#include <string>
#include <vector>

#include "app/Dialogs.hpp"
#include "match/Match.hpp"
#include "ui/FormationBoard.hpp"

namespace rsf::matchday {

// Tactics during a pause or at half-time (Etapa 3): the team shape dragged
// on a board, the formation, the role of each position and substitutions
// (made at the next stoppage, at once at half-time). Changes apply to the
// match as they are made.
//
// The board (item 3.2): any player is dragged anywhere on the pitch. While
// he is dragged the zones of the pitch and the position each one makes are
// shown, the one under him lit, with the formation the drop would leave
// ("4-3-3 » 5-2-3") and the lines it would have; the match keeps the spot
// valid (inside the pitch, clear of the others). Dropped, his position is
// identified ("Posição identificada: ZAG") and the formation is named from
// its lines. Dropped in the team's own goal he goes in goal and the
// goalkeeper takes his place; the goalkeeper dropped on a team-mate swaps
// with him (the team always has one).
class TacticsDialog : public Dialog {
 public:
  TacticsDialog(match::Match& m, int team);
  bool frame(App& app) override;

  // scripted use (screenshot tour): a player chosen; a player held as if
  // dragged to `spot` (shape coordinates, as dropped), then dropped there
  void select(int slot) { selected_ = slot; }
  void holdDrag(int slot, Vector2 spot);
  void dropHeld() { scriptedDrop_ = scripted_; }

 private:
  struct Token {
    int player = -1;
    int slot = 0;      // 0: in goal
    Vector2 at{0, 0};  // on the board
  };
  std::vector<Token> tokensOn(Rectangle board) const;
  board::BoardSlots slotsOn(const std::vector<Token>& tokens) const;
  board::DropPlan planDrop(Vector2 pointer, Rectangle board, const std::vector<Token>& tokens) const;
  void drop(const board::DropPlan& plan);
  void keeperSwap(int slot);
  void drawHeader(Rectangle board, const board::DropPlan& plan, const std::vector<Token>& tokens);
  void drawZones(Rectangle board, const board::DropPlan& plan);
  void drawLines(const std::vector<Token>& tokens, const board::DropPlan& plan);
  void drawBoard(Rectangle board);
  void drawSide(App& app, Rectangle side);
  void drawPlayerCard(Rectangle r, int player, int slot);
  void drawRoles(Rectangle r, int slot);
  void drawBench(Rectangle r, int player, int slot);
  void flash(std::string text, bool good);
  Vector2 boardPoint(Vector2 spot, Rectangle board) const;

  match::Match& m_;
  int team_;
  int selected_ = -1;  // slot
  int press_ = -1;     // slot pressed on the board
  Vector2 pressAt_{0, 0};
  bool dragging_ = false;
  bool swapMode_ = false;
  bool scripted_ = false;      // the tour holds a drag (no mouse)
  bool scriptedDrop_ = false;  // ... and drops it on the next frame
  Vector2 scriptedAt_{0, 0};
  std::string note_;
  bool noteGood_ = true;
  float noteAge_ = 99.0f;
  float benchScroll_ = 0.0f;
};

std::unique_ptr<Dialog> makeTacticsDialog(match::Match& m, int team);

}  // namespace rsf::matchday
