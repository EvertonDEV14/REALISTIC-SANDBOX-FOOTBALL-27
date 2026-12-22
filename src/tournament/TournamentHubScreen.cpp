// A tournament being played (official Etapa 3, item 3): the round of the
// day (its matches, played in 3D, watched or simulated), the table, the
// groups and the knockout bracket drawn as the stages finish, every match
// and the top scorers. The champion gets his screen; the tournament is saved
// after each match.
#include <algorithm>
#include <map>
#include <optional>

#include "app/App.hpp"
#include "app/Dialogs.hpp"
#include "celebration/ChampionScreen.hpp"
#include "core/Log.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "quickmatch/MatchSetup.hpp"
#include "quickmatch/QuickMatchScreens.hpp"
#include "render/TrophyModel.hpp"
#include "tournament/Tournament.hpp"
#include "tournament/TournamentScreens.hpp"
#include "ui/CompetitionViews.hpp"
#include "ui/Widgets.hpp"

namespace rsf {

namespace {

constexpr Rectangle kContent{64, 250, 1792, 750};

enum class View { Round, Table, Groups, Bracket, Games, Scorers };

std::string clubName(const Database& db, const std::string& id) {
  const Club* c = db.club(id);
  return c ? c->name : id;
}

// "2 x 1", "1 x 1 (pên. 4 x 3)", "2 x 2 (prorr.)"
std::string scoreText(const comp::Fixture& f) {
  std::string s = str::fmt("%d x %d", f.hg, f.ag);
  if (f.penalties) s += str::fmt("  (pên. %d x %d)", f.hp, f.ap);
  else if (f.extraTime) s += "  (prorr.)";
  return s;
}

std::string venueOf(const Database& db, const comp::Fixture& f) {
  const Stadium* st = nullptr;
  if (!f.venue.empty()) st = db.stadium(f.venue);
  else if (const Club* h = db.club(f.home)) st = db.stadium(h->stadiumId);
  return st ? st->name : std::string();
}

// The round being played, in a line: "Rodada 3", "Fase de grupos — 2ª rodada",
// "Semifinal — jogo de ida", "Final".
std::string roundTitle(const TournamentSave& t) {
  const auto ids = tournament::roundAllFixtures(t);
  if (ids.empty()) return t.comp.finished ? "Torneio encerrado" : "";
  const comp::Fixture* f = t.comp.fixture(ids.front());
  if (!f) return "";
  const comp::Stage& st = t.comp.stages[static_cast<size_t>(f->stage)];
  if (st.kind == comp::StageKind::League) return str::fmt("Rodada %d", f->round);
  if (st.kind == comp::StageKind::Groups) return str::fmt("Fase de grupos — %dª rodada", f->round);
  return tournament::fixtureLabel(t, *f);
}

void crestAndName(const Database& db, const std::string& id, Rectangle r, float crest, int textSize, bool mine) {
  if (const Club* c = db.club(id)) drawClubCrest(*c, {r.x + (r.width - crest) / 2, r.y, crest, crest});
  drawTextBox(utf8::upper(clubName(db, id)), {r.x - 20, r.y + crest + 8, r.width + 40, textSize + 10.0f},
              ts(Face::Heading, static_cast<float>(textSize), mine ? theme::limeText : theme::text), HAlign::Center, VAlign::Middle, 16);
}

// ---------------------------------------------------------------------------
// A match's result (after a 3D match, or opened from the list of matches)
// ---------------------------------------------------------------------------
class ResultDialog : public Dialog {
 public:
  ResultDialog(std::string competition, std::string label, comp::Fixture f, std::vector<std::string> human, std::vector<std::string> notes)
      : competition_(std::move(competition)), label_(std::move(label)), f_(std::move(f)), human_(std::move(human)), notes_(std::move(notes)) {}

  bool frame(App& app) override {
    const Database& db = app.db();
    const bool homeMine = std::find(human_.begin(), human_.end(), f_.home) != human_.end();
    const bool awayMine = std::find(human_.begin(), human_.end(), f_.away) != human_.end();
    const int side = homeMine == awayMine ? -1 : (homeMine ? 0 : 1);
    std::string title = "Resultado";
    Color accent = theme::cyan;
    if (side >= 0) {
      bool won = side == 0 ? f_.hg > f_.ag : f_.ag > f_.hg, lost = side == 0 ? f_.hg < f_.ag : f_.ag < f_.hg;
      if (f_.penalties) {
        won = side == 0 ? f_.hp > f_.ap : f_.ap > f_.hp;
        lost = !won;
      }
      title = won ? "Vitória" : lost ? "Derrota" : "Empate";
      accent = won ? theme::lime : lost ? theme::tabRed : theme::cyan;
    }
    Rectangle r = drawDialogFrame(1400, 820, title, Icon::Ball, accent);
    drawTextBox(utf8::upper(competition_) + "  •  " + label_, {r.x, r.y, r.width, 34}, ts(Face::Heading, 26, theme::limeText), HAlign::Center,
                VAlign::Middle, 16);
    const float colW = 380, crest = 120, top = r.y + 48;
    crestAndName(db, f_.home, {r.x + r.width / 2 - 300 - colW / 2, top, colW, crest + 50}, crest, 28, homeMine);
    crestAndName(db, f_.away, {r.x + r.width / 2 + 300 - colW / 2, top, colW, crest + 50}, crest, 28, awayMine);
    drawTextBox(str::fmt("%d  x  %d", f_.hg, f_.ag), {r.x + r.width / 2 - 200, top + 10, 400, 100}, ts(Face::Display, 90, theme::text),
                HAlign::Center);
    if (f_.penalties)
      drawTextBox(str::fmt("Pênaltis: %d x %d", f_.hp, f_.ap), {r.x + r.width / 2 - 200, top + 112, 400, 34},
                  ts(Face::Heading, 26, theme::limeText), HAlign::Center);
    else if (f_.extraTime)
      drawTextBox("Após a prorrogação", {r.x + r.width / 2 - 200, top + 112, 400, 34}, ts(Face::Heading, 24, theme::textSoft), HAlign::Center);
    // the goals of each side
    const float gy = top + crest + 66;
    for (int s = 0; s < 2; ++s) {
      std::vector<std::string> lines;
      for (const comp::GoalRecord& g : f_.goals) {
        if (g.home != (s == 0)) continue;
        std::string who = tournament::playerName(db, g.player);
        if (who.empty()) who = "Gol";
        lines.push_back(str::fmt("%s %d'%s%s", who.c_str(), g.minute, g.penalty ? " (pên.)" : "", g.ownGoal ? " (contra)" : ""));
      }
      const float w = r.width / 2 - 60;
      const float x = s == 0 ? r.x + 20 : r.x + r.width / 2 + 40;
      if (lines.empty()) {
        drawTextBox("—", {x, gy, w, 30}, ts(Face::BodySemi, 21, theme::textMuted), s == 0 ? HAlign::Right : HAlign::Left);
        continue;
      }
      const size_t perCol = 7, cols = lines.size() > perCol ? 2 : 1;
      for (size_t li = 0; li < lines.size() && li < perCol * 2; ++li) {
        const size_t col = li / perCol, rowi = li % perCol;
        const float cw = w / static_cast<float>(cols);
        const float cx = s == 0 ? x + w - cw * static_cast<float>(col + 1) : x + cw * static_cast<float>(col);
        drawTextBox(lines[li], {cx, gy + rowi * 27.0f, cw - 8, 27}, ts(Face::BodySemi, 21, theme::textSoft), s == 0 ? HAlign::Right : HAlign::Left,
                    VAlign::Middle, 14);
      }
    }
    std::string notes;
    for (const std::string& n : notes_) notes += "• " + n + "\n";
    const std::string venue = venueOf(db, f_);
    if (!venue.empty()) notes += "• Estádio: " + venue + "\n";
    drawWrapped(notes, {r.x + 20, gy + 206, r.width - 360, 150}, ts(Face::Body, 21, theme::text), 1.25f);
    WidgetId id = wid("tr.ok");
    ui().setDefaultFocus(id);
    widgets::ButtonOpts bo;
    bo.style = widgets::Style::Primary;
    bo.icon = Icon::ChevronRight;
    bool done = widgets::button(id, {r.x + r.width - 280, r.y + r.height - 64, 280, 64}, "Continuar", bo);
    Ui& u = ui();
    if (u.interactive() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      done = true;
    }
    return !done;
  }

 private:
  std::string competition_, label_;
  comp::Fixture f_;
  std::vector<std::string> human_, notes_;
};

// ---------------------------------------------------------------------------
// The hub
// ---------------------------------------------------------------------------
class TournamentHubScreen : public Screen {
 public:
  TournamentHubScreen(std::string id, int tab, TournamentHubAction action) : id_(std::move(id)), tab_(tab), action_(action) {}
  const char* name() const override { return "tournament-hub"; }
  Backdrop backdrop() const override { return Backdrop::Hub; }

  void onEnter(App& app) override {
    if (loaded_ || failed_) return;
    std::string err;
    if (!app.tournaments().load(id_, t_, &err)) {
      failed_ = true;
      log::error("Torneio %s: %s", id_.c_str(), err.c_str());
      app.pop();
      app.error("Não foi possível abrir o torneio", err.empty() ? std::string("Arquivo inválido.") : err);
      return;
    }
    loaded_ = true;
    placeRound();
  }

  void onLeave(App& app) override {
    if (loaded_ && dirty_) save(app, false);
  }

  // (screenshot tour) "tab", "simulate-round", "simulate-days" (whole
  // rounds), "simulate-all", "result" (the dialog of the last match played),
  // "close-dialogs", "select", "play" (the lineup of the player's match)
  bool tourCommand(std::string_view name, int value) override {
    static const char* kKnown[] = {"tab", "simulate-round", "simulate-days", "simulate-all", "result", "close-dialogs", "select", "play"};
    for (const char* k : kKnown)
      if (name == k) {
        tour_.push_back({std::string(name), value});
        return true;
      }
    return false;
  }

  void frame(App& app) override {
    Ui& u = ui();
    if (!loaded_) return;
    collectPlayed(app);
    for (const auto& [name, value] : tour_) runTourCommand(app, name, value);
    tour_.clear();
    if (action_ != TournamentHubAction::None) {
      const TournamentHubAction a = action_;
      action_ = TournamentHubAction::None;
      if (a == TournamentHubAction::SimulateRound) simulateRound(app);
      else if (a == TournamentHubAction::SimulateAll) simulateAll(app);
    }
    if (autosave_) {
      autosave_ = false;
      save(app, false);
    }
    // the champion's screen, once
    if (t_.comp.finished && !t_.championSeen && !t_.comp.champion.empty()) {
      t_.championSeen = true;
      dirty_ = true;
      save(app, false);
      openChampion(app);
      return;
    }

    drawTop(app);
    const std::vector<View> views = viewsOf();
    std::vector<std::string> labels;
    for (View v : views) labels.push_back(viewLabel(v));
    tab_ = std::clamp(tab_, 0, static_cast<int>(views.size()) - 1);
    widgets::tabs(wid("th.tabs"), {64, 168, 1556, 64}, labels, tab_);
    if (widgets::flatButton(wid("th.save"), {1636, 170, 220, 58}, "Salvar", {widgets::Style::Secondary, Icon::Save, true, {}, 24}))
      save(app, true);

    switch (views[static_cast<size_t>(tab_)]) {
      case View::Round: roundView(app); break;
      case View::Table: tableView(app); break;
      case View::Groups: groupsView(app); break;
      case View::Bracket: bracketView(app); break;
      case View::Games: gamesView(app); break;
      case View::Scorers: scorersView(app); break;
    }

    widgets::hintBar({{Action::Confirm, "Selecionar"}, {Action::PrevTab, "Aba anterior"}, {Action::NextTab, "Próxima aba"},
                      {Action::Menu, "Salvar"}, {Action::Back, "Voltar"}});
    if (u.interactive() && u.in().pressed(Action::Menu)) {
      u.in().consume(Action::Menu);
      save(app, true);
    }
    if (u.interactive() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      app.pop();
    }
  }

 private:
  // ---------------------------------------------------------------------------
  // Saving, playing, simulating
  // ---------------------------------------------------------------------------
  void save(App& app, bool explicitSave) {
    std::string err;
    if (app.tournaments().save(t_, &err)) {
      dirty_ = false;
      if (explicitSave) {
        ui().cue(Cue::Confirm);
        app.toast("Torneio salvo.", ToastKind::Success);
      }
    } else {
      app.error("Não foi possível salvar o torneio", err);
    }
  }

  void changed() {
    dirty_ = true;
    autosave_ = true;
    placeRound();
  }

  // the selection of the round list goes to the first match still to play
  void placeRound() {
    const auto ids = tournament::roundAllFixtures(t_);
    const std::string key = roundTitle(t_) + str::fmt("|%zu", ids.size());
    if (key == roundKey_) return;
    roundKey_ = key;
    roundList_ = {};
    // a match of the player's first, else the first still to play
    int first = -1, human = -1;
    for (size_t i = 0; i < ids.size(); ++i) {
      const comp::Fixture* f = t_.comp.fixture(ids[i]);
      if (!f || f->played) continue;
      if (first < 0) first = static_cast<int>(i);
      if (human < 0 && tournament::humanPlays(t_, *f)) human = static_cast<int>(i);
    }
    roundList_.selected = std::max(0, human >= 0 ? human : first);
  }

  void play(App& app, int fixtureId, bool watch) {
    std::string err;
    auto m = tournament::matchSetup(app.db(), t_, fixtureId, app.settings(), watch, &err);
    if (!m) {
      app.error("Não foi possível abrir a partida", err.empty() ? std::string("Partida indisponível.") : err);
      return;
    }
    auto slot = std::make_shared<std::optional<MatchOutcome>>();
    m->context.onFinished = [slot](const MatchOutcome& o) { *slot = o; };
    pending_ = slot;
    pendingFixture_ = fixtureId;
    app.push(makeLineupScreen(m));
  }

  void collectPlayed(App& app) {
    if (!pending_ || !pending_->has_value()) return;
    const MatchOutcome o = **pending_;
    pending_.reset();
    const comp::Fixture* f = t_.comp.fixture(pendingFixture_);
    if (!f || f->played) return;
    std::vector<std::string> notes;
    std::string err;
    if (!tournament::recordPlayed(app.db(), t_, pendingFixture_, o, &notes, &err)) {
      app.error("Não foi possível registrar a partida", err);
      return;
    }
    changed();
    showResult(app, pendingFixture_, notes);
  }

  void showResult(App& app, int fixtureId, std::vector<std::string> notes = {}) {
    const comp::Fixture* f = t_.comp.fixture(fixtureId);
    if (!f || !f->played) return;
    app.openDialog(std::make_unique<ResultDialog>(t_.comp.name, tournament::fixtureLabel(t_, *f), *f, t_.humanClubs, std::move(notes)));
  }

  void simulateOne(App& app, int fixtureId) {
    std::string err;
    if (!tournament::simulate(app.db(), t_, fixtureId, &err)) {
      app.error("Não foi possível simular a partida", err);
      return;
    }
    changed();
    showResult(app, fixtureId);
  }

  void simulateRound(App& app) {
    const int n = tournament::simulateRound(app.db(), t_, false);
    if (n > 0) {
      changed();
      app.toast(str::fmt("%d partida%s simulada%s.", n, n == 1 ? "" : "s", n == 1 ? "" : "s"), ToastKind::Success);
    }
  }

  void simulateAll(App& app) {
    const int n = tournament::simulateAll(app.db(), t_);
    if (n > 0) changed();  // the champion's screen follows
  }

  void openChampion(App& app) {
    const comp::Competition& c = t_.comp;
    ChampionInfo info;
    info.competitionName = c.name;
    info.clubId = c.champion;
    info.trophy = c.trophy;
    info.primary = c.primary;
    info.secondary = c.secondary;
    const Database& db = app.db();
    // the final (or the last match of the champion)
    const comp::Fixture* last = nullptr;
    for (const comp::Fixture& f : c.fixtures)
      if (f.played && f.involves(c.champion) && (!last || last->date < f.date || (last->date == f.date && last->id < f.id))) last = &f;
    if (c.rules.format != comp::Format::League && last) {
      info.lines.push_back("Final: " + clubName(db, last->home) + " " + scoreText(*last) + " " + clubName(db, last->away));
    } else if (c.rules.format == comp::Format::League) {
      const auto rows = comp::standings(c, 0, 0);
      if (!rows.empty())
        info.lines.push_back(str::fmt("%d pontos em %d jogos (%d vitórias)", rows.front().points, rows.front().played, rows.front().won));
    }
    if (!c.runnerUp.empty()) info.lines.push_back("Vice-campeão: " + clubName(db, c.runnerUp));
    const auto scorers = comp::topScorers(c, 1);
    if (!scorers.empty()) {
      std::string who = tournament::playerName(db, scorers.front().first);
      if (!who.empty()) info.lines.push_back(str::fmt("Artilheiro: %s (%d gols)", who.c_str(), scorers.front().second));
    }
    app.push(makeChampionScreen(std::move(info)));
  }

  void runTourCommand(App& app, const std::string& name, int value) {
    if (name == "tab") tab_ = value;
    else if (name == "simulate-round") {
      for (int i = 0; i < std::max(1, value); ++i) simulateRound(app);
    } else if (name == "simulate-days") {
      // whole rounds, the player's matches too
      int n = 0;
      for (int i = 0; i < std::max(1, value); ++i) n += tournament::simulateRound(app.db(), t_, true);
      if (n > 0) changed();
    } else if (name == "simulate-all") simulateAll(app);
    else if (name == "close-dialogs") app.closeDialogs();
    else if (name == "select") roundList_.selected = value;
    else if (name == "play") {
      // the player's match of the round (or the first one, watched)
      const auto todo = tournament::roundFixtures(t_);
      if (!todo.empty()) {
        const comp::Fixture* f = t_.comp.fixture(todo.front());
        play(app, todo.front(), !(f && tournament::humanPlays(t_, *f)));
      }
    }
    else if (name == "result") {
      const comp::Fixture* last = nullptr;
      for (const comp::Fixture& f : t_.comp.fixtures)
        if (f.played && (!last || last->date < f.date || (last->date == f.date && last->id < f.id))) last = &f;
      if (last) showResult(app, last->id, {"(turnê) resultado da última partida disputada"});
    }
  }

  // ---------------------------------------------------------------------------
  // The top card and the views
  // ---------------------------------------------------------------------------
  std::vector<View> viewsOf() const {
    switch (t_.comp.rules.format) {
      case comp::Format::League: return {View::Round, View::Table, View::Games, View::Scorers};
      case comp::Format::Knockout: return {View::Round, View::Bracket, View::Games, View::Scorers};
      case comp::Format::GroupsKnockout: return {View::Round, View::Groups, View::Bracket, View::Games, View::Scorers};
    }
    return {View::Round, View::Games, View::Scorers};
  }
  static const char* viewLabel(View v) {
    switch (v) {
      case View::Round: return "Rodada";
      case View::Table: return "Classificação";
      case View::Groups: return "Grupos";
      case View::Bracket: return "Mata-mata";
      case View::Games: return "Jogos";
      case View::Scorers: return "Artilharia";
    }
    return "";
  }

  void drawTop(App& app) {
    const comp::Competition& c = t_.comp;
    Rectangle card{64, 40, 980, 100};
    draw::shadow(card, 6, 12, Color{0, 0, 0, 140});
    draw::rect(card, Color{22, 28, 44, 235});
    Rectangle sw{card.x + 16, card.y + 12, 76, 76};
    draw::rounded(sw, 10, theme::fromRgb(c.primary));
    draw::rounded({sw.x, sw.y + sw.height * 0.62f, sw.width, sw.height * 0.38f}, 8, theme::fromRgb(c.secondary));
    drawIcon(Icon::Trophy, draw::shrink(sw, 16), WHITE);
    const float tx = sw.x + sw.width + 18, tw = card.x + card.width - tx - 16;
    drawTextBox(c.name, {tx, card.y + 12, tw, 42}, ts(Face::Heading, 36, theme::text), HAlign::Left, VAlign::Middle, 22);
    std::string sub = std::string(comp::formatName(c.rules.format)) + str::fmt("  •  %zu clubes", c.clubs.size()) + "  •  " +
                      render::trophyModelName(c.trophy);
    if (t_.humanClubs.size() == 1) sub += "  •  você: " + clubName(app.db(), t_.humanClubs.front());
    else if (t_.humanClubs.size() > 1) sub += str::fmt("  •  você controla %zu clubes", t_.humanClubs.size());
    drawTextBox(sub, {tx, card.y + 56, tw, 30}, ts(Face::BodyMedium, 22, theme::textSoft), HAlign::Left, VAlign::Middle, 15);

    const auto [played, total] = tournament::progress(c);
    std::string right = c.finished ? "TORNEIO ENCERRADO" : utf8::upper(roundTitle(t_));
    drawTextBox(right, {1056, 50, 800, 38}, ts(Face::Heading, 30, theme::text), HAlign::Right, VAlign::Middle, 20);
    std::string line = str::fmt("%d de %d jogos disputados", played, total);
    if (c.finished) line = "Campeão: " + clubName(app.db(), c.champion) + "  •  " + line;
    drawTextBox(line, {1056, 92, 800, 30}, ts(Face::Label, 23, theme::limeText), HAlign::Right, VAlign::Middle, 16);
  }

  bool mine(const std::string& id) const { return std::find(t_.humanClubs.begin(), t_.humanClubs.end(), id) != t_.humanClubs.end(); }

  // ---- the round ----
  void roundView(App& app) {
    const Database& db = app.db();
    const comp::Competition& c = t_.comp;
    Rectangle left{kContent.x, kContent.y, 1120, kContent.height};
    Rectangle right{kContent.x + 1136, kContent.y, kContent.width - 1136, kContent.height};
    widgets::panel(left);
    widgets::panel(right);
    const auto ids = tournament::roundAllFixtures(t_);
    const auto todo = tournament::roundFixtures(t_);
    const auto date = tournament::roundDate(t_);
    int humanTodo = 0;
    for (int id : todo)
      if (const comp::Fixture* f = c.fixture(id); f && tournament::humanPlays(t_, *f)) ++humanTodo;
    widgets::sectionTitle({left.x + 20, left.y + 16, left.width - 40, 40}, c.finished ? "Torneio encerrado" : roundTitle(t_),
                          date ? str::fmt("%zu de %zu a disputar  •  %s", todo.size(), ids.size(), date->br().c_str()) : std::string());
    Rectangle listR{left.x + 12, left.y + 68, left.width - 24, left.height - 68 - 12};
    if (c.finished) {
      finishedPanel(app, left, right);
      return;
    }
    WidgetId id = wid("th.round");
    ui().setDefaultFocus(id);
    auto res = widgets::list(id, listR, static_cast<int>(ids.size()), 74, roundList_, [&](int i, Rectangle row, bool selected, bool focused) {
      const comp::Fixture* f = c.fixture(ids[static_cast<size_t>(i)]);
      if (f) fixtureRow(db, *f, row, selected && focused, selected, true);
    });
    const int sel = std::clamp(roundList_.selected, 0, std::max(0, static_cast<int>(ids.size()) - 1));
    const comp::Fixture* f = ids.empty() ? nullptr : c.fixture(ids[static_cast<size_t>(sel)]);
    if (res.activated >= 0 && f) {
      if (f->played) showResult(app, f->id);
      else if (tournament::humanPlays(t_, *f)) play(app, f->id, false);
      else simulateOne(app, f->id);
      return;
    }
    matchPanel(app, right, f, static_cast<int>(todo.size()) - humanTodo, humanTodo);
  }

  void fixtureRow(const Database& db, const comp::Fixture& f, Rectangle row, bool hot, bool selected, bool roundList) {
    const bool human = tournament::humanPlays(t_, f);
    Color fill = hot ? theme::lime : (selected ? theme::panelLighter : Color{22, 28, 44, 200});
    draw::rect({row.x, row.y + 2, row.width, row.height - 4}, fill);
    if (human && !hot) draw::rect({row.x, row.y + 2, 5, row.height - 4}, theme::lime);
    const Color text = hot ? theme::textOnLime : theme::text;
    const Color soft = hot ? Color{30, 40, 20, 255} : theme::textSoft;
    const float labelW = roundList ? 260 : 330;
    std::string label = tournament::fixtureLabel(t_, f);
    if (!roundList) label = f.date.br() + "  •  " + label;
    drawTextBox(label, {row.x + 16, row.y, labelW - 20, row.height}, ts(Face::BodySemi, 19, soft), HAlign::Left, VAlign::Middle, 12);
    const float mid = row.x + labelW + (row.width - labelW - 150) / 2;
    const float cs = row.height - 26, nameW = (row.width - labelW - 150) / 2 - cs - 90;
    const Club* h = db.club(f.home);
    const Club* a = db.club(f.away);
    if (h) drawClubCrest(*h, {mid - 70 - cs, row.y + 13, cs, cs});
    drawTextBox(h ? h->name : f.home, {mid - 80 - cs - nameW, row.y, nameW, row.height},
                ts(Face::BodySemi, 23, mine(f.home) && !hot ? theme::limeText : text), HAlign::Right, VAlign::Middle, 14);
    if (a) drawClubCrest(*a, {mid + 70, row.y + 13, cs, cs});
    drawTextBox(a ? a->name : f.away, {mid + 80 + cs, row.y, nameW, row.height},
                ts(Face::BodySemi, 23, mine(f.away) && !hot ? theme::limeText : text), HAlign::Left, VAlign::Middle, 14);
    Rectangle score{mid - 60, row.y + 12, 120, row.height - 24};
    draw::rounded(score, 6, hot ? Color{60, 70, 30, 255} : Color{10, 14, 26, 255});
    drawTextBox(f.played ? str::fmt("%d - %d", f.hg, f.ag) : std::string("x"), score,
                ts(Face::Heading, 26, hot ? theme::lime : theme::text), HAlign::Center);
    std::string status;
    Color sc = soft;
    if (f.played) {
      if (f.penalties) status = str::fmt("pên. %d-%d", f.hp, f.ap);
      else if (f.extraTime) status = "prorr.";
      else status = "Encerrado";
    } else {
      status = human ? "Você joga" : "A disputar";
      if (human && !hot) sc = theme::limeText;
    }
    drawTextBox(status, {row.x + row.width - 150, row.y, 136, row.height}, ts(Face::Heading, 19, sc), HAlign::Right, VAlign::Middle, 13);
  }

  void matchPanel(App& app, Rectangle r, const comp::Fixture* f, int othersTodo, int humanTodo) {
    const Database& db = app.db();
    float y = r.y + 20;
    if (f) {
      drawTextBox(utf8::upper(tournament::fixtureLabel(t_, *f)), {r.x + 20, y, r.width - 40, 32}, ts(Face::Heading, 24, theme::limeText),
                  HAlign::Center, VAlign::Middle, 16);
      y += 44;
      const float cw = (r.width - 40) / 2, crest = 110;
      crestAndName(db, f->home, {r.x + 20, y, cw, crest + 40}, crest, 22, mine(f->home));
      crestAndName(db, f->away, {r.x + 20 + cw, y, cw, crest + 40}, crest, 22, mine(f->away));
      y += crest + 52;
      drawTextBox(f->played ? scoreText(*f) : std::string("x"), {r.x + 20, y, r.width - 40, 54}, ts(Face::Display, f->played ? 46 : 40, theme::text),
                  HAlign::Center, VAlign::Middle, 22);
      y += 58;
      const std::string venue = venueOf(db, *f);
      const int hs = tournament::humanSide(t_, *f);
      std::string who = hs == 0 ? "Você controla o mandante" : hs == 1 ? "Você controla o visitante" : "Partida entre clubes da CPU";
      if (tournament::humanPlays(t_, *f) && hs < 0) who = "Seus dois clubes se enfrentam: você controla o mandante";
      drawTextBox(venue.empty() ? who : venue + "  •  " + who, {r.x + 20, y, r.width - 40, 30}, ts(Face::Body, 19, theme::textSoft),
                  HAlign::Center, VAlign::Middle, 13);
      y += 44;
    }
    // the match selected
    const float bx = r.x + 20, bw = r.width - 40;
    const bool can = f && !f->played;
    const bool human = f && tournament::humanPlays(t_, *f);
    if (human) {
      if (widgets::button(wid("th.play"), {bx, y, bw, 64}, "Jogar partida",
                          {widgets::Style::Primary, Icon::Play, can, "Esta partida já foi disputada.", 26}))
        play(app, f->id, false);
    } else {
      if (widgets::button(wid("th.watch"), {bx, y, bw, 64}, "Assistir em 3D",
                          {widgets::Style::Secondary, Icon::Play, can, "Esta partida já foi disputada.", 26}))
        play(app, f->id, true);
    }
    y += 76;
    if (widgets::button(wid("th.simone"), {bx, y, bw, 60}, "Simular partida",
                        {widgets::Style::Secondary, Icon::Bolt, can, "Esta partida já foi disputada.", 24}))
      simulateOne(app, f->id);
    y += 88;
    // the round
    std::string why = othersTodo > 0 ? std::string() : humanTodo > 0 ? "Só faltam as partidas dos seus clubes: jogue ou simule cada uma." : "Nada a simular.";
    if (widgets::button(wid("th.simround"), {bx, y, bw, 60}, othersTodo > 0 ? str::fmt("Simular rodada (%d)", othersTodo) : std::string("Simular rodada"),
                        {widgets::Style::Secondary, Icon::Refresh, othersTodo > 0, why, 24}))
      simulateRound(app);
    y += 72;
    if (widgets::button(wid("th.simall"), {bx, y, bw, 60}, "Simular até o fim", {widgets::Style::Ghost, Icon::Trophy, !t_.comp.finished, {}, 24})) {
      App* a = &app;
      const bool humanLeft = humanMatchesLeft() > 0;
      app.confirm("Simular até o fim?",
                  humanLeft ? "Todas as partidas que faltam serão simuladas, inclusive as dos clubes controlados por você, até o campeão."
                            : "Todas as partidas que faltam serão simuladas até o campeão.",
                  "Simular", [this, a]() { simulateAll(*a); });
    }
    y += 72;
    drawWrapped(humanTodo > 0 && othersTodo > 0 ? "\"Simular rodada\" simula os outros jogos do dia; as partidas dos seus clubes ficam para você."
                                               : "Enter na lista: joga a partida de um clube seu, simula as outras ou mostra um resultado.",
                {bx, y, bw, r.y + r.height - y - 12}, ts(Face::Body, 18, theme::textMuted), 1.25f);
  }

  int humanMatchesLeft() const {
    int n = 0;
    for (const comp::Fixture& f : t_.comp.fixtures)
      if (!f.played && tournament::humanPlays(t_, f)) ++n;
    return n;
  }

  void finishedPanel(App& app, Rectangle left, Rectangle right) {
    const Database& db = app.db();
    const comp::Competition& c = t_.comp;
    Rectangle body{left.x + 24, left.y + 80, left.width - 48, left.height - 100};
    const Club* champ = db.club(c.champion);
    if (champ) drawClubCrest(*champ, {body.x + (body.width - 220) / 2, body.y + 20, 220, 220});
    drawTextBox(championHeadline(c.name), {body.x, body.y + 262, body.width, 44}, ts(Face::Heading, 34, theme::limeText), HAlign::Center,
                VAlign::Middle, 20);
    drawTextBox(champ ? utf8::upper(champ->name) : c.champion, {body.x, body.y + 310, body.width, 80}, ts(Face::Display, 70, theme::text),
                HAlign::Center, VAlign::Middle, 30);
    if (!c.runnerUp.empty())
      drawTextBox("Vice-campeão: " + clubName(db, c.runnerUp), {body.x, body.y + 400, body.width, 34}, ts(Face::BodySemi, 24, theme::textSoft),
                  HAlign::Center);
    for (const std::string& h : t_.humanClubs)
      if (h != c.champion) {
        const std::string label = comp::reachedLabel(c, h);
        if (!label.empty())
          drawTextBox(clubName(db, h) + ": " + label, {body.x, body.y + 444, body.width, 30}, ts(Face::Body, 21, theme::textMuted), HAlign::Center);
        break;
      }
    float y = right.y + 24;
    WidgetId id = wid("th.champion");
    ui().setDefaultFocus(id);
    if (widgets::button(id, {right.x + 20, y, right.width - 40, 68}, "Ver campeão", {widgets::Style::Primary, Icon::Trophy, true, {}, 26}))
      openChampion(app);
    y += 84;
    if (widgets::button(wid("th.newfrom"), {right.x + 20, y, right.width - 40, 60}, "Jogar de novo", {widgets::Style::Secondary, Icon::Refresh, true, {}, 24})) {
      // the same tournament again: a new draw, the same rules and clubs
      TournamentSave again;
      again.preset = t_.preset;
      again.humanClubs = t_.humanClubs;
      again.comp = t_.comp;
      again.comp.id.clear();
      std::string err;
      if (!tournament::create(db, again, &err) || !app.tournaments().save(again, &err)) {
        app.error("Não foi possível criar o torneio", err);
        return;
      }
      app.toast("Novo sorteio: " + again.comp.name + ".", ToastKind::Success);
      app.replace(makeTournamentHubScreen(again.id));
      return;
    }
    y += 76;
    drawWrapped("\"Jogar de novo\" cria um torneio novo com o mesmo nome, as mesmas regras e os mesmos clubes, e um novo sorteio. Este fica salvo como está.",
                {right.x + 20, y, right.width - 40, 120}, ts(Face::Body, 18, theme::textMuted), 1.25f);
  }

  // ---- the table, the groups, the bracket ----
  void tableView(App& app) {
    const comp::Competition& c = t_.comp;
    widgets::panel(kContent);
    Rectangle inner{kContent.x + 16, kContent.y + 16, kContent.width - 32, kContent.height - 32};
    if (c.stages.empty()) return;
    const auto rows = compview::shownTable(app.db(), c, 0, 0);
    ui().setDefaultFocus(wid("th.table"));
    compview::table(app.db(), t_.humanClubs, inner, rows, c.rules.promoted, c.rules.relegated, &tableList_, wid("th.table"), 34);
  }

  void groupsView(App& app) {
    widgets::panel(kContent);
    Rectangle inner{kContent.x + 16, kContent.y + 16, kContent.width - 32, kContent.height - 32};
    compview::groups(app.db(), t_.humanClubs, t_.comp, inner);
  }

  void bracketView(App& app) {
    widgets::panel(kContent);
    Rectangle inner{kContent.x + 16, kContent.y + 16, kContent.width - 32, kContent.height - 32};
    bool any = false;
    for (const comp::Stage& st : t_.comp.stages) any = any || (st.kind == comp::StageKind::Knockout && st.drawn);
    if (!any) {
      drawWrapped("O mata-mata é sorteado quando a fase de grupos termina: os classificados de cada grupo entram no chaveamento.",
                  draw::shrink(inner, 40), ts(Face::Body, 24, theme::textSoft), 1.3f);
      return;
    }
    ui().setDefaultFocus(wid("th.cup"));
    compview::knockout(app.db(), t_.humanClubs, t_.comp, inner, cupList_, wid("th.cup"));
  }

  // ---- every match ----
  void gamesView(App& app) {
    const Database& db = app.db();
    const comp::Competition& c = t_.comp;
    widgets::panel(kContent);
    std::vector<int> order;
    for (const comp::Fixture& f : c.fixtures) order.push_back(f.id);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
      const comp::Fixture* fa = c.fixture(a);
      const comp::Fixture* fb = c.fixture(b);
      if (fa->date != fb->date) return fa->date < fb->date;
      return a < b;
    });
    const auto [played, total] = tournament::progress(c);
    widgets::sectionTitle({kContent.x + 20, kContent.y + 16, kContent.width - 40, 40}, "Todos os jogos",
                          str::fmt("%d de %d disputados", played, total));
    // opened on the round being played
    const std::string key = roundKey_;
    if (gamesPlacedFor_ != key) {
      gamesPlacedFor_ = key;
      for (size_t i = 0; i < order.size(); ++i)
        if (!c.fixture(order[i])->played) {
          gamesList_.selected = static_cast<int>(i);
          gamesList_.scroll = std::max(0.0f, (static_cast<float>(i) - 3.0f) * 66.0f);
          break;
        }
    }
    Rectangle listR{kContent.x + 12, kContent.y + 68, kContent.width - 24, kContent.height - 80};
    WidgetId id = wid("th.games");
    ui().setDefaultFocus(id);
    auto res = widgets::list(id, listR, static_cast<int>(order.size()), 66, gamesList_, [&](int i, Rectangle row, bool selected, bool focused) {
      fixtureRow(db, *c.fixture(order[static_cast<size_t>(i)]), row, selected && focused, selected, false);
    });
    if (res.activated >= 0) {
      const comp::Fixture* f = c.fixture(order[static_cast<size_t>(res.activated)]);
      if (f->played) {
        showResult(app, f->id);
      } else {
        const auto today = tournament::roundDate(t_);
        if (today && f->date == *today) {
          // to the round, on this match
          const auto ids = tournament::roundAllFixtures(t_);
          for (size_t k = 0; k < ids.size(); ++k)
            if (ids[k] == f->id) roundList_.selected = static_cast<int>(k);
          tab_ = 0;
        } else {
          app.toast("Esta partida é da rodada de " + f->date.br() + ": dispute as rodadas anteriores primeiro.", ToastKind::Info);
        }
      }
    }
  }

  // ---- the top scorers ----
  void scorersView(App& app) {
    const Database& db = app.db();
    widgets::panel(kContent);
    const auto top = comp::topScorers(t_.comp, 40);
    widgets::sectionTitle({kContent.x + 20, kContent.y + 16, kContent.width - 40, 40}, "Artilharia",
                          top.empty() ? std::string() : str::fmt("%zu jogadores", top.size()));
    Rectangle listR{kContent.x + 12, kContent.y + 68, kContent.width - 24, kContent.height - 80};
    if (top.empty()) {
      drawTextBox("Nenhum gol marcado ainda.", draw::shrink(listR, 30), ts(Face::Heading, 28, theme::textSoft), HAlign::Center);
      return;
    }
    WidgetId id = wid("th.scorers");
    ui().setDefaultFocus(id);
    widgets::list(id, listR, static_cast<int>(top.size()), 62, scorersList_, [&](int i, Rectangle row, bool selected, bool focused) {
      const bool hot = selected && focused;
      const auto& [playerId, goals] = top[static_cast<size_t>(i)];
      const Player* p = db.player(playerId);
      const Club* club = p ? db.club(p->clubId) : nullptr;
      draw::rect({row.x, row.y + 1, row.width, row.height - 2}, hot ? theme::lime : (i % 2 ? theme::rowAlt : Color{22, 28, 44, 200}));
      const Color text = hot ? theme::textOnLime : theme::text;
      const Color soft = hot ? Color{30, 40, 20, 255} : theme::textSoft;
      // the same goals share the position
      int pos = i + 1;
      while (pos > 1 && top[static_cast<size_t>(pos - 2)].second == goals) --pos;
      drawTextBox(str::fmt("%dº", pos), {row.x + 10, row.y, 70, row.height}, ts(Face::Heading, 24, soft), HAlign::Center);
      std::string name = tournament::playerName(db, playerId);
      if (name.empty()) name = "Jogador fora dos dados";
      drawTextBox(name, {row.x + 96, row.y, 620, row.height}, ts(Face::BodySemi, 24, text), HAlign::Left, VAlign::Middle, 15);
      if (club) {
        drawClubCrest(*club, {row.x + 740, row.y + 10, row.height - 20, row.height - 20});
        drawTextBox(club->name, {row.x + 740 + row.height, row.y, 560, row.height},
                    ts(Face::BodySemi, 22, mine(club->id) && !hot ? theme::limeText : soft), HAlign::Left, VAlign::Middle, 14);
      }
      drawTextBox(str::fmt("%d gol%s", goals, goals == 1 ? "" : "s"), {row.x + row.width - 220, row.y, 200, row.height},
                  ts(Face::Heading, 26, hot ? theme::textOnLime : theme::limeText), HAlign::Right);
    });
  }

  std::string id_;
  int tab_ = 0;
  TournamentHubAction action_ = TournamentHubAction::None;
  TournamentSave t_;
  bool loaded_ = false, failed_ = false, dirty_ = false, autosave_ = false;
  std::shared_ptr<std::optional<MatchOutcome>> pending_;
  int pendingFixture_ = -1;
  std::string roundKey_, gamesPlacedFor_;
  widgets::ListState roundList_, tableList_, cupList_, gamesList_, scorersList_;
  std::vector<std::pair<std::string, int>> tour_;
};

}  // namespace

std::unique_ptr<Screen> makeTournamentHubScreen(const std::string& id, int tab, TournamentHubAction action) {
  return std::make_unique<TournamentHubScreen>(id, tab, action);
}

}  // namespace rsf
