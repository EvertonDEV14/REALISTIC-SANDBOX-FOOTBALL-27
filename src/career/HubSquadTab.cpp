#include <algorithm>

#include "career/HubState.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "graphics/Canvas.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "players/RatingModel.hpp"
#include "ui/GameViews.hpp"

namespace rsf::hub {

namespace {

struct Column {
  std::string label;
  float width;  // 0 = flexible (name)
  HAlign align;
  SquadSort sort;
  bool sortable;
  int stat = -1;  // headline stat index (attributes view)
};

std::vector<Column> columnsFor(SquadView v) {
  using S = SquadSort;
  switch (v) {
    case SquadView::Overview:
      return {{"Nº", 56, HAlign::Center, S::Number, true},     {"Pos", 74, HAlign::Center, S::Position, true},
              {"Nome", 0, HAlign::Left, S::Name, true},        {"Nac", 70, HAlign::Center, S::Name, false},
              {"Idade", 76, HAlign::Center, S::Age, true},     {"Ger", 74, HAlign::Center, S::Overall, true},
              {"Pot", 74, HAlign::Center, S::Potential, true}, {"Papel", 146, HAlign::Center, S::Position, false}};
    case SquadView::Attributes: {
      std::vector<Column> c = {{"Pos", 74, HAlign::Center, S::Position, true},
                               {"Nome", 0, HAlign::Left, S::Name, true},
                               {"Ger", 74, HAlign::Center, S::Overall, true}};
      const auto& faces = ratingModel().faces(false);
      for (size_t i = 0; i < 6; ++i)
        c.push_back({i < faces.size() ? faces[i].shortLabel : std::string("?"), 72, HAlign::Center, S::Overall, false,
                     static_cast<int>(i)});
      return c;
    }
    case SquadView::Development:
      return {{"Pos", 74, HAlign::Center, S::Position, true},  {"Nome", 0, HAlign::Left, S::Name, true},
              {"Idade", 76, HAlign::Center, S::Age, true},     {"Ger", 74, HAlign::Center, S::Overall, true},
              {"Pot", 74, HAlign::Center, S::Potential, true}, {"Evolução", 230, HAlign::Left, S::Potential, false}};
  }
  return {};
}

std::vector<Rectangle> layoutColumns(const std::vector<Column>& cols, Rectangle row) {
  float fixed = 0;
  for (const auto& c : cols) fixed += c.width;
  float flex = std::max(120.0f, row.width - fixed - 16);
  std::vector<Rectangle> out;
  float x = row.x + 8;
  for (const auto& c : cols) {
    float w = c.width > 0 ? c.width : flex;
    out.push_back({x, row.y, w, row.height});
    x += w;
  }
  return out;
}

void summaryCard(App& app, State& s, Rectangle r) {
  draw::shadow(r, 4, 10, Color{0, 0, 0, 120});
  draw::rect(r, Color{22, 28, 44, 235});
  const Club* club = managedClub(app, s);
  if (club) drawClubCrest(*club, {r.x + 14, r.y + 10, r.height - 20, r.height - 20});
  int counts[4] = {0, 0, 0, 0};
  for (const auto& p : s.career.squad) counts[static_cast<int>(posLine(p.mainPos()))]++;
  struct Item {
    const char* label;
    int value;
    Color color;
  };
  Item items[4] = {{"ATA", counts[3], theme::danger},
                   {"MEI", counts[2], theme::success},
                   {"DEF", counts[1], theme::info},
                   {"GOL", counts[0], theme::warning}};
  float x = r.x + r.height + 10;
  for (const auto& it : items) {
    draw::circle({x + 8, r.y + r.height / 2}, 6, it.color);
    drawTextBox(it.label, {x + 22, r.y, 60, r.height}, ts(Face::Heading, 24, theme::textSoft), HAlign::Left);
    drawTextBox(std::to_string(it.value), {x + 70, r.y, 46, r.height}, ts(Face::Heading, 28, theme::text), HAlign::Left);
    x += 132;
  }
  Vector2 c{r.x + r.width - r.height / 2 - 6, r.y + r.height / 2};
  draw::ring(c, r.height * 0.36f, r.height * 0.43f, theme::lime);
  drawTextBox(std::to_string(s.career.squad.size()), {c.x - 40, c.y - 22, 80, 44}, ts(Face::Display, 34, theme::text), HAlign::Center);
  drawTextBox("JOGADORES", {c.x - 190, r.y, 130, r.height}, ts(Face::Label, 20, theme::textMuted), HAlign::Right);
}

void viewSelector(State& s, Rectangle r) {
  static const char* kViews[] = {"Visão geral", "Atributos", "Desenvolvimento"};
  Ui& u = ui();
  float x = r.x;
  for (int i = 0; i < 3; ++i) {
    float w = textWidth(utf8::upper(kViews[i]), ts(Face::Heading, 26, WHITE)) + 40;
    Rectangle t{x, r.y, w, r.height};
    bool on = static_cast<int>(s.squadView) == i;
    bool hov = u.hovered(t);
    draw::rect(t, on ? Color{40, 48, 70, 255} : (hov ? Color{32, 38, 56, 255} : Color{22, 28, 44, 230}));
    if (on) draw::rect({t.x, t.y + t.height - 4, t.width, 4}, theme::tabRed);
    drawTextBox(utf8::upper(kViews[i]), t, ts(Face::Heading, 26, on ? theme::text : theme::textSoft), HAlign::Center);
    if (u.interactive() && u.clicked(wid("hub.s.view", i), t)) {
      s.squadView = static_cast<SquadView>(i);
      u.cue(Cue::Toggle);
    }
    x += w + 4;
  }
  std::string sort = std::string("Ordenar: ") + sortLabel(s.squadSort);
  float sw = textWidth(sort, ts(Face::Heading, 24, WHITE));
  float ix = r.x + r.width - 30;
  drawIcon(s.sortDescending ? Icon::ChevronDown : Icon::ChevronUp, {ix, r.y + (r.height - 26) / 2, 26, 26}, theme::limeText);
  drawTextBox(sort, {ix - sw - 8, r.y, sw + 6, r.height}, ts(Face::Heading, 24, theme::textSoft), HAlign::Left);
  widgets::keyGlyph({ix - sw - 60, r.y + (r.height - 32) / 2, 40, 32}, Action::Option, widgets::gamepadHints());
}

void setSort(State& s, SquadSort key) {
  if (s.squadSort == key) {
    s.sortDescending = !s.sortDescending;
  } else {
    s.squadSort = key;
    s.sortDescending = key == SquadSort::Overall || key == SquadSort::Potential;
  }
  sortSquad(s);
}

}  // namespace

void squadTab(App& app, State& s, Rectangle area) {
  Ui& u = ui();
  const Database& db = app.db();
  const Date today = s.career.currentDate;
  float leftW = 1010;
  summaryCard(app, s, {area.x, area.y, leftW, 74});
  viewSelector(s, {area.x, area.y + 90, leftW, 52});

  // Keyboard / gamepad: R cycles the sort column, F the view.
  if (u.interactive()) {
    if (u.in().pressed(Action::Option)) {
      u.in().consume(Action::Option);
      static const SquadSort kCycle[] = {SquadSort::Position, SquadSort::Overall, SquadSort::Potential, SquadSort::Age,
                                         SquadSort::Name, SquadSort::Number};
      int cur = 0;
      for (int i = 0; i < 6; ++i)
        if (kCycle[i] == s.squadSort) cur = i;
      SquadSort next = kCycle[(cur + 1) % 6];
      s.squadSort = next;
      s.sortDescending = next == SquadSort::Overall || next == SquadSort::Potential;
      sortSquad(s);
      u.cue(Cue::Toggle);
    }
    if (u.in().pressed(Action::Special)) {
      u.in().consume(Action::Special);
      s.squadView = static_cast<SquadView>((static_cast<int>(s.squadView) + 1) % 3);
      u.cue(Cue::Toggle);
    }
  }

  auto cols = columnsFor(s.squadView);
  Rectangle head{area.x, area.y + 154, leftW, 40};
  draw::rect(head, Color{12, 16, 30, 220});
  auto hcells = layoutColumns(cols, head);
  for (size_t i = 0; i < cols.size(); ++i) {
    const Column& c = cols[i];
    bool active = c.sortable && c.sort == s.squadSort;
    std::string label = utf8::upper(c.label);
    Rectangle cell = hcells[i];
    if (c.align == HAlign::Left) cell = draw::shrink(cell, 10, 0);
    TextStyle hs = ts(Face::Heading, 21, active ? theme::limeText : theme::textMuted);
    drawTextBox(label, cell, hs, c.align, VAlign::Middle, 14);
    if (active) {
      float lw = std::min(textWidth(label, hs), cell.width);
      float lx = c.align == HAlign::Left ? cell.x + lw + 4 : cell.x + (cell.width + lw) / 2 + 2;
      drawIcon(s.sortDescending ? Icon::ChevronDown : Icon::ChevronUp, {lx, cell.y + (cell.height - 16) / 2, 16, 16}, theme::limeText);
    }
    if (c.sortable && u.interactive() && u.clicked(wid("hub.s.head", static_cast<int>(i)), hcells[i])) {
      setSort(s, c.sort);
      u.cue(Cue::Toggle);
    }
  }

  Rectangle listR{area.x, head.y + head.height + 4, leftW, area.y + area.height - head.y - head.height - 4};
  WidgetId listId = wid("hub.s.list");
  u.setDefaultFocus(listId);
  int count = static_cast<int>(s.squadOrder.size());
  widgets::list(listId, listR, count, 56, s.squadList, [&](int row, Rectangle rr, bool selected, bool focused) {
    const Player& p = s.career.squad[static_cast<size_t>(s.squadOrder[static_cast<size_t>(row)])];
    int idx = s.squadOrder[static_cast<size_t>(row)];
    bool hot = selected && focused;
    Color fill = hot ? theme::lime : (selected ? theme::panelLighter : (row % 2 ? theme::rowAlt : Color{22, 28, 44, 230}));
    draw::rect({rr.x, rr.y + 1, rr.width, rr.height - 2}, fill);
    Color text = hot ? theme::textOnLime : theme::text;
    Color soft = hot ? Color{30, 40, 20, 255} : theme::textSoft;
    auto cells = layoutColumns(cols, rr);
    for (size_t i = 0; i < cols.size(); ++i) {
      const std::string& key = cols[i].stat >= 0 ? std::string() : cols[i].label;
      Rectangle c = cells[i];
      if (key == "Nº") {
        drawTextBox(p.number > 0 ? std::to_string(p.number) : std::string("–"), c, ts(Face::Heading, 24, soft), HAlign::Center);
      } else if (key == "Pos") {
        drawTextBox(posCode(p.mainPos()), c, ts(Face::Heading, 24, hot ? theme::textOnLime : theme::cyan), HAlign::Center);
      } else if (key == "Nome") {
        float as = rr.height - 12;
        drawPlayerAvatar(p, managedKitFor(app, s, p), {c.x + 6, c.y + 6, as, as});
        float nx = c.x + as + 18;
        drawTextBox(views::compactName(p, c.x + c.width - nx - 8, 24, Face::BodySemi), {nx, c.y, c.x + c.width - nx - 8, c.height},
                    ts(Face::BodySemi, 24, text), HAlign::Left);
      } else if (key == "Nac") {
        drawFlag(db.country(p.nationality), draw::center(c, 40, 26));
      } else if (key == "Idade") {
        auto a = p.age(today);
        drawTextBox(a ? std::to_string(*a) : std::string("–"), c, ts(Face::BodySemi, 24, text), HAlign::Center);
      } else if (key == "Ger") {
        widgets::ratingPill(draw::center(c, 50, 32), p.overall());
      } else if (key == "Pot") {
        drawTextBox(std::to_string(p.potential), c, ts(Face::Heading, 26, hot ? theme::textOnLime : theme::ratingColor(p.potential)),
                    HAlign::Center);
      } else if (key == "Papel") {
        const std::string& role = s.roles[static_cast<size_t>(idx)];
        Color rc = hot ? theme::textOnLime : roleColor(role);
        drawTextBox(role, c, ts(Face::Heading, 23, rc), HAlign::Center);
      } else if (key == "Evolução") {
        Rectangle bar{c.x + 6, c.y + c.height / 2 - 5, c.width - 64, 10};
        draw::rounded(bar, 5, hot ? Color{10, 15, 31, 50} : Color{255, 255, 255, 24});
        float tp = std::clamp(p.potential / 99.0f, 0.0f, 1.0f), to = std::clamp(p.overall() / 99.0f, 0.0f, 1.0f);
        draw::rounded({bar.x, bar.y, bar.width * tp, bar.height}, 5, hot ? Color{10, 15, 31, 90} : Color{225, 242, 92, 70});
        draw::rounded({bar.x, bar.y, bar.width * to, bar.height}, 5, hot ? theme::textOnLime : theme::ratingColor(p.overall()));
        int margin = std::max(0, p.potential - p.overall());
        drawTextBox(margin > 0 ? str::fmt("+%d", margin) : std::string("–"), {bar.x + bar.width + 6, c.y, 52, c.height},
                    ts(Face::Heading, 22, hot ? theme::textOnLime : theme::limeText), HAlign::Left);
      } else if (cols[i].stat >= 0) {
        // Headline stat columns (outfield set for every player).
        int v = ratingModel().faceStat(p.attributes, static_cast<size_t>(cols[i].stat), false);
        drawTextBox(std::to_string(v), c, ts(Face::Heading, 24, hot ? theme::textOnLime : theme::ratingColor(v)), HAlign::Center);
      }
    }
  });

  if (count > 0) {
    int idx = s.squadOrder[static_cast<size_t>(std::clamp(s.squadList.selected, 0, count - 1))];
    const Club* club = managedClub(app, s);
    const Player& shown = s.career.squad[static_cast<size_t>(idx)];
    views::playerDetail(db, shown, managedKitFor(app, s, shown), {area.x + leftW + 24, area.y, area.width - leftW - 24, area.height},
                        today, club ? club->name : s.career.clubId);
  }
}

}  // namespace rsf::hub
