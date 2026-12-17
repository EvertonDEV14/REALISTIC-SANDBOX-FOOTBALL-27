#pragma once
#include <memory>
#include <string>

#include "app/Dialogs.hpp"
#include "match/Match.hpp"

namespace rsf::matchday {

// Tactics during a pause or at half-time (Etapa 3): the team shape dragged
// on a board (the match keeps it valid: inside the pitch, no two players on
// top of each other, the goalkeeper in goal), the formation, the role of
// each position and substitutions (made at the next stoppage, at once at
// half-time). Changes apply to the match as they are made.
class TacticsDialog : public Dialog {
 public:
  TacticsDialog(match::Match& m, int team);
  bool frame(App& app) override;

  // scripted use (screenshot tour)
  void select(int slot) { selected_ = slot; }

 private:
  struct Token {
    int player = -1;
    int slot = 0;      // 0: in goal
    Vector2 at{0, 0};  // on the board
  };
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
  std::string note_;
  bool noteGood_ = true;
  float noteAge_ = 99.0f;
  float benchScroll_ = 0.0f;
};

std::unique_ptr<Dialog> makeTacticsDialog(match::Match& m, int team);

}  // namespace rsf::matchday
