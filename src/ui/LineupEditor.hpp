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
  void reset() { picked_.reset(); }

 private:
  struct Ref {
    enum class Area { Starter, Bench, Reserve } area;
    int index;
    bool operator==(const Ref& o) const { return area == o.area && index == o.index; }
  };
  static int& slotOf(Lineup& l, const Ref& r);
  void swap(Lineup& l, const Ref& a, const Ref& b);

  std::optional<Ref> picked_;
  bool showReserves_ = false;
  float scroll_ = 0.0f;
  int detail_ = -1;
};

}  // namespace rsf
