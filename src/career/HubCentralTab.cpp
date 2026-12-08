#include <algorithm>

#include "career/HubState.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "graphics/Canvas.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"

namespace rsf::hub {

namespace {

// Focusable dashboard panel; returns true when activated.
bool dashPanel(WidgetId id, Rectangle r, bool& focused) {
  Ui& u = ui();
  focused = u.focusable(id, r);
  bool act = u.activated(id, r);
  draw::shadow(r, 4, 12, Color{0, 0, 0, 140});
  draw::rect(r, Color{22, 28, 44, 238});
  draw::gradientV({r.x, r.y, r.width, std::min(90.0f, r.height * 0.3f)}, Color{255, 255, 255, 10}, Color{255, 255, 255, 0});
  if (focused) {
    draw::outline(draw::shrink(r, -3), 4, theme::lime);
  } else {
    draw::outline(r, 1, Color{255, 255, 255, 22});
  }
  return act;
}

void panelTitle(Rectangle r, std::string_view title, float size = 46) {
  drawTextBox(utf8::upper(title), {r.x + 24, r.y + 14, r.width - 48, size + 8}, ts(Face::Display, size, theme::cyan), HAlign::Left,
              VAlign::Middle, size * 0.6f);
}

const Fixture* fixtureOn(const CareerSave& c, const Date& d) {
  for (const auto& f : c.fixtures)
    if (f.date == d && (f.homeId == c.clubId || f.awayId == c.clubId)) return &f;
  return nullptr;
}

void calendarPanel(App& app, State& s, Rectangle r) {
  bool focused = false;
  if (dashPanel(wid("hub.c.calendar"), r, focused)) {
    ui().cue(Cue::Error);
    app.toast("Avançar no calendário ainda não está disponível na carreira. Para jogar uma partida, use a Partida Rápida.", ToastKind::Warning);
  }
  const CareerSave& c = s.career;
  // Title: disabled "advance" action with its stage badge.
  drawTextBox("AVANÇAR", {r.x + 24, r.y + 12, 260, 56}, ts(Face::Display, 50, theme::textDisabled), HAlign::Left);
  float tw = textWidth("AVANÇAR", ts(Face::Display, 50, WHITE));
  drawIcon(Icon::Lock, {r.x + 24 + tw + 14, r.y + 26, 28, 28}, theme::textDisabled);
  widgets::badge({r.x + 24 + tw + 54, r.y + 26, 150, 28}, "Indisponível", theme::panelLighter, theme::textSoft);
  const Date& today = c.currentDate;
  std::string month = utf8::upper(monthNamePt(today.month)) + " " + std::to_string(today.year);
  drawTextBox(month, {r.x + r.width - 424, r.y + 14, 400, 34}, ts(Face::Heading, 32, theme::text), HAlign::Right);
  std::string next = "Sem jogos marcados";
  if (const Fixture* f = c.nextFixture()) {
    int days = f->date.toDays() - today.toDays();
    next = days == 0 ? std::string("Jogo hoje") : str::fmt("Próximo jogo em %d dia(s)  •  %s", days, f->date.br().c_str());
  }
  drawTextBox(next, {r.x + r.width - 524, r.y + 48, 500, 26}, ts(Face::Label, 21, theme::textMuted), HAlign::Right);

  // Seven days from today.
  float top = r.y + 86, cellW = (r.width - 2) / 7.0f, cellH = r.y + r.height - top;
  for (int i = 0; i < 7; ++i) {
    Date d = today.addDays(i);
    Rectangle cell{r.x + 1 + i * cellW, top, cellW, cellH};
    if (i > 0) draw::rect({cell.x, cell.y + 6, 1, cell.height - 12}, Color{255, 255, 255, 30});
    bool isToday = i == 0;
    drawTextBox(weekdayShortPt(d.weekday()), {cell.x + 14, cell.y, cell.width - 20, 30},
                ts(Face::Heading, 24, isToday ? theme::text : theme::textSoft), HAlign::Left);
    draw::rect({cell.x + (i == 0 ? 0 : 4), cell.y + 32, cell.width - (i == 0 ? 4 : 8), isToday ? 3.0f : 1.0f},
               isToday ? theme::text : Color{255, 255, 255, 50});
    drawTextBox(std::to_string(d.day), {cell.x + 14, cell.y + 38, 70, 52}, ts(Face::Display, 46, theme::text), HAlign::Left);
    if (const Fixture* f = fixtureOn(c, d)) {
      bool home = f->homeId == c.clubId;
      const Club* opp = app.db().club(home ? f->awayId : f->homeId);
      if (opp) drawClubCrest(*opp, {cell.x + cell.width - 58, cell.y + 42, 44, 44});
      drawTextBox(str::fmt("R%d  •  %s", f->round, home ? "CASA" : "FORA"), {cell.x + 14, cell.y + cellH - 36, cell.width - 20, 26},
                  ts(Face::Heading, 20, theme::limeText), HAlign::Left, VAlign::Middle, 14);
    }
  }
}

void notificationsPanel(State& s, Rectangle r) {
  bool focused = false;
  auto order = inboxOrder(s);
  int firstUnread = -1;
  for (int i : order)
    if (!s.career.inbox[static_cast<size_t>(i)].read) {
      firstUnread = i;
      break;
    }
  if (dashPanel(wid("hub.c.inbox"), r, focused)) {
    ui().cue(Cue::Confirm);
    s.tab = CareerHubTab::Office;
    int target = firstUnread >= 0 ? firstUnread : (order.empty() ? -1 : order.front());
    for (size_t k = 0; k < order.size(); ++k)
      if (order[k] == target) s.inboxList.selected = static_cast<int>(k);
  }
  panelTitle(r, "Notificações", 44);
  int unread = s.career.unreadCount();
  Rectangle body{r.x + 24, r.y + 90, r.width - 48, r.height - 140};
  drawIcon(Icon::Mail, {body.x + (body.width - 120) / 2, body.y + 40, 120, 120}, theme::glowBright);
  if (unread > 0) {
    draw::circle({body.x + body.width / 2 + 64, body.y + 52}, 22, theme::tabRed);
    drawTextBox(std::to_string(unread), {body.x + body.width / 2 + 42, body.y + 30, 44, 44}, ts(Face::Heading, 26, WHITE), HAlign::Center);
  }
  if (firstUnread >= 0) {
    const auto& m = s.career.inbox[static_cast<size_t>(firstUnread)];
    drawTextBox(m.from, {body.x, body.y + 190, body.width, 34}, ts(Face::Heading, 28, theme::text), HAlign::Center, VAlign::Middle, 18);
    drawWrapped(m.subject, {body.x, body.y + 228, body.width, 70}, ts(Face::BodyMedium, 24, theme::textSoft), 1.25f, HAlign::Center);
  } else {
    drawTextBox("Nenhuma mensagem nova", {body.x, body.y + 200, body.width, 34}, ts(Face::Heading, 26, theme::textSoft),
                HAlign::Center);
  }
}

void standingsPanel(App& app, State& s, Rectangle r) {
  bool focused = false;
  const Database& db = app.db();
  auto table = s.career.sortedTable(db);
  int pos = s.career.clubPosition(db);
  if (dashPanel(wid("hub.c.table"), r, focused)) {
    ui().cue(Cue::Confirm);
    s.tab = CareerHubTab::Season;
    s.tableList.selected = std::max(0, pos - 1);
  }
  panelTitle(r, "Classificação", 44);
  float y = r.y + 84;
  drawTextBox("J", {r.x + r.width - 150, y, 50, 30}, ts(Face::Heading, 24, theme::textSoft), HAlign::Center);
  drawTextBox("PTS", {r.x + r.width - 90, y, 60, 30}, ts(Face::Heading, 24, theme::textSoft), HAlign::Center);
  y += 36;
  int n = static_cast<int>(table.size());
  int rows = std::min(n, 7);
  int first = std::clamp(pos - 1 - rows / 2, 0, std::max(0, n - rows));
  float rowH = 48;
  for (int k = 0; k < rows; ++k) {
    const StandingRow& row = table[static_cast<size_t>(first + k)];
    Rectangle rr{r.x + 12, y + k * rowH, r.width - 24, rowH - 2};
    bool mine = row.clubId == s.career.clubId;
    if (mine) {
      draw::rect(rr, Color{225, 242, 92, 30});
      draw::rect({rr.x, rr.y, 5, rr.height}, theme::lime);
    }
    draw::rect({rr.x, rr.y + rr.height, rr.width, 1}, Color{255, 255, 255, 20});
    drawTextBox(std::to_string(first + k + 1), {rr.x + 12, rr.y, 40, rr.height}, ts(Face::Heading, 26, theme::text), HAlign::Left);
    const Club* c = db.club(row.clubId);
    if (c) drawClubCrest(*c, {rr.x + 56, rr.y + 8, rr.height - 16, rr.height - 16});
    drawTextBox(c ? c->name : row.clubId, {rr.x + 56 + rr.height, rr.y, rr.width - 56 - rr.height - 150, rr.height},
                ts(mine ? Face::BodyBold : Face::BodySemi, 24, mine ? theme::lime : theme::text), HAlign::Left, VAlign::Middle, 16);
    drawTextBox(std::to_string(row.played), {rr.x + rr.width - 138, rr.y, 50, rr.height}, ts(Face::Heading, 24, theme::text),
                HAlign::Center);
    drawTextBox(std::to_string(row.points), {rr.x + rr.width - 78, rr.y, 60, rr.height}, ts(Face::Heading, 24, theme::text),
                HAlign::Center);
  }
}

void nextMatchPanel(App& app, State& s, Rectangle r) {
  const Database& db = app.db();
  const CareerSave& c = s.career;
  const Fixture* f = c.nextFixture();
  Ui& u = ui();
  WidgetId id = wid("hub.c.next");
  bool focused = u.focusable(id, r);
  if (u.activated(id, r)) {
    u.cue(Cue::Confirm);
    s.tab = CareerHubTab::Season;
    auto list = c.clubFixtures();
    for (size_t k = 0; k < list.size(); ++k)
      if (list[k] == f) s.fixtureList.selected = static_cast<int>(k);
  }
  if (focused) draw::rect(draw::shrink(r, -8), theme::lime);
  draw::shadow(r, 4, 14, Color{0, 0, 0, 160});
  draw::gradientV(r, Color{24, 34, 66, 255}, Color{10, 14, 30, 255});
  draw::glowLine({r.x, r.y + r.height * 0.58f}, {r.x + r.width, r.y + r.height * 0.42f}, 2, Color{76, 141, 255, 50}, 0.8f);
  drawTextBox("PRÓXIMA PARTIDA", {r.x + 26, r.y + 18, 400, 34}, ts(Face::Heading, 30, theme::limeText), HAlign::Left);
  if (!f) {
    drawTextBox("Nenhuma partida restante nesta temporada", {r.x, r.y + r.height / 2 - 20, r.width, 40},
                ts(Face::Heading, 30, theme::textSoft), HAlign::Center);
    return;
  }
  const League* league = db.league(c.leagueId);
  drawTextBox(str::fmt("%s  •  Rodada %d", league ? league->shortName.c_str() : c.leagueId.c_str(), f->round),
              {r.x + r.width - 426, r.y + 20, 400, 30}, ts(Face::Label, 22, theme::textSoft), HAlign::Right);
  const Club* home = db.club(f->homeId);
  const Club* away = db.club(f->awayId);
  float cs = 150, cy = r.y + 78;
  float hx = r.x + r.width * 0.25f, ax = r.x + r.width * 0.75f;
  if (home) drawClubCrest(*home, {hx - cs / 2, cy, cs, cs});
  if (away) drawClubCrest(*away, {ax - cs / 2, cy, cs, cs});
  drawTextBox("VS", {r.x + r.width / 2 - 80, cy + 30, 160, 90}, ts(Face::Display, 84, Color{150, 170, 210, 255}), HAlign::Center);
  auto clubName = [](const Club* c, const std::string& id) { return utf8::upper(c ? c->name : id); };
  drawTextBox(clubName(home, f->homeId), {hx - 170, cy + cs + 10, 340, 40}, ts(Face::Heading, 34, theme::text), HAlign::Center,
              VAlign::Middle, 20);
  drawTextBox(clubName(away, f->awayId), {ax - 170, cy + cs + 10, 340, 40}, ts(Face::Heading, 34, theme::text), HAlign::Center,
              VAlign::Middle, 20);
  // Bottom strip with date and venue.
  Rectangle strip{r.x + 26, r.y + r.height - 70, r.width - 52, 46};
  draw::rect(strip, Color{5, 8, 23, 200});
  widgets::badge({strip.x + 10, strip.y + 9, 104, 28}, "Agenda", theme::lime, theme::textOnLime);
  const Stadium* st = home ? db.stadium(home->stadiumId) : nullptr;
  std::string info = f->date.longPt() + (st ? "  •  " + st->name : std::string());
  drawTextBox(info, {strip.x + 128, strip.y, strip.width - 140, strip.height}, ts(Face::BodySemi, 22, theme::text), HAlign::Left,
              VAlign::Middle, 15);
}

}  // namespace

void centralTab(App& app, State& s, Rectangle area) {
  Rectangle calendar{area.x, area.y, 1010, 232};
  Rectangle inbox{area.x, area.y + 248, 497, area.height - 248};
  Rectangle table{area.x + 513, area.y + 248, 497, area.height - 248};
  Rectangle next{area.x + 1034, area.y, area.width - 1034, 430};
  ui().setDefaultFocus(wid("hub.c.next"));
  calendarPanel(app, s, calendar);
  notificationsPanel(s, inbox);
  standingsPanel(app, s, table);
  nextMatchPanel(app, s, next);

  float tileY = area.y + 450, tileH = area.height - 450;
  float tileW = (area.width - 1034 - 16) / 2;
  double avgAge = 0;
  int counted = 0;
  for (const auto& p : s.career.squad)
    if (auto a = p.age(s.career.currentDate)) {
      avgAge += *a;
      ++counted;
    }
  std::string squadSub = str::fmt("%zu jogadores", s.career.squad.size());
  if (counted) squadSub += "  •  idade média " + str::decimal(avgAge / counted, 1);
  if (widgets::tile(wid("hub.c.squad"), {area.x + 1034, tileY, tileW, tileH}, "Elenco", squadSub, Icon::Users))
    s.tab = CareerHubTab::Squad;
  int growing = 0;
  for (int i : s.prospects) {
    const Player& p = s.career.squad[static_cast<size_t>(i)];
    if (p.potential > p.overall()) ++growing;
  }
  if (widgets::tile(wid("hub.c.dev"), {area.x + 1034 + tileW + 16, tileY, tileW, tileH}, "Desenvolvimento",
                    str::fmt("%d jovem(ns) com margem de evolução", growing), Icon::Chart))
    s.tab = CareerHubTab::Development;
}

}  // namespace rsf::hub
