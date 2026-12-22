// The Season tab of the career hub: the club's matches in every
// competition, and each competition's table, groups or knockout bracket,
// with the seasons already played (the history).
#include <algorithm>

#include "career/HubState.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "leagues/Database.hpp"

namespace rsf::hub {

namespace {

const Color kZoneUp{76, 141, 255, 255};
const Color kZoneDown{226, 72, 72, 255};

Color compColor(const comp::Competition& k) {
  if (k.kind == "league") return theme::limeText;
  if (k.kind == "cup") return Color{236, 190, 80, 255};
  return theme::cyan;
}

std::string compTag(const comp::Competition& k) {
  if (k.kind == "league") return "LIGA";
  if (k.kind == "cup") return "COPA";
  return "INTER";
}

void fixturesPanel(App& app, State& s, Rectangle r) {
  const Database& db = app.db();
  const CareerSave& c = s.career;
  widgets::panel(r);
  const auto list = career::clubMatches(c);
  int played = 0;
  for (const auto& m : list) played += career::fixtureOf(c, m)->played ? 1 : 0;
  widgets::sectionTitle({r.x + 20, r.y + 16, r.width - 40, 40}, "Jogos do clube", str::fmt("%d de %zu disputados", played, list.size()));
  const auto next = career::nextMatch(c);
  Rectangle listR{r.x + 12, r.y + 68, r.width - 24, r.height - 68 - 64};
  // opened on the next match (again when it changes)
  const std::string key = next ? c.season + str::fmt("|%d|%d", next->comp, next->fixture) : c.season;
  if (s.fixturePlacedFor != key) {
    s.fixturePlacedFor = key;
    for (size_t k = 0; k < list.size(); ++k)
      if (next && list[k].comp == next->comp && list[k].fixture == next->fixture) {
        s.fixtureList.selected = static_cast<int>(k);
        s.fixtureList.scroll = std::max(0.0f, (static_cast<float>(k) - 2.0f) * 62.0f);
      }
  }
  WidgetId id = wid("hub.t.fixtures");
  ui().setDefaultFocus(id);
  widgets::list(id, listR, static_cast<int>(list.size()), 62, s.fixtureList, [&](int i, Rectangle row, bool selected, bool focused) {
    const career::MatchRef& m = list[static_cast<size_t>(i)];
    const comp::Fixture& f = *career::fixtureOf(c, m);
    const comp::Competition& k = *career::competitionOf(c, m);
    bool hot = selected && focused;
    bool isNext = next && next->comp == m.comp && next->fixture == m.fixture;
    Color fill = hot ? theme::lime : (selected ? theme::panelLighter : (i % 2 ? theme::rowAlt : Color{22, 28, 44, 200}));
    draw::rect({row.x, row.y + 1, row.width, row.height - 2}, fill);
    if (isNext && !hot) draw::rect({row.x, row.y + 1, 5, row.height - 2}, theme::lime);
    Color text = hot ? theme::textOnLime : theme::text;
    Color soft = hot ? Color{30, 40, 20, 255} : theme::textSoft;
    drawTextBox(compTag(k), {row.x + 12, row.y + 4, 84, 26}, ts(Face::Heading, 18, hot ? theme::textOnLime : compColor(k)), HAlign::Left);
    const std::string sub = k.kind == "league" ? str::fmt("R%d", f.round) : career::matchLabel(k, f);
    drawTextBox(sub, {row.x + 12, row.y + 30, 150, 26}, ts(Face::BodySemi, 16, soft), HAlign::Left, VAlign::Middle, 11);
    drawTextBox(std::string(weekdayShortPt(f.date.weekday())) + " " + f.date.br(), {row.x + 160, row.y, 170, row.height},
                ts(Face::BodySemi, 21, soft), HAlign::Left);
    bool home = f.home == c.clubId;
    widgets::badge({row.x + 334, row.y + (row.height - 28) / 2, 72, 28}, f.venue.empty() ? (home ? "Casa" : "Fora") : "Neutro",
                   home ? (hot ? theme::textOnLime : theme::glowBlue) : (hot ? Color{60, 70, 40, 255} : theme::panelLighter),
                   hot ? theme::lime : WHITE);
    const Club* opp = db.club(home ? f.away : f.home);
    float cs = row.height - 18;
    if (opp) drawClubCrest(*opp, {row.x + 418, row.y + 9, cs, cs});
    float nx = row.x + 418 + cs + 12;
    float statusW = 150;
    drawTextBox(opp ? opp->name : (home ? f.away : f.home), {nx, row.y, row.x + row.width - statusW - nx - 8, row.height},
                ts(Face::BodySemi, 22, text), HAlign::Left, VAlign::Middle, 14);
    std::string status;
    Color statusColor = isNext && !hot ? theme::limeText : soft;
    if (f.played) {
      const int mine = home ? f.hg : f.ag, theirs = home ? f.ag : f.hg;
      status = str::fmt("%d x %d", f.hg, f.ag);
      if (f.penalties) status += str::fmt(" (%d-%d)", f.hp, f.ap);
      bool won = mine > theirs, lost = mine < theirs;
      if (f.penalties) {
        won = home ? f.hp > f.ap : f.ap > f.hp;
        lost = !won;
      }
      if (!hot) statusColor = won ? theme::lime : lost ? kZoneDown : theme::textSoft;
    } else {
      status = isNext ? "Próximo" : "A disputar";
    }
    drawTextBox(status, {row.x + row.width - statusW - 12, row.y, statusW, row.height}, ts(Face::Heading, 22, statusColor), HAlign::Right);
  });
  drawWrapped("Calendário gerado pelo RSF27 para esta carreira; não corresponde às tabelas oficiais. A Copa Nacional e a Copa "
              "Internacional de Clubes RSF27 são formatos do jogo.",
              {r.x + 24, r.y + r.height - 60, r.width - 48, 52}, ts(Face::Body, 18, theme::textMuted), 1.25f);
}

}  // namespace

std::vector<comp::Row> shownTable(const Database& db, const comp::Competition& k, int stage, int group) {
  std::vector<comp::Row> rows = comp::standings(k, stage, group);
  bool any = false;
  for (const comp::Row& r : rows) any = any || r.played > 0;
  if (!any) {
    // nobody has played yet: the clubs in alphabetical order (no draw of lots)
    auto name = [&](const std::string& id) {
      const Club* c = db.club(id);
      return c ? c->name : id;
    };
    std::sort(rows.begin(), rows.end(), [&](const comp::Row& a, const comp::Row& b) { return name(a.club) < name(b.club); });
  }
  return rows;
}

namespace {

// A table (a league or a group), the club highlighted, the zones marked.
void drawTable(const Database& db, const CareerSave& c, Rectangle r, const std::vector<comp::Row>& table, int up, int down,
               widgets::ListState* st, WidgetId id, float maxRow) {
  struct Col {
    const char* label;
    float w;
  };
  const bool wide = r.width > 700;
  const Col all[] = {{"J", 46}, {"V", 46}, {"E", 46}, {"D", 46}, {"GP", 50}, {"GC", 50}, {"SG", 56}, {"PTS", 64}};
  const Col slim[] = {{"J", 40}, {"SG", 50}, {"PTS", 56}};
  const Col* cols = wide ? all : slim;
  const size_t ncols = wide ? std::size(all) : std::size(slim);
  float colsW = 0;
  for (size_t k = 0; k < ncols; ++k) colsW += cols[k].w;
  Rectangle head{r.x, r.y, r.width, 32};
  draw::rect(head, Color{12, 16, 30, 220});
  auto value = [&](const comp::Row& sr, const char* label) -> std::string {
    const std::string l = label;
    if (l == "J") return std::to_string(sr.played);
    if (l == "V") return std::to_string(sr.won);
    if (l == "E") return std::to_string(sr.drawn);
    if (l == "D") return std::to_string(sr.lost);
    if (l == "GP") return std::to_string(sr.goalsFor);
    if (l == "GC") return std::to_string(sr.goalsAgainst);
    if (l == "SG") return sr.goalDifference() == 0 ? std::string("0") : str::fmt("%+d", sr.goalDifference());
    return std::to_string(sr.points);
  };
  auto drawCols = [&](Rectangle row, const comp::Row* sr, Color color, bool header) {
    float x = row.x + row.width - colsW - 10;
    for (size_t k = 0; k < ncols; ++k) {
      const bool pts = k + 1 == ncols;
      drawTextBox(header ? std::string(cols[k].label) : value(*sr, cols[k].label), {x, row.y, cols[k].w, row.height},
                  ts(header || pts ? Face::Heading : Face::BodySemi, header ? 18 : 20, color), HAlign::Center);
      x += cols[k].w;
    }
  };
  drawTextBox("#", {head.x + 4, head.y, 36, head.height}, ts(Face::Heading, 18, theme::textMuted), HAlign::Center);
  drawTextBox("CLUBE", {head.x + 50, head.y, 300, head.height}, ts(Face::Heading, 18, theme::textMuted), HAlign::Left);
  drawCols(head, nullptr, theme::textMuted, true);
  Rectangle listR{r.x, head.y + head.height + 3, r.width, r.y + r.height - head.y - head.height - 3};
  const float rowH = std::max(26.0f, std::min(maxRow, listR.height / std::max<size_t>(1, table.size())));
  auto drawRow = [&](int i, Rectangle row, bool selected, bool focused) {
    const comp::Row& sr = table[static_cast<size_t>(i)];
    const bool mine = sr.club == c.clubId;
    const bool hot = selected && focused;
    Color fill = hot ? theme::lime : (mine ? Color{225, 242, 92, 34} : (i % 2 ? theme::rowAlt : Color{22, 28, 44, 200}));
    draw::rect({row.x, row.y, row.width, row.height - 1}, fill);
    const int n = static_cast<int>(table.size());
    if (i < up) draw::rect({row.x, row.y, 4, row.height - 1}, kZoneUp);
    else if (down > 0 && i >= n - down) draw::rect({row.x, row.y, 4, row.height - 1}, kZoneDown);
    else if (mine && !hot) draw::rect({row.x, row.y, 4, row.height - 1}, theme::lime);
    Color text = hot ? theme::textOnLime : (mine ? theme::lime : theme::text);
    drawTextBox(std::to_string(i + 1), {row.x + 4, row.y, 36, row.height}, ts(Face::Heading, 20, text), HAlign::Center);
    const Club* club = db.club(sr.club);
    float cs = row.height - 8;
    if (club) drawClubCrest(*club, {row.x + 48, row.y + 4, cs, cs});
    drawTextBox(club ? club->name : sr.club, {row.x + 56 + cs, row.y, row.width - colsW - 76 - cs, row.height},
                ts(mine ? Face::BodyBold : Face::BodySemi, 20, text), HAlign::Left, VAlign::Middle, 13);
    drawCols(row, &sr, text, false);
  };
  if (st) {
    widgets::list(id, listR, static_cast<int>(table.size()), rowH, *st, drawRow);
  } else {
    for (size_t i = 0; i < table.size(); ++i) drawRow(static_cast<int>(i), {listR.x, listR.y + i * rowH, listR.width, rowH}, false, false);
  }
}

// "2 x 1", or both legs and the aggregate, or the date still to come
std::string tieScore(const comp::Competition& k, int stage, int tie, const comp::Tie& t) {
  std::vector<const comp::Fixture*> legs;
  for (const comp::Fixture& f : k.fixtures)
    if (f.stage == stage && f.tie == tie) legs.push_back(&f);
  std::sort(legs.begin(), legs.end(), [](const comp::Fixture* a, const comp::Fixture* b) { return a->leg < b->leg; });
  if (legs.empty()) return t.bye() ? "folga" : "";
  std::string out;
  int aggA = 0, aggB = 0;
  bool allPlayed = true;
  for (const comp::Fixture* f : legs) {
    if (!out.empty()) out += "  ";
    if (!f->played) {
      out += f->date.br().substr(0, 5);
      allPlayed = false;
      continue;
    }
    // from the point of view of a (the first club shown)
    const int ga = f->home == t.a ? f->hg : f->ag, gb = f->home == t.a ? f->ag : f->hg;
    aggA += ga;
    aggB += gb;
    out += str::fmt("%d-%d", ga, gb);
    if (f->penalties) out += str::fmt(" (p %d-%d)", f->home == t.a ? f->hp : f->ap, f->home == t.a ? f->ap : f->hp);
  }
  if (legs.size() > 1 && allPlayed) out += str::fmt("  [%d-%d]", aggA, aggB);
  return out;
}

void knockoutView(App& app, State& s, const comp::Competition& k, Rectangle r, bool groupsToo) {
  const Database& db = app.db();
  const CareerSave& c = s.career;
  struct Item {
    int stage = -1, tie = -1;  // tie -1: the stage's header; -2: the byes' caption
    std::vector<std::string> byes;  // a row of clubs with a bye
  };
  std::vector<Item> items;
  for (size_t st = 0; st < k.stages.size(); ++st) {
    const comp::Stage& stage = k.stages[st];
    if (stage.kind != comp::StageKind::Knockout) continue;
    items.push_back({static_cast<int>(st), -1, {}});
    if (!stage.drawn) continue;
    std::vector<std::string> byes;
    for (size_t t = 0; t < stage.ties.size(); ++t) {
      if (stage.ties[t].bye()) byes.push_back(stage.ties[t].a);
      else items.push_back({static_cast<int>(st), static_cast<int>(t), {}});
    }
    if (byes.empty()) continue;
    items.push_back({static_cast<int>(st), -2, {}});
    for (size_t b = 0; b < byes.size(); b += 3)
      items.push_back({static_cast<int>(st), -3, std::vector<std::string>(byes.begin() + static_cast<std::ptrdiff_t>(b),
                                                                          byes.begin() + static_cast<std::ptrdiff_t>(std::min(byes.size(), b + 3)))});
  }
  (void)groupsToo;
  widgets::list(wid("hub.t.cup"), r, static_cast<int>(items.size()), 44, s.cupList, [&](int i, Rectangle row, bool selected, bool focused) {
    const Item& it = items[static_cast<size_t>(i)];
    const comp::Stage& stage = k.stages[static_cast<size_t>(it.stage)];
    const bool hot = selected && focused;
    if (it.tie == -2) {
      int n = 0;
      for (const comp::Tie& t : stage.ties) n += t.bye() ? 1 : 0;
      drawTextBox(str::fmt("COM FOLGA NESTA FASE (%d): ENTRAM NA SEGUINTE", n), {row.x + 14, row.y, row.width - 28, row.height},
                  ts(Face::Heading, 18, hot ? theme::lime : theme::textMuted), HAlign::Left);
      return;
    }
    if (it.tie == -3) {
      draw::rect({row.x, row.y, row.width, row.height - 1}, hot ? theme::lime : Color{22, 28, 44, 200});
      const float cw = row.width / 3.0f, cs = row.height - 14;
      for (size_t b = 0; b < it.byes.size(); ++b) {
        const std::string& id = it.byes[b];
        const Club* cl = db.club(id);
        const bool mine = id == c.clubId;
        const float x = row.x + 10 + static_cast<float>(b) * cw;
        if (cl) drawClubCrest(*cl, {x, row.y + 7, cs, cs});
        drawTextBox(cl ? cl->name : id, {x + cs + 8, row.y, cw - cs - 22, row.height},
                    ts(mine ? Face::BodyBold : Face::BodySemi, 18, hot ? theme::textOnLime : (mine ? theme::lime : theme::textSoft)),
                    HAlign::Left, VAlign::Middle, 12);
      }
      return;
    }
    if (it.tie < 0) {
      draw::rect({row.x, row.y + 2, row.width, row.height - 4}, hot ? theme::lime : Color{12, 16, 30, 230});
      std::string right = stage.drawn ? (stage.legs >= 2 ? std::string("ida e volta") : std::string("jogo único")) : std::string("a sortear");
      if (!stage.dates.empty()) right += "  •  " + stage.dates.front().br();
      drawTextBox(utf8::upper(stage.name), {row.x + 14, row.y, row.width * 0.6f, row.height}, ts(Face::Heading, 22, hot ? theme::textOnLime : theme::cyan),
                  HAlign::Left);
      drawTextBox(right, {row.x + row.width * 0.5f, row.y, row.width * 0.5f - 14, row.height},
                  ts(Face::BodySemi, 18, hot ? theme::textOnLime : theme::textSoft), HAlign::Right);
      return;
    }
    const comp::Tie& t = stage.ties[static_cast<size_t>(it.tie)];
    const bool mine = t.a == c.clubId || t.b == c.clubId;
    Color fill = hot ? theme::lime : (mine ? Color{225, 242, 92, 34} : (i % 2 ? theme::rowAlt : Color{22, 28, 44, 200}));
    draw::rect({row.x, row.y, row.width, row.height - 1}, fill);
    const float cs = row.height - 12, mid = row.x + row.width / 2;
    auto side = [&](const std::string& id, bool left) {
      if (id.empty()) return;
      const Club* cl = db.club(id);
      const bool winner = t.winner == id;
      Color tc = hot ? theme::textOnLime : (winner ? theme::lime : (t.decided() ? theme::textMuted : theme::text));
      const float bx = left ? row.x + 10 : row.x + row.width - 10 - cs;
      if (cl) drawClubCrest(*cl, {bx, row.y + 6, cs, cs});
      const float nx = left ? bx + cs + 8 : mid + 110;
      drawTextBox(cl ? cl->name : id, {nx, row.y, mid - 110 - (left ? nx : row.x + 10 + cs + 8) + (left ? 0 : mid - 110), row.height},
                  ts(winner ? Face::BodyBold : Face::BodySemi, 19, tc), left ? HAlign::Left : HAlign::Right, VAlign::Middle, 12);
    };
    // names: the left one up to the middle, the right one from the middle
    {
      const Club* ca = db.club(t.a);
      const bool wa = t.winner == t.a;
      Color ta = hot ? theme::textOnLime : (wa ? theme::lime : (t.decided() ? theme::textMuted : theme::text));
      if (ca) drawClubCrest(*ca, {row.x + 10, row.y + 6, cs, cs});
      drawTextBox(ca ? ca->name : t.a, {row.x + 18 + cs, row.y, mid - 120 - row.x - 18 - cs, row.height},
                  ts(wa ? Face::BodyBold : Face::BodySemi, 19, ta), HAlign::Left, VAlign::Middle, 12);
    }
    if (!t.bye()) {
      const Club* cb = db.club(t.b);
      const bool wb = t.winner == t.b;
      Color tb = hot ? theme::textOnLime : (wb ? theme::lime : (t.decided() ? theme::textMuted : theme::text));
      if (cb) drawClubCrest(*cb, {row.x + row.width - 10 - cs, row.y + 6, cs, cs});
      drawTextBox(cb ? cb->name : t.b, {mid + 120, row.y, row.x + row.width - 18 - cs - mid - 120, row.height},
                  ts(wb ? Face::BodyBold : Face::BodySemi, 19, tb), HAlign::Right, VAlign::Middle, 12);
    }
    (void)side;
    drawTextBox(tieScore(k, it.stage, it.tie, t), {mid - 115, row.y, 230, row.height},
                ts(Face::Heading, 18, hot ? theme::textOnLime : theme::text), HAlign::Center, VAlign::Middle, 12);
  });
}

void groupsView(App& app, State& s, const comp::Competition& k, Rectangle r) {
  const Database& db = app.db();
  const comp::Stage& g = k.stages.front();
  const int n = static_cast<int>(g.groups.size());
  const int cols = 2, rows = (n + 1) / 2;
  const float gap = 12, w = (r.width - gap) / cols, h = (r.height - gap * (rows - 1)) / rows;
  for (int i = 0; i < n; ++i) {
    Rectangle cell{r.x + (i % cols) * (w + gap), r.y + (i / cols) * (h + gap), w, h};
    drawTextBox(str::fmt("GRUPO %c", 'A' + i), {cell.x + 6, cell.y, cell.width, 28}, ts(Face::Heading, 20, theme::cyan), HAlign::Left);
    drawTable(db, s.career, {cell.x, cell.y + 30, cell.width, cell.height - 30}, shownTable(db, k, 0, i), k.rules.qualifiers, 0, nullptr,
              WidgetId{}, 34);
  }
}

void historyView(App& app, State& s, Rectangle r) {
  const Database& db = app.db();
  const CareerSave& c = s.career;
  if (c.history.empty()) {
    drawWrapped("Nenhuma temporada encerrada ainda. Ao fim de cada temporada, a campanha do clube, os campeões de cada competição e "
                "os das outras ligas ficam registrados aqui.",
                {r.x + 20, r.y + 20, r.width - 40, 200}, ts(Face::Body, 22, theme::textSoft), 1.3f);
    return;
  }
  auto name = [&](const std::string& id) {
    const Club* cl = db.club(id);
    return cl ? cl->name : id;
  };
  widgets::list(wid("hub.t.hist"), r, static_cast<int>(c.history.size()), 210, s.historyList,
                [&](int i, Rectangle row, bool selected, bool focused) {
                  const SeasonRecord& h = c.history[c.history.size() - 1 - static_cast<size_t>(i)];
                  const bool hot = selected && focused;
                  draw::rect({row.x, row.y + 2, row.width, row.height - 4}, hot ? Color{60, 70, 30, 255} : Color{22, 28, 44, 220});
                  drawTextBox("TEMPORADA " + h.season + "  •  " + name(h.clubId), {row.x + 16, row.y + 8, row.width - 32, 32},
                              ts(Face::Heading, 24, theme::limeText), HAlign::Left, VAlign::Middle, 15);
                  std::string body;
                  for (const auto& e : h.competitions) {
                    body += e.name + ": " + (e.position > 0 ? str::fmt("%dº lugar", e.position) : e.reached);
                    if (e.position == 1 && e.champion == h.clubId) body += " (campeão)";
                    body += "\n";
                  }
                  body += str::fmt("%d jogos: %d V, %d E, %d D, %d gols a favor e %d contra", h.played, h.won, h.drawn, h.lost,
                                   h.goalsFor, h.goalsAgainst);
                  if (h.topScorerGoals > 0) body += str::fmt("  •  artilheiro: %s (%d)", h.topScorerName.c_str(), h.topScorerGoals);
                  body += "\nObjetivo: " + h.objective + (h.objectiveMet ? " (cumprido)" : " (não cumprido)");
                  std::string others;
                  for (const auto& e : h.otherLeagues)
                    if (!e.champion.empty()) others += (others.empty() ? "" : "  •  ") + e.name + ": " + name(e.champion);
                  if (!others.empty()) body += "\nOutros campeões: " + others;
                  drawWrapped(body, {row.x + 16, row.y + 44, row.width - 32, row.height - 50}, ts(Face::Body, 19, theme::text), 1.22f);
                });
}

void competitionPanel(App& app, State& s, Rectangle r) {
  const CareerSave& c = s.career;
  widgets::panel(r);
  const std::vector<int> views = seasonViews(s);
  std::vector<std::string> labels;
  for (int k : views) labels.push_back(c.competitions[static_cast<size_t>(k)].shortName);
  labels.push_back("Histórico");
  s.compView = std::clamp(s.compView, 0, static_cast<int>(labels.size()) - 1);
  widgets::tabs(wid("hub.t.comp"), {r.x + 12, r.y + 12, r.width - 24, 54}, labels, s.compView);
  Rectangle body{r.x + 12, r.y + 78, r.width - 24, r.height - 90};
  if (s.compView >= static_cast<int>(views.size())) {
    historyView(app, s, body);
    return;
  }
  const comp::Competition& k = c.competitions[static_cast<size_t>(views[static_cast<size_t>(s.compView)])];
  std::string sub = k.name;
  if (!comp::takesPart(k, c.clubId)) sub += "  •  o clube não disputa";
  else if (!k.finished) {
    if (!comp::alive(k, c.clubId)) sub += "  •  eliminado (" + comp::reachedLabel(k, c.clubId) + ")";
  } else {
    const Club* ch = app.db().club(k.champion);
    sub += "  •  campeão: " + (ch ? ch->name : k.champion);
  }
  drawTextBox(sub, {body.x + 4, body.y, body.width - 8, 30}, ts(Face::BodySemi, 20, theme::textSoft), HAlign::Left, VAlign::Middle, 13);
  body.y += 34;
  body.height -= 34;
  if (k.stages.empty()) return;
  const comp::Stage& first = k.stages.front();
  if (first.kind == comp::StageKind::League) {
    std::string legend;
    if (k.rules.promoted > 0) legend += str::fmt("Azul: vagas na Copa Internacional (%d)", k.rules.promoted);
    if (k.rules.relegated > 0)
      legend += (legend.empty() ? "" : "   ") + str::fmt("Vermelho: zona de rebaixamento (%d; sem segunda divisão nos dados)", k.rules.relegated);
    drawTable(app.db(), c, {body.x, body.y, body.width, body.height - 30}, shownTable(app.db(), k, 0, 0), k.rules.promoted, k.rules.relegated,
              &s.tableList, wid("hub.t.table"), 32);
    drawTextBox(legend, {body.x + 4, body.y + body.height - 26, body.width - 8, 26}, ts(Face::Body, 17, theme::textMuted), HAlign::Left,
                VAlign::Middle, 12);
    return;
  }
  if (first.kind == comp::StageKind::Groups) {
    const int cur = comp::currentStage(k);
    const bool knockoutOn = cur > 0 || k.finished;
    std::vector<std::string> modes = {"Grupos", "Mata-mata"};
    int mode = s.cupView;
    if (s.cupViewFor != k.id) {
      mode = knockoutOn ? 1 : 0;
      s.cupViewFor = k.id;
    }
    widgets::tabs(wid("hub.t.mode"), {body.x, body.y, 420, 46}, modes, mode);
    s.cupView = mode;
    Rectangle inner{body.x, body.y + 54, body.width, body.height - 54};
    if (mode == 0) groupsView(app, s, k, inner);
    else knockoutView(app, s, k, inner, true);
    return;
  }
  knockoutView(app, s, k, body, false);
}

}  // namespace

void seasonTab(App& app, State& s, Rectangle area) {
  fixturesPanel(app, s, {area.x, area.y, 800, area.height});
  competitionPanel(app, s, {area.x + 816, area.y, area.width - 816, area.height});
}

}  // namespace rsf::hub
