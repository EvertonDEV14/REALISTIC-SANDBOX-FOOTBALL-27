#include <algorithm>
#include <map>

#include "app/App.hpp"
#include "core/Random.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "quickmatch/QuickMatchScreens.hpp"
#include "ui/GameViews.hpp"
#include "ui/Widgets.hpp"

namespace rsf {

namespace {

class TeamSelectScreen : public Screen {
 public:
  explicit TeamSelectScreen(std::shared_ptr<MatchSetup> m) : m_(std::move(m)) {}
  const char* name() const override { return "qm-teams"; }

  void frame(App& app) override {
    Ui& u = ui();
    const Database& db = app.db();
    widgets::header("Partida Rápida", side_ == 0 ? "Passo 2 de 5  \xE2\x80\xA2  Escolha o clube mandante"
                                                 : "Passo 3 de 5  \xE2\x80\xA2  Escolha o clube visitante");
    for (int s = 0; s < 2; ++s) drawPanel(app, s);

    // Center column
    Rectangle mid{860, 330, 200, 450};
    drawTextBox("VS", {mid.x, mid.y + 120, mid.width, 120}, ts(Face::Display, 110, Color{255, 255, 255, 220}), HAlign::Center);
    drawWrapped(competitionLabel(db, *m_), {mid.x + 6, mid.y + 260, mid.width - 12, 90}, ts(Face::Heading, 24, theme::textSoft), 1.15f,
                HAlign::Center);
    widgets::ButtonOpts bo;
    bo.style = widgets::Style::Primary;
    bo.textSize = 24;
    if (widgets::flatButton(wid("qm.teams.next"), {mid.x, 880, mid.width, 60}, "Continuar", bo)) proceed(app);

    widgets::hintBar({{Action::Confirm, side_ == 0 ? "Confirmar mandante" : "Confirmar visitante"},
                      {Action::Back, "Voltar"},
                      {Action::PrevTab, "Liga"},
                      {Action::NextTab, "Liga"},
                      {Action::Option, "Aleatório"},
                      {Action::Special, "Inverter lados"}});

    if (!u.interactive()) return;
    Input& in = u.in();
    TeamSelection& t = side_ == 0 ? m_->home : m_->away;
    if (in.pressed(Action::Left)) cycleClub(app, t, -1);
    if (in.pressed(Action::Right)) cycleClub(app, t, +1);
    if (in.pressed(Action::PrevTab)) cycleCollection(app, t, -1);
    if (in.pressed(Action::NextTab)) cycleCollection(app, t, +1);
    if (in.pressed(Action::Option)) randomClub(app, t);
    if (in.pressed(Action::Special)) {
      std::swap(m_->home, m_->away);
      u.cue(Cue::Toggle);
    }
    for (Action a : {Action::Left, Action::Right, Action::Up, Action::Down, Action::PrevTab, Action::NextTab, Action::Option, Action::Special})
      in.consume(a);
    if (in.pressed(Action::Confirm)) {
      in.consume(Action::Confirm);
      if (side_ == 0) {
        side_ = 1;
        u.cue(Cue::Confirm);
      } else {
        proceed(app);
      }
    }
    if (in.pressed(Action::Back)) {
      in.consume(Action::Back);
      if (side_ == 1) {
        side_ = 0;
        u.cue(Cue::Back);
      } else {
        app.pop();
      }
    }
  }

 private:
  const TeamRatings& ratingsFor(App& app, const std::string& clubId) {
    auto it = cache_.find(clubId);
    if (it != cache_.end()) return it->second;
    return cache_.emplace(clubId, clubStrength(app.db().squad(clubId))).first->second;
  }

  void drawPanel(App& app, int s) {
    Ui& u = ui();
    const Database& db = app.db();
    TeamSelection& t = s == 0 ? m_->home : m_->away;
    const Club* club = db.club(t.clubId);
    float x = s == 0 ? 280.0f : 1080.0f, w = 560.0f;
    bool active = side_ == s;
    drawTextBox(s == 0 ? "MANDANTE" : "VISITANTE", {x, 168, w, 40}, ts(Face::Heading, 30, s == 0 ? theme::limeText : theme::lightBlue),
                HAlign::Center);
    Rectangle countryR{x, 220, w, 76};
    Rectangle cardR{x, 306, w, 470};
    Rectangle leagueR{x, 786, w, 130};
    views::countryBar(db, club ? club->country : std::string(), countryR, active);
    if (club) {
      views::clubCard(*club, ratingsFor(app, club->id), cardR, active, true);
    } else {
      draw::rect(cardR, Color{30, 35, 50, 240});
      drawTextBox("Nenhum clube", cardR, ts(Face::Heading, 30, theme::textMuted), HAlign::Center);
    }
    const League* league = t.collection == kCustomCollection ? nullptr : db.league(t.collection);
    views::leagueBar(league, "Clubes criados", leagueR, true, active);
    if (!active) draw::rect({x, 220, w, 696}, Color{5, 8, 23, 70});
    if (active) draw::rect({x, 922, w, 6}, s == 0 ? theme::lime : theme::lightBlue);

    // Mouse: arrows and panel activation
    if (!u.interactive()) return;
    float cs = std::min(cardR.width * 0.5f, cardR.height * 0.5f);
    float ay = cardR.y + 78 + cs / 2 - 30;
    if (u.clicked(wid("qm.teams.prev", s), {cardR.x + 20, ay, 70, 60})) {
      side_ = s;
      cycleClub(app, t, -1);
    } else if (u.clicked(wid("qm.teams.next", s), {cardR.x + cardR.width - 90, ay, 70, 60})) {
      side_ = s;
      cycleClub(app, t, +1);
    } else if (u.clicked(wid("qm.teams.lprev", s), {leagueR.x, leagueR.y, 60, 56})) {
      side_ = s;
      cycleCollection(app, t, -1);
    } else if (u.clicked(wid("qm.teams.lnext", s), {leagueR.x + leagueR.width - 60, leagueR.y, 60, 56})) {
      side_ = s;
      cycleCollection(app, t, +1);
    } else if (u.clicked(wid("qm.teams.panel", s), {x, 220, w, 696}) && side_ != s) {
      side_ = s;
      u.cue(Cue::Navigate);
    }
  }

  void cycleClub(App& app, TeamSelection& t, int d) {
    auto clubs = clubsInCollection(app.db(), t.collection);
    if (clubs.empty()) return;
    int idx = 0;
    for (size_t i = 0; i < clubs.size(); ++i)
      if (clubs[i]->id == t.clubId) idx = static_cast<int>(i);
    idx = (idx + d + static_cast<int>(clubs.size())) % static_cast<int>(clubs.size());
    t.clubId = clubs[static_cast<size_t>(idx)]->id;
    ui().cue(Cue::Navigate);
  }

  void cycleCollection(App& app, TeamSelection& t, int d) {
    auto cols = clubCollections(app.db());
    if (cols.empty()) return;
    int idx = 0;
    for (size_t i = 0; i < cols.size(); ++i)
      if (cols[i] == t.collection) idx = static_cast<int>(i);
    idx = (idx + d + static_cast<int>(cols.size())) % static_cast<int>(cols.size());
    t.collection = cols[static_cast<size_t>(idx)];
    auto clubs = clubsInCollection(app.db(), t.collection);
    if (!clubs.empty()) t.clubId = clubs.front()->id;
    ui().cue(Cue::Toggle);
  }

  void randomClub(App& app, TeamSelection& t) {
    auto clubs = clubsInCollection(app.db(), t.collection);
    if (clubs.empty()) return;
    const std::string& other = (&t == &m_->home ? m_->away : m_->home).clubId;
    Rng rng(static_cast<uint64_t>(GetTime() * 1e6) ^ hashString(t.clubId));
    for (int tries = 0; tries < 8; ++tries) {
      const Club* c = clubs[static_cast<size_t>(rng.range(0, static_cast<int>(clubs.size()) - 1))];
      if (c->id != other || clubs.size() == 1) {
        t.clubId = c->id;
        break;
      }
    }
    ui().cue(Cue::Toggle);
  }

  void proceed(App& app) {
    if (m_->home.clubId.empty() || m_->away.clubId.empty()) {
      app.toast("Escolha os dois clubes.", ToastKind::Warning);
      ui().cue(Cue::Error);
      return;
    }
    if (m_->home.clubId == m_->away.clubId) {
      app.toast("Escolha clubes diferentes para mandante e visitante.", ToastKind::Warning);
      ui().cue(Cue::Error);
      return;
    }
    // a created club starts without players: a match needs eleven on each side
    for (const TeamSelection* t : {&m_->home, &m_->away}) {
      size_t players = app.db().squad(t->clubId).size();
      if (players >= 11) continue;
      const Club* c = app.db().club(t->clubId);
      app.toast(str::fmt("%s tem %zu %s no elenco: uma partida precisa de pelo menos 11 (crie ou complete o elenco na aba Elenco "
                         "do editor de clube).",
                         c ? c->name.c_str() : t->clubId.c_str(), players, players == 1 ? "jogador" : "jogadores"),
                ToastKind::Warning);
      ui().cue(Cue::Error);
      return;
    }
    ui().cue(Cue::Confirm);
    prepareMatchDefaults(app.db(), *m_, app.settings());
    app.push(makeKitSelectScreen(m_));
  }

  std::shared_ptr<MatchSetup> m_;
  int side_ = 0;
  std::map<std::string, TeamRatings> cache_;
};

}  // namespace

std::unique_ptr<Screen> makeTeamSelectScreen(std::shared_ptr<MatchSetup> setup) {
  return std::make_unique<TeamSelectScreen>(std::move(setup));
}

}  // namespace rsf
