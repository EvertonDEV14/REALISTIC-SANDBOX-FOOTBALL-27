#include "ui/LineupEditor.hpp"

#include <algorithm>

#include "app/App.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "graphics/Canvas.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "ui/GameViews.hpp"
#include "ui/Widgets.hpp"

namespace rsf {

int& LineupEditor::slotOf(Lineup& l, const Ref& r) {
  switch (r.area) {
    case Ref::Area::Starter: return l.starters[static_cast<size_t>(r.index)];
    case Ref::Area::Bench: return l.bench[static_cast<size_t>(r.index)];
    default: return l.reserves[static_cast<size_t>(r.index)];
  }
}

void LineupEditor::swap(Lineup& l, const Ref& a, const Ref& b) {
  std::swap(slotOf(l, a), slotOf(l, b));
  // Empty starter slots (small squads) never leave holes in the lists.
  l.bench.erase(std::remove(l.bench.begin(), l.bench.end(), -1), l.bench.end());
  l.reserves.erase(std::remove(l.reserves.begin(), l.reserves.end(), -1), l.reserves.end());
}

LineupEditor::Result LineupEditor::frame(App& app, const std::vector<Player>& squad, Lineup& lineup, const Kit& kit, const Kit& keeperKit,
                                         const Club& club, const Date& today, Rectangle area) {
  Ui& u = ui();
  Result res;
  const Formation& f = formationById(lineup.formationId);
  const auto& all = formations();
  int fi = 0;
  for (size_t i = 0; i < all.size(); ++i)
    if (all[i].id == f.id) fi = static_cast<int>(i);

  // Toolbar
  float x = area.x, y = area.y;
  int d = widgets::selector(wid("le.form"), {x, y, 430, 60}, "Formação", f.name);
  if (u.interactive() && u.in().pressed(Action::Option)) {
    u.in().consume(Action::Option);
    d = 1;
    u.cue(Cue::Toggle);
  }
  if (d != 0 && !squad.empty()) {
    fi = (fi + d + static_cast<int>(all.size())) % static_cast<int>(all.size());
    lineup = changeFormation(squad, lineup, all[static_cast<size_t>(fi)]);
    picked_.reset();
    res.changed = true;
  }
  widgets::ButtonOpts ab;
  ab.icon = Icon::Refresh;
  ab.textSize = 23;
  if (widgets::button(wid("le.auto"), {x + 446, y, 300, 60}, "Escalação automática", ab)) {
    lineup = autoLineup(squad, formationById(lineup.formationId));
    picked_.reset();
    res.changed = true;
    res.message = "Melhores jogadores escalados automaticamente";
  }
  widgets::ButtonOpts rb;
  rb.icon = Icon::Users;
  rb.textSize = 23;
  bool toggleRes = widgets::button(wid("le.res"), {x + 762, y, 238, 60}, showReserves_ ? "Ver banco" : "Ver reservas", rb);
  if (u.interactive() && u.in().pressed(Action::Special)) {
    u.in().consume(Action::Special);
    toggleRes = true;
    u.cue(Cue::Toggle);
  }
  if (toggleRes) {
    showReserves_ = !showReserves_;
    scroll_ = 0;
  }
  TeamRatings tr = teamRatings(squad, lineup);
  Rectangle rt{area.x + 1026, y, 520, 60};
  widgets::card(rt, Color{24, 30, 46, 230});
  views::ratingTriplet(tr, {rt.x + 10, rt.y + 2, 330, 56}, theme::text, theme::textMuted, true);
  widgets::stars({rt.x + 352, rt.y + 18, 150, 24}, tr.stars, Color{246, 196, 60, 255}, Color{255, 255, 255, 40});

  // Pitch
  Rectangle pitchR{area.x, area.y + 76, 1000, 500};
  views::pitch(pitchR);
  drawTextBox(utf8::upper(club.name) + "  \xE2\x80\xA2  " + f.name, {pitchR.x + 26, pitchR.y + 22, 600, 30},
              ts(Face::Heading, 24, theme::limeText), HAlign::Left);
  int focusedPlayer = -1;
  std::optional<Ref> activated;
  for (int i = 0; i < 11; ++i) {
    Vector2 c = views::slotPosition(f.slots[static_cast<size_t>(i)], pitchR);
    Rectangle hit{c.x - 62, c.y - 46, 124, 104};
    WidgetId id = wid("le.slot", i);
    if (i == 9 || (i == 0 && detail_ < 0)) u.setDefaultFocus(id);
    bool foc = u.focusable(id, hit);
    if (u.activated(id, hit)) activated = Ref{Ref::Area::Starter, i};
    int idx = lineup.starters[static_cast<size_t>(i)];
    bool pick = picked_ && *picked_ == Ref{Ref::Area::Starter, i};
    if (idx >= 0 && idx < static_cast<int>(squad.size())) {
      const Player& p = squad[static_cast<size_t>(idx)];
      int rating = ratingInSlot(p, f.slots[static_cast<size_t>(i)].pos);
      bool inGoal = f.slots[static_cast<size_t>(i)].pos == Pos::GK;  // whoever plays in goal wears the keeper's kit
      views::pitchToken(p, inGoal ? keeperKit : kit, c, 58, rating, rating < p.overall(), foc, pick);
      if (foc) focusedPlayer = idx;
    } else {
      draw::ring(c, 26, 29, foc ? theme::lime : Color{255, 255, 255, 90});
      drawTextBox(posCode(f.slots[static_cast<size_t>(i)].pos), {c.x - 40, c.y - 14, 80, 28}, ts(Face::Heading, 20, theme::textSoft),
                  HAlign::Center);
    }
  }

  // Bench or reserves
  Rectangle listR{area.x, pitchR.y + pitchR.height + 14, 1000, area.y + area.height - (pitchR.y + pitchR.height + 14)};
  const std::vector<int>& list = showReserves_ ? lineup.reserves : lineup.bench;
  drawTextBox(showReserves_ ? str::fmt("RESERVAS (%zu)", lineup.reserves.size()) : str::fmt("BANCO (%zu)", lineup.bench.size()),
              {listR.x, listR.y, 400, 28}, ts(Face::Heading, 24, theme::limeText), HAlign::Left);
  Rectangle view{listR.x, listR.y + 34, listR.width, listR.height - 34};
  const int cols = 5;
  float cw = (view.width - (cols - 1) * 10) / cols, ch = 76;
  int rows = (static_cast<int>(list.size()) + cols - 1) / cols;
  float content = rows * (ch + 10);
  u.beginScrollRegion(wid("le.list"), view, scroll_, content);
  canvas::pushClip(view);
  for (size_t i = 0; i < list.size(); ++i) {
    int col = static_cast<int>(i) % cols, row = static_cast<int>(i) / cols;
    Rectangle cr{view.x + col * (cw + 10), view.y + row * (ch + 10) - scroll_, cw, ch};
    Ref ref{showReserves_ ? Ref::Area::Reserve : Ref::Area::Bench, static_cast<int>(i)};
    WidgetId id = wid(showReserves_ ? "le.reserve" : "le.bench", static_cast<int>(i));
    bool foc = u.focusable(id, cr);
    if (u.activated(id, cr)) activated = ref;
    int idx = list[i];
    if (idx < 0 || idx >= static_cast<int>(squad.size())) continue;
    const Player& p = squad[static_cast<size_t>(idx)];
    views::benchCard(p, p.isGoalkeeper() ? &keeperKit : &kit, cr, p.overall(), foc, picked_ && *picked_ == ref);
    if (foc) focusedPlayer = idx;
  }
  if (list.empty())
    drawTextBox(showReserves_ ? "Nenhum jogador fora da relação" : "Banco vazio", view, ts(Face::Body, 24, theme::textMuted), HAlign::Center);
  canvas::popClip();
  u.endScrollRegion();
  widgets::scrollbar({view.x + view.width + 6, view.y, 6, view.height}, scroll_, content, view.height);

  // Pick / swap
  if (activated) {
    if (!picked_) {
      picked_ = activated;
      u.cue(Cue::Toggle);
    } else if (*picked_ == *activated) {
      picked_.reset();
      u.cue(Cue::Back);
    } else {
      swap(lineup, *picked_, *activated);
      picked_.reset();
      res.changed = true;
      u.cue(Cue::Confirm);
    }
  }

  // Details
  if (focusedPlayer >= 0) detail_ = focusedPlayer;
  if (detail_ < 0 || detail_ >= static_cast<int>(squad.size())) detail_ = lineup.starters[0];
  Rectangle detailR{area.x + 1026, area.y + 76, area.width - 1026, area.height - 76};
  if (detail_ >= 0 && detail_ < static_cast<int>(squad.size())) {
    // the kit he wears in this lineup: in goal or outfield as a starter, by his position otherwise
    const Kit* worn = squad[static_cast<size_t>(detail_)].isGoalkeeper() ? &keeperKit : &kit;
    for (int i = 0; i < 11; ++i)
      if (lineup.starters[static_cast<size_t>(i)] == detail_) worn = f.slots[static_cast<size_t>(i)].pos == Pos::GK ? &keeperKit : &kit;
    views::playerDetail(app.db(), squad[static_cast<size_t>(detail_)], worn, detailR, today, club.name);
  }
  else
    widgets::panel(detailR);
  return res;
}

}  // namespace rsf
