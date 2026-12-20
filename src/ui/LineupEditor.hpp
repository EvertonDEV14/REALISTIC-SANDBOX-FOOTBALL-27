#pragma once
#include <optional>
#include <string>
#include <vector>

#include "core/Date.hpp"
#include "raylib.h"
#include "teams/Club.hpp"
#include "teams/Formation.hpp"

namespace rsf {

class App;

// Interactive lineup board: pitch with the starting eleven, substitutes and
// reserves, formation choice and player details. Used by the quick match
// and by the career squad screen.
//
// Free formation (item 3.2): any starter is dragged anywhere on the pitch;
// the zones and the formation the drop would leave are shown while he is
// dragged, his position is identified when he is dropped and the formation
// is named from its lines (Lineup::shape; the match starts with it).
// Dropped in the team's goal he goes in goal; the goalkeeper dropped on a
// team-mate swaps with him.
class LineupEditor {
 public:
  struct Result {
    bool changed = false;
    std::string message;
  };
  // `kit` is worn by the outfield players, `keeperKit` by the player in goal
  // and by the goalkeepers on the bench and in the reserves.
  Result frame(App& app, const std::vector<Player>& squad, Lineup& lineup, const Kit& kit, const Kit& keeperKit, const Club& club,
               const Date& today, Rectangle area);
  bool picking() const { return picked_.has_value(); }
  void reset() {
    picked_.reset();
    press_ = -1;
    dragging_ = false;
  }
  // scripted use (screenshot tour): a starter held as if dragged to `spot`
  // (shape coordinates, as dropped), then dropped there
  void holdDrag(int slot, Vector2 spot) {
    press_ = slot;
    dragging_ = scripted_ = true;
    scriptedDrop_ = false;
    scriptedAt_ = spot;
  }
  void dropHeld() { scriptedDrop_ = scripted_; }

 private:
  struct Ref {
    enum class Area { Starter, Bench, Reserve } area;
    int index;
    bool operator==(const Ref& o) const { return area == o.area && index == o.index; }
  };
  static int& slotOf(Lineup& l, const Ref& r);
  void swap(Lineup& l, const Ref& a, const Ref& b);

  std::optional<Ref> picked_;
  int press_ = -1;  // starter slot pressed on the board
  Vector2 pressAt_{0, 0};
  bool dragging_ = false;
  bool scripted_ = false, scriptedDrop_ = false;
  Vector2 scriptedAt_{0, 0};
  bool showReserves_ = false;
  float scroll_ = 0.0f;
  int detail_ = -1;
};

}  // namespace rsf
