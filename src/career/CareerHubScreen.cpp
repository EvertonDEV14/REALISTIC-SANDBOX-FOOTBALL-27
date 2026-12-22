#include <algorithm>

#include "app/App.hpp"
#include "career/HubState.hpp"
#include "career/Universe.hpp"
#include "career/Market.hpp"
#include "career/News.hpp"
#include "career/Press.hpp"
#include "career/World.hpp"
#include "core/Log.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "graphics/Canvas.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "players/RatingModel.hpp"
#include "ui/Widgets.hpp"

namespace rsf {

namespace hub {

void refresh(State& s) {
  const auto& squad = s.career.squad;
  s.bestXI = autoLineup(squad, formationById(s.career.formationId));
  s.ratings = teamRatings(squad, s.bestXI);
  s.roles.assign(squad.size(), "Reserva");
  for (int i : s.bestXI.starters)
    if (i >= 0 && i < static_cast<int>(squad.size())) s.roles[static_cast<size_t>(i)] = "Titular";
  for (int i : s.bestXI.bench)
    if (i >= 0 && i < static_cast<int>(squad.size())) s.roles[static_cast<size_t>(i)] = "Rotação";
  for (size_t i = 0; i < squad.size(); ++i) {
    auto age = squad[i].age(s.career.currentDate);
    if (s.roles[i] == "Reserva" && age && *age <= 21) s.roles[i] = "Promessa";
  }
  s.prospects.clear();
  for (size_t i = 0; i < squad.size(); ++i) {
    auto age = squad[i].age(s.career.currentDate);
    if (age && *age <= 23) s.prospects.push_back(static_cast<int>(i));
  }
  std::stable_sort(s.prospects.begin(), s.prospects.end(), [&](int a, int b) {
    const Player& pa = squad[static_cast<size_t>(a)];
    const Player& pb = squad[static_cast<size_t>(b)];
    int ma = pa.potential - pa.overall(), mb = pb.potential - pb.overall();
    if (ma != mb) return ma > mb;
    return pa.potential > pb.potential;
  });
  sortSquad(s);
}

const char* sortLabel(SquadSort s) {
  switch (s) {
    case SquadSort::Position: return "Posição";
    case SquadSort::Number: return "Número";
    case SquadSort::Name: return "Nome";
    case SquadSort::Age: return "Idade";
    case SquadSort::Overall: return "Geral";
    case SquadSort::Potential: return "Potencial";
  }
  return "";
}

void sortSquad(State& s) {
  const auto& squad = s.career.squad;
  const Date today = s.career.currentDate;
  s.squadOrder.resize(squad.size());
  for (size_t i = 0; i < squad.size(); ++i) s.squadOrder[i] = static_cast<int>(i);
  auto key = [&](const Player& p) -> long {
    switch (s.squadSort) {
      case SquadSort::Position: return static_cast<long>(p.mainPos());
      case SquadSort::Number: return p.number > 0 ? p.number : 1000;
      case SquadSort::Age: return p.age(today).value_or(99);
      case SquadSort::Overall: return p.overall();
      case SquadSort::Potential: return p.potential;
      case SquadSort::Name: return 0;
    }
    return 0;
  };
  std::stable_sort(s.squadOrder.begin(), s.squadOrder.end(), [&](int ia, int ib) {
    const Player& a = squad[static_cast<size_t>(ia)];
    const Player& b = squad[static_cast<size_t>(ib)];
    if (s.squadSort == SquadSort::Name) {
      std::string na = utf8::fold(a.name), nb = utf8::fold(b.name);
      if (na != nb) return s.sortDescending ? na > nb : na < nb;
    } else {
      long ka = key(a), kb = key(b);
      if (ka != kb) return s.sortDescending ? ka > kb : ka < kb;
    }
    if (a.mainPos() != b.mainPos()) return a.mainPos() < b.mainPos();
    if (a.overall() != b.overall()) return a.overall() > b.overall();
    return utf8::fold(a.name) < utf8::fold(b.name);
  });
}

const Club* managedClub(App& app, const State& s) { return app.db().club(s.career.clubId); }

const Kit* managedKit(App& app, const State& s) {
  const Club* c = managedClub(app, s);
  return c ? &c->homeKit() : nullptr;
}

const Kit* managedKitFor(App& app, const State& s, const Player& p) {
  const Club* c = managedClub(app, s);
  if (!c) return nullptr;
  if (p.isGoalkeeper())
    if (const Kit* gk = c->goalkeeperKit()) return gk;
  return &c->homeKit();
}

std::vector<int> inboxOrder(const State& s) {
  std::vector<int> order(s.career.inbox.size());
  for (size_t i = 0; i < order.size(); ++i) order[i] = static_cast<int>(i);
  // Stored oldest first; show newest first, keeping insertion order for equal dates.
  std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
    return s.career.inbox[static_cast<size_t>(a)].date > s.career.inbox[static_cast<size_t>(b)].date;
  });
  return order;
}

void markRead(State& s, int index) {
  if (index < 0 || index >= static_cast<int>(s.career.inbox.size())) return;
  auto& m = s.career.inbox[static_cast<size_t>(index)];
  if (!m.read) {
    m.read = true;
    s.dirty = true;
  }
}

std::string seasonPhase(const State& s) {
  const CareerSave& c = s.career;
  if (career::seasonOver(c)) return "Temporada encerrada";
  if (career::matchToday(c)) return "Dia de jogo";
  if (c.currentDate < c.seasonStart) return "Pré-temporada";
  if (const comp::Competition* lg = c.league())
    if (const comp::Fixture* f = comp::nextFixtureOf(*lg, c.clubId)) return str::fmt("Rodada %d", f->round);
  return "Temporada";
}

Color roleColor(const std::string& role) {
  if (role == "Titular") return theme::lime;
  if (role == "Rotação") return theme::cyan;
  if (role == "Promessa") return theme::magenta;
  return theme::textMuted;
}

}  // namespace hub

namespace {

constexpr Rectangle kContent{64, 250, 1792, 750};

class CareerHubScreen : public Screen {
 public:
  CareerHubScreen(std::string id, CareerHubTab tab, CareerHubAction action, int compView) : id_(std::move(id)), action_(action) {
    s_.self = state_;
    s_.tab = tab;
    s_.compView = compView;
  }
  const char* name() const override { return "career-hub"; }
  Backdrop backdrop() const override { return Backdrop::Hub; }

  void onEnter(App& app) override {
    if (s_.loaded || failed_) return;
    std::string err;
    if (!app.careers().load(id_, s_.career, &err)) {
      failed_ = true;
      log::error("Carreira %s: %s", id_.c_str(), err.c_str());
      app.pop();
      app.error("Não foi possível abrir a carreira", err.empty() ? std::string("Arquivo inválido.") : err);
      return;
    }
    s_.loaded = true;
    // a save of an older version gets its cups; the squad its status
    career::completeLoad(app.db(), s_.career);
    hub::refresh(s_);
  }

  void onLeave(App& app) override {
    if (s_.loaded && s_.dirty) save(app, false);
  }

  // (screenshot tour) the views of the tabs, a dialog of the market or of
  // the press: run on the next frame, where the app is at hand
  bool tourCommand(std::string_view name, int value) override {
    static const char* kKnown[] = {"market-view", "office-view", "offer", "press", "moves-all", "close-dialogs"};
    for (const char* k : kKnown)
      if (name == k) {
        tour_.push_back({std::string(name), value});
        return true;
      }
    return false;
  }

  void frame(App& app) override {
    Ui& u = ui();
    if (!s_.loaded) return;
    // a match played in 3D is back: its result is recorded and shown
    hub::collectPlayedMatch(app, s_);
    // a title won: the champion's screen (after the report)
    hub::showNewTitles(app, s_);
    if (s_.autosave) {
      s_.autosave = false;
      save(app, false);
    }
    for (const auto& [name, value] : tour_) runTourCommand(app, name, value);
    tour_.clear();
    if (action_ != CareerHubAction::None) {
      const CareerHubAction a = action_;
      action_ = CareerHubAction::None;
      switch (a) {
        case CareerHubAction::Advance: hub::advanceAction(app, s_); break;
        case CareerHubAction::SimulateToday: hub::simulateToday(app, s_); break;
        case CareerHubAction::PlayToday: hub::playToday(app, s_, false); break;
        case CareerHubAction::PreMatchToday: hub::playToday(app, s_, true); break;
        case CareerHubAction::None: break;
      }
    }
    drawTop(app);

    // (the order of CareerHubTab)
    std::vector<std::string> labels = {"Central", "Elenco", "Temporada", "Mercado", "Notícias", "Escritório", "Treinos"};
    const int unread = s_.career.unreadCount();
    const int offers = career::offersWaiting(s_.career);
    const int news = career::unreadNews(s_.career);
    int active = static_cast<int>(s_.tab);
    widgets::tabs(wid("hub.tabs"), {64, 168, 1556, 64}, labels, active, {0, 0, 0, offers, news, unread, 0});
    s_.tab = static_cast<CareerHubTab>(active);
    if (widgets::flatButton(wid("hub.save"), {1636, 170, 220, 58}, "Salvar", {widgets::Style::Secondary, Icon::Save, true, {}, 24}))
      save(app, true);

    switch (s_.tab) {
      case CareerHubTab::Central: hub::centralTab(app, s_, kContent); break;
      case CareerHubTab::Squad: hub::squadTab(app, s_, kContent); break;
      case CareerHubTab::Season: hub::seasonTab(app, s_, kContent); break;
      case CareerHubTab::Market: hub::marketTab(app, s_, kContent); break;
      case CareerHubTab::News: hub::newsTab(app, s_, kContent); break;
      case CareerHubTab::Office: hub::officeTab(app, s_, kContent); break;
      case CareerHubTab::Development: hub::developmentTab(app, s_, kContent); break;
    }

    std::vector<widgets::Hint> hints = {{Action::Confirm, "Selecionar"}};
    if (s_.tab == CareerHubTab::Squad) {
      hints.push_back({Action::Option, "Ordenar"});
      hints.push_back({Action::Special, "Visualização"});
    }
    hints.push_back({Action::PrevTab, "Aba anterior"});
    hints.push_back({Action::NextTab, "Próxima aba"});
    hints.push_back({Action::Menu, "Salvar"});
    hints.push_back({Action::Back, "Voltar"});
    widgets::hintBar(hints);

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
  void save(App& app, bool explicitSave) {
    std::string err;
    if (app.careers().save(s_.career, &err)) {
      s_.dirty = false;
      if (explicitSave) {
        ui().cue(Cue::Confirm);
        app.toast("Carreira salva.", ToastKind::Success);
      }
    } else {
      app.error("Não foi possível salvar a carreira", err);
    }
  }

  void drawTop(App& app) {
    const Club* club = hub::managedClub(app, s_);
    // Manager card (crest, manager, club and team overall).
    Rectangle card{64, 40, 620, 100};
    draw::shadow(card, 6, 12, Color{0, 0, 0, 140});
    draw::rect(card, Color{22, 28, 44, 235});
    float ovrW = 150;
    Rectangle ovr{card.x + card.width - ovrW, card.y, ovrW, card.height};
    draw::poly({{ovr.x, ovr.y}, {ovr.x + ovr.width + 40, ovr.y}, {ovr.x + ovr.width - 20, ovr.y + ovr.height}, {ovr.x, ovr.y + ovr.height}},
               theme::panelLighter);
    drawTextBox(std::to_string(s_.ratings.ovr), {ovr.x, ovr.y + 4, ovr.width - 10, ovr.height - 30}, ts(Face::Display, 62, theme::text),
                HAlign::Center);
    drawTextBox("GERAL", {ovr.x, ovr.y + ovr.height - 32, ovr.width - 10, 24}, ts(Face::Label, 19, theme::textSoft), HAlign::Center);
    Rectangle crest{card.x + 16, card.y + 12, 76, 76};
    if (club) drawClubCrest(*club, crest);
    float tx = crest.x + crest.width + 18, tw = ovr.x - tx - 12;
    drawTextBox(s_.career.managerName, {tx, card.y + 12, tw, 42}, ts(Face::Heading, 36, theme::text), HAlign::Left, VAlign::Middle, 22);
    drawTextBox(club ? club->name : s_.career.clubId, {tx, card.y + 56, tw, 30}, ts(Face::BodyMedium, 24, theme::textSoft), HAlign::Left,
                VAlign::Middle, 16);

    // Date and season on the right.
    const std::optional<League> league = career::universeLeague(app.db(), s_.career, s_.career.leagueId);
    drawTextBox(utf8::upper(s_.career.currentDate.longPt()), {1056, 50, 800, 38}, ts(Face::Heading, 30, theme::text), HAlign::Right,
                VAlign::Middle, 20);
    std::string sub = (league ? league->shortName.empty() ? league->name : league->shortName : s_.career.leagueId) + " " +
                      s_.career.season + "  •  " + hub::seasonPhase(s_);
    drawTextBox(sub, {1056, 92, 800, 30}, ts(Face::Label, 23, theme::limeText), HAlign::Right, VAlign::Middle, 16);
  }

  void runTourCommand(App& app, const std::string& name, int value) {
    if (name == "close-dialogs") app.closeDialogs();
    else if (name == "market-view") {
      app.closeDialogs();
      s_.tab = CareerHubTab::Market;
      s_.marketView = value;
    } else if (name == "office-view") {
      s_.officeView = value;
    } else if (name == "moves-all") {
      s_.movesMineOnly = value == 0;
    } else if (name == "offer") {
      // the first player of the search the club can make an offer for
      career::PlayerFilter f;
      f.minOvr = 70;
      career::SquadCache squads(app.db(), s_.career);
      for (const career::MarketRow& r : career::searchPlayers(app.db(), s_.career, f, 60)) {
        const auto p = career::careerPlayer(app.db(), s_.career, r.playerId);
        if (!p || r.clubId.empty()) continue;
        if (!career::saleView(app.db(), s_.career, *p, s_.career.clubId, squads).forSale) continue;
        hub::openOfferDialog(app, s_, r.playerId, value != 0);
        break;
      }
    } else if (name == "press") {
      if (!hub::openSpecialConference(app, s_))
        if (auto pc = career::preMatchConference(app.db(), s_.career)) hub::openPressConference(app, s_, *pc);
    }
  }

  std::vector<std::pair<std::string, int>> tour_;
  std::string id_;
  CareerHubAction action_ = CareerHubAction::None;
  std::shared_ptr<hub::State> state_ = std::make_shared<hub::State>();
  hub::State& s_ = *state_;
  bool failed_ = false;
};

}  // namespace

std::unique_ptr<Screen> makeCareerHubScreen(const std::string& careerId, CareerHubTab tab, CareerHubAction action, int compView) {
  return std::make_unique<CareerHubScreen>(careerId, tab, action, compView);
}

}  // namespace rsf
