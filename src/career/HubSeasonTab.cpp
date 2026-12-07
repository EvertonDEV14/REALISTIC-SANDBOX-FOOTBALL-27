#include <algorithm>

#include "career/HubState.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"

namespace rsf::hub {

namespace {

void fixturesPanel(App& app, State& s, Rectangle r) {
  const Database& db = app.db();
  const CareerSave& c = s.career;
  widgets::panel(r);
  auto list = c.clubFixtures();
  widgets::sectionTitle({r.x + 20, r.y + 16, r.width - 40, 40}, "Calendário do clube", str::fmt("%zu jogos", list.size()));
  const Fixture* next = c.nextFixture();
  Rectangle listR{r.x + 12, r.y + 68, r.width - 24, r.height - 68 - 64};
  WidgetId id = wid("hub.t.fixtures");
  ui().setDefaultFocus(id);
  widgets::list(id, listR, static_cast<int>(list.size()), 62, s.fixtureList, [&](int i, Rectangle row, bool selected, bool focused) {
    const Fixture& f = *list[static_cast<size_t>(i)];
    bool hot = selected && focused;
    bool isNext = &f == next;
    Color fill = hot ? theme::lime : (selected ? theme::panelLighter : (i % 2 ? theme::rowAlt : Color{22, 28, 44, 200}));
    draw::rect({row.x, row.y + 1, row.width, row.height - 2}, fill);
    if (isNext && !hot) draw::rect({row.x, row.y + 1, 5, row.height - 2}, theme::lime);
    Color text = hot ? theme::textOnLime : theme::text;
    Color soft = hot ? Color{30, 40, 20, 255} : theme::textSoft;
    drawTextBox(str::fmt("R%d", f.round), {row.x + 16, row.y, 60, row.height}, ts(Face::Heading, 26, hot ? theme::textOnLime : theme::limeText),
                HAlign::Left);
    drawTextBox(std::string(weekdayShortPt(f.date.weekday())) + " " + f.date.br(), {row.x + 80, row.y, 190, row.height},
                ts(Face::BodySemi, 22, soft), HAlign::Left);
    bool home = f.homeId == c.clubId;
    widgets::badge({row.x + 276, row.y + (row.height - 28) / 2, 78, 28}, home ? "Casa" : "Fora",
                   home ? (hot ? theme::textOnLime : theme::glowBlue) : (hot ? Color{60, 70, 40, 255} : theme::panelLighter),
                   hot ? theme::lime : WHITE);
    const Club* opp = db.club(home ? f.awayId : f.homeId);
    float cs = row.height - 18;
    if (opp) drawClubCrest(*opp, {row.x + 372, row.y + 9, cs, cs});
    float nx = row.x + 372 + cs + 14;
    float statusW = 150;
    drawTextBox(opp ? opp->name : (home ? f.awayId : f.homeId), {nx, row.y, row.x + row.width - statusW - nx - 8, row.height},
                ts(Face::BodySemi, 24, text), HAlign::Left, VAlign::Middle, 16);
    std::string status = f.played ? str::fmt("%d x %d", f.homeGoals, f.awayGoals) : std::string(isNext ? "Próximo" : "A disputar");
    drawTextBox(status, {row.x + row.width - statusW - 12, row.y, statusW, row.height},
                ts(Face::Heading, 22, isNext && !hot ? theme::limeText : soft), HAlign::Right);
  });
  drawWrapped("Calendário gerado pelo RSF27 para esta carreira (turno e returno); não corresponde à tabela oficial da competição.",
              {r.x + 24, r.y + r.height - 60, r.width - 48, 52}, ts(Face::Body, 19, theme::textMuted), 1.25f);
}

void tablePanel(App& app, State& s, Rectangle r) {
  const Database& db = app.db();
  const CareerSave& c = s.career;
  widgets::panel(r);
  const League* league = db.league(c.leagueId);
  widgets::sectionTitle({r.x + 20, r.y + 16, r.width - 40, 40}, "Classificação",
                        league ? league->name + " " + league->season : c.leagueId);
  auto table = c.sortedTable(db);
  struct Col {
    const char* label;
    float w;
  };
  const Col cols[] = {{"J", 50}, {"V", 50}, {"E", 50}, {"D", 50}, {"GP", 56}, {"GC", 56}, {"SG", 60}, {"PTS", 70}};
  Rectangle head{r.x + 12, r.y + 68, r.width - 24, 36};
  draw::rect(head, Color{12, 16, 30, 220});
  float colsW = 0;
  for (const auto& col : cols) colsW += col.w;
  auto drawCols = [&](Rectangle row, const StandingRow* sr, Color color, bool header) {
    float x = row.x + row.width - colsW - 22;
    for (size_t k = 0; k < std::size(cols); ++k) {
      std::string v;
      if (header) v = cols[k].label;
      else {
        switch (k) {
          case 0: v = std::to_string(sr->played); break;
          case 1: v = std::to_string(sr->won); break;
          case 2: v = std::to_string(sr->drawn); break;
          case 3: v = std::to_string(sr->lost); break;
          case 4: v = std::to_string(sr->goalsFor); break;
          case 5: v = std::to_string(sr->goalsAgainst); break;
          case 6: v = sr->goalDifference() == 0 ? std::string("0") : str::fmt("%+d", sr->goalDifference()); break;
          default: v = std::to_string(sr->points); break;
        }
      }
      bool pts = k + 1 == std::size(cols);
      drawTextBox(v, {x, row.y, cols[k].w, row.height},
                  ts(header ? Face::Heading : (pts ? Face::Heading : Face::BodySemi), header ? 20 : 22, color), HAlign::Center);
      x += cols[k].w;
    }
  };
  drawTextBox("#", {head.x + 8, head.y, 40, head.height}, ts(Face::Heading, 20, theme::textMuted), HAlign::Center);
  drawTextBox("CLUBE", {head.x + 60, head.y, 300, head.height}, ts(Face::Heading, 20, theme::textMuted), HAlign::Left);
  drawCols(head, nullptr, theme::textMuted, true);

  Rectangle listR{r.x + 12, head.y + head.height + 4, r.width - 24, r.y + r.height - head.y - head.height - 20};
  WidgetId id = wid("hub.t.table");
  float rowH = std::max(30.0f, std::min(36.0f, listR.height / std::max<size_t>(1, table.size())));
  widgets::list(id, listR, static_cast<int>(table.size()), rowH, s.tableList, [&](int i, Rectangle row, bool selected, bool focused) {
    const StandingRow& sr = table[static_cast<size_t>(i)];
    bool mine = sr.clubId == c.clubId;
    bool hot = selected && focused;
    Color fill = hot ? theme::lime : (mine ? Color{225, 242, 92, 34} : (i % 2 ? theme::rowAlt : Color{22, 28, 44, 200}));
    draw::rect({row.x, row.y, row.width, row.height - 1}, fill);
    if (mine && !hot) draw::rect({row.x, row.y, 5, row.height - 1}, theme::lime);
    Color text = hot ? theme::textOnLime : (mine ? theme::lime : theme::text);
    drawTextBox(std::to_string(i + 1), {row.x + 8, row.y, 40, row.height}, ts(Face::Heading, 22, text), HAlign::Center);
    const Club* club = db.club(sr.clubId);
    float cs = row.height - 8;
    if (club) drawClubCrest(*club, {row.x + 58, row.y + 4, cs, cs});
    drawTextBox(club ? club->name : sr.clubId, {row.x + 66 + cs, row.y, row.width - colsW - 110 - cs, row.height},
                ts(mine ? Face::BodyBold : Face::BodySemi, 21, text), HAlign::Left, VAlign::Middle, 15);
    drawCols(row, &sr, text, false);
  });
}

}  // namespace

void seasonTab(App& app, State& s, Rectangle area) {
  fixturesPanel(app, s, {area.x, area.y, 860, area.height});
  tablePanel(app, s, {area.x + 876, area.y, area.width - 876, area.height});
}

}  // namespace rsf::hub
