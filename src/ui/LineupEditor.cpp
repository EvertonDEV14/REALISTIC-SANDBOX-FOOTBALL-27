#include "ui/LineupEditor.hpp"

#include <algorithm>
#include <cmath>

#include "app/App.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "graphics/Canvas.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "players/RatingModel.hpp"
#include "ui/FormationBoard.hpp"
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
    // the best players for the slots as they are (a dragged shape is kept)
    Formation shaped = formationById(lineup.formationId);
    shaped.slots = lineupSlots(lineup);
    std::vector<FormationSlot> keep = lineup.shape;
    lineup = autoLineup(squad, shaped);
    lineup.shape = keep;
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

  // Pitch: the slots as the lineup plays them (dragged, or the formation's)
  Rectangle pitchR{area.x, area.y + 76, 1000, 500};
  views::pitch(pitchR);
  std::array<FormationSlot, 11> slots = lineupSlots(lineup);
  auto boardSlots = [&]() {
    board::BoardSlots b;
    for (size_t i = 0; i < 11; ++i) {
      b.shape[i] = Vector2{slots[i].x, slots[i].y};
      b.pos[i] = slots[i].pos;
      b.used[i] = i > 0;
      b.at[i] = views::slotPosition(slots[i], pitchR);
      b.swappable[i] = i > 0 && lineup.starters[i] >= 0 && lineup.starters[i] < static_cast<int>(squad.size());
    }
    return b;
  };
  board::BoardSlots bs = boardSlots();
  auto nameOf = [&](int slot) {
    int idx = lineup.starters[static_cast<size_t>(slot)];
    if (idx < 0 || idx >= static_cast<int>(squad.size())) return std::string("Ninguém");
    const Player& p = squad[static_cast<size_t>(idx)];
    return p.shortName.empty() ? p.name : p.shortName;
  };
  // a drag dropped: the position identified, the formation named
  auto drop = [&](const board::DropPlan& d) {
    auto longPos = [](Pos p) { return std::string(ratingModel().position(p).name); };
    auto shortPos = [](Pos p) { return std::string(ratingModel().position(p).shortLabel); };
    switch (d.kind) {
      case board::DropKind::None: return;
      case board::DropKind::Move: {
        std::string before = match::formationName(bs.shape, bs.used);
        if (lineup.shape.size() != 11) lineup.shape.assign(slots.begin(), slots.end());
        lineup.shape[static_cast<size_t>(press_)] = FormationSlot{d.pos, d.spot.x, d.spot.y};
        // dragged back to the formation's own slots: the formation again
        const Formation& base = formationById(lineup.formationId);
        bool same = true;
        for (size_t i = 1; i < 11; ++i)
          same = same && lineup.shape[i].pos == base.slots[i].pos && std::fabs(lineup.shape[i].x - base.slots[i].x) < 1e-4f &&
                 std::fabs(lineup.shape[i].y - base.slots[i].y) < 1e-4f;
        if (same) lineup.shape.clear();
        res.changed = true;
        res.message = "Posição identificada: " + shortPos(d.pos) + " (" + longPos(d.pos) + ")  ·  formação " +
                      (d.formation != before ? before + " » " + d.formation : d.formation);
        u.cue(Cue::Confirm);
        return;
      }
      case board::DropKind::NoRoom:
        res.message = "Sem espaço livre ali: a posição não mudou";
        u.cue(Cue::Back);
        return;
      case board::DropKind::ToGoal:
      case board::DropKind::KeeperSwap: {
        std::string in = nameOf(d.target), out = nameOf(0);
        std::swap(lineup.starters[0], lineup.starters[static_cast<size_t>(d.target)]);
        res.changed = true;
        res.message = "Posição identificada: " + shortPos(Pos::GK) + "  ·  " + in + " vai para o gol e " + out + " joga como " +
                      longPos(slots[static_cast<size_t>(d.target)].pos);
        u.cue(Cue::Confirm);
        return;
      }
      case board::DropKind::KeeperNowhere:
        res.message = "O time precisa de um goleiro: solte o goleiro sobre um jogador para os dois trocarem de lugar";
        u.cue(Cue::Back);
        return;
    }
  };
  // press, drag, drop (a click without moving still picks the player)
  Input& in = u.in();
  if (scriptedDrop_) {
    drop(board::planDrop(bs, press_, board::point(scriptedAt_, pitchR), pitchR));
    scripted_ = scriptedDrop_ = dragging_ = false;
    press_ = -1;
    slots = lineupSlots(lineup);
    bs = boardSlots();
  }
  if (u.interactive() && !scripted_) {
    Vector2 mouse = in.mouse();
    if (in.mousePressed() && draw::inside(mouse, pitchR)) {
      press_ = -1;
      float best = board::kPickRadius;
      for (int i = 0; i < 11; ++i) {
        float dd = std::hypot(mouse.x - bs.at[static_cast<size_t>(i)].x, mouse.y - bs.at[static_cast<size_t>(i)].y);
        if (dd < best && bs.swappable[static_cast<size_t>(i)] == (i > 0)) {
          // (an empty slot is not dragged; the goalkeeper's is, onto a team-mate)
          if (i == 0 && (lineup.starters[0] < 0 || lineup.starters[0] >= static_cast<int>(squad.size()))) continue;
          best = dd;
          press_ = i;
        }
      }
      pressAt_ = mouse;
      dragging_ = false;
    }
    if (press_ >= 0 && in.mouseDown() && !dragging_ && std::hypot(mouse.x - pressAt_.x, mouse.y - pressAt_.y) > board::kDragStart) {
      dragging_ = true;
      picked_.reset();
      u.cancelPress();  // (no click on release)
    }
    if (press_ >= 0 && !in.mouseDown()) {
      if (dragging_) {
        drop(board::planDrop(bs, press_, mouse, pitchR));
        in.consumeMouse();
        slots = lineupSlots(lineup);
        bs = boardSlots();
      }
      press_ = -1;
      dragging_ = false;
    }
  }
  const bool held = dragging_ && press_ >= 0;
  board::DropPlan plan = held ? board::planDrop(bs, press_, scripted_ ? board::point(scriptedAt_, pitchR) : in.mouse(), pitchR)
                              : board::DropPlan{};

  // header: the formation as it stands (or as the drop would leave it) and its lines
  {
    std::string now = match::formationName(bs.shape, bs.used);
    std::string clubTag = utf8::upper(club.name) + "  \xE2\x80\xA2  ";
    if (held && plan.kind == board::DropKind::Move && plan.formation != now) {
      board::header(pitchR, clubTag + now + "  »  " + plan.formation, theme::cyan, board::planLines(bs, plan));
    } else {
      bool edited = lineup.shape.size() == 11;
      std::string tag = !edited ? "" : now == f.id ? "  ·  AJUSTADA" : "  ·  PERSONALIZADA (BASE " + f.id + ")";
      board::header(pitchR, clubTag + now + tag, edited ? theme::cyan : theme::limeText, board::planLines(bs, plan));
    }
  }
  if (lineup.shape.size() == 11) {
    widgets::ButtonOpts ro;
    ro.icon = Icon::Refresh;
    ro.textSize = 20;
    if (widgets::button(wid("le.restore"), {pitchR.x + pitchR.width - 214, pitchR.y + 20, 196, 56}, "Restaurar", ro)) {
      lineup.shape.clear();
      res.changed = true;
      res.message = "Formação " + f.id + " restaurada";
      slots = lineupSlots(lineup);
      bs = boardSlots();
    }
  }
  if (held && press_ >= 1) {
    board::ZoneLight light;
    light.zone = plan.kind == board::DropKind::Move || plan.kind == board::DropKind::NoRoom;
    light.pos = match::posForSpot(plan.kind == board::DropKind::Move ? plan.spot : match::clampSpot(plan.want));
    light.warn = plan.kind == board::DropKind::NoRoom;
    light.goal = plan.kind == board::DropKind::ToGoal;
    board::zones(pitchR, light);
  }
  {
    std::array<Vector2, 11> at = bs.at;
    std::array<bool, 11> show{};
    for (size_t i = 1; i < 11; ++i) show[i] = lineup.starters[i] >= 0;
    bool moving = held && plan.kind == board::DropKind::Move;
    if (moving) at[static_cast<size_t>(press_)] = plan.ghost;
    board::lines(board::planLines(bs, plan), at, show, theme::withAlpha(moving ? theme::cyan : WHITE, moving ? 0.34f : 0.22f));
  }

  int focusedPlayer = -1;
  std::optional<Ref> activated;
  for (int pass = 0; pass < 2; ++pass) {
    for (int i = 0; i < 11; ++i) {
      bool dragged = held && i == press_;
      if ((pass == 1) != dragged) continue;
      const FormationSlot& sl = slots[static_cast<size_t>(i)];
      Vector2 c = bs.at[static_cast<size_t>(i)];
      // the place of the one swapping with the goalkeeper
      bool swapTarget = held && ((plan.kind == board::DropKind::ToGoal && i == 0) || (plan.kind == board::DropKind::KeeperSwap && i == plan.target));
      if (swapTarget) {
        draw::ring(c, 33, 37, theme::withAlpha(theme::cyan, 0.9f));
        Pos goes = plan.kind == board::DropKind::ToGoal ? slots[static_cast<size_t>(press_)].pos : Pos::GK;
        drawTextBox("» " + std::string(ratingModel().position(goes).shortLabel), {c.x + 36, c.y - 14, 90, 28},
                    ts(Face::Heading, 22, theme::cyan), HAlign::Left);
      }
      if (dragged) {
        Vector2 to = plan.ghost;
        bool bad = plan.kind == board::DropKind::NoRoom || plan.kind == board::DropKind::KeeperNowhere;
        Color col = bad ? theme::warning : theme::cyan;
        draw::glowLine(c, to, 2.0f, theme::withAlpha(col, 0.7f));
        draw::ring(c, 29, 31, theme::withAlpha(col, 0.5f));
        board::dragLabel(to, 58, bad ? (plan.kind == board::DropKind::NoRoom ? "SEM ESPAÇO" : "FICA NO GOL")
                                     : std::string(ratingModel().position(plan.pos).shortLabel),
                         col);
        c = to;
      }
      Rectangle hit{c.x - 62, c.y - 46, 124, 104};
      WidgetId id = wid("le.slot", i);
      if (i == 9 || (i == 0 && detail_ < 0)) u.setDefaultFocus(id);
      bool foc = u.focusable(id, hit);
      if (!held && u.activated(id, hit)) activated = Ref{Ref::Area::Starter, i};
      int idx = lineup.starters[static_cast<size_t>(i)];
      bool pick = picked_ && *picked_ == Ref{Ref::Area::Starter, i};
      if (idx >= 0 && idx < static_cast<int>(squad.size())) {
        const Player& p = squad[static_cast<size_t>(idx)];
        int rating = ratingInSlot(p, sl.pos);
        bool inGoal = sl.pos == Pos::GK;  // whoever plays in goal wears the keeper's kit
        views::pitchToken(p, inGoal ? keeperKit : kit, c, 58, rating, rating < p.overall(), foc && !dragged, pick);
        if (foc) focusedPlayer = idx;
      } else {
        draw::ring(c, 26, 29, foc ? theme::lime : Color{255, 255, 255, 90});
        drawTextBox(posCode(sl.pos), {c.x - 40, c.y - 14, 80, 28}, ts(Face::Heading, 20, theme::textSoft), HAlign::Center);
      }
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
      if (lineup.starters[static_cast<size_t>(i)] == detail_) worn = slots[static_cast<size_t>(i)].pos == Pos::GK ? &keeperKit : &kit;
    views::playerDetail(app.db(), squad[static_cast<size_t>(detail_)], worn, detailR, today, club.name);
  }
  else
    widgets::panel(detailR);
  return res;
}

}  // namespace rsf
