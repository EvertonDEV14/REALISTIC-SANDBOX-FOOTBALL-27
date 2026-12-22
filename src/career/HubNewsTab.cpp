// The Notícias tab of the career hub (official Etapa 3, item 2.6): the news
// centre of the career (results, highlights, injuries, the market and its
// rumours, the competitions, tables, titles, crises, the press), newest
// first, with filters. The news is written by career/News from what happens
// in the career.
#include <algorithm>

#include "career/HubState.hpp"
#include "career/News.hpp"
#include "career/World.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "leagues/Database.hpp"
#include "ui/GameViews.hpp"

namespace rsf::hub {

namespace {

Color categoryColor(const std::string& k) {
  if (k == "resultado") return theme::lime;
  if (k == "destaque") return theme::cyan;
  if (k == "lesao") return theme::danger;
  if (k == "mercado") return theme::warning;
  if (k == "rumor") return theme::magenta;
  if (k == "competicao" || k == "tabela") return theme::lightBlue;
  if (k == "titulo") return Color{236, 190, 80, 255};
  if (k == "crise") return theme::tabRed;
  if (k == "desempenho") return theme::success;
  if (k == "coletiva") return theme::glowBright;
  if (k == "patrocinio") return theme::violet;
  if (k == "treino") return theme::info;
  return theme::textSoft;
}

std::vector<int> newsOrder(const CareerSave& c, int filter) {
  std::vector<int> order;
  for (int i = static_cast<int>(c.news.size()) - 1; i >= 0; --i)
    if (career::newsMatchesFilter(c.news[static_cast<size_t>(i)], filter)) order.push_back(i);
  return order;
}

void newsView(App& app, State& s, const NewsItem& n, Rectangle r) {
  widgets::panel(r);
  const Database& db = app.db();
  const float x = r.x + 32, w = r.width - 64;
  float y = r.y + 26;
  const Color cc = categoryColor(n.category);
  const std::string cat = utf8::upper(career::newsCategoryLabel(n.category));
  const float bw = textWidth(cat, ts(Face::Heading, 20, WHITE)) + 30;
  widgets::badge({x, y, bw, 32}, cat, cc, theme::textOnLime);
  drawTextBox(n.date.longPt(), {x + bw + 16, y, w - bw - 16, 32}, ts(Face::Label, 21, theme::textMuted), HAlign::Left);
  y += 52;
  const float th = drawWrapped(n.headline, {x, y, w, 150}, ts(Face::Display, 40, theme::text), 1.12f);
  y += th + 18;
  // the clubs and the player it is about
  float cx = x;
  for (const std::string& id : n.clubs) {
    if (const Club* cl = db.club(id)) {
      drawClubCrest(*cl, {cx, y, 48, 48});
      cx += 58;
    }
  }
  if (!n.playerId.empty())
    if (const Player* p = career::findPlayer(db, s.career, n.playerId)) {
      const std::string club = career::clubOfPlayer(db, s.career, n.playerId);
      drawPlayerAvatar(*p, kitOfClub(app, club, *p), {cx + (cx > x ? 12 : 0), y - 4, 56, 56});
      drawTextBox(p->name, {cx + (cx > x ? 12 : 0) + 66, y, 360, 48}, ts(Face::Heading, 24, theme::cyan), HAlign::Left, VAlign::Middle, 15);
    }
  if (!n.clubs.empty() || !n.playerId.empty()) y += 66;
  draw::rect({x, y, w, 1}, Color{255, 255, 255, 30});
  y += 20;
  drawWrapped(n.body, {x, y, w, r.y + r.height - y - 20}, ts(Face::Body, 25, theme::textSoft), 1.42f);
}

}  // namespace

void newsTab(App& app, State& s, Rectangle area) {
  Ui& u = ui();
  CareerSave& c = s.career;
  const std::vector<std::string> filters = {"Todas", "Meu clube", "Resultados", "Mercado", "Competições"};
  const int before = s.newsFilter;
  segmented("hub.n.filter", {area.x, area.y, 1000, 54}, filters, s.newsFilter);
  if (before != s.newsFilter) s.newsList = widgets::ListState{};
  const int unread = career::unreadNews(c);
  widgets::ButtonOpts all;
  all.icon = Icon::Check;
  all.textSize = 22;
  if (unread == 0) {
    all.enabled = false;
    all.disabledReason = "Todas as notícias já foram lidas.";
  }
  if (widgets::button(wid("hub.n.readAll"), {area.x + 1016, area.y, 340, 54}, "Marcar todas como lidas", all)) {
    for (NewsItem& n : c.news) n.read = true;
    s.dirty = true;
  }
  drawTextBox(str::fmt("%zu notícia(s)  \xE2\x80\xA2  %d não lida(s)", c.news.size(), unread), {area.x + 1370, area.y, area.width - 1370, 54},
              ts(Face::Label, 21, theme::textMuted), HAlign::Right);

  const std::vector<int> order = newsOrder(c, s.newsFilter);
  Rectangle listP{area.x, area.y + 64, 1000, area.height - 64};
  widgets::panel(listP);
  Rectangle listR{listP.x + 12, listP.y + 12, listP.width - 24, listP.height - 24};
  WidgetId id = wid("hub.n.list");
  u.setDefaultFocus(id);
  if (order.empty())
    drawWrapped(c.news.empty() ? "Nenhuma notícia ainda: avance no calendário para acompanhar os resultados, o mercado e as competições."
                               : "Nenhuma notícia neste filtro.",
                {listR.x + 60, listR.y + 120, listR.width - 120, 160}, ts(Face::Heading, 26, theme::textMuted), 1.3f, HAlign::Center);
  const Database& db = app.db();
  widgets::list(id, listR, static_cast<int>(order.size()), 92, s.newsList, [&](int i, Rectangle row, bool selected, bool focused) {
    const NewsItem& n = c.news[static_cast<size_t>(order[static_cast<size_t>(i)])];
    const bool hot = selected && focused;
    const Color fill = hot ? theme::lime : (selected ? theme::panelLighter : (i % 2 ? theme::rowAlt : Color{22, 28, 44, 200}));
    draw::rect({row.x, row.y + 2, row.width, row.height - 4}, fill);
    const Color cc = categoryColor(n.category);
    draw::rect({row.x, row.y + 2, 6, row.height - 4}, hot ? theme::textOnLime : cc);
    if (!n.read) draw::circle({row.x + 24, row.y + 24}, 6, hot ? theme::textOnLime : theme::lime);
    const Color soft = hot ? Color{30, 40, 20, 255} : theme::textMuted;
    drawTextBox(utf8::upper(career::newsCategoryLabel(n.category)), {row.x + 40, row.y + 8, 260, 28},
                ts(Face::Heading, 19, hot ? theme::textOnLime : cc), HAlign::Left);
    drawTextBox(n.date.br(), {row.x + row.width - 220, row.y + 8, 140, 28}, ts(Face::Label, 18, soft), HAlign::Right);
    // its importance: one to three bars
    for (int b = 0; b < 3; ++b)
      draw::rect({row.x + row.width - 64 + b * 14.0f, row.y + 26 - b * 5.0f, 9, 8 + b * 5.0f},
                 b < n.importance ? (hot ? theme::textOnLime : theme::limeText) : Color{255, 255, 255, 30});
    float tx = row.x + 40;
    if (!n.clubs.empty())
      if (const Club* cl = db.club(n.clubs.front())) {
        drawClubCrest(*cl, {tx, row.y + 42, 38, 38});
        tx += 50;
      }
    drawTextBox(n.headline, {tx, row.y + 40, row.x + row.width - 20 - tx, 44},
                ts(n.read ? Face::BodyMedium : Face::BodyBold, 23, hot ? theme::textOnLime : theme::text), HAlign::Left, VAlign::Middle, 15);
  });
  Rectangle detail{area.x + 1016, area.y + 64, area.width - 1016, area.height - 64};
  if (order.empty()) {
    widgets::panel(detail);
    return;
  }
  const int sel = std::clamp(s.newsList.selected, 0, static_cast<int>(order.size()) - 1);
  NewsItem& n = c.news[static_cast<size_t>(order[static_cast<size_t>(sel)])];
  if (u.isFocused(id) && !n.read) {
    n.read = true;
    s.dirty = true;
  }
  newsView(app, s, n, detail);
}

}  // namespace rsf::hub
