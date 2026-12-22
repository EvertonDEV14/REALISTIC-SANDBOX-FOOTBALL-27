// The scenario editor (official Etapa 3, item 4): the scenario's name and
// structure; its leagues (identity, calendar, turns, points, criteria and
// divisions with promotion and relegation); its clubs (moved between its
// leagues, replaced, copied as new clubs of the player or created in the
// club editor); its competitions (copies of the game's cups or new ones:
// identity, format, rules and participants). The side shows what still keeps
// it from a career; "Salvar cenário" writes it to saves/scenarios and
// "Começar carreira" opens a new career in it. Nothing here changes the
// game's leagues and competitions.
#include <algorithm>
#include <map>
#include <set>

#include "app/App.hpp"
#include "app/Dialogs.hpp"
#include "career/CareerMenuScreen.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "customization/ClubEditorScreen.hpp"
#include "customization/ColorPicker.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "leagues/Database.hpp"
#include "render/TrophyModel.hpp"
#include "scenario/Scenario.hpp"
#include "scenario/ScenarioScreens.hpp"
#include "tournament/Tournament.hpp"
#include "ui/RulesEditor.hpp"
#include "ui/Widgets.hpp"

namespace rsf {

namespace {

constexpr Rectangle kContent{64, 240, 1312, 760};
constexpr Rectangle kSide{1400, 160, 456, 840};
constexpr float kListW = 440;

// every club of a league as it is (no ranking needed to count them)
const scenario::Ranking kAsListed = [](const ScenarioLeague& l) { return l.clubs; };

class ScenarioEditorScreen : public Screen {
 public:
  ScenarioEditorScreen(ScenarioStart start, std::string id, int tab) : start_(start), id_(std::move(id)), tab_(std::clamp(tab, 0, 3)) {}
  const char* name() const override { return "scenario-editor"; }
  Backdrop backdrop() const override { return Backdrop::Hub; }

  void onEnter(App& app) override {
    if (!loaded_) {
      loaded_ = true;
      load(app);
      return;
    }
    // back from the club editor: its new club joins the league it was made for
    overall_.clear();
    adoptNewClubs(app);
    touch(app, false);
  }

  // (screenshot tour) "tab", "leaguesub", "cupsub", "league", "cup", "source"
  bool tourCommand(std::string_view name, int value) override {
    if (name == "tab") tab_ = std::clamp(value, 0, 3);
    else if (name == "leaguesub") leagueSub_ = std::clamp(value, 0, 1);
    else if (name == "cupsub") cupSub_ = std::clamp(value, 0, 2);
    else if (name == "league") leagueList_.selected = clubLeague_ = srcLeague_ = std::max(0, value);
    else if (name == "cup") cupList_.selected = std::max(0, value);
    else if (name == "source") source_ = value;
    else return false;
    return true;
  }

  void frame(App& app) override {
    Ui& u = ui();
    if (!loadError_.empty()) {
      errorView(app);
      return;
    }
    widgets::header(isNew_ ? "Novo cenário" : "Editar cenário", s_.name.empty() ? std::string("Sem nome") : s_.name,
                    problems_.empty() ? std::string("Pronto para carreira")
                                      : str::fmt("%zu pendência%s", problems_.size(), problems_.size() == 1 ? "" : "s"));
    static const std::vector<std::string> kTabs{"Geral", "Ligas", "Clubes", "Competições"};
    widgets::tabs(wid("se.tabs"), {kContent.x, 160, kContent.width, 64}, kTabs, tab_);
    switch (tab_) {
      case 0: generalTab(app); break;
      case 1: leaguesTab(app); break;
      case 2: clubsTab(app); break;
      default: cupsTab(app); break;
    }
    sidePanel(app);
    widgets::hintBar({{Action::Confirm, "Selecionar"}, {Action::PrevTab, "Aba anterior"}, {Action::NextTab, "Próxima aba"},
                      {Action::Back, "Voltar"}});
    if (u.interactive() && !widgets::isEditingText() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      leave(app);
    }
  }

 private:
  // ---------------------------------------------------------------------------
  // Loading, changes, saving
  // ---------------------------------------------------------------------------
  void load(App& app) {
    const Database& db = app.db();
    if (start_ == ScenarioStart::Open) {
      std::string err;
      if (!app.scenarios().load(id_, s_, &err)) loadError_ = err.empty() ? std::string("O cenário não pôde ser aberto.") : err;
    } else {
      s_ = start_ == ScenarioStart::Game ? scenario::fromGame(db, "Universo do jogo (cópia)") : scenario::blank("Novo cenário");
      isNew_ = true;
      dirty_ = true;
    }
    for (const Club* c : db.customClubs()) knownCustom_.insert(c->id);
    for (size_t i = 0; i < db.countries().size(); ++i) countryOrder_.push_back(i);
    std::sort(countryOrder_.begin(), countryOrder_.end(),
              [&](size_t a, size_t b) { return utf8::fold(db.countries()[a].name) < utf8::fold(db.countries()[b].name); });
    for (const Stadium* st : db.stadiums())
      if (st && st->capacity > 0) stadiums_.push_back(st);
    std::stable_sort(stadiums_.begin(), stadiums_.end(), [](const Stadium* a, const Stadium* b) { return a->capacity > b->capacity; });
    calendars_ = scenario::calendars(db);
    touch(app, false);
    if (start_ == ScenarioStart::Blank) tab_ = 0;
  }

  // after every change: the tiers, what is missing, unsaved
  void touch(App& app, bool changed = true) {
    if (changed) dirty_ = true;
    scenario::computeTiers(s_);
    problems_ = scenario::problems(app.db(), s_);
  }

  void adoptNewClubs(App& app) {
    std::vector<const Club*> fresh;
    for (const Club* c : app.db().customClubs())
      if (knownCustom_.insert(c->id).second) fresh.push_back(c);
    const std::string league = creatingFor_;
    creatingFor_.clear();
    ScenarioLeague* l = league.empty() ? nullptr : s_.league(league);
    if (!l || fresh.empty()) return;
    for (const Club* c : fresh) scenario::addClub(s_, l->id, c->id);
    touch(app);
    app.toast(fresh.size() == 1 ? fresh[0]->name + " entrou na " + l->name + "."
                                : str::fmt("%zu clubes novos entraram na ", fresh.size()) + l->name + ".",
              ToastKind::Success);
  }

  bool save(App& app) {
    if (str::trim(s_.name).empty()) {
      ui().cue(Cue::Error);
      app.toast("Dê um nome ao cenário antes de salvar.", ToastKind::Warning);
      tab_ = 0;
      return false;
    }
    s_.name = str::trim(s_.name);
    std::string err;
    if (!app.scenarios().save(s_, &err)) {
      app.error("Não foi possível salvar o cenário", err);
      return false;
    }
    isNew_ = false;
    dirty_ = false;
    id_ = s_.id;
    ui().cue(Cue::Confirm);
    app.toast("Cenário salvo: " + s_.name + ".", ToastKind::Success);
    return true;
  }

  void leave(App& app) {
    if (!dirty_) {
      app.pop();
      return;
    }
    App* a = &app;
    std::vector<DialogChoice> choices;
    choices.push_back({"Salvar e sair", widgets::Style::Primary, [this, a]() {
                         if (save(*a)) a->pop();
                       }});
    choices.push_back({"Sair sem salvar", widgets::Style::Danger, [a]() { a->pop(); }});
    choices.push_back({"Continuar editando", widgets::Style::Secondary, {}, true});
    app.openDialog(std::make_unique<MessageDialog>("Sair do cenário?",
                                                   "As mudanças neste cenário ainda não foram salvas. As ligas e competições "
                                                   "originais do jogo não mudam em nenhum caso.",
                                                   std::move(choices), Icon::Warning, theme::warning, 0));
  }

  void errorView(App& app) {
    widgets::header("Cenário", "Não foi possível abrir");
    Rectangle box = draw::center({0, 0, 1920, 1080}, 980, 360);
    widgets::panel(box);
    drawIcon(Icon::Warning, {box.x + (box.width - 80) / 2, box.y + 30, 80, 80}, theme::warning);
    drawWrapped(loadError_, {box.x + 40, box.y + 130, box.width - 80, 120}, ts(Face::Body, 24, theme::text), 1.3f, HAlign::Center);
    WidgetId back = wid("se.err.back");
    ui().setDefaultFocus(back);
    if (widgets::button(back, {box.x + (box.width - 260) / 2, box.y + box.height - 92, 260, 64}, "Voltar",
                        {widgets::Style::Secondary, Icon::ArrowLeft}) ||
        (ui().interactive() && ui().in().pressed(Action::Back))) {
      ui().in().consume(Action::Back);
      app.pop();
    }
  }

  // ---------------------------------------------------------------------------
  // Shared pieces
  // ---------------------------------------------------------------------------
  int overallOf(App& app, const std::string& id) {
    auto it = overall_.find(id);
    if (it != overall_.end()) return it->second;
    return overall_[id] = tournament::clubOverall(app.db(), id);
  }

  std::string clubName(App& app, const std::string& id) {
    const Club* c = app.db().club(id);
    return c ? c->name : id;
  }

  void label(const char* text, float x, float& y, float w) {
    drawTextBox(text, {x, y, w, 28}, ts(Face::Label, 20, theme::textSoft), HAlign::Left);
    y += 32;
  }

  // a text field that marks the scenario changed
  void field(App& app, const char* key, Rectangle r, std::string& text, const char* placeholder, size_t max) {
    const std::string before = text;
    widgets::textField(wid(key), r, text, placeholder, max);
    if (text != before) touch(app);
  }

  void openColor(App& app, const char* title, Rgb* target, Rgb other) {
    App* a = &app;
    app.openDialog(makeColorPicker(title, *target, [this, a, target](Rgb c) {
      *target = c;
      touch(*a);
    }, {*target, other}));
  }

  void swatch(Rectangle sw, Rgb primary, Rgb secondary, Icon icon) {
    draw::rounded(sw, 10, theme::fromRgb(primary));
    draw::rounded({sw.x, sw.y + sw.height * 0.62f, sw.width, sw.height * 0.38f}, 8, theme::fromRgb(secondary));
    drawIcon(icon, draw::shrink(sw, sw.width * 0.24f), WHITE);
  }

  // a club in a list: crest, name, where it comes from, its strength and a badge
  void clubRow(App& app, const Club& c, Rectangle row, bool hot, std::string badge, Color badgeColor) {
    draw::rect({row.x, row.y + 1, row.width, row.height - 2}, hot ? theme::lime : Color{22, 28, 44, 200});
    std::string note;
    if (row.width < 560 && !badge.empty()) {
      // narrow: a bar in the badge's colour, its text in the second line
      draw::rect({row.x, row.y + 1, 6, row.height - 2}, hot ? theme::textOnLime : badgeColor);
      note = badge;
      badge.clear();
    }
    const Color text = hot ? theme::textOnLime : theme::text;
    const Color soft = hot ? Color{30, 40, 20, 255} : theme::textSoft;
    float x = row.x + 10;
    const float cs = row.height - 14;
    drawClubCrest(c, {x, row.y + 7, cs, cs});
    x += cs + 12;
    const float right = badge.empty() ? 84 : 250;
    drawTextBox(c.name, {x, row.y + 2, row.x + row.width - right - x, row.height * 0.56f}, ts(Face::BodySemi, 22, text), HAlign::Left,
                VAlign::Middle, 14);
    std::string sub;
    if (c.custom) sub = "Criado por você";
    else if (const League* l = app.db().league(c.leagueId)) sub = "Do jogo: " + (l->shortName.empty() ? l->name : l->shortName);
    else sub = "Sem liga no jogo";
    const size_t players = app.db().squad(c.id).size();
    if (players < 11) sub += str::fmt("  •  %zu jogadores (mínimo 11)", players);
    if (!note.empty()) sub = note + "  •  " + sub;
    drawTextBox(sub, {x, row.y + row.height * 0.52f, row.x + row.width - right - x, row.height * 0.44f},
                ts(Face::Body, 17, players < 11 && !hot ? theme::warning : soft), HAlign::Left, VAlign::Middle, 12);
    widgets::ratingPill({row.x + row.width - right + 12, row.y + (row.height - 34) / 2, 60, 34}, overallOf(app, c.id));
    if (!badge.empty())
      widgets::badge({row.x + row.width - 168, row.y + (row.height - 28) / 2, 158, 28}, badge, hot ? theme::textOnLime : badgeColor,
                     hot ? theme::lime : WHITE);
  }

  std::string leagueShort(const ScenarioLeague& l) const { return l.shortName.empty() ? l.name : l.shortName; }

  // the clubs of a source: all, one of the game's leagues, the player's, outside the scenario's leagues
  std::vector<const Club*> sourceClubs(App& app, int& source, std::string* title) {
    const Database& db = app.db();
    const auto& leagues = db.leagues();
    const int sources = static_cast<int>(leagues.size()) + 3;
    source = (source % sources + sources) % sources;
    std::vector<const Club*> out;
    if (source == 0) {
      *title = "Todos os clubes";
      out = db.allClubs();
    } else if (source <= static_cast<int>(leagues.size())) {
      const League& l = leagues[static_cast<size_t>(source - 1)];
      *title = "Do jogo: " + l.name;
      for (const std::string& id : l.clubs)
        if (const Club* c = db.club(id)) out.push_back(c);
      std::sort(out.begin(), out.end(), [](const Club* a, const Club* b) { return a->name < b->name; });
    } else if (source == static_cast<int>(leagues.size()) + 1) {
      *title = "Clubes criados por você";
      out = db.customClubs();
    } else {
      *title = "Fora das ligas do cenário";
      for (const Club* c : db.allClubs())
        if (s_.leagueOf(c->id).empty()) out.push_back(c);
    }
    return out;
  }

  // ---------------------------------------------------------------------------
  // Geral: name, description and the structure
  // ---------------------------------------------------------------------------
  void generalTab(App& app) {
    widgets::panel(kContent);
    const float x = kContent.x + 32, w = 600;
    float y = kContent.y + 28;
    label("NOME DO CENÁRIO", x, y, w);
    WidgetId nameId = wid("se.name");
    ui().setDefaultFocus(nameId);
    field(app, "se.name", {x, y, w, 64}, s_.name, "Ex.: Brasil com acesso e rebaixamento", 48);
    y += 84;
    label("DESCRIÇÃO", x, y, w);
    field(app, "se.desc", {x, y, w, 64}, s_.description, "Opcional: o que muda neste universo", 120);
    y += 96;
    drawWrapped("Um cenário é um universo alternativo para a carreira: ligas com os clubes que você quiser, divisões com acesso e "
                "rebaixamento e competições com os formatos que você escolher.",
                {x, y, w, 110}, ts(Face::Body, 22, theme::textSoft), 1.3f);
    y += 120;
    drawWrapped("Ele é independente do jogo: criar ou mudar um cenário não altera as ligas e as competições originais. Uma carreira "
                "começada nele guarda uma cópia; os acessos e rebaixamentos da carreira mudam só essa cópia.",
                {x, y, w, 130}, ts(Face::Body, 22, theme::textSoft), 1.3f);
    y += 140;
    drawWrapped("Ligas: nome, país, cores, troféu, calendário, turnos, pontos, critérios e divisões.  Clubes: transferir entre as ligas "
                "do cenário, substituir, copiar ou criar.  Competições: copas do jogo ou novas, com formato, regras e participantes.",
                {x, y, w, 150}, ts(Face::Body, 20, theme::textMuted), 1.3f);

    // the structure: each pyramid from the top, then the competitions
    const float rx = kContent.x + 680, rw = kContent.width - 680 - 24;
    widgets::sectionTitle({rx, kContent.y + 18, rw, 42}, "Estrutura", scenario::summary(s_));
    struct Row {
      int league = -1, cup = -1, depth = 0;
    };
    std::vector<Row> rows;
    std::set<std::string> placed;
    for (size_t i = 0; i < s_.leagues.size(); ++i) {
      if (s_.leagues[i].tier != 1) continue;
      const ScenarioLeague* l = &s_.leagues[i];
      for (int depth = 0; l && placed.insert(l->id).second; ++depth) {
        rows.push_back({static_cast<int>(l - s_.leagues.data()), -1, depth});
        l = l->below.empty() ? nullptr : s_.league(l->below);
      }
    }
    for (size_t i = 0; i < s_.leagues.size(); ++i)
      if (!placed.count(s_.leagues[i].id)) rows.push_back({static_cast<int>(i), -1, 0});
    for (size_t i = 0; i < s_.cups.size(); ++i) rows.push_back({-1, static_cast<int>(i), 0});
    Rectangle listR{rx, kContent.y + 72, rw, kContent.height - 88};
    if (rows.empty()) {
      drawWrapped("Ainda não há ligas nem competições. Crie ou importe ligas na aba Ligas e monte as competições na aba Competições.",
                  draw::shrink(listR, 20), ts(Face::Body, 22, theme::textSoft), 1.3f);
      return;
    }
    auto res = widgets::list(wid("se.structure"), listR, static_cast<int>(rows.size()), 76, structList_,
                             [&](int i, Rectangle row, bool selected, bool focused) {
                               const Row& r = rows[static_cast<size_t>(i)];
                               const bool hot = selected && focused;
                               draw::rect({row.x, row.y + 1, row.width, row.height - 2},
                                          hot ? theme::lime : (i % 2 ? theme::rowAlt : Color{22, 28, 44, 200}));
                               const Color text = hot ? theme::textOnLime : theme::text;
                               const Color soft = hot ? Color{30, 40, 20, 255} : theme::textSoft;
                               const float indent = 12 + r.depth * 34.0f;
                               Rectangle sw{row.x + indent, row.y + 12, row.height - 24, row.height - 24};
                               std::string title, sub;
                               if (r.league >= 0) {
                                 const ScenarioLeague& l = s_.leagues[static_cast<size_t>(r.league)];
                                 swatch(sw, l.primary, l.secondary, Icon::Shield);
                                 title = str::fmt("%dª  ", l.tier) + l.name;
                                 sub = str::fmt("%zu clubes  •  ", l.clubs.size()) + app.db().countryName(l.country);
                                 if (const ScenarioLeague* b = l.below.empty() ? nullptr : s_.league(l.below))
                                   sub += str::fmt("  •  %d desce%s para a divisão de baixo, ", l.relegated, l.relegated == 1 ? "" : "m") + b->name;
                               } else {
                                 const ScenarioCup& c = s_.cups[static_cast<size_t>(r.cup)];
                                 swatch(sw, c.primary, c.secondary, Icon::Trophy);
                                 title = c.name;
                                 const int n = static_cast<int>(scenario::cupClubs(s_, c, kAsListed).size());
                                 sub = str::fmt("%d clubes  •  ", n) + comp::formatName(c.rules.format);
                               }
                               const float tx = sw.x + sw.width + 14;
                               drawTextBox(title, {tx, row.y + 6, row.x + row.width - tx - 12, 36}, ts(Face::BodySemi, 23, text), HAlign::Left,
                                           VAlign::Middle, 15);
                               drawTextBox(sub, {tx, row.y + 40, row.x + row.width - tx - 12, 28}, ts(Face::Body, 18, soft), HAlign::Left,
                                           VAlign::Middle, 12);
                             });
    if (res.activated >= 0) {
      const Row& r = rows[static_cast<size_t>(res.activated)];
      if (r.league >= 0) {
        leagueList_.selected = clubLeague_ = r.league;
        tab_ = 1;
      } else {
        cupList_.selected = r.cup;
        tab_ = 3;
      }
    }
  }

  // ---------------------------------------------------------------------------
  // Ligas
  // ---------------------------------------------------------------------------
  void leaguesTab(App& app) {
    const Database& db = app.db();
    Rectangle left{kContent.x, kContent.y, kListW, kContent.height};
    Rectangle right{kContent.x + kListW + 16, kContent.y, kContent.width - kListW - 16, kContent.height};
    widgets::panel(left);
    widgets::panel(right);
    widgets::sectionTitle({left.x + 20, left.y + 14, left.width - 40, 40}, "Ligas", str::fmt("%zu", s_.leagues.size()));
    const int n = static_cast<int>(s_.leagues.size());
    leagueList_.selected = std::clamp(leagueList_.selected, 0, std::max(0, n - 1));
    Rectangle listR{left.x + 12, left.y + 64, left.width - 24, left.height - 64 - 236};
    WidgetId listId = wid("se.leagues");
    ui().setDefaultFocus(listId);
    if (n == 0) {
      drawWrapped("Nenhuma liga. Crie uma liga nova ou importe uma liga do jogo.", draw::shrink(listR, 16),
                  ts(Face::Body, 21, theme::textSoft), 1.3f);
    } else {
      widgets::list(listId, listR, n, 84, leagueList_, [&](int i, Rectangle row, bool selected, bool focused) {
        const ScenarioLeague& l = s_.leagues[static_cast<size_t>(i)];
        const bool hot = selected && focused;
        draw::rounded({row.x, row.y + 3, row.width, row.height - 6}, 8, hot ? theme::lime : (selected ? theme::panelLighter : theme::rowAlt));
        const Color text = hot ? theme::textOnLime : theme::text;
        const Color soft = hot ? Color{30, 40, 20, 255} : theme::textSoft;
        Rectangle sw{row.x + 12, row.y + 14, row.height - 28, row.height - 28};
        swatch(sw, l.primary, l.secondary, Icon::Shield);
        const float tx = sw.x + sw.width + 14, tw = row.x + row.width - tx - 10;
        drawTextBox(l.name, {tx, row.y + 8, tw, 38}, ts(Face::BodySemi, 23, text), HAlign::Left, VAlign::Middle, 15);
        drawTextBox(str::fmt("%dª divisão  •  %zu clubes  •  ", l.tier, l.clubs.size()) + l.country, {tx, row.y + 44, tw, 30},
                    ts(Face::Body, 18, soft), HAlign::Left, VAlign::Middle, 12);
      });
    }
    // new, remove; import one of the game's
    float by = left.y + left.height - 224;
    const float bx = left.x + 16, bw = left.width - 32, half = (bw - 12) / 2;
    if (widgets::button(wid("se.l.new"), {bx, by, half, 56}, "Nova liga", {widgets::Style::Secondary, Icon::Plus, true, {}, 22})) {
      const std::string country = n > 0 ? s_.leagues[static_cast<size_t>(leagueList_.selected)].country
                                        : (db.leagues().empty() ? std::string("BRA") : db.leagues().front().country);
      s_.leagues.push_back(scenario::newLeague(db, s_, str::fmt("Nova liga %d", n + 1), country));
      leagueList_.selected = n;
      leagueSub_ = 0;
      touch(app);
      app.toast("Liga criada. Dê um nome e escolha os clubes na aba Clubes.", ToastKind::Success);
    }
    if (widgets::button(wid("se.l.remove"), {bx + half + 12, by, half, 56}, "Remover",
                        {widgets::Style::Ghost, Icon::Trash, n > 0, "O cenário não tem ligas.", 22})) {
      const ScenarioLeague& l = s_.leagues[static_cast<size_t>(leagueList_.selected)];
      const std::string id = l.id;
      App* a = &app;
      app.confirm("Remover a liga?",
                  "A liga " + l.name + str::fmt(" sai do cenário com os seus %zu clubes (eles ficam livres para outras ligas). ", l.clubs.size()) +
                      "As competições deixam de usar os clubes dela.",
                  "Remover", [this, a, id]() {
                    scenario::removeLeague(s_, id);
                    touch(*a);
                    a->toast("Liga removida do cenário.", ToastKind::Info);
                  },
                  true);
    }
    by += 68;
    const auto& gameLeagues = db.leagues();
    const bool canImport = !gameLeagues.empty();
    if (canImport) importLeague_ = (importLeague_ % static_cast<int>(gameLeagues.size()) + static_cast<int>(gameLeagues.size())) %
                                   static_cast<int>(gameLeagues.size());
    if (const int d = widgets::selector(wid("se.l.importsel"), {bx, by, bw, 56}, "Do jogo",
                                        canImport ? gameLeagues[static_cast<size_t>(importLeague_)].shortName : std::string("—"), canImport))
      importLeague_ += d;
    by += 68;
    if (widgets::button(wid("se.l.import"), {bx, by, bw, 56}, "Importar liga do jogo",
                        {widgets::Style::Secondary, Icon::Upload, canImport, "O jogo não tem ligas para importar.", 22})) {
      const League& g = gameLeagues[static_cast<size_t>(importLeague_)];
      std::vector<std::string> kept;
      ScenarioLeague L = scenario::importLeague(db, s_, g.id, &kept);
      if (!L.id.empty()) {
        s_.leagues.push_back(std::move(L));
        leagueList_.selected = static_cast<int>(s_.leagues.size()) - 1;
        touch(app);
        std::string msg = "Liga importada: " + g.name + ".";
        if (!kept.empty())
          msg += str::fmt(" %zu clube%s já estava%s em outra liga do cenário e ficou%s nela.", kept.size(), kept.size() == 1 ? "" : "s",
                          kept.size() == 1 ? "" : "m", kept.size() == 1 ? "" : "ram");
        app.toast(msg, ToastKind::Success);
      }
    }

    if (n == 0) {
      drawWrapped("As ligas do cenário aparecem aqui. Uma liga importada do jogo vem com os seus clubes, calendário, cores e "
                  "critérios; uma liga nova começa vazia.",
                  draw::shrink(right, 40), ts(Face::Body, 23, theme::textSoft), 1.35f);
      return;
    }
    ScenarioLeague& l = s_.leagues[static_cast<size_t>(leagueList_.selected)];
    static const std::vector<std::string> kSubs{"Identidade e calendário", "Regras e divisões"};
    widgets::tabs(wid("se.l.sub"), {right.x + 16, right.y + 14, right.width - 32, 56}, kSubs, leagueSub_);
    if (leagueSub_ == 0) leagueIdentity(app, l, right);
    else leagueRules(app, l, right);
  }

  void leagueIdentity(App& app, ScenarioLeague& l, Rectangle right) {
    const Database& db = app.db();
    const float colW = (right.width - 72) / 2;
    const float x = right.x + 24, x2 = x + colW + 24;
    float y = right.y + 92;
    label("NOME DA LIGA", x, y, colW);
    field(app, "se.l.name", {x, y, colW, 60}, l.name, "Ex.: Série Ouro", 48);
    y += 76;
    label("NOME CURTO (TABELAS E PLACAR)", x, y, colW);
    field(app, "se.l.short", {x, y, colW, 60}, l.shortName, "Igual ao nome", 24);
    y += 84;
    if (const int d = widgets::selector(wid("se.l.country"), {x, y, colW, 60}, "País", db.countryName(l.country))) {
      cycleCountry(db, l.country, d);
      touch(app);
    }
    y += 76;
    // the calendar: one of the game's leagues'
    int cal = -1;
    for (size_t i = 0; i < calendars_.size(); ++i)
      if (l.seasonStart && l.seasonEnd && calendars_[i].start == *l.seasonStart && calendars_[i].end == *l.seasonEnd) cal = static_cast<int>(i);
    auto dayMonth = [](const Date& d) { return str::fmt("%02d/%02d", d.day, d.month); };
    std::string calText = cal >= 0 ? calendars_[static_cast<size_t>(cal)].season + " (" + dayMonth(calendars_[static_cast<size_t>(cal)].start) +
                                         " a " + dayMonth(calendars_[static_cast<size_t>(cal)].end) + ")"
                                   : (l.seasonStart && l.seasonEnd ? "Próprio (" + dayMonth(*l.seasonStart) + " a " + dayMonth(*l.seasonEnd) + ")"
                                                                   : std::string("Sem datas"));
    if (const int d = widgets::selector(wid("se.l.cal"), {x, y, colW, 60}, "Calendário", calText, !calendars_.empty())) {
      const int m = static_cast<int>(calendars_.size());
      const int next = cal < 0 ? 0 : ((cal + d) % m + m) % m;
      const scenario::Calendar& c = calendars_[static_cast<size_t>(next)];
      l.season = c.season;
      l.seasonStart = c.start;
      l.seasonEnd = c.end;
      touch(app);
    }
    y += 76;
    drawWrapped("O calendário define a temporada da liga (as datas de cada ano da carreira). Os calendários disponíveis são os das "
                "ligas do jogo.",
                {x, y, colW, 90}, ts(Face::Body, 19, theme::textMuted), 1.25f);

    float y2 = right.y + 92;
    label("CORES DA LIGA", x2, y2, colW);
    if (colorField(wid("se.l.primary"), {x2, y2, colW, 60}, "Cor principal", l.primary)) openColor(app, "Cor principal", &l.primary, l.secondary);
    y2 += 72;
    if (colorField(wid("se.l.secondary"), {x2, y2, colW, 60}, "Cor secundária", l.secondary))
      openColor(app, "Cor secundária", &l.secondary, l.primary);
    y2 += 84;
    label("TROFÉU DO CAMPEÃO", x2, y2, colW);
    if (const int d = widgets::selector(wid("se.l.trophy"), {x2, y2, colW, 60}, "Modelo",
                                        str::fmt("%d. %s", l.trophy + 1, render::trophyModelName(l.trophy)))) {
      l.trophy = (l.trophy + d + render::kTrophyModels) % render::kTrophyModels;
      touch(app);
    }
    y2 += 72;
    drawWrapped(render::trophyModelDescription(l.trophy), {x2, y2, colW, 56}, ts(Face::Body, 19, theme::textSoft), 1.2f);
    y2 += 70;
    // the league's badge as the career shows it
    Rectangle badge{x2 + (colW - 170) / 2, y2, 170, 170};
    drawLeagueBadge(leagueShort(l), theme::fromRgb(l.primary), theme::fromRgb(l.secondary), {}, badge);
    drawTextBox(l.origin.empty() ? std::string("Liga criada no cenário") : "Cópia da liga do jogo: " + l.origin,
                {x2, badge.y + badge.height + 12, colW, 28}, ts(Face::Body, 18, theme::textMuted), HAlign::Center, VAlign::Middle, 12);
  }

  void cycleCountry(const Database& db, std::string& code, int delta) {
    if (countryOrder_.empty()) return;
    const int n = static_cast<int>(countryOrder_.size());
    int cur = 0;
    for (int i = 0; i < n; ++i)
      if (db.countries()[countryOrder_[static_cast<size_t>(i)]].code == code) cur = i;
    cur = (cur + delta + n) % n;
    code = db.countries()[countryOrder_[static_cast<size_t>(cur)]].code;
  }

  void leagueRules(App& app, ScenarioLeague& l, Rectangle right) {
    const float colW = (right.width - 72) / 2;
    const float x = right.x + 24, x2 = x + colW + 24;
    float y = right.y + 92;
    const float step = 72;
    if (widgets::selector(wid("se.l.legs"), {x, y, colW, 60}, "Turnos", l.legs >= 2 ? "Turno e returno" : "Turno único")) {
      l.legs = l.legs >= 2 ? 1 : 2;
      touch(app);
    }
    y += step;
    if (const int d = widgets::selector(wid("se.l.win"), {x, y, colW, 60}, "Pontos por vitória", std::to_string(l.pointsWin))) {
      l.pointsWin = std::clamp(l.pointsWin + d, 2, 3);
      touch(app);
    }
    y += step;
    // the division below: none or another league of the scenario
    std::vector<const ScenarioLeague*> others;
    for (const ScenarioLeague& o : s_.leagues)
      if (o.id != l.id) others.push_back(&o);
    int cur = 0;
    for (size_t i = 0; i < others.size(); ++i)
      if (others[i]->id == l.below) cur = static_cast<int>(i) + 1;
    const ScenarioLeague* below = cur > 0 ? others[static_cast<size_t>(cur - 1)] : nullptr;
    if (const int d = widgets::selector(wid("se.l.below"), {x, y, colW, 60}, "Divisão abaixo", below ? below->name : std::string("Nenhuma"),
                                        !others.empty())) {
      const int m = static_cast<int>(others.size()) + 1;
      cur = ((cur + d) % m + m) % m;
      l.below = cur > 0 ? others[static_cast<size_t>(cur - 1)]->id : std::string();
      below = cur > 0 ? others[static_cast<size_t>(cur - 1)] : nullptr;
      if (!below) l.relegated = 0;
      else if (l.relegated == 0) l.relegated = std::max(1, std::min<int>({2, static_cast<int>(l.clubs.size()) / 2, static_cast<int>(below->clubs.size()) / 2}));
      touch(app);
    }
    y += step;
    const int most = below ? std::max(0, std::min(static_cast<int>(l.clubs.size()) / 2, static_cast<int>(below->clubs.size()) / 2)) : 0;
    if (const int d = widgets::selector(wid("se.l.down"), {x, y, colW, 60}, "Descem / sobem",
                                        below ? str::fmt("%d clube%s", l.relegated, l.relegated == 1 ? "" : "s") : std::string("—"),
                                        below != nullptr)) {
      l.relegated = std::clamp(l.relegated + d, 0, std::max(0, most));
      touch(app);
    }
    y += step + 8;
    // the zones in words
    const ScenarioLeague* up = scenario::above(s_, l.id);
    const int green = scenario::zoneUp(s_, l);
    std::string zones = str::fmt("%dª divisão. ", l.tier);
    if (up) zones += str::fmt("Os %d melhores sobem para a divisão de cima, ", up->relegated) + up->name + ". ";
    if (green > 0) zones += str::fmt("Zona verde: %d lugar%s (acesso ou vaga em competição). ", green, green == 1 ? "" : "es");
    if (below && l.relegated > 0) zones += str::fmt("Zona vermelha: os %d últimos descem para a divisão de baixo, ", l.relegated) + below->name + ".";
    else zones += "Sem rebaixamento (nenhuma divisão abaixo).";
    Rectangle box{x, y, colW, std::min(230.0f, right.y + right.height - 24 - y)};
    draw::rounded(box, 10, Color{12, 16, 30, 220});
    drawTextBox("ZONAS DA TABELA", {box.x + 16, box.y + 10, box.width - 32, 28}, ts(Face::Heading, 21, theme::limeText), HAlign::Left);
    drawWrapped(zones, {box.x + 16, box.y + 46, box.width - 32, box.height - 56}, ts(Face::Body, 20, theme::text), 1.3f);
    // the criteria
    if (rulesui::tieBreakEditor("se.l", {x2, right.y + 92, colW, 470}, l.tieBreaks, tieList_)) touch(app);
  }

  // ---------------------------------------------------------------------------
  // Clubes
  // ---------------------------------------------------------------------------
  void clubsTab(App& app) {
    Database& db = app.db();
    Rectangle left{kContent.x, kContent.y, 600, kContent.height};
    Rectangle right{kContent.x + 616, kContent.y, kContent.width - 616, kContent.height};
    widgets::panel(left);
    widgets::panel(right);
    if (s_.leagues.empty()) {
      drawWrapped("Crie ou importe uma liga na aba Ligas para escolher os clubes dela.", draw::shrink(left, 32),
                  ts(Face::Body, 23, theme::textSoft), 1.3f);
      return;
    }
    const int nl = static_cast<int>(s_.leagues.size());
    clubLeague_ = (clubLeague_ % nl + nl) % nl;
    ScenarioLeague& L = s_.leagues[static_cast<size_t>(clubLeague_)];
    if (const int d = widgets::selector(wid("se.c.league"), {left.x + 16, left.y + 16, left.width - 32, 60}, "Liga", L.name)) {
      clubLeague_ += d;
      inLeague_ = {};
      return;
    }
    widgets::sectionTitle({left.x + 20, left.y + 86, left.width - 40, 36}, "Clubes da liga", str::fmt("%zu", L.clubs.size()));
    Rectangle listL{left.x + 16, left.y + 128, left.width - 32, left.height - 128 - 84};
    const int nc = static_cast<int>(L.clubs.size());
    inLeague_.selected = std::clamp(inLeague_.selected, 0, std::max(0, nc - 1));
    WidgetId leagueClubs = wid("se.c.inleague");
    ui().setDefaultFocus(leagueClubs);
    if (nc == 0) {
      drawWrapped("Nenhum clube nesta liga. Escolha clubes na lista ao lado: Enter coloca o clube nesta liga.", draw::shrink(listL, 20),
                  ts(Face::Body, 21, theme::textSoft), 1.3f);
    } else {
      widgets::list(leagueClubs, listL, nc, 62, inLeague_, [&](int i, Rectangle row, bool selected, bool focused) {
        if (const Club* c = db.club(L.clubs[static_cast<size_t>(i)])) clubRow(app, *c, row, selected && focused, {}, theme::glowBlue);
        else {
          draw::rect({row.x, row.y + 1, row.width, row.height - 2}, Color{60, 24, 24, 220});
          drawTextBox("Clube não encontrado: " + L.clubs[static_cast<size_t>(i)], draw::shrink(row, 12), ts(Face::Body, 19, theme::warning),
                      HAlign::Left);
        }
      });
    }
    const std::string picked = nc > 0 ? L.clubs[static_cast<size_t>(inLeague_.selected)] : std::string();
    const Club* pickedClub = db.club(picked);
    const float bw = (left.width - 48) / 2, by = left.y + left.height - 72;
    if (widgets::button(wid("se.c.remove"), {left.x + 16, by, bw, 56}, "Retirar da liga",
                        {widgets::Style::Ghost, Icon::Minus, nc > 0, "A liga não tem clubes.", 21})) {
      const std::string name = clubName(app, picked);
      scenario::removeClub(s_, L.id, picked);
      touch(app);
      app.toast(name + " saiu da " + L.name + ".", ToastKind::Info);
    }
    const bool editable = pickedClub && pickedClub->custom;
    if (widgets::button(wid("se.c.edit"), {left.x + 32 + bw, by, bw, 56}, "Editar clube",
                        {widgets::Style::Secondary, Icon::Edit, editable,
                         pickedClub ? "Os clubes do jogo são editados na Personalização. Para uma versão só deste cenário, use Copiar clube."
                                    : "Escolha um clube da liga.",
                         21}))
      app.push(makeClubEditorScreen(picked));

    // the clubs to choose from
    std::string title;
    const std::vector<const Club*> avail = sourceClubs(app, source_, &title);
    widgets::sectionTitle({right.x + 20, right.y + 86, right.width - 40, 36}, "Clubes disponíveis", str::fmt("%zu", avail.size()));
    if (const int d = widgets::selector(wid("se.c.source"), {right.x + 16, right.y + 16, right.width - 32, 60}, "Origem", title)) {
      source_ += d;
      avail_ = {};
    }
    Rectangle listR{right.x + 16, right.y + 128, right.width - 32, right.height - 128 - 84};
    const int na = static_cast<int>(avail.size());
    avail_.selected = std::clamp(avail_.selected, 0, std::max(0, na - 1));
    auto res = widgets::list(wid("se.c.avail"), listR, na, 62, avail_, [&](int i, Rectangle row, bool selected, bool focused) {
      const Club& c = *avail[static_cast<size_t>(i)];
      const std::string where = s_.leagueOf(c.id);
      const ScenarioLeague* wl = where.empty() ? nullptr : s_.league(where);
      clubRow(app, c, row, selected && focused, wl ? (wl->id == L.id ? std::string("Nesta liga") : leagueShort(*wl)) : std::string(),
              wl && wl->id == L.id ? theme::glowBlue : theme::panelLighter);
    });
    if (res.activated >= 0) {
      const Club& c = *avail[static_cast<size_t>(res.activated)];
      if (s_.leagueOf(c.id) == L.id) {
        app.toast(c.name + " já está na " + L.name + ".", ToastKind::Info);
      } else {
        const std::string left = scenario::addClub(s_, L.id, c.id);
        touch(app);
        const ScenarioLeague* from = left.empty() ? nullptr : s_.league(left);
        app.toast(c.name + " entrou na " + L.name + (from ? " (saiu da " + from->name + ")." : std::string(".")), ToastKind::Success);
      }
    }
    const std::string chosen = na > 0 ? avail[static_cast<size_t>(avail_.selected)]->id : std::string();
    const float rw = (right.width - 64) / 3, ry = right.y + right.height - 72;
    const bool canReplace = !picked.empty() && !chosen.empty() && s_.leagueOf(chosen) != L.id;
    if (widgets::button(wid("se.c.replace"), {right.x + 16, ry, rw, 56}, "Substituir",
                        {widgets::Style::Secondary, Icon::Swap, canReplace,
                         "Escolha um clube da liga (à esquerda) e um clube de fora dela (nesta lista).", 21})) {
      std::string left;
      const std::string oldName = clubName(app, picked), newName = clubName(app, chosen);
      if (scenario::replaceClub(s_, L.id, picked, chosen, &left)) {
        touch(app);
        const ScenarioLeague* from = left.empty() ? nullptr : s_.league(left);
        app.toast(newName + " entrou no lugar do " + oldName + " na " + L.name + (from ? " (saiu da " + from->name + ")." : std::string(".")),
                  ToastKind::Success);
      }
    }
    if (widgets::button(wid("se.c.copy"), {right.x + 32 + rw, ry, rw, 56}, "Copiar clube",
                        {widgets::Style::Secondary, Icon::Plus, !chosen.empty(), "Escolha o clube a copiar nesta lista.", 21})) {
      std::string err;
      const auto copy = scenario::copyClub(db, chosen, "", &err);
      if (!copy) {
        app.error("Não foi possível copiar o clube", err);
      } else {
        knownCustom_.insert(*copy);
        scenario::addClub(s_, L.id, *copy);
        touch(app);
        app.toast(clubName(app, *copy) + " criado e colocado na " + L.name + ". O original continua igual; edite a cópia em Editar clube.",
                  ToastKind::Success);
      }
    }
    if (widgets::button(wid("se.c.create"), {right.x + 48 + 2 * rw, ry, rw, 56}, "Criar clube",
                        {widgets::Style::Secondary, Icon::Shield, true, {}, 21})) {
      creatingFor_ = L.id;
      app.push(makeClubEditorScreen({}));
    }
  }

  // ---------------------------------------------------------------------------
  // Competições
  // ---------------------------------------------------------------------------
  void cupsTab(App& app) {
    const Database& db = app.db();
    Rectangle left{kContent.x, kContent.y, kListW, kContent.height};
    Rectangle right{kContent.x + kListW + 16, kContent.y, kContent.width - kListW - 16, kContent.height};
    widgets::panel(left);
    widgets::panel(right);
    widgets::sectionTitle({left.x + 20, left.y + 14, left.width - 40, 40}, "Competições", str::fmt("%zu", s_.cups.size()));
    const int n = static_cast<int>(s_.cups.size());
    cupList_.selected = std::clamp(cupList_.selected, 0, std::max(0, n - 1));
    Rectangle listR{left.x + 12, left.y + 64, left.width - 24, left.height - 64 - 236};
    WidgetId listId = wid("se.cups");
    ui().setDefaultFocus(listId);
    if (n == 0) {
      drawWrapped("Nenhuma competição. Copie uma copa do jogo ou crie uma nova.", draw::shrink(listR, 16), ts(Face::Body, 21, theme::textSoft),
                  1.3f);
    } else {
      widgets::list(listId, listR, n, 84, cupList_, [&](int i, Rectangle row, bool selected, bool focused) {
        const ScenarioCup& c = s_.cups[static_cast<size_t>(i)];
        const bool hot = selected && focused;
        draw::rounded({row.x, row.y + 3, row.width, row.height - 6}, 8, hot ? theme::lime : (selected ? theme::panelLighter : theme::rowAlt));
        const Color text = hot ? theme::textOnLime : theme::text;
        const Color soft = hot ? Color{30, 40, 20, 255} : theme::textSoft;
        Rectangle sw{row.x + 12, row.y + 14, row.height - 28, row.height - 28};
        swatch(sw, c.primary, c.secondary, Icon::Trophy);
        const float tx = sw.x + sw.width + 14, tw = row.x + row.width - tx - 10;
        drawTextBox(c.name, {tx, row.y + 8, tw, 38}, ts(Face::BodySemi, 23, text), HAlign::Left, VAlign::Middle, 15);
        const int clubs = static_cast<int>(scenario::cupClubs(s_, c, kAsListed).size());
        const std::string kind = scenario::cupKind(db, s_, c) == "international" ? "Internacional" : "Nacional";
        drawTextBox(kind + str::fmt("  •  %d clubes  •  ", clubs) + comp::formatName(c.rules.format), {tx, row.y + 44, tw, 30},
                    ts(Face::Body, 18, soft), HAlign::Left, VAlign::Middle, 12);
      });
    }
    float by = left.y + left.height - 224;
    const float bx = left.x + 16, bw = left.width - 32, half = (bw - 12) / 2;
    if (widgets::button(wid("se.k.new"), {bx, by, half, 56}, "Nova", {widgets::Style::Secondary, Icon::Plus, true, {}, 22})) {
      ScenarioCup c = scenario::newCup(s_, str::fmt("Nova copa %d", n + 1));
      // a new cup takes every club of the first league, to start from
      if (!s_.leagues.empty()) c.sources.push_back({s_.leagues.front().id, 0});
      s_.cups.push_back(std::move(c));
      cupList_.selected = n;
      cupSub_ = 0;
      touch(app);
      app.toast("Competição criada. Defina o formato e os participantes.", ToastKind::Success);
    }
    if (widgets::button(wid("se.k.remove"), {bx + half + 12, by, half, 56}, "Remover",
                        {widgets::Style::Ghost, Icon::Trash, n > 0, "O cenário não tem competições.", 22})) {
      const std::string id = s_.cups[static_cast<size_t>(cupList_.selected)].id;
      const std::string cname = s_.cups[static_cast<size_t>(cupList_.selected)].name;
      App* a = &app;
      app.confirm("Remover a competição?", "A competição " + cname + " sai do cenário. As ligas e os clubes não mudam.", "Remover",
                  [this, a, id]() {
                    s_.cups.erase(std::remove_if(s_.cups.begin(), s_.cups.end(), [&](const ScenarioCup& c) { return c.id == id; }),
                                  s_.cups.end());
                    touch(*a);
                    a->toast("Competição removida do cenário.", ToastKind::Info);
                  },
                  true);
    }
    by += 68;
    const auto games = scenario::gameCups(db, s_);
    const bool canImport = !games.empty() && !s_.leagues.empty();
    const int m = std::max(1, static_cast<int>(games.size()));
    importCup_ = (importCup_ % m + m) % m;
    if (const int d = widgets::selector(wid("se.k.importsel"), {bx, by, bw, 56}, "Do jogo",
                                        canImport ? games[static_cast<size_t>(importCup_)].second : std::string("Crie ligas antes"), canImport))
      importCup_ += d;
    by += 68;
    if (widgets::button(wid("se.k.import"), {bx, by, bw, 56}, "Copiar copa do jogo",
                        {widgets::Style::Secondary, Icon::Upload, canImport, "As copas do jogo tiram os clubes das ligas: crie as ligas antes.",
                         22})) {
      ScenarioCup c = scenario::importCup(db, s_, games[static_cast<size_t>(importCup_)].first);
      if (!c.id.empty()) {
        s_.cups.push_back(std::move(c));
        cupList_.selected = static_cast<int>(s_.cups.size()) - 1;
        touch(app);
        app.toast("Competição copiada do jogo: " + s_.cups.back().name + ".", ToastKind::Success);
      }
    }

    if (n == 0) {
      drawWrapped("As competições do cenário são disputadas junto com as ligas na carreira. Copie a copa nacional de um país, a copa "
                  "internacional ou crie a sua: os participantes saem das ligas do cenário (todos ou os melhores) e de convites.",
                  draw::shrink(right, 40), ts(Face::Body, 23, theme::textSoft), 1.35f);
      return;
    }
    ScenarioCup& c = s_.cups[static_cast<size_t>(cupList_.selected)];
    static const std::vector<std::string> kSubs{"Identidade", "Formato e regras", "Participantes"};
    widgets::tabs(wid("se.k.sub"), {right.x + 16, right.y + 14, right.width - 32, 56}, kSubs, cupSub_);
    switch (cupSub_) {
      case 0: cupIdentity(app, c, right); break;
      case 1: cupRules(app, c, right); break;
      default: cupClubsView(app, c, right); break;
    }
  }

  void cupIdentity(App& app, ScenarioCup& c, Rectangle right) {
    const float colW = (right.width - 72) / 2;
    const float x = right.x + 24, x2 = x + colW + 24;
    float y = right.y + 92;
    label("NOME DA COMPETIÇÃO", x, y, colW);
    field(app, "se.k.name", {x, y, colW, 60}, c.name, "Ex.: Copa do Cenário", 48);
    y += 76;
    label("NOME CURTO (TABELAS E PLACAR)", x, y, colW);
    field(app, "se.k.short", {x, y, colW, 60}, c.shortName, "Igual ao nome", 24);
    y += 84;
    // the final's stadium (a single-match final)
    const bool single = c.rules.format != comp::Format::League && c.rules.finalLegs < 2;
    int cur = 0;
    for (size_t i = 0; i < stadiums_.size(); ++i)
      if (stadiums_[i]->id == c.finalVenue) cur = static_cast<int>(i) + 1;
    const std::string venue = !single ? std::string(c.rules.format == comp::Format::League ? "Sem final (pontos corridos)" : "Nos dois estádios")
                                      : (cur > 0 ? stadiums_[static_cast<size_t>(cur - 1)]->name : std::string("Estádio do mandante"));
    if (const int d = widgets::selector(wid("se.k.venue"), {x, y, colW, 60}, "Final", venue, single && !stadiums_.empty())) {
      const int m = static_cast<int>(stadiums_.size()) + 1;
      cur = ((cur + d) % m + m) % m;
      c.finalVenue = cur > 0 ? stadiums_[static_cast<size_t>(cur - 1)]->id : std::string();
      touch(app);
    }
    y += 76;
    drawWrapped(c.origin.empty() ? std::string("Competição criada no cenário.")
                                 : "Copiada do jogo (" + c.origin + "): o formato e as regras do jogo, que você pode mudar.",
                {x, y, colW, 90}, ts(Face::Body, 19, theme::textMuted), 1.25f);

    float y2 = right.y + 92;
    label("CORES DA COMPETIÇÃO", x2, y2, colW);
    if (colorField(wid("se.k.primary"), {x2, y2, colW, 60}, "Cor principal", c.primary)) openColor(app, "Cor principal", &c.primary, c.secondary);
    y2 += 72;
    if (colorField(wid("se.k.secondary"), {x2, y2, colW, 60}, "Cor secundária", c.secondary))
      openColor(app, "Cor secundária", &c.secondary, c.primary);
    y2 += 84;
    label("TROFÉU", x2, y2, colW);
    if (const int d = widgets::selector(wid("se.k.trophy"), {x2, y2, colW, 60}, "Modelo",
                                        str::fmt("%d. %s", c.trophy + 1, render::trophyModelName(c.trophy)))) {
      c.trophy = (c.trophy + d + render::kTrophyModels) % render::kTrophyModels;
      touch(app);
    }
    y2 += 72;
    drawWrapped(render::trophyModelDescription(c.trophy), {x2, y2, colW, 56}, ts(Face::Body, 19, theme::textSoft), 1.2f);
    y2 += 70;
    Rectangle badge{x2 + (colW - 170) / 2, y2, 170, 170};
    drawLeagueBadge(c.shortName.empty() ? c.name : c.shortName, theme::fromRgb(c.primary), theme::fromRgb(c.secondary), {}, badge);
  }

  void cupRules(App& app, ScenarioCup& c, Rectangle right) {
    const int n = static_cast<int>(scenario::cupClubs(s_, c, kAsListed).size());
    const float colW = (right.width - 72) / 2;
    const float x = right.x + 24, x2 = x + colW + 24;
    if (rulesui::rulesColumn("se.k", {x, right.y + 92, colW, right.height - 100}, c.rules, n, false)) touch(app);
    const bool table = c.rules.format != comp::Format::Knockout;
    if (table) {
      if (rulesui::tieBreakEditor("se.k", {x2, right.y + 92, colW, 470}, c.rules.tieBreaks, cupTie_)) touch(app);
    } else {
      drawWrapped("No mata-mata, um confronto empatado se decide " +
                      std::string(c.rules.extraTime ? "na prorrogação e, se continuar empatado, nos pênaltis." : "direto nos pênaltis.") +
                      (c.rules.awayGoals ? " Em ida e volta, o gol fora de casa desempata antes." : ""),
                  {x2, right.y + 98, colW, 160}, ts(Face::Body, 22, theme::textSoft), 1.3f);
    }
    const std::string bad = n < 2 ? std::string() : comp::validate(c.rules, n);
    Rectangle box{x2, right.y + right.height - 170, colW, 150};
    draw::rounded(box, 10, Color{12, 16, 30, 220});
    drawTextBox(bad.empty() ? "RESUMO" : "AJUSTE NECESSÁRIO", {box.x + 16, box.y + 10, box.width - 32, 28},
                ts(Face::Heading, 21, bad.empty() ? theme::limeText : theme::warning), HAlign::Left);
    const std::string body = n < 2 ? std::string("Escolha os participantes na aba Participantes.")
                                   : (bad.empty() ? tournament::formatSummary(c.rules, n) + "." : bad);
    drawWrapped(body, {box.x + 16, box.y + 44, box.width - 32, box.height - 52}, ts(Face::Body, 20, theme::text), 1.3f);
  }

  void cupClubsView(App& app, ScenarioCup& c, Rectangle right) {
    const Database& db = app.db();
    const float colW = (right.width - 72) / 2;
    const float x = right.x + 24, x2 = x + colW + 24;
    float y = right.y + 92;
    // the leagues it takes clubs from
    if (s_.leagues.empty()) {
      drawWrapped("O cenário não tem ligas.", {x, y, colW, 60}, ts(Face::Body, 21, theme::textSoft), 1.3f);
    } else {
      const int nl = static_cast<int>(s_.leagues.size());
      srcLeague_ = (srcLeague_ % nl + nl) % nl;
      const ScenarioLeague& L = s_.leagues[static_cast<size_t>(srcLeague_)];
      if (const int d = widgets::selector(wid("se.k.srcleague"), {x, y, colW, 60}, "Liga", L.name)) srcLeague_ += d;
      y += 72;
      auto it = std::find_if(c.sources.begin(), c.sources.end(), [&](const CupSource& src) { return src.league == L.id; });
      // -1: out; 0: all; k: the best k
      const int size = static_cast<int>(L.clubs.size());
      const int value = it == c.sources.end() ? -1 : it->top;
      const std::string text = value < 0 ? std::string("Não participa")
                                         : (value == 0 || value >= size ? str::fmt("Todos (%d)", size)
                                                                        : str::fmt("Os %d melhores", value));
      if (const int d = widgets::selector(wid("se.k.srctop"), {x, y, colW, 60}, "Participação", text)) {
        // the values in order: out, the best 1 .. size-1, all
        std::vector<int> values{-1};
        for (int k = 1; k < size; ++k) values.push_back(k);
        values.push_back(0);
        int i = 0;
        for (size_t k = 0; k < values.size(); ++k)
          if (values[k] == (value >= size ? 0 : value)) i = static_cast<int>(k);
        const int m = static_cast<int>(values.size());
        const int next = values[static_cast<size_t>(((i + d) % m + m) % m)];
        if (next < 0) c.sources.erase(it);
        else if (it == c.sources.end()) c.sources.push_back({L.id, next});
        else it->top = next;
        touch(app);
      }
      y += 80;
    }
    // what it takes from each league, and the total
    drawTextBox("VAGAS POR LIGA", {x, y, colW, 28}, ts(Face::Label, 20, theme::textSoft), HAlign::Left);
    y += 32;
    for (const CupSource& src : c.sources) {
      const ScenarioLeague* l = s_.league(src.league);
      if (!l) continue;
      if (y + 30 > right.y + right.height - 150) break;
      const int size = static_cast<int>(l->clubs.size());
      drawTextBox(l->name, {x + 6, y, colW * 0.6f, 30}, ts(Face::BodySemi, 21, theme::text), HAlign::Left, VAlign::Middle, 14);
      drawTextBox(src.top == 0 || src.top >= size ? str::fmt("todos (%d)", size) : str::fmt("os %d melhores", src.top),
                  {x + colW * 0.6f, y, colW * 0.4f - 6, 30}, ts(Face::Body, 20, theme::textSoft), HAlign::Right, VAlign::Middle, 13);
      y += 34;
    }
    if (c.sources.empty()) {
      drawTextBox("Nenhuma liga.", {x + 6, y, colW, 30}, ts(Face::Body, 20, theme::textMuted), HAlign::Left);
      y += 34;
    }
    const int total = static_cast<int>(scenario::cupClubs(s_, c, kAsListed).size());
    std::string country;
    const bool intl = scenario::cupKind(db, s_, c, &country) == "international";
    Rectangle box{x, right.y + right.height - 140, colW, 120};
    draw::rounded(box, 10, Color{12, 16, 30, 220});
    drawTextBox(str::fmt("%d PARTICIPANTES", total), {box.x + 16, box.y + 10, box.width - 32, 30},
                ts(Face::Heading, 22, total >= 2 ? theme::limeText : theme::warning), HAlign::Left);
    drawWrapped((intl ? std::string("Competição internacional. ") : "Copa nacional (" + db.countryName(country) + "). ") +
                    "Os melhores de cada liga saem da tabela final da temporada anterior; na primeira temporada, da força dos elencos.",
                {box.x + 16, box.y + 44, box.width - 32, box.height - 50}, ts(Face::Body, 18, theme::textSoft), 1.25f);

    // the clubs invited one by one
    std::string title;
    const std::vector<const Club*> avail = sourceClubs(app, guestSource_, &title);
    if (const int d = widgets::selector(wid("se.k.guestsrc"), {x2, right.y + 92, colW, 60}, "Convidar de", title)) {
      guestSource_ += d;
      guestList_ = {};
    }
    drawTextBox(str::fmt("CONVIDADOS: %zu", c.clubs.size()), {x2, right.y + 160, colW, 28}, ts(Face::Label, 20, theme::textSoft), HAlign::Left);
    Rectangle listR{x2, right.y + 194, colW, right.height - 194 - 60};
    const int na = static_cast<int>(avail.size());
    guestList_.selected = std::clamp(guestList_.selected, 0, std::max(0, na - 1));
    auto inSources = [&](const std::string& id) {
      const std::string where = s_.leagueOf(id);
      for (const CupSource& src : c.sources)
        if (src.league == where) return true;
      return false;
    };
    auto res = widgets::list(wid("se.k.guests"), listR, na, 62, guestList_, [&](int i, Rectangle row, bool selected, bool focused) {
      const Club& cl = *avail[static_cast<size_t>(i)];
      const bool guest = std::find(c.clubs.begin(), c.clubs.end(), cl.id) != c.clubs.end();
      clubRow(app, cl, row, selected && focused, guest ? std::string("Convidado") : (inSources(cl.id) ? std::string("Pela liga") : std::string()),
              guest ? theme::glowBlue : theme::panelLighter);
    });
    if (res.activated >= 0) {
      const Club& cl = *avail[static_cast<size_t>(res.activated)];
      auto g = std::find(c.clubs.begin(), c.clubs.end(), cl.id);
      if (g != c.clubs.end()) {
        c.clubs.erase(g);
        touch(app);
        app.toast(cl.name + " não é mais convidado.", ToastKind::Info);
      } else {
        c.clubs.push_back(cl.id);
        touch(app);
        app.toast(cl.name + (inSources(cl.id) ? " convidado (ele já pode entrar pela liga: participa uma vez só)." : " convidado."),
                  ToastKind::Success);
      }
    }
    drawTextBox("Enter convida ou retira o convite.", {x2, right.y + right.height - 52, colW, 32}, ts(Face::Body, 18, theme::textMuted),
                HAlign::Left);
  }

  // ---------------------------------------------------------------------------
  // The side: the state, "Salvar cenário", "Começar carreira"
  // ---------------------------------------------------------------------------
  void sidePanel(App& app) {
    widgets::panel(kSide);
    const float x = kSide.x + 24, w = kSide.width - 48;
    float y = kSide.y + 22;
    drawTextBox(s_.name.empty() ? std::string("Sem nome") : s_.name, {x, y, w, 42}, ts(Face::Heading, 32, theme::text), HAlign::Left,
                VAlign::Middle, 20);
    y += 46;
    drawTextBox(scenario::summary(s_), {x, y, w, 30}, ts(Face::BodySemi, 21, theme::limeText), HAlign::Left, VAlign::Middle, 14);
    y += 36;
    drawTextBox(isNew_ ? std::string("Ainda não salvo") : (dirty_ ? std::string("Mudanças não salvas") : std::string("Salvo")),
                {x, y, w, 28}, ts(Face::Body, 19, dirty_ ? theme::warning : theme::textMuted), HAlign::Left);
    y += 44;
    Rectangle box{x - 8, y, w + 16, kSide.y + kSide.height - 260 - y};
    draw::rounded(box, 10, Color{12, 16, 30, 220});
    if (problems_.empty()) {
      drawTextBox("PRONTO PARA UMA CARREIRA", {box.x + 16, box.y + 12, box.width - 32, 30}, ts(Face::Heading, 22, theme::limeText),
                  HAlign::Left);
      drawWrapped("As ligas têm clubes com elencos completos e as competições têm formato e participantes. Salve e comece uma carreira "
                  "neste universo.",
                  {box.x + 16, box.y + 52, box.width - 32, box.height - 60}, ts(Face::Body, 20, theme::textSoft), 1.3f);
    } else {
      drawTextBox(str::fmt("PENDÊNCIAS (%zu)", problems_.size()), {box.x + 16, box.y + 12, box.width - 32, 30},
                  ts(Face::Heading, 22, theme::warning), HAlign::Left);
      float py = box.y + 52;
      const TextStyle st = ts(Face::Body, 19, theme::text);
      for (size_t i = 0; i < problems_.size(); ++i) {
        const float h = wrappedHeight("• " + problems_[i], box.width - 32, st, 1.25f);
        if (py + h > box.y + box.height - 40) {
          drawTextBox(str::fmt("e mais %zu…", problems_.size() - i), {box.x + 16, box.y + box.height - 36, box.width - 32, 28},
                      ts(Face::Body, 18, theme::textMuted), HAlign::Left);
          break;
        }
        drawWrapped("• " + problems_[i], {box.x + 16, py, box.width - 32, h}, st, 1.25f);
        py += h + 8;
      }
    }
    drawWrapped("Nada do que você faz aqui altera as ligas e as competições originais do jogo.", {x, kSide.y + kSide.height - 244, w, 56},
                ts(Face::Body, 18, theme::textMuted), 1.25f);
    if (widgets::button(wid("se.save"), {kSide.x + 16, kSide.y + kSide.height - 172, kSide.width - 32, 68}, "Salvar cenário",
                        {widgets::Style::Primary, Icon::Save, true, {}, 26}))
      save(app);
    const std::string why = problems_.empty() ? std::string() : "O cenário tem pendências: " + problems_.front();
    if (widgets::button(wid("se.career"), {kSide.x + 16, kSide.y + kSide.height - 88, kSide.width - 32, 68}, "Começar carreira",
                        {widgets::Style::Secondary, Icon::Briefcase, problems_.empty(), why, 24}))
      startCareer(app);
  }

  void startCareer(App& app) {
    if ((dirty_ || isNew_) && !save(app)) return;
    app.push(makeNewCareerScreen(0, {}, s_.id));
  }

  ScenarioStart start_;
  std::string id_;
  int tab_ = 0;
  bool loaded_ = false, isNew_ = false, dirty_ = false;
  std::string loadError_;
  Scenario s_;
  std::vector<std::string> problems_;
  std::set<std::string> knownCustom_;
  std::string creatingFor_;
  std::map<std::string, int> overall_;
  std::vector<size_t> countryOrder_;
  std::vector<const Stadium*> stadiums_;
  std::vector<scenario::Calendar> calendars_;
  int leagueSub_ = 0, cupSub_ = 0, importLeague_ = 0, importCup_ = 0;
  int clubLeague_ = 0, source_ = 0, srcLeague_ = 0, guestSource_ = 0;
  widgets::ListState structList_, leagueList_, tieList_, inLeague_, avail_, cupList_, cupTie_, guestList_;
};

}  // namespace

std::unique_ptr<Screen> makeScenarioEditorScreen(ScenarioStart start, const std::string& id, int tab) {
  return std::make_unique<ScenarioEditorScreen>(start, id, tab);
}

}  // namespace rsf
