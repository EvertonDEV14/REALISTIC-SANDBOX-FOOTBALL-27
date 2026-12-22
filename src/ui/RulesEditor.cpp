#include "ui/RulesEditor.hpp"

#include <algorithm>

#include "graphics/Draw.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"

namespace rsf::rulesui {

namespace {

const comp::TieBreak kAllTieBreaks[] = {comp::TieBreak::GoalDifference, comp::TieBreak::GoalsFor, comp::TieBreak::Wins,
                                        comp::TieBreak::HeadToHead, comp::TieBreak::AwayGoals};

WidgetId key(const std::string& prefix, const char* name) { return wid(prefix + "." + name); }

}  // namespace

void fitRules(comp::Rules& r, int n) {
  if (r.format != comp::Format::GroupsKnockout || n < 4) return;
  r.groups = std::clamp(r.groups, 1, std::max(1, std::min(32, n / 2)));
  const int smallest = n / r.groups;
  r.qualifiers = std::clamp(r.qualifiers, 1, std::max(1, smallest - 1));
}

bool rulesColumn(const std::string& prefix, Rectangle column, comp::Rules& r, int n, bool zones, bool formats) {
  bool changed = false;
  const float x = column.x, w = column.width;
  float y = column.y;
  const float step = 72;
  auto sel = [&](const char* name, const std::string& label, const std::string& value, bool enabled = true) {
    const int d = widgets::selector(key(prefix, name), {x, y, w, 60}, label, value, enabled);
    y += step;
    if (d != 0) changed = true;
    return d;
  };
  auto legs = [](int l) { return std::string(l >= 2 ? "Ida e volta" : "Jogo único"); };
  if (formats) {
    if (const int d = sel("format", "Formato", comp::formatName(r.format))) {
      static const comp::Format order[] = {comp::Format::League, comp::Format::Knockout, comp::Format::GroupsKnockout};
      int i = 0;
      for (int k = 0; k < 3; ++k)
        if (order[k] == r.format) i = k;
      r.format = order[(i + d + 3) % 3];
      fitRules(r, n);
    }
  }
  const bool league = r.format == comp::Format::League, groups = r.format == comp::Format::GroupsKnockout;
  const bool knockout = r.format != comp::Format::League;
  if (league || groups) {
    if (sel("legs", groups ? "Fase de grupos" : "Turnos", r.legs >= 2 ? "Turno e returno" : "Turno único")) r.legs = r.legs >= 2 ? 1 : 2;
  }
  if (groups) {
    const int maxGroups = std::max(1, std::min(32, n / 2));
    if (const int d = sel("groups", "Grupos", std::to_string(r.groups))) {
      r.groups = std::clamp(r.groups + d, 1, maxGroups);
      fitRules(r, n);
    }
    if (const int d = sel("qual", "Classificados por grupo", std::to_string(r.qualifiers))) {
      r.qualifiers = std::max(1, r.qualifiers + d);
      fitRules(r, n);
    }
  }
  if (knockout) {
    if (sel("kolegs", "Mata-mata", legs(r.knockoutLegs))) r.knockoutLegs = r.knockoutLegs >= 2 ? 1 : 2;
    if (sel("final", "Final", legs(r.finalLegs))) r.finalLegs = r.finalLegs >= 2 ? 1 : 2;
    if (widgets::toggle(key(prefix, "away"), {x, y, w, 60}, "Gol fora de casa desempata", r.awayGoals)) changed = true;
    y += step;
    if (widgets::toggle(key(prefix, "extra"), {x, y, w, 60}, "Prorrogação antes dos pênaltis", r.extraTime)) changed = true;
    y += step;
  }
  if (league || groups) {
    if (const int d = sel("win", "Pontos por vitória", std::to_string(r.pointsWin))) r.pointsWin = std::clamp(r.pointsWin + d, 2, 3);
    if (zones && league && y + step <= column.y + column.height) {
      const int half = std::max(0, n / 2);
      if (const int d = sel("up", "Zona azul (vagas)", std::to_string(r.promoted))) r.promoted = std::clamp(r.promoted + d, 0, half);
      if (const int d = sel("down", "Zona vermelha (rebaixamento)", std::to_string(r.relegated)))
        r.relegated = std::clamp(r.relegated + d, 0, half);
    }
  }
  return changed;
}

bool tieBreakEditor(const std::string& prefix, Rectangle r, std::vector<comp::TieBreak>& tieBreaks, widgets::ListState& state) {
  bool changed = false;
  drawTextBox("CRITÉRIOS DE DESEMPATE (EM ORDEM)", {r.x, r.y, r.width, 30}, ts(Face::Label, 21, theme::textSoft), HAlign::Left);
  // the rows: the criteria used, in order, then the others; the draw of lots last
  std::vector<comp::TieBreak> used;
  for (comp::TieBreak t : tieBreaks)
    if (t != comp::TieBreak::Lots) used.push_back(t);
  std::vector<comp::TieBreak> rows = used;
  for (comp::TieBreak t : kAllTieBreaks)
    if (std::find(used.begin(), used.end(), t) == used.end()) rows.push_back(t);
  Rectangle listR{r.x, r.y + 38, r.width, 6 * 52.0f};
  auto res = widgets::list(key(prefix, "tiebreaks"), listR, static_cast<int>(rows.size()) + 1, 52, state,
                           [&](int i, Rectangle row, bool selected, bool focused) {
                             const bool hot = selected && focused;
                             const bool lots = i == static_cast<int>(rows.size());
                             const comp::TieBreak t = lots ? comp::TieBreak::Lots : rows[static_cast<size_t>(i)];
                             const bool on = lots || i < static_cast<int>(used.size());
                             draw::rect({row.x, row.y + 1, row.width, row.height - 2},
                                        hot ? theme::lime : (i % 2 ? theme::rowAlt : Color{22, 28, 44, 200}));
                             const Color text = hot ? theme::textOnLime : (on ? theme::text : theme::textMuted);
                             drawTextBox(on ? std::to_string(lots ? static_cast<int>(used.size()) + 1 : i + 1) + "º" : "—",
                                         {row.x + 8, row.y, 56, row.height}, ts(Face::Heading, 22, text), HAlign::Center);
                             drawTextBox(comp::tieBreakName(t), {row.x + 70, row.y, row.width - 230, row.height},
                                         ts(Face::BodySemi, 22, text), HAlign::Left);
                             drawTextBox(lots ? "sempre o último" : (on ? "em uso" : "fora"), {row.x + row.width - 170, row.y, 160, row.height},
                                         ts(Face::Body, 19, hot ? theme::textOnLime : theme::textMuted), HAlign::Right);
                           });
  const int sel = state.selected;
  const bool isLots = sel >= static_cast<int>(rows.size());
  auto store = [&](std::vector<comp::TieBreak> list) {
    list.push_back(comp::TieBreak::Lots);
    tieBreaks = std::move(list);
    changed = true;
  };
  // Enter: in or out
  if (res.activated >= 0 && !isLots) {
    const comp::TieBreak t = rows[static_cast<size_t>(res.activated)];
    std::vector<comp::TieBreak> next = used;
    auto it = std::find(next.begin(), next.end(), t);
    if (it != next.end()) next.erase(it);
    else next.push_back(t);
    store(next);
  }
  const float by = listR.y + listR.height + 14, bw = (r.width - 16) / 2;
  const bool canUp = !isLots && sel > 0 && sel < static_cast<int>(used.size());
  const bool canDown = !isLots && sel + 1 < static_cast<int>(used.size());
  if (widgets::button(key(prefix, "tb.up"), {r.x, by, bw, 56}, "Subir",
                      {widgets::Style::Secondary, Icon::ChevronUp, canUp, "Escolha um critério em uso que não seja o primeiro.", 22})) {
    std::vector<comp::TieBreak> next = used;
    std::swap(next[static_cast<size_t>(sel)], next[static_cast<size_t>(sel - 1)]);
    store(next);
    state.selected = sel - 1;
  }
  if (widgets::button(key(prefix, "tb.down"), {r.x + bw + 16, by, bw, 56}, "Descer",
                      {widgets::Style::Secondary, Icon::ChevronDown, canDown, "Escolha um critério em uso que não seja o último.", 22})) {
    std::vector<comp::TieBreak> next = used;
    std::swap(next[static_cast<size_t>(sel)], next[static_cast<size_t>(sel + 1)]);
    store(next);
    state.selected = sel + 1;
  }
  drawWrapped("Enter liga ou desliga um critério. Os pontos vêm sempre primeiro; o sorteio decide o que nada mais separar.",
              {r.x, by + 66, r.width, 56}, ts(Face::Body, 19, theme::textMuted), 1.25f);
  return changed;
}

}  // namespace rsf::rulesui
