// The career's days in the hub (official Etapa 3, item 2.1): AVANÇAR, the
// match day (the match played in 3D or simulated), the match report with
// the round's other results, and the end of the season.
#include <algorithm>

#include "app/Dialogs.hpp"
#include "career/CareerMatch.hpp"
#include "celebration/ChampionScreen.hpp"
#include "career/HubState.hpp"
#include "core/Random.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "leagues/Database.hpp"
#include "quickmatch/QuickMatchScreens.hpp"

namespace rsf::hub {

namespace {

std::string clubName(const Database& db, const std::string& id) {
  const Club* c = db.club(id);
  return c ? c->name : id;
}

std::string playerName(const Database& db, const CareerSave& c, const std::string& id) {
  for (const Player& p : c.squad)
    if (p.id == id) return p.shortName.empty() ? p.name : p.shortName;
  if (const Player* p = db.player(id)) return p->shortName.empty() ? p->name : p->shortName;
  return "";
}

// "2 x 1", "1 x 1 (pên. 4 x 3)", "2 x 2 (prorr.)"
std::string scoreText(int hg, int ag, bool extraTime, bool penalties, int hp, int ap) {
  std::string s = str::fmt("%d x %d", hg, ag);
  if (penalties) s += str::fmt("  (pên. %d x %d)", hp, ap);
  else if (extraTime) s += "  (prorr.)";
  return s;
}

std::string venueOf(const Database& db, const comp::Fixture& f) {
  const Stadium* st = nullptr;
  if (!f.venue.empty()) st = db.stadium(f.venue);
  else if (const Club* h = db.club(f.home)) st = db.stadium(h->stadiumId);
  return st ? st->name : std::string();
}

void crestAndName(const Database& db, const std::string& id, Rectangle r, float crest, int textSize) {
  if (const Club* c = db.club(id)) drawClubCrest(*c, {r.x + (r.width - crest) / 2, r.y, crest, crest});
  drawTextBox(utf8::upper(clubName(db, id)), {r.x - 20, r.y + crest + 8, r.width + 40, textSize + 10.0f},
              ts(Face::Heading, static_cast<float>(textSize), theme::text), HAlign::Center, VAlign::Middle, 16);
}

// ---------------------------------------------------------------------------
// The match report
// ---------------------------------------------------------------------------
class ReportDialog : public Dialog {
 public:
  ReportDialog(State& s, career::MatchReport rep) : state_(s.self), rep_(std::move(rep)) {}

  bool frame(App& app) override {
    const auto held = state_.lock();
    if (!held) return false;  // the hub is gone
    const Database& db = app.db();
    const CareerSave& c = held->career;
    const comp::Competition* k = career::competitionOf(c, rep_.ref);
    const comp::Fixture* f = career::fixtureOf(c, rep_.ref);
    if (!k || !f) return false;
    const bool home = f->home == c.clubId;
    const int mine = home ? f->hg : f->ag, theirs = home ? f->ag : f->hg;
    bool won = mine > theirs, lost = mine < theirs;
    if (f->penalties) {
      won = home ? f->hp > f->ap : f->ap > f->hp;
      lost = !won;
    }
    const Color accent = won ? theme::lime : lost ? theme::tabRed : theme::cyan;
    Rectangle r = drawDialogFrame(1500, 900, won ? "Vitória" : lost ? "Derrota" : "Empate", Icon::Ball, accent);
    drawTextBox(utf8::upper(k->name) + "  \xE2\x80\xA2  " + career::matchLabel(*k, *f), {r.x, r.y, r.width, 34},
                ts(Face::Heading, 26, theme::limeText), HAlign::Center, VAlign::Middle, 16);
    // the scoreboard
    const float colW = 380, crest = 120, top = r.y + 48;
    crestAndName(db, f->home, {r.x + r.width / 2 - 300 - colW / 2, top, colW, crest + 50}, crest, 28);
    crestAndName(db, f->away, {r.x + r.width / 2 + 300 - colW / 2, top, colW, crest + 50}, crest, 28);
    drawTextBox(str::fmt("%d  x  %d", f->hg, f->ag), {r.x + r.width / 2 - 200, top + 10, 400, 100}, ts(Face::Display, 90, theme::text),
                HAlign::Center);
    if (f->penalties)
      drawTextBox(str::fmt("Pênaltis: %d x %d", f->hp, f->ap), {r.x + r.width / 2 - 200, top + 112, 400, 34},
                  ts(Face::Heading, 26, theme::limeText), HAlign::Center);
    else if (f->extraTime)
      drawTextBox("Após a prorrogação", {r.x + r.width / 2 - 200, top + 112, 400, 34}, ts(Face::Heading, 24, theme::textSoft),
                  HAlign::Center);
    // the goals of each side (a long list in two columns)
    float gy = top + crest + 66;
    const float goalsH = 196;
    for (int side = 0; side < 2; ++side) {
      std::vector<std::string> lines;
      for (const comp::GoalRecord& g : f->goals) {
        if (g.home != (side == 0)) continue;
        std::string who = playerName(db, c, g.player);
        if (who.empty()) who = "Gol";
        lines.push_back(str::fmt("%s %d'%s%s", who.c_str(), g.minute, g.penalty ? " (pên.)" : "", g.ownGoal ? " (contra)" : ""));
      }
      const float colW = r.width / 2 - 60;
      const float x = side == 0 ? r.x + 20 : r.x + r.width / 2 + 40;
      if (lines.empty()) {
        drawTextBox("\xE2\x80\x94", {x, gy, colW, 30}, ts(Face::BodySemi, 21, theme::textMuted), side == 0 ? HAlign::Right : HAlign::Left);
        continue;
      }
      const size_t perCol = 7;
      const size_t cols = lines.size() > perCol ? 2 : 1;
      for (size_t li = 0; li < lines.size() && li < perCol * 2; ++li) {
        const size_t col = li / perCol, rowi = li % perCol;
        const float w = colW / static_cast<float>(cols);
        // the home side reads towards the middle; the away side from it
        const float cx = side == 0 ? x + colW - w * static_cast<float>(col + 1) : x + w * static_cast<float>(col);
        drawTextBox(lines[li], {cx, gy + rowi * 27.0f, w - 8, 27}, ts(Face::BodySemi, 21, theme::textSoft),
                    side == 0 ? HAlign::Right : HAlign::Left, VAlign::Middle, 14);
      }
    }
    // the notes (bans, injuries, what was simulated)
    float ny = gy + goalsH;
    std::string notes;
    for (const std::string& n : rep_.notes) notes += "\xE2\x80\xA2 " + n + "\n";
    if (!notes.empty()) {
      drawWrapped(notes, {r.x + 20, ny, r.width * 0.5f - 40, 200}, ts(Face::Body, 21, theme::text), 1.25f);
    }
    // the other results of the day in the same competition, and the table
    std::string others;
    int shown = 0;
    for (const career::MatchRef& m : rep_.others) {
      if (m.comp != rep_.ref.comp || shown >= 9) continue;
      const comp::Fixture* o = career::fixtureOf(c, m);
      if (!o) continue;
      others += clubName(db, o->home) + "  " + scoreText(o->hg, o->ag, o->extraTime, o->penalties, o->hp, o->ap) + "  " +
                clubName(db, o->away) + "\n";
      ++shown;
    }
    const float ox = r.x + r.width * 0.5f + 10;
    drawTextBox(shown ? "OUTROS RESULTADOS" : "", {ox, ny - 4, r.width * 0.5f - 30, 30}, ts(Face::Heading, 22, theme::cyan),
                HAlign::Left);
    if (shown) drawWrapped(others, {ox, ny + 30, r.width * 0.5f - 30, 260}, ts(Face::BodySemi, 20, theme::textSoft), 1.25f);
    if (k->kind == "league") {
      const int pos = c.clubPosition();
      drawTextBox(str::fmt("%s: %dº lugar", k->shortName.c_str(), pos), {r.x + 20, r.y + r.height - 64, 700, 60},
                  ts(Face::Heading, 28, theme::text), HAlign::Left);
    } else if (const auto alive = comp::takesPart(*k, c.clubId) && comp::alive(*k, c.clubId); !alive) {
      drawTextBox(k->shortName + ": " + comp::reachedLabel(*k, c.clubId), {r.x + 20, r.y + r.height - 64, 800, 60},
                  ts(Face::Heading, 28, theme::text), HAlign::Left);
    }
    widgets::ButtonOpts bo;
    bo.style = widgets::Style::Primary;
    bo.icon = Icon::ChevronRight;
    WidgetId id = wid("rep.ok");
    ui().setDefaultFocus(id);
    bool done = widgets::button(id, {r.x + r.width - 280, r.y + r.height - 64, 280, 64}, "Continuar", bo);
    // the press conference after the match (the coach may leave it to the press officer)
    if (auto pc = career::postMatchConference(db, c, rep_)) {
      widgets::ButtonOpts press;
      press.icon = Icon::Users;
      if (widgets::button(wid("rep.press"), {r.x + r.width - 280 - 20 - 330, r.y + r.height - 64, 330, 64}, "Coletiva pós-jogo", press)) {
        State& s = *held;
        App* ap = &app;
        std::weak_ptr<State> weak = held;
        openPressConference(app, s, *pc, [weak, ap]() {
          if (auto h = weak.lock()) openSpecialConference(*ap, *h);
        });
        return false;
      }
    }
    Ui& u = ui();
    if (u.interactive() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      done = true;
    }
    if (done) openSpecialConference(app, *held);  // a title, a crisis: the press is waiting
    return !done;
  }

 private:
  std::weak_ptr<State> state_;
  career::MatchReport rep_;
};

// ---------------------------------------------------------------------------
// A match played in 3D: the setup from the career
// ---------------------------------------------------------------------------
void playMatch(App& app, State& s, bool preMatch = false) {
  std::string err;
  auto m = career::matchSetupFor(app.db(), s.career, app.settings(), &err);
  if (!m) {
    app.toast(err + " Use \"Simular resultado\".", ToastKind::Warning);
    return;
  }
  auto slot = std::make_shared<std::optional<MatchOutcome>>();
  m->context.onFinished = [slot](const MatchOutcome& o) { *slot = o; };
  // the title it decides (worked out on a copy of the career, at the final
  // whistle: the career does not change during the match) and whether its
  // ceremony and the champion's screen were shown
  const Database* db = &app.db();
  std::weak_ptr<State> weak = s.self;
  m->context.titleOf = [db, weak](const MatchOutcome& o) -> std::optional<TitleDecision> {
    const auto held = weak.lock();
    if (!held) return std::nullopt;
    return career::titleDecidedBy(*db, held->career, o);
  };
  auto celebrated = std::make_shared<bool>(false);
  m->context.onTitleCelebrated = [celebrated] { *celebrated = true; };
  s.pendingOutcome = slot;
  s.pendingCelebrated = celebrated;
  app.push(preMatch ? makePreMatchScreen(m) : makeLineupScreen(m));
}

// ---------------------------------------------------------------------------
// The match day
// ---------------------------------------------------------------------------
class MatchDayDialog : public Dialog {
 public:
  explicit MatchDayDialog(State& s) : state_(s.self) {}

  bool frame(App& app) override {
    const auto held = state_.lock();
    if (!held) return false;  // the hub is gone
    State& s_ = *held;
    const Database& db = app.db();
    CareerSave& c = s_.career;
    const auto ref = career::matchToday(c);
    if (!ref) return false;
    const comp::Competition& k = *career::competitionOf(c, *ref);
    const comp::Fixture& f = *career::fixtureOf(c, *ref);
    Rectangle r = drawDialogFrame(1300, 820, "Dia de jogo", Icon::Ball, theme::lime);
    drawTextBox(utf8::upper(k.name) + "  \xE2\x80\xA2  " + career::matchLabel(k, f), {r.x, r.y, r.width, 34},
                ts(Face::Heading, 28, theme::limeText), HAlign::Center, VAlign::Middle, 16);
    std::string when = f.date.longPt();
    const std::string venue = venueOf(db, f);
    if (!venue.empty()) when += "  \xE2\x80\xA2  " + venue + (f.venue.empty() ? "" : " (campo neutro)");
    drawTextBox(when, {r.x, r.y + 38, r.width, 30}, ts(Face::BodySemi, 22, theme::textSoft), HAlign::Center, VAlign::Middle, 15);
    const float crest = 130, top = r.y + 86;
    crestAndName(db, f.home, {r.x + r.width / 2 - 320 - 190, top, 380, crest + 50}, crest, 28);
    crestAndName(db, f.away, {r.x + r.width / 2 + 320 - 190, top, 380, crest + 50}, crest, 28);
    drawTextBox("VS", {r.x + r.width / 2 - 100, top + 20, 200, 90}, ts(Face::Display, 80, Color{150, 170, 210, 255}), HAlign::Center);
    const comp::Decider d = comp::decider(k, f);
    if (d.secondLeg)
      drawTextBox(str::fmt("Jogo de ida: %s %d x %d %s", clubName(db, f.away).c_str(), d.firstAway, d.firstHome, clubName(db, f.home).c_str()),
                  {r.x, top + crest + 60, r.width, 30}, ts(Face::Heading, 22, theme::cyan), HAlign::Center, VAlign::Middle, 15);
    else if (d.needed)
      drawTextBox("Jogo eliminatório: em caso de empate, prorrogação e pênaltis", {r.x, top + crest + 60, r.width, 30},
                  ts(Face::Heading, 22, theme::cyan), HAlign::Center, VAlign::Middle, 15);
    // who is out, and who is tired
    std::string out, tired;
    for (const Player& p : c.squad) {
      const std::string why = career::unavailableReason(c, p, k.id);
      if (!why.empty()) out += "\xE2\x80\xA2 " + p.name + " \xE2\x80\x94 " + why + "\n";
      else if (const SquadStatus* st = career::findStatus(c, p.id); st && st->fitness < 75)
        tired += str::fmt("%s (%d%%)  ", p.shortName.empty() ? p.name.c_str() : p.shortName.c_str(), st->fitness);
    }
    float y = top + crest + 104;
    drawTextBox("DESFALQUES", {r.x + 20, y, 400, 30}, ts(Face::Heading, 22, theme::textMuted), HAlign::Left);
    drawWrapped(out.empty() ? std::string("Nenhum: elenco completo à disposição.") : out, {r.x + 20, y + 32, r.width * 0.5f - 40, 200},
                ts(Face::Body, 21, theme::text), 1.25f);
    drawTextBox("CONDIÇÃO FÍSICA BAIXA", {r.x + r.width * 0.5f + 10, y, 500, 30}, ts(Face::Heading, 22, theme::textMuted), HAlign::Left);
    drawWrapped(tired.empty() ? std::string("Todos descansados.") : tired, {r.x + r.width * 0.5f + 10, y + 32, r.width * 0.5f - 30, 200},
                ts(Face::Body, 21, theme::text), 1.25f);
    // the choices
    widgets::ButtonOpts play;
    play.style = widgets::Style::Primary;
    play.icon = Icon::Play;
    widgets::ButtonOpts sim;
    sim.icon = Icon::Bolt;
    widgets::ButtonOpts back;
    back.icon = Icon::ArrowLeft;
    const float by = r.y + r.height - 64;
    WidgetId playId = wid("md.play");
    ui().setDefaultFocus(playId);
    if (widgets::button(playId, {r.x + r.width - 330, by, 330, 64}, "Jogar partida", play)) {
      playMatch(app, s_);
      return false;
    }
    if (widgets::button(wid("md.sim"), {r.x + r.width - 330 - 20 - 330, by, 330, 64}, "Simular resultado", sim)) {
      simulateToday(app, s_);
      return false;
    }
    bool done = widgets::button(wid("md.back"), {r.x, by, 240, 64}, "Voltar", back);
    // the press conference before the match
    if (auto pc = career::preMatchConference(db, c)) {
      widgets::ButtonOpts press;
      press.icon = Icon::Users;
      if (widgets::button(wid("md.press"), {r.x + 260, by, 330, 64}, "Coletiva pré-jogo", press)) openPressConference(app, s_, *pc);
    } else if (!c.press.promise.empty()) {
      drawTextBox("Você prometeu a vitória na coletiva.", {r.x + 260, by, 330, 64}, ts(Face::BodySemi, 20, theme::warning), HAlign::Left,
                  VAlign::Middle, 13);
    } else {
      drawTextBox("Coletiva pré-jogo realizada.", {r.x + 260, by, 330, 64}, ts(Face::BodySemi, 20, theme::textMuted), HAlign::Left,
                  VAlign::Middle, 13);
    }
    Ui& u = ui();
    if (u.interactive() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      done = true;
    }
    return !done;
  }

 private:
  std::weak_ptr<State> state_;
};

// ---------------------------------------------------------------------------
// The end of the season
// ---------------------------------------------------------------------------
class SeasonEndDialog : public Dialog {
 public:
  explicit SeasonEndDialog(State& s) : state_(s.self) {}

  bool frame(App& app) override {
    const auto held = state_.lock();
    if (!held) return false;  // the hub is gone
    State& s_ = *held;
    const Database& db = app.db();
    CareerSave& c = s_.career;
    if (!career::seasonOver(c)) return false;
    Rectangle r = drawDialogFrame(1300, 860, "Fim da temporada " + c.season, Icon::Trophy, theme::lime);
    std::string body;
    const int pos = c.clubPosition();
    if (const comp::Competition* lg = c.league())
      body += str::fmt("%s: %dº lugar (campeão: %s)\n", lg->name.c_str(), pos, clubName(db, lg->champion).c_str());
    for (const comp::Competition& k : c.competitions) {
      if (k.kind == "league") continue;
      if (comp::takesPart(k, c.clubId))
        body += k.name + ": " + comp::reachedLabel(k, c.clubId) + " (campeão: " + clubName(db, k.champion) + ")\n";
      else
        body += k.name + ": campeão " + clubName(db, k.champion) + "\n";
    }
    const comp::Competition* lg = c.league();
    const bool met = career::objectiveMet(c.objective, pos, lg ? static_cast<int>(lg->clubs.size()) : 0, lg ? lg->rules.promoted : 0,
                                          lg ? lg->rules.relegated : 0);
    body += "\nObjetivo da diretoria: " + c.objective + (met ? " \xE2\x80\x94 cumprido." : " \xE2\x80\x94 não cumprido.");
    int best = 0;
    std::string scorer;
    for (const SquadStatus& st : c.status)
      if (st.goals > best) {
        best = st.goals;
        scorer = playerName(db, c, st.playerId);
      }
    if (best > 0) body += str::fmt("\nArtilheiro do clube: %s, %d gol(s).", scorer.c_str(), best);
    body += "\n\nAo iniciar a próxima temporada, as outras ligas têm a temporada simulada (os campeões vão para o histórico), "
            "o elenco envelhece (os jovens evoluem, os veteranos caem) e as copas são sorteadas de novo a partir das "
            "classificações finais.";
    drawWrapped(body, {r.x + 20, r.y + 10, r.width - 40, r.height - 100}, ts(Face::BodySemi, 24, theme::text), 1.3f);
    widgets::ButtonOpts bo;
    bo.style = widgets::Style::Primary;
    bo.icon = Icon::ChevronRight;
    WidgetId id = wid("se.next");
    ui().setDefaultFocus(id);
    const std::string next = "Iniciar a temporada " + career::nextSeasonLabel(c.season);
    if (widgets::button(id, {r.x + r.width - 460, r.y + r.height - 64, 460, 64}, next, bo)) {
      std::string err;
      if (career::startNextSeason(db, c, &err)) {
        s_.dirty = s_.autosave = true;
        refresh(s_);
        app.toast("Começou a temporada " + c.season + ".", ToastKind::Success);
      } else {
        app.error("Não foi possível iniciar a temporada", err);
      }
      return false;
    }
    widgets::ButtonOpts back;
    back.icon = Icon::ArrowLeft;
    bool done = widgets::button(wid("se.back"), {r.x, r.y + r.height - 64, 240, 64}, "Voltar", back);
    Ui& u = ui();
    if (u.interactive() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      done = true;
    }
    return !done;
  }

 private:
  std::weak_ptr<State> state_;
};

}  // namespace

std::string advanceTitle(const State& s) {
  if (career::seasonOver(s.career)) return "FIM DA TEMPORADA";
  if (career::matchToday(s.career)) return "DIA DE JOGO";
  return "AVANÇAR";
}

void advanceAction(App& app, State& s) {
  CareerSave& c = s.career;
  if (career::seasonOver(c)) {
    ui().cue(Cue::Confirm);
    app.openDialog(std::make_unique<SeasonEndDialog>(s));
    return;
  }
  if (career::matchToday(c)) {
    ui().cue(Cue::Confirm);
    app.openDialog(std::make_unique<MatchDayDialog>(s));
    return;
  }
  const career::AdvanceReport rep = career::advance(app.db(), c);
  s.dirty = s.autosave = true;
  refresh(s);
  int games = 0;
  for (const auto& d : rep.results) games += static_cast<int>(d.matches.size());
  ui().cue(Cue::Confirm);
  if (rep.stop == career::StopReason::MatchDay) {
    app.toast(str::fmt("%d dia(s) depois: dia de jogo. %d partida(s) de outros clubes disputadas no caminho.", rep.days, games),
              ToastKind::Info);
    app.openDialog(std::make_unique<MatchDayDialog>(s));
  } else if (rep.stop == career::StopReason::SeasonOver) {
    app.openDialog(std::make_unique<SeasonEndDialog>(s));
  } else {
    app.toast(str::fmt("%d dia(s) depois.", rep.days), ToastKind::Info);
  }
  openSpecialConference(app, s);  // a conference waiting goes on top (a crisis before the match)
}

void simulateToday(App& app, State& s) {
  if (!career::matchToday(s.career)) return;
  auto rep = career::simulateMyMatch(app.db(), s.career);
  s.dirty = s.autosave = true;
  refresh(s);
  if (rep) app.openDialog(std::make_unique<ReportDialog>(s, *rep));
}

void playToday(App& app, State& s, bool preMatch) {
  if (!career::matchToday(s.career) && !career::seasonOver(s.career)) {
    career::advance(app.db(), s.career);
    s.dirty = s.autosave = true;
    refresh(s);
  }
  if (career::matchToday(s.career)) playMatch(app, s, preMatch);
}

void collectPlayedMatch(App& app, State& s) {
  if (!s.pendingOutcome || !s.pendingOutcome->has_value()) return;
  const MatchOutcome o = **s.pendingOutcome;
  const bool celebrated = s.pendingCelebrated && *s.pendingCelebrated;
  s.pendingOutcome.reset();
  s.pendingCelebrated.reset();
  CareerSave& c = s.career;
  if (!career::matchToday(c)) return;
  std::string err;
  auto rep = career::recordMyMatch(app.db(), c, career::playedFrom(c, o), &err);
  if (!rep) {
    app.error("Não foi possível registrar a partida", err);
    return;
  }
  // the ceremony after the final whistle showed the champion's screen
  if (celebrated)
    if (const comp::Competition* k = career::competitionOf(c, rep->ref); k && k->finished)
      s.titlesSeen.insert(str::fmt("%d|%s", c.seasonNumber, k->id.c_str()));
  s.dirty = s.autosave = true;
  refresh(s);
  app.openDialog(std::make_unique<ReportDialog>(s, *rep));
}

void showNewTitles(App& app, State& s) {
  const CareerSave& c = s.career;
  std::vector<const comp::Competition*> fresh;
  for (const comp::Competition& k : c.competitions) {
    if (!k.finished || k.champion != c.clubId) continue;
    const std::string key = str::fmt("%d|%s", c.seasonNumber, k.id.c_str());
    if (!s.titlesSeen.count(key)) {
      if (!s.titlesPrimed) s.titlesSeen.insert(key);  // won before the hub opened
      else fresh.push_back(&k);
    }
  }
  s.titlesPrimed = true;
  // (after the match report and the other dialogs)
  if (fresh.empty() || app.hasDialog()) return;
  const Database& db = app.db();
  // pushed last first: the first title is on top
  for (auto it = fresh.rbegin(); it != fresh.rend(); ++it) {
    const comp::Competition& k = **it;
    s.titlesSeen.insert(str::fmt("%d|%s", c.seasonNumber, k.id.c_str()));
    app.push(makeChampionScreen(championInfoOf(db, k, [&db, &c](const std::string& id) { return career::careerPlayerName(db, c, id); })));
  }
}

std::vector<int> seasonViews(const State& s) {
  std::vector<int> out;
  const CareerSave& c = s.career;
  for (size_t k = 0; k < c.competitions.size(); ++k)
    if (comp::takesPart(c.competitions[k], c.clubId)) out.push_back(static_cast<int>(k));
  for (size_t k = 0; k < c.competitions.size(); ++k)
    if (!comp::takesPart(c.competitions[k], c.clubId)) out.push_back(static_cast<int>(k));
  return out;
}

std::string fixtureCaption(const CareerSave& c, const career::MatchRef& m, bool withCompetition) {
  const comp::Competition* k = career::competitionOf(c, m);
  const comp::Fixture* f = career::fixtureOf(c, m);
  if (!k || !f) return "";
  const std::string label = career::matchLabel(*k, *f);
  return withCompetition ? k->shortName + "  \xE2\x80\xA2  " + label : label;
}

}  // namespace rsf::hub
