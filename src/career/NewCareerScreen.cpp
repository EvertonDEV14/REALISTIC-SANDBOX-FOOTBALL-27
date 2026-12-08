#include <algorithm>
#include <map>

#include "app/App.hpp"
#include "career/Career.hpp"
#include "career/CareerMenuScreen.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "graphics/Canvas.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "menus/LoadingScreen.hpp"
#include "ui/GameViews.hpp"
#include "ui/Widgets.hpp"

namespace rsf {

namespace {

constexpr const char* kStepNames[] = {"Escolha a liga", "Escolha o clube", "Configure a carreira"};

class NewCareerScreen : public Screen {
 public:
  NewCareerScreen(int step, std::string clubId) : step_(std::clamp(step, 0, 2)), clubId_(std::move(clubId)) {}
  const char* name() const override { return "career-new"; }
  Backdrop backdrop() const override { return Backdrop::Hub; }

  void onEnter(App& app) override {
    if (initialized_) return;
    initialized_ = true;
    const Database& db = app.db();
    if (const Club* c = db.club(clubId_)) leagueId_ = c->leagueId;
    if (leagueId_.empty() && !db.leagues().empty()) leagueId_ = db.leagues().front().id;
    if (clubId_.empty() || !db.club(clubId_)) {
      auto clubs = db.clubsInLeague(leagueId_);
      clubId_ = clubs.empty() ? std::string() : clubs.front()->id;
    }
    for (size_t i = 0; i < db.countries().size(); ++i) countryOrder_.push_back(i);
    std::sort(countryOrder_.begin(), countryOrder_.end(), [&](size_t a, size_t b) {
      return utf8::fold(db.countries()[a].name) < utf8::fold(db.countries()[b].name);
    });
    nationality_ = db.country("BRA") ? "BRA" : (db.countries().empty() ? std::string("BRA") : db.countries().front().code);
  }

  void frame(App& app) override {
    Ui& u = ui();
    widgets::header("Nova carreira", str::fmt("Passo %d de 3  •  %s", step_ + 1, kStepNames[step_]));
    int before = step_;
    switch (step_) {
      case 0: leagueStep(app); break;
      case 1: clubStep(app); break;
      default: configStep(app); break;
    }
    if (step_ == 2) widgets::hintBar({{Action::Confirm, "Selecionar"}, {Action::Menu, "Criar carreira"}, {Action::Back, "Voltar"}});
    else widgets::hintBar({{Action::Confirm, "Selecionar"}, {Action::Back, "Voltar"}});

    if (before == step_ && u.interactive() && !widgets::isEditingText() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      if (step_ > 0) {
        --step_;
        u.cue(Cue::Back);
      } else {
        app.pop();
      }
    }
  }

 private:
  // ---------------------------------------------------------------- step 1
  void leagueStep(App& app) {
    Ui& u = ui();
    const Database& db = app.db();
    const auto& leagues = db.leagues();
    int n = static_cast<int>(leagues.size());
    float gap = 40;
    float w = std::min(520.0f, (canvas::kWidth - 2 * theme::margin - (n - 1) * gap) / std::max(1, n));
    float total = n * w + (n - 1) * gap;
    float x0 = (canvas::kWidth - total) / 2;
    for (int i = 0; i < n; ++i) {
      const League& l = leagues[static_cast<size_t>(i)];
      Rectangle r{x0 + i * (w + gap), 236, w, 640};
      WidgetId id = wid("nc.league", i);
      if (l.id == leagueId_) u.setDefaultFocus(id);
      bool focused = u.focusable(id, r);
      if (u.activated(id, r)) {
        u.cue(Cue::Confirm);
        chooseLeague(db, l.id);
      }
      views::leagueCard(db, l, r, focused);
    }
    drawWrapped("O modo carreira usa os clubes das ligas cadastradas. Os clubes criados na Personalização podem ser usados na "
                "Partida Rápida.",
                {x0, 900, total, 64}, ts(Face::Body, 24, theme::textMuted), 1.3f, HAlign::Center);
  }

  void chooseLeague(const Database& db, const std::string& id) {
    if (leagueId_ != id) {
      leagueId_ = id;
      const Club* c = db.club(clubId_);
      if (!c || c->leagueId != id) {
        auto clubs = db.clubsInLeague(id);
        clubId_ = clubs.empty() ? std::string() : clubs.front()->id;
      }
      scroll_ = 0;
    }
    step_ = 1;
  }

  const std::vector<ClubStrength>& strengths(const Database& db) {
    auto it = strengths_.find(leagueId_);
    if (it == strengths_.end()) it = strengths_.emplace(leagueId_, leagueStrengthTable(db, leagueId_)).first;
    return it->second;
  }

  // ---------------------------------------------------------------- step 2
  void clubStep(App& app) {
    Ui& u = ui();
    const Database& db = app.db();
    auto clubs = db.clubsInLeague(leagueId_);
    const auto& table = strengths(db);
    Rectangle grid{64, 236, 1180, 740};
    const int cols = 5;
    const float gap = 14, ch = 172;
    const float cw = (grid.width - 16 - (cols - 1) * gap) / cols;
    int n = static_cast<int>(clubs.size());
    int rows = (n + cols - 1) / cols;
    float content = rows * ch + std::max(0, rows - 1) * gap;
    u.beginScrollRegion(wid("nc.grid"), grid, scroll_, content);
    canvas::pushClip(grid);
    for (int i = 0; i < n; ++i) {
      const Club& c = *clubs[static_cast<size_t>(i)];
      Rectangle r{grid.x + (i % cols) * (cw + gap), grid.y + (i / cols) * (ch + gap) - scroll_, cw, ch};
      WidgetId id = wid("nc.club", i);
      if (c.id == clubId_) u.setDefaultFocus(id);
      bool focused = u.focusable(id, r);
      if (focused) clubId_ = c.id;
      if (u.activated(id, r)) {
        u.cue(Cue::Confirm);
        clubId_ = c.id;
        step_ = 2;
      }
      int rank = strengthRank(table, c.id);
      TeamRatings t = rank > 0 ? table[static_cast<size_t>(rank - 1)].ratings : TeamRatings{};
      drawClubCell(c, t, r, focused);
    }
    canvas::popClip();
    u.endScrollRegion();
    widgets::scrollbar({grid.x + grid.width - 8, grid.y, 6, grid.height}, scroll_, content, grid.height);

    if (const Club* sel = db.club(clubId_)) drawClubDetail(app, *sel, table, {1260, 236, 596, 740});
  }

  static void drawClubCell(const Club& c, const TeamRatings& t, Rectangle r, bool focused) {
    views::selectionCard(r, focused);
    Color text = focused ? theme::textOnLime : theme::text;
    float cs = 84;
    drawClubCrest(c, {r.x + (r.width - cs) / 2, r.y + 12, cs, cs});
    drawTextBox(utf8::upper(c.name), {r.x + 10, r.y + 100, r.width - 20, 30}, ts(Face::Heading, 26, text), HAlign::Center,
                VAlign::Middle, 16);
    float sh = 18, starsW = 5 * sh + 4 * 4, pw = 50;
    float total = pw + 12 + starsW;
    float x = r.x + (r.width - total) / 2;
    widgets::ratingPill({x, r.y + 134, pw, 28}, t.ovr);
    widgets::stars({x + pw + 12, r.y + 139, starsW, sh}, t.stars, focused ? Color{10, 15, 31, 255} : Color{240, 196, 64, 255},
                   focused ? Color{10, 15, 31, 60} : Color{255, 255, 255, 40});
  }

  void drawClubDetail(App& app, const Club& c, const std::vector<ClubStrength>& table, Rectangle r) {
    const Database& db = app.db();
    widgets::panel(r);
    float x = r.x + 28, w = r.width - 56, y = r.y + 24;
    int rank = strengthRank(table, c.id);
    TeamRatings t = rank > 0 ? table[static_cast<size_t>(rank - 1)].ratings : TeamRatings{};
    drawClubCrest(c, {x, y, 110, 110});
    float tx = x + 130, tw = w - 130;
    drawTextBox(utf8::upper(c.name), {tx, y + 2, tw, 48}, ts(Face::Display, 44, theme::lime), HAlign::Left, VAlign::Middle, 28);
    drawTextBox(c.fullName.empty() ? c.name : c.fullName, {tx, y + 50, tw, 28}, ts(Face::BodyMedium, 21, theme::textSoft),
                HAlign::Left, VAlign::Middle, 15);
    const Country* country = db.country(c.country);
    drawFlag(country, {tx, y + 84, 36, 24});
    std::string place = c.city.empty() ? db.countryName(c.country) : c.city + ", " + db.countryName(c.country);
    drawTextBox(place, {tx + 46, y + 80, tw - 46, 30}, ts(Face::Body, 21, theme::textSoft), HAlign::Left, VAlign::Middle, 15);
    y += 128;
    views::ratingTriplet(t, {x, y, w, 76}, theme::text, theme::textMuted, true);
    y += 90;

    widgets::sectionTitle({x, y, w, 36}, "Diretoria", str::fmt("Força no campeonato: %dº de %zu", rank, table.size()));
    y += 44;
    drawTextBox(boardObjectiveFor(std::max(1, rank), static_cast<int>(table.size())), {x, y, w, 36},
                ts(Face::Heading, 30, theme::cyan), HAlign::Left, VAlign::Middle, 20);
    y += 48;

    float half = (w - 24) / 2;
    widgets::sectionTitle({x, y, half, 36}, "Estádio");
    widgets::sectionTitle({x + half + 24, y, half, 36}, "Orçamento");
    y += 42;
    const Stadium* st = db.stadium(c.stadiumId);
    drawTextBox(st ? st->name : std::string("Não informado"), {x + 4, y, half - 4, 28}, ts(Face::BodySemi, 22, theme::text),
                HAlign::Left, VAlign::Middle, 15);
    if (st && st->capacity > 0)
      drawTextBox("Capacidade: " + str::thousands(st->capacity), {x + 4, y + 28, half - 4, 26},
                  ts(Face::Body, 20, theme::textMuted), HAlign::Left);
    CareerFinances f = estimateFinances(c.country, t.ovr);
    drawTextBox(str::money(f.transferBudget, f.currency), {x + half + 28, y, half - 4, 28}, ts(Face::BodySemi, 22, theme::text),
                HAlign::Left);
    drawTextBox("Transferências (estimativa RSF27)", {x + half + 28, y + 28, half - 4, 26}, ts(Face::Body, 20, theme::textMuted),
                HAlign::Left, VAlign::Middle, 14);
    y += 70;

    widgets::sectionTitle({x, y, w, 36}, "Destaques do elenco");
    y += 44;
    std::vector<const Player*> best;
    for (const auto& p : db.squad(c.id)) best.push_back(&p);
    std::stable_sort(best.begin(), best.end(), [](const Player* a, const Player* b) { return a->overall() > b->overall(); });
    for (size_t i = 0; i < best.size() && i < 3 && y + 40 <= r.y + r.height - 12; ++i) {
      const Player& p = *best[i];
      widgets::ratingPill({x + 4, y + 4, 46, 30}, p.overall());
      drawTextBox(posCode(p.mainPos()), {x + 62, y, 60, 38}, ts(Face::Heading, 22, theme::cyan), HAlign::Left);
      drawTextBox(p.name, {x + 122, y, w - 122, 38}, ts(Face::BodySemi, 22, theme::text), HAlign::Left, VAlign::Middle, 15);
      y += 42;
    }
  }

  // ---------------------------------------------------------------- step 3
  void configStep(App& app) {
    Ui& u = ui();
    const Database& db = app.db();
    const Club* club = db.club(clubId_);
    if (!club) {
      step_ = 1;
      return;
    }
    Rectangle form{64, 236, 1000, 740};
    widgets::panel(form);
    float x = form.x + 32, w = form.width - 64, y = form.y + 24;
    widgets::sectionTitle({x, y, w, 40}, "Treinador");
    y += 56;
    drawTextBox("NOME DO TREINADOR", {x, y, w, 26}, ts(Face::Label, 21, theme::textSoft), HAlign::Left);
    y += 30;
    WidgetId nameId = wid("nc.manager");
    u.setDefaultFocus(nameId);
    widgets::textField(nameId, {x, y, w, 62}, managerName_, "Digite o nome do treinador", 32);
    y += 80;
    std::string natName = db.countryName(nationality_);
    int d = widgets::selector(wid("nc.nat"), {x, y, w, 62}, "Nacionalidade", natName);
    if (d != 0) cycleNationality(db, d);
    y += 92;

    widgets::sectionTitle({x, y, w, 40}, "Carreira");
    y += 56;
    drawTextBox("NOME DO SAVE", {x, y, w, 26}, ts(Face::Label, 21, theme::textSoft), HAlign::Left);
    y += 30;
    std::string placeholder = club->name + " — " + (str::trim(managerName_).empty() ? std::string("Treinador") : str::trim(managerName_));
    widgets::textField(wid("nc.save"), {x, y, w, 62}, saveName_, placeholder, 48);
    y += 80;
    int s = widgets::selector(wid("nc.board"), {x, y, w, 62}, "Exigência da diretoria", boardStrictnessLabel(strictness_));
    if (s != 0) strictness_ = std::clamp(strictness_ + s, 0, 4);
    y += 72;
    drawWrapped("Define o rigor com que a diretoria vai avaliar os resultados quando as partidas da carreira passarem a ser "
                "disputadas.",
                {x, y, w, 60}, ts(Face::Body, 20, theme::textMuted), 1.3f);

    Rectangle createR{x, form.y + form.height - 96, 380, 66};
    if (widgets::button(wid("nc.create"), createR, "Criar carreira", {widgets::Style::Primary, Icon::Check})) create(app);
    if (widgets::button(wid("nc.back"), {x + 400, createR.y, 240, 66}, "Voltar", {widgets::Style::Secondary, Icon::ArrowLeft})) {
      step_ = 1;
      u.cue(Cue::Back);
    }
    if (u.interactive() && !widgets::isEditingText() && u.in().pressed(Action::Menu)) {
      u.in().consume(Action::Menu);
      create(app);
    }
    drawSummary(app, *club, {1080, 236, 776, 740});
  }

  void cycleNationality(const Database& db, int delta) {
    if (countryOrder_.empty()) return;
    int n = static_cast<int>(countryOrder_.size());
    int cur = 0;
    for (int i = 0; i < n; ++i)
      if (db.countries()[countryOrder_[static_cast<size_t>(i)]].code == nationality_) cur = i;
    cur = (cur + delta + n) % n;
    nationality_ = db.countries()[countryOrder_[static_cast<size_t>(cur)]].code;
  }

  void drawSummary(App& app, const Club& c, Rectangle r) {
    const Database& db = app.db();
    widgets::panel(r);
    float x = r.x + 32, w = r.width - 64, y = r.y + 28;
    drawTextBox("RESUMO DA CARREIRA", {x, y, w, 30}, ts(Face::Heading, 26, theme::limeText), HAlign::Left);
    y += 46;
    drawClubCrest(c, {x, y, 140, 140});
    float tx = x + 164, tw = w - 164;
    drawTextBox(utf8::upper(c.name), {tx, y + 12, tw, 56}, ts(Face::Display, 52, theme::text), HAlign::Left, VAlign::Middle, 30);
    const League* l = db.league(c.leagueId);
    std::string comp = l ? l->name + " " + l->season : std::string("Liga não cadastrada");
    drawTextBox(comp, {tx, y + 72, tw, 30}, ts(Face::BodyMedium, 23, theme::textSoft), HAlign::Left, VAlign::Middle, 16);
    std::string mgr = str::trim(managerName_);
    drawTextBox("Técnico: " + (mgr.empty() ? std::string("a definir") : mgr), {tx, y + 106, tw, 30},
                ts(Face::BodySemi, 23, mgr.empty() ? theme::textMuted : theme::cyan), HAlign::Left, VAlign::Middle, 16);
    y += 170;

    const auto& table = strengths(db);
    int rank = strengthRank(table, c.id);
    TeamRatings t = rank > 0 ? table[static_cast<size_t>(rank - 1)].ratings : TeamRatings{};
    CareerFinances f = estimateFinances(c.country, t.ovr);
    struct Row {
      const char* label;
      std::string value;
    };
    std::vector<Row> rows;
    if (l && l->seasonStart) rows.push_back({"Início da temporada", l->seasonStart->longPt()});
    rows.push_back({"Objetivo da diretoria", boardObjectiveFor(std::max(1, rank), static_cast<int>(table.size()))});
    rows.push_back({"Exigência da diretoria", boardStrictnessLabel(strictness_)});
    rows.push_back({"Orçamento de transferências", str::money(f.transferBudget, f.currency) + " (estimativa)"});
    rows.push_back({"Elenco", str::fmt("%zu jogadores  •  geral %d", db.squad(c.id).size(), t.ovr)});
    for (const auto& row : rows) {
      drawTextBox(utf8::upper(row.label), {x, y, w, 24}, ts(Face::Label, 20, theme::textMuted), HAlign::Left);
      drawTextBox(row.value, {x, y + 24, w, 32}, ts(Face::BodySemi, 24, theme::text), HAlign::Left, VAlign::Middle, 16);
      y += 70;
    }
    drawWrapped("O calendário da temporada é gerado pelo jogo para cada carreira e não corresponde à tabela oficial. Os valores "
                "financeiros são estimativas do RSF27.",
                {x, r.y + r.height - 96, w, 76}, ts(Face::Body, 20, theme::textMuted), 1.3f);
  }

  void create(App& app) {
    Ui& u = ui();
    std::string manager = str::trim(managerName_);
    if (manager.empty()) {
      u.cue(Cue::Error);
      app.toast("Informe o nome do treinador.", ToastKind::Warning);
      u.setFocus(wid("nc.manager"));
      return;
    }
    u.cue(Cue::Confirm);
    NewCareerOptions opt;
    opt.saveName = saveName_;
    opt.managerName = manager;
    opt.managerNationality = nationality_;
    opt.clubId = clubId_;
    opt.boardStrictness = strictness_;
    struct Job {
      int phase = 0;
      bool ok = false;
      std::string error;
      CareerSave career;
    };
    auto job = std::make_shared<Job>();
    auto step = [job, opt](App& a, float& progress, std::string& stage) -> bool {
      switch (job->phase) {
        case 0:
          stage = "Montando elenco, calendário e mensagens";
          progress = 0.15f;
          job->phase = 1;
          return false;
        case 1:
          if (!createCareer(a.db(), opt, job->career, &job->error)) return true;
          stage = "Salvando carreira";
          progress = 0.6f;
          job->phase = 2;
          return false;
        default:
          if (!a.careers().save(job->career, &job->error)) return true;
          job->ok = true;
          stage = "Carreira pronta";
          progress = 1.0f;
          return true;
      }
    };
    auto done = [job](App& a) {
      if (!job->ok) {
        a.pop();
        a.error("Não foi possível criar a carreira", job->error.empty() ? std::string("Erro desconhecido.") : job->error);
        return;
      }
      a.popUntil("career-menu");
      a.push(makeCareerHubScreen(job->career.id));
      a.toast("Carreira criada e salva.", ToastKind::Success);
    };
    app.push(std::make_unique<LoadingScreen>("Criando carreira", step, done, false));
  }

  int step_ = 0;
  bool initialized_ = false;
  std::string leagueId_, clubId_;
  std::map<std::string, std::vector<ClubStrength>> strengths_;
  float scroll_ = 0;
  std::string managerName_, saveName_, nationality_ = "BRA";
  int strictness_ = 2;
  std::vector<size_t> countryOrder_;
};

}  // namespace

std::unique_ptr<Screen> makeNewCareerScreen(int startStep, const std::string& clubId) {
  return std::make_unique<NewCareerScreen>(startStep, clubId);
}

}  // namespace rsf
