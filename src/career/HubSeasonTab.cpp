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
#include "scenario/Scenario.hpp"
#include "ui/CompetitionViews.hpp"

namespace rsf::hub {

namespace {

using compview::kZoneDown;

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
  drawWrapped(c.scenario.empty() ? std::string("Calendário gerado pelo RSF27 para esta carreira; não corresponde às tabelas oficiais. A Copa "
                                               "Nacional e a Copa Internacional de Clubes RSF27 são formatos do jogo.")
                                 : "Calendário gerado pelo RSF27 para esta carreira, no cenário \"" + c.scenario.name +
                                       "\": as ligas, as divisões e as competições são as do Criador de Cenários.",
              {r.x + 24, r.y + r.height - 60, r.width - 48, 52}, ts(Face::Body, 18, theme::textMuted), 1.25f);
}

}  // namespace

std::vector<comp::Row> shownTable(const Database& db, const comp::Competition& k, int stage, int group) {
  return compview::shownTable(db, k, stage, group);
}

namespace {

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
    if (const ScenarioLeague* sl = c.scenario.empty() ? nullptr : c.scenario.league(k.id)) {
      // a scenario's divisions: promotion, places in its competitions, relegation
      const ScenarioLeague* up = scenario::above(c.scenario, sl->id);
      const ScenarioLeague* down = sl->below.empty() ? nullptr : c.scenario.league(sl->below);
      if (k.rules.promoted > 0)
        legend += up && up->relegated >= k.rules.promoted
                      ? str::fmt("Azul: acesso à divisão de cima, %s (%d)", up->name.c_str(), k.rules.promoted)
                  : up ? str::fmt("Azul: acesso à divisão de cima, %s (%d), e vagas em competições (%d)", up->name.c_str(), up->relegated,
                                  k.rules.promoted)
                       : str::fmt("Azul: vagas em competições (%d)", k.rules.promoted);
      if (k.rules.relegated > 0 && down)
        legend += (legend.empty() ? "" : "   ") + str::fmt("Vermelho: rebaixamento para a divisão de baixo, %s (%d)", down->name.c_str(), k.rules.relegated);
    } else {
      if (k.rules.promoted > 0) legend += str::fmt("Azul: vagas na Copa Internacional (%d)", k.rules.promoted);
      if (k.rules.relegated > 0)
        legend += (legend.empty() ? "" : "   ") + str::fmt("Vermelho: zona de rebaixamento (%d; sem segunda divisão nos dados)", k.rules.relegated);
    }
    compview::table(app.db(), {c.clubId}, {body.x, body.y, body.width, body.height - 30}, shownTable(app.db(), k, 0, 0), k.rules.promoted,
                    k.rules.relegated, &s.tableList, wid("hub.t.table"), 32);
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
    if (mode == 0) compview::groups(app.db(), {c.clubId}, k, inner);
    else compview::knockout(app.db(), {c.clubId}, k, inner, s.cupList, wid("hub.t.cup"));
    return;
  }
  compview::knockout(app.db(), {c.clubId}, k, body, s.cupList, wid("hub.t.cup"));
}

}  // namespace

void seasonTab(App& app, State& s, Rectangle area) {
  fixturesPanel(app, s, {area.x, area.y, 800, area.height});
  competitionPanel(app, s, {area.x + 816, area.y, area.width - 816, area.height});
}

}  // namespace rsf::hub
