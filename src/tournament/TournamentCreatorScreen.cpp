// The tournament creator (official Etapa 3, item 3.2): a model (one of the
// game's competitions) or a blank tournament; its name, colours and trophy
// (three 3D models); its format and rules; its clubs (by league, one by one,
// the clubs made by the player, mixed); the clubs the player controls and
// the final's stadium. "Criar torneio" draws it and opens its hub; it stays
// disabled, with the reason, while the rules do not fit the clubs.
#include <algorithm>
#include <cmath>
#include <map>

#include "app/App.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "customization/ColorPicker.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "render/PreviewStage.hpp"
#include "tournament/Tournament.hpp"
#include "tournament/TournamentScreens.hpp"
#include "ui/Widgets.hpp"

namespace rsf {

namespace {

constexpr Rectangle kContent{64, 240, 1312, 760};
constexpr Rectangle kSide{1400, 160, 456, 840};

const comp::TieBreak kAllTieBreaks[] = {comp::TieBreak::GoalDifference, comp::TieBreak::GoalsFor, comp::TieBreak::Wins,
                                        comp::TieBreak::HeadToHead, comp::TieBreak::AwayGoals};

class TournamentCreatorScreen : public Screen {
 public:
  TournamentCreatorScreen(std::string presetKey, int tab) : startKey_(std::move(presetKey)), tab_(std::clamp(tab, 0, 4)) {}
  const char* name() const override { return "tournament-creator"; }
  Backdrop backdrop() const override { return Backdrop::Hub; }

  void onEnter(App& app) override {
    if (loaded_) return;
    loaded_ = true;
    presets_ = tournament::presets(app.db());
    comp_ = tournament::blank();
    for (const auto& p : presets_)
      if (p.key == startKey_) apply(app, p, false);
    for (const Stadium* s : app.db().stadiums())
      if (s && s->capacity > 0) stadiums_.push_back(s);
    std::stable_sort(stadiums_.begin(), stadiums_.end(), [](const Stadium* a, const Stadium* b) { return a->capacity > b->capacity; });
    dirty_ = false;
  }
  void onLeave(App&) override { stage_.shutdown(); }

  // (screenshot tour) "tab" switches the tab; "preset" applies the n-th model
  bool tourCommand(std::string_view name, int value) override {
    if (name == "tab") {
      tab_ = std::clamp(value, 0, 4);
      return true;
    }
    if (name == "preset" || name == "source") {
      tour_.push_back({std::string(name), value});
      return true;
    }
    return false;
  }

  void drawWorld(App& app) override {
    stage_.setTrophy(comp_.trophy, theme::fromRgb(comp_.primary), theme::fromRgb(comp_.secondary));
    if (!stage_.hasTrophy()) return;
    const float h = stage_.trophyHeight();
    const float size = std::max(h, stage_.trophyRadius() * 2.0f * 1.0f);
    const float yaw = std::fmod(app.time() * 24.0f, 360.0f);
    if (stage_.begin(848, 780, {0, h * 0.5f, 0}, size * 2.45f, 20.0f, 9.0f, Color{0, 0, 0, 0}, Color{0, 0, 0, 0})) {
      stage_.drawTrophy(yaw, yaw * DEG2RAD * 0.3f);
      stage_.end();
    }
  }

  void frame(App& app) override {
    Ui& u = ui();
    for (const auto& [name, value] : tour_) {
      const int n = static_cast<int>(presets_.size());
      const int i = value < 0 ? n + value : value;  // -1: the last model
      if (name == "preset" && i >= 0 && i < n) apply(app, presets_[static_cast<size_t>(i)], false);
      if (name == "source") source_ = value;
    }
    tour_.clear();
    const std::string why = tournament::problem(app.db(), comp_, human_);
    widgets::header("Criar torneio", "Modelo, identidade, formato, regras e participantes",
                    why.empty() ? "Pronto para criar" : "Faltam ajustes");
    static const std::vector<std::string> kTabs{"Modelo", "Identidade", "Formato e regras", "Participantes", "Controle e final"};
    widgets::tabs(wid("tc.tabs"), {kContent.x, 160, kContent.width, 64}, kTabs, tab_);
    switch (tab_) {
      case 0: modelTab(app); break;
      case 1: identityTab(app); break;
      case 2: rulesTab(app); break;
      case 3: clubsTab(app); break;
      default: controlTab(app); break;
    }
    sidePanel(app, why);

    widgets::hintBar({{Action::Confirm, "Selecionar"}, {Action::PrevTab, "Aba anterior"}, {Action::NextTab, "Próxima aba"},
                      {Action::Back, "Voltar"}});
    if (u.interactive() && !widgets::isEditingText() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      if (!dirty_) {
        app.pop();
      } else {
        App* a = &app;
        app.confirm("Descartar o torneio?", "As escolhas feitas neste torneio ainda não criado serão perdidas.", "Descartar",
                    [a]() { a->pop(); }, true);
      }
    }
  }

 private:
  // ---------------------------------------------------------------------------
  // The model
  // ---------------------------------------------------------------------------
  void apply(App& app, const tournament::Preset& p, bool notify) {
    comp_ = p.comp;
    presetKey_ = p.key;
    human_.clear();
    overall_.clear();
    sortClubs(app);
    dirty_ = true;
    if (notify) app.toast("Modelo aplicado: " + p.title + ". Ajuste nas outras abas ou crie o torneio.", ToastKind::Success);
  }

  void modelTab(App& app) {
    widgets::panel(kContent);
    widgets::sectionTitle({kContent.x + 24, kContent.y + 16, kContent.width - 48, 44}, "Ponto de partida",
                          "As competições do jogo com os seus formatos, ou um torneio em branco");
    Rectangle listR{kContent.x + 16, kContent.y + 72, kContent.width - 32, kContent.height - 88};
    const int n = static_cast<int>(presets_.size()) + 1;
    WidgetId id = wid("tc.models");
    ui().setDefaultFocus(id);
    auto res = widgets::list(id, listR, n, 96, modelList_, [&](int i, Rectangle row, bool selected, bool focused) {
      const bool hot = selected && focused;
      const bool blank = i == 0;
      const tournament::Preset* p = blank ? nullptr : &presets_[static_cast<size_t>(i - 1)];
      const bool current = blank ? presetKey_.empty() : presetKey_ == p->key;
      Rectangle b{row.x, row.y + 3, row.width, row.height - 6};
      draw::rounded(b, 8, hot ? theme::lime : (selected ? theme::panelLighter : theme::rowAlt));
      const Color text = hot ? theme::textOnLime : theme::text;
      const Color soft = hot ? Color{30, 40, 20, 255} : theme::textSoft;
      // the competition's colours and its kind
      Rectangle sw{b.x + 16, b.y + 14, b.height - 28, b.height - 28};
      if (blank) {
        draw::rounded(sw, 10, hot ? Color{60, 70, 30, 255} : theme::panelLight);
        drawIcon(Icon::Plus, draw::shrink(sw, 14), hot ? theme::textOnLime : theme::textSoft);
      } else {
        draw::rounded(sw, 10, theme::fromRgb(p->comp.primary));
        draw::rounded({sw.x, sw.y + sw.height * 0.62f, sw.width, sw.height * 0.38f}, 8, theme::fromRgb(p->comp.secondary));
        drawIcon(Icon::Trophy, draw::shrink(sw, 16), WHITE);
      }
      const float tx = sw.x + sw.width + 18, tw = b.x + b.width - tx - 190;
      drawTextBox(blank ? std::string("Torneio em branco") : p->title, {tx, b.y + 8, tw, 40}, ts(Face::Heading, 28, text), HAlign::Left,
                  VAlign::Middle, 18);
      drawTextBox(blank ? std::string("Defina tudo: nome, troféu, formato, regras e participantes.") : p->description,
                  {tx, b.y + 46, tw, 34}, ts(Face::Body, 21, soft), HAlign::Left, VAlign::Middle, 14);
      if (current)
        widgets::badge({b.x + b.width - 170, b.y + (b.height - 32) / 2, 150, 32}, "Em uso", hot ? theme::textOnLime : theme::glowBlue,
                       hot ? theme::lime : WHITE);
    });
    if (res.activated == 0) {
      comp_ = tournament::blank();
      presetKey_.clear();
      human_.clear();
      dirty_ = true;
      app.toast("Torneio em branco: dê um nome e escolha os participantes.", ToastKind::Info);
      tab_ = 1;
    } else if (res.activated > 0) {
      apply(app, presets_[static_cast<size_t>(res.activated - 1)], true);
    }
  }

  // ---------------------------------------------------------------------------
  // The identity
  // ---------------------------------------------------------------------------
  void identityTab(App& app) {
    widgets::panel(kContent);
    const float x = kContent.x + 32, w = 820;
    float y = kContent.y + 28;
    auto label = [&](const char* t) {
      drawTextBox(t, {x, y, w, 30}, ts(Face::Label, 21, theme::textSoft), HAlign::Left);
      y += 34;
    };
    label("NOME DO TORNEIO");
    WidgetId nameId = wid("tc.name");
    ui().setDefaultFocus(nameId);
    const std::string before = comp_.name + "|" + comp_.shortName;
    widgets::textField(nameId, {x, y, w, 64}, comp_.name, "Ex.: Copa dos Amigos", 48);
    y += 84;
    label("NOME CURTO (TABELAS E PLACAR)");
    widgets::textField(wid("tc.short"), {x, y, 520, 64}, comp_.shortName, "Igual ao nome", 24);
    if (before != comp_.name + "|" + comp_.shortName) dirty_ = true;
    y += 92;
    label("CORES DA COMPETIÇÃO");
    const float half = (w - 16) / 2;
    if (colorField(wid("tc.primary"), {x, y, half, 64}, "Cor principal", comp_.primary)) openColor(app, "Cor principal", &comp_.primary);
    if (colorField(wid("tc.secondary"), {x + half + 16, y, half, 64}, "Cor secundária", comp_.secondary))
      openColor(app, "Cor secundária", &comp_.secondary);
    y += 92;
    label("TROFÉU");
    const int d = widgets::selector(wid("tc.trophy"), {x, y, w, 64}, "Modelo",
                                    str::fmt("%d. %s", comp_.trophy + 1, render::trophyModelName(comp_.trophy)));
    if (d != 0) {
      comp_.trophy = (comp_.trophy + d + render::kTrophyModels) % render::kTrophyModels;
      dirty_ = true;
    }
    y += 76;
    drawWrapped(render::trophyModelDescription(comp_.trophy), {x, y, w, 30}, ts(Face::Body, 22, theme::textSoft), 1.2f);
    y += 54;
    drawWrapped("As cores aparecem nas fitas e na faixa da base do troféu, no cabeçalho do torneio e na tela do campeão. "
                "O troféu gira na prévia ao lado.",
                {x, y, w, 80}, ts(Face::Body, 20, theme::textMuted), 1.25f);
  }

  void openColor(App& app, const char* title, Rgb* target) {
    bool* dirty = &dirty_;
    app.openDialog(makeColorPicker(title, *target, [target, dirty](Rgb c) {
      *target = c;
      *dirty = true;
    }, {comp_.primary, comp_.secondary}));
  }

  // ---------------------------------------------------------------------------
  // The format and the rules
  // ---------------------------------------------------------------------------
  void rulesTab(App& app) {
    (void)app;
    widgets::panel(kContent);
    comp::Rules& r = comp_.rules;
    const int n = static_cast<int>(comp_.clubs.size());
    const float x = kContent.x + 28, w = 640;
    float y = kContent.y + 24;
    const float step = 72;
    auto sel = [&](const char* key, const std::string& label, const std::string& value, bool enabled = true) {
      const int d = widgets::selector(wid(key), {x, y, w, 60}, label, value, enabled);
      y += step;
      if (d != 0) dirty_ = true;
      return d;
    };
    auto legs = [](int l) { return std::string(l >= 2 ? "Ida e volta" : "Jogo único"); };
    WidgetId first = wid("tc.format");
    ui().setDefaultFocus(first);
    if (const int d = sel("tc.format", "Formato", comp::formatName(r.format))) {
      static const comp::Format order[] = {comp::Format::League, comp::Format::Knockout, comp::Format::GroupsKnockout};
      int i = 0;
      for (int k = 0; k < 3; ++k)
        if (order[k] == r.format) i = k;
      r.format = order[(i + d + 3) % 3];
      fitRules();
    }
    const bool league = r.format == comp::Format::League, groups = r.format == comp::Format::GroupsKnockout;
    const bool knockout = r.format != comp::Format::League;
    if (league || groups) {
      if (sel("tc.legs", groups ? "Fase de grupos" : "Turnos", r.legs >= 2 ? "Turno e returno" : "Turno único")) r.legs = r.legs >= 2 ? 1 : 2;
    }
    if (groups) {
      const int maxGroups = std::max(1, std::min(32, n / 2));
      if (const int d = sel("tc.groups", "Grupos", std::to_string(r.groups))) {
        r.groups = std::clamp(r.groups + d, 1, maxGroups);
        fitRules();
      }
      if (const int d = sel("tc.qual", "Classificados por grupo", std::to_string(r.qualifiers))) {
        r.qualifiers = std::max(1, r.qualifiers + d);
        fitRules();
      }
    }
    if (knockout) {
      if (sel("tc.kolegs", "Mata-mata", legs(r.knockoutLegs))) r.knockoutLegs = r.knockoutLegs >= 2 ? 1 : 2;
      if (sel("tc.final", "Final", legs(r.finalLegs))) r.finalLegs = r.finalLegs >= 2 ? 1 : 2;
      if (widgets::toggle(wid("tc.away"), {x, y, w, 60}, "Gol fora de casa desempata", r.awayGoals)) dirty_ = true;
      y += step;
      if (widgets::toggle(wid("tc.extra"), {x, y, w, 60}, "Prorrogação antes dos pênaltis", r.extraTime)) dirty_ = true;
      y += step;
    }
    if (league || groups) {
      if (const int d = sel("tc.win", "Pontos por vitória", std::to_string(r.pointsWin))) r.pointsWin = std::clamp(r.pointsWin + d, 2, 3);
      if (league && y + step <= kContent.y + kContent.height - 120) {
        const int half = std::max(0, n / 2);
        if (const int d = sel("tc.up", "Zona azul (vagas)", std::to_string(r.promoted))) r.promoted = std::clamp(r.promoted + d, 0, half);
        if (const int d = sel("tc.down", "Zona vermelha (rebaixamento)", std::to_string(r.relegated)))
          r.relegated = std::clamp(r.relegated + d, 0, half);
      }
    }
    // the criteria of the tables
    const float rx = kContent.x + 700, rw = kContent.width - 700 - 28;
    if (league || groups) tieBreakEditor({rx, kContent.y + 24, rw, 470});
    else
      drawWrapped("No mata-mata, um confronto empatado se decide " +
                      std::string(r.extraTime ? "na prorrogação e, se continuar empatado, nos pênaltis." : "direto nos pênaltis.") +
                      (r.awayGoals ? " Em ida e volta, o gol fora de casa desempata antes." : ""),
                  {rx, kContent.y + 30, rw, 160}, ts(Face::Body, 22, theme::textSoft), 1.3f);
    // the format in a sentence, or what is wrong
    const std::string bad = comp::validate(r, n);
    Rectangle box{rx, kContent.y + kContent.height - 230, rw, 200};
    draw::rounded(box, 10, Color{12, 16, 30, 220});
    drawTextBox(bad.empty() ? "RESUMO" : "AJUSTE NECESSÁRIO", {box.x + 18, box.y + 12, box.width - 36, 30},
                ts(Face::Heading, 22, bad.empty() ? theme::limeText : theme::warning), HAlign::Left);
    std::string body = n < 2 ? std::string("Escolha os participantes na aba Participantes.") : bad.empty() ? tournament::formatSummary(r, n) : bad;
    drawWrapped(body, {box.x + 18, box.y + 50, box.width - 36, box.height - 60}, ts(Face::Body, 22, theme::text), 1.3f);
  }

  // keeps the groups and the qualifiers inside what the clubs allow
  void fitRules() {
    comp::Rules& r = comp_.rules;
    const int n = static_cast<int>(comp_.clubs.size());
    if (r.format != comp::Format::GroupsKnockout || n < 4) return;
    r.groups = std::clamp(r.groups, 1, std::max(1, std::min(32, n / 2)));
    const int smallest = n / r.groups;
    r.qualifiers = std::clamp(r.qualifiers, 1, std::max(1, smallest - 1));
  }

  void tieBreakEditor(Rectangle r) {
    comp::Rules& rules = comp_.rules;
    drawTextBox("CRITÉRIOS DE DESEMPATE (EM ORDEM)", {r.x, r.y, r.width, 30}, ts(Face::Label, 21, theme::textSoft), HAlign::Left);
    // the rows: the criteria used, in order, then the others; the draw of lots last
    std::vector<comp::TieBreak> used;
    for (comp::TieBreak t : rules.tieBreaks)
      if (t != comp::TieBreak::Lots) used.push_back(t);
    std::vector<comp::TieBreak> rows = used;
    for (comp::TieBreak t : kAllTieBreaks)
      if (std::find(used.begin(), used.end(), t) == used.end()) rows.push_back(t);
    Rectangle listR{r.x, r.y + 38, r.width, 6 * 52.0f};
    WidgetId id = wid("tc.tiebreaks");
    auto res = widgets::list(id, listR, static_cast<int>(rows.size()) + 1, 52, tieList_, [&](int i, Rectangle row, bool selected, bool focused) {
      const bool hot = selected && focused;
      const bool lots = i == static_cast<int>(rows.size());
      const comp::TieBreak t = lots ? comp::TieBreak::Lots : rows[static_cast<size_t>(i)];
      const bool on = lots || i < static_cast<int>(used.size());
      draw::rect({row.x, row.y + 1, row.width, row.height - 2}, hot ? theme::lime : (i % 2 ? theme::rowAlt : Color{22, 28, 44, 200}));
      const Color text = hot ? theme::textOnLime : (on ? theme::text : theme::textMuted);
      drawTextBox(on ? std::to_string(lots ? static_cast<int>(used.size()) + 1 : i + 1) + "º" : "—", {row.x + 8, row.y, 56, row.height},
                  ts(Face::Heading, 22, text), HAlign::Center);
      drawTextBox(comp::tieBreakName(t), {row.x + 70, row.y, row.width - 230, row.height}, ts(Face::BodySemi, 22, text), HAlign::Left);
      drawTextBox(lots ? "sempre o último" : (on ? "em uso" : "fora"), {row.x + row.width - 170, row.y, 160, row.height},
                  ts(Face::Body, 19, hot ? theme::textOnLime : theme::textMuted), HAlign::Right);
    });
    const int sel = tieList_.selected;
    const bool isLots = sel >= static_cast<int>(rows.size());
    auto store = [&](std::vector<comp::TieBreak> list) {
      list.push_back(comp::TieBreak::Lots);
      rules.tieBreaks = std::move(list);
      dirty_ = true;
    };
    // Enter: in or out
    if (res.activated >= 0 && !isLots) {
      const comp::TieBreak t = rows[static_cast<size_t>(res.activated)];
      std::vector<comp::TieBreak> next = used;
      auto it = std::find(next.begin(), next.end(), t);
      if (it != next.end()) next.erase(it);
      else next.push_back(t);
      store(next);
    }
    const float by = listR.y + listR.height + 14, bw = (r.width - 16) / 2;
    const bool canUp = !isLots && sel > 0 && sel < static_cast<int>(used.size());
    const bool canDown = !isLots && sel + 1 < static_cast<int>(used.size());
    if (widgets::button(wid("tc.tb.up"), {r.x, by, bw, 56}, "Subir", {widgets::Style::Secondary, Icon::ChevronUp, canUp,
                                                                       "Escolha um critério em uso que não seja o primeiro.", 22})) {
      std::vector<comp::TieBreak> next = used;
      std::swap(next[static_cast<size_t>(sel)], next[static_cast<size_t>(sel - 1)]);
      store(next);
      tieList_.selected = sel - 1;
    }
    if (widgets::button(wid("tc.tb.down"), {r.x + bw + 16, by, bw, 56}, "Descer",
                        {widgets::Style::Secondary, Icon::ChevronDown, canDown, "Escolha um critério em uso que não seja o último.", 22})) {
      std::vector<comp::TieBreak> next = used;
      std::swap(next[static_cast<size_t>(sel)], next[static_cast<size_t>(sel + 1)]);
      store(next);
      tieList_.selected = sel + 1;
    }
    drawWrapped("Enter liga ou desliga um critério. Os pontos vêm sempre primeiro; o sorteio decide o que nada mais separar.",
                {r.x, by + 66, r.width, 56}, ts(Face::Body, 19, theme::textMuted), 1.25f);
  }

  // ---------------------------------------------------------------------------
  // The clubs
  // ---------------------------------------------------------------------------
  int overallOf(App& app, const std::string& id) {
    auto it = overall_.find(id);
    if (it != overall_.end()) return it->second;
    return overall_[id] = tournament::clubOverall(app.db(), id);
  }

  void sortClubs(App& app) {
    for (const std::string& id : comp_.clubs) overallOf(app, id);
    std::stable_sort(comp_.clubs.begin(), comp_.clubs.end(), [&](const std::string& a, const std::string& b) {
      const int oa = overall_[a], ob = overall_[b];
      if (oa != ob) return oa > ob;
      const Club* ca = app.db().club(a);
      const Club* cb = app.db().club(b);
      return (ca ? ca->name : a) < (cb ? cb->name : b);
    });
    human_.erase(std::remove_if(human_.begin(), human_.end(),
                                [&](const std::string& h) { return std::find(comp_.clubs.begin(), comp_.clubs.end(), h) == comp_.clubs.end(); }),
                 human_.end());
    fitRules();
  }

  bool inTournament(const std::string& id) const { return std::find(comp_.clubs.begin(), comp_.clubs.end(), id) != comp_.clubs.end(); }

  // the clubs of the chosen source: all, a league, the player's, without a league
  std::vector<const Club*> sourceClubs(App& app, std::string* label) {
    const auto& leagues = app.db().leagues();
    const int sources = static_cast<int>(leagues.size()) + 3;
    source_ = (source_ % sources + sources) % sources;
    std::vector<const Club*> out;
    if (source_ == 0) {
      *label = "Todos os clubes";
      out = app.db().allClubs();
    } else if (source_ <= static_cast<int>(leagues.size())) {
      const League& l = leagues[static_cast<size_t>(source_ - 1)];
      *label = l.name;
      for (const std::string& id : l.clubs)
        if (const Club* c = app.db().club(id)) out.push_back(c);
      std::sort(out.begin(), out.end(), [](const Club* a, const Club* b) { return a->name < b->name; });
    } else if (source_ == static_cast<int>(leagues.size()) + 1) {
      *label = "Clubes criados por você";
      out = app.db().customClubs();
    } else {
      *label = "Clubes sem liga";
      for (const Club* c : app.db().allClubs())
        if (c->leagueId.empty() && !c->custom) out.push_back(c);
    }
    return out;
  }

  void clubRow(App& app, const Club& c, Rectangle row, bool hot, int seed, bool marked, const char* markText) {
    draw::rect({row.x, row.y + 1, row.width, row.height - 2}, hot ? theme::lime : Color{22, 28, 44, 200});
    const Color text = hot ? theme::textOnLime : theme::text;
    const Color soft = hot ? Color{30, 40, 20, 255} : theme::textSoft;
    float x = row.x + 10;
    if (seed > 0) {
      drawTextBox(std::to_string(seed), {x, row.y, 40, row.height}, ts(Face::Heading, 20, soft), HAlign::Center);
      x += 46;
    }
    const float cs = row.height - 14;
    drawClubCrest(c, {x, row.y + 7, cs, cs});
    x += cs + 12;
    const float right = 190;
    drawTextBox(c.name, {x, row.y + 2, row.x + row.width - right - x, row.height * 0.56f}, ts(Face::BodySemi, 22, text), HAlign::Left,
                VAlign::Middle, 14);
    std::string sub;
    if (c.custom) sub = "Criado por você";
    else if (const League* l = app.db().league(c.leagueId)) sub = l->shortName.empty() ? l->name : l->shortName;
    else sub = "Sem liga";
    const size_t players = app.db().squad(c.id).size();
    if (players < 11) sub += str::fmt("  •  %zu jogadores (mínimo 11)", players);
    drawTextBox(sub, {x, row.y + row.height * 0.52f, row.x + row.width - right - x, row.height * 0.44f},
                ts(Face::Body, 17, players < 11 && !hot ? theme::warning : soft), HAlign::Left, VAlign::Middle, 12);
    widgets::ratingPill({row.x + row.width - right + 8, row.y + (row.height - 34) / 2, 60, 34}, overallOf(app, c.id));
    if (marked)
      widgets::badge({row.x + row.width - 112, row.y + (row.height - 28) / 2, 102, 28}, markText, hot ? theme::textOnLime : theme::glowBlue,
                     hot ? theme::lime : WHITE);
  }

  void clubsTab(App& app) {
    Rectangle left{kContent.x, kContent.y, 640, kContent.height};
    Rectangle right{kContent.x + 656, kContent.y, kContent.width - 656, kContent.height};
    widgets::panel(left);
    widgets::panel(right);
    std::string label;
    const std::vector<const Club*> clubs = sourceClubs(app, &label);
    widgets::sectionTitle({left.x + 20, left.y + 14, left.width - 40, 40}, "Clubes disponíveis", str::fmt("%zu", clubs.size()));
    if (const int d = widgets::selector(wid("tc.source"), {left.x + 16, left.y + 62, left.width - 32, 56}, "Origem", label)) {
      source_ += d;
      availList_ = {};
    }
    Rectangle listL{left.x + 16, left.y + 128, left.width - 32, left.height - 128 - 84};
    WidgetId availId = wid("tc.avail");
    ui().setDefaultFocus(availId);
    auto resA = widgets::list(availId, listL, static_cast<int>(clubs.size()), 62, availList_, [&](int i, Rectangle row, bool selected, bool focused) {
      const Club& c = *clubs[static_cast<size_t>(i)];
      clubRow(app, c, row, selected && focused, 0, inTournament(c.id), "No torneio");
    });
    if (resA.activated >= 0) {
      const std::string id = clubs[static_cast<size_t>(resA.activated)]->id;
      if (inTournament(id)) comp_.clubs.erase(std::find(comp_.clubs.begin(), comp_.clubs.end(), id));
      else comp_.clubs.push_back(id);
      sortClubs(app);
      dirty_ = true;
    }
    int missing = 0;
    for (const Club* c : clubs) missing += inTournament(c->id) ? 0 : 1;
    if (widgets::button(wid("tc.addall"), {left.x + 16, left.y + left.height - 72, left.width - 32, 56},
                        str::fmt("Adicionar todos desta lista (%d)", missing),
                        {widgets::Style::Secondary, Icon::Plus, missing > 0, "Todos os clubes desta lista já estão no torneio.", 22})) {
      for (const Club* c : clubs)
        if (!inTournament(c->id)) comp_.clubs.push_back(c->id);
      sortClubs(app);
      dirty_ = true;
    }

    widgets::sectionTitle({right.x + 20, right.y + 14, right.width - 40, 40}, "Participantes", str::fmt("%zu clubes", comp_.clubs.size()));
    drawTextBox("Ordem de força dos elencos: os primeiros são os cabeças de chave do sorteio.",
                {right.x + 20, right.y + 62, right.width - 40, 50}, ts(Face::Body, 19, theme::textMuted), HAlign::Left, VAlign::Middle, 13);
    Rectangle listR{right.x + 16, right.y + 128, right.width - 32, right.height - 128 - 84};
    if (comp_.clubs.empty()) {
      drawWrapped("Nenhum participante. Escolha clubes na lista ao lado (Enter adiciona ou retira) ou adicione uma liga inteira.",
                  draw::shrink(listR, 24), ts(Face::Body, 22, theme::textSoft), 1.3f);
    } else {
      auto resP = widgets::list(wid("tc.parts"), listR, static_cast<int>(comp_.clubs.size()), 62, partList_,
                                [&](int i, Rectangle row, bool selected, bool focused) {
                                  const Club* c = app.db().club(comp_.clubs[static_cast<size_t>(i)]);
                                  if (c) clubRow(app, *c, row, selected && focused, i + 1, false, "");
                                });
      if (resP.activated >= 0) {
        comp_.clubs.erase(comp_.clubs.begin() + resP.activated);
        sortClubs(app);
        dirty_ = true;
      }
    }
    if (widgets::button(wid("tc.clear"), {right.x + 16, right.y + right.height - 72, right.width - 32, 56}, "Remover todos",
                        {widgets::Style::Ghost, Icon::Trash, !comp_.clubs.empty(), "O torneio não tem participantes.", 22})) {
      comp_.clubs.clear();
      sortClubs(app);
      dirty_ = true;
    }
  }

  // ---------------------------------------------------------------------------
  // The clubs the player controls and the final
  // ---------------------------------------------------------------------------
  void controlTab(App& app) {
    Rectangle left{kContent.x, kContent.y, 640, kContent.height};
    Rectangle right{kContent.x + 656, kContent.y, kContent.width - 656, kContent.height};
    widgets::panel(left);
    widgets::panel(right);
    widgets::sectionTitle({left.x + 20, left.y + 14, left.width - 40, 40}, "Clubes controlados por você", str::fmt("%zu", human_.size()));
    Rectangle listL{left.x + 16, left.y + 70, left.width - 32, left.height - 70 - 96};
    WidgetId humanId = wid("tc.human");
    ui().setDefaultFocus(humanId);
    if (comp_.clubs.empty()) {
      drawWrapped("Escolha os participantes primeiro.", draw::shrink(listL, 24), ts(Face::Body, 22, theme::textSoft), 1.3f);
    } else {
      auto res = widgets::list(humanId, listL, static_cast<int>(comp_.clubs.size()), 62, humanList_, [&](int i, Rectangle row, bool selected, bool focused) {
        const std::string& id = comp_.clubs[static_cast<size_t>(i)];
        const Club* c = app.db().club(id);
        if (c) clubRow(app, *c, row, selected && focused, 0, std::find(human_.begin(), human_.end(), id) != human_.end(), "Você");
      });
      if (res.activated >= 0) {
        const std::string id = comp_.clubs[static_cast<size_t>(res.activated)];
        auto it = std::find(human_.begin(), human_.end(), id);
        if (it != human_.end()) human_.erase(it);
        else human_.push_back(id);
        dirty_ = true;
      }
    }
    drawWrapped(human_.empty() ? "Nenhum clube marcado: você assiste em 3D ou simula todas as partidas."
                               : "Você joga as partidas dos clubes marcados; as outras você assiste ou simula.",
                {left.x + 20, left.y + left.height - 86, left.width - 40, 70}, ts(Face::Body, 20, theme::textMuted), 1.25f);

    // the final's stadium
    const comp::Rules& r = comp_.rules;
    widgets::sectionTitle({right.x + 20, right.y + 14, right.width - 40, 40}, "Estádio da final");
    Rectangle listR{right.x + 16, right.y + 70, right.width - 32, right.height - 70 - 96};
    if (r.format == comp::Format::League) {
      drawWrapped("Em pontos corridos não há final: o campeão é quem termina a última rodada em primeiro.", draw::shrink(listR, 24),
                  ts(Face::Body, 22, theme::textSoft), 1.3f);
      return;
    }
    if (r.finalLegs >= 2) {
      drawWrapped("A final em ida e volta é disputada nos estádios dos dois finalistas. Para escolher um estádio, mude a final para "
                  "jogo único na aba Formato e regras.",
                  draw::shrink(listR, 24), ts(Face::Body, 22, theme::textSoft), 1.3f);
      return;
    }
    const int count = static_cast<int>(stadiums_.size()) + 1;
    auto res = widgets::list(wid("tc.venue"), listR, count, 62, venueList_, [&](int i, Rectangle row, bool selected, bool focused) {
      const bool hot = selected && focused;
      const Stadium* s = i == 0 ? nullptr : stadiums_[static_cast<size_t>(i - 1)];
      const bool current = s ? comp_.finalVenue == s->id : comp_.finalVenue.empty();
      draw::rect({row.x, row.y + 1, row.width, row.height - 2}, hot ? theme::lime : (i % 2 ? theme::rowAlt : Color{22, 28, 44, 200}));
      const Color text = hot ? theme::textOnLime : theme::text;
      const Color soft = hot ? Color{30, 40, 20, 255} : theme::textSoft;
      drawIcon(s ? Icon::Stadium : Icon::Home, {row.x + 12, row.y + 14, row.height - 28, row.height - 28}, soft);
      const float x = row.x + row.height + 6;
      drawTextBox(s ? s->name : std::string("Estádio do clube mandante"), {x, row.y + 2, row.width - 300, row.height * 0.56f},
                  ts(Face::BodySemi, 22, text), HAlign::Left, VAlign::Middle, 14);
      std::string sub = s ? str::fmt("%s  •  %s lugares", s->city.c_str(), str::thousands(s->capacity).c_str())
                          : std::string("A final no estádio do finalista com melhor posição no chaveamento");
      drawTextBox(sub, {x, row.y + row.height * 0.52f, row.width - 300, row.height * 0.44f}, ts(Face::Body, 17, soft), HAlign::Left,
                  VAlign::Middle, 12);
      if (current)
        widgets::badge({row.x + row.width - 120, row.y + (row.height - 28) / 2, 110, 28}, "Final", hot ? theme::textOnLime : theme::glowBlue,
                       hot ? theme::lime : WHITE);
    });
    if (res.activated >= 0) {
      comp_.finalVenue = res.activated == 0 ? std::string() : stadiums_[static_cast<size_t>(res.activated - 1)]->id;
      dirty_ = true;
    }
  }

  // ---------------------------------------------------------------------------
  // The side: the trophy, the summary, "Criar torneio"
  // ---------------------------------------------------------------------------
  void sidePanel(App& app, const std::string& why) {
    widgets::panel(kSide);
    Rectangle pv{kSide.x + 16, kSide.y + 16, kSide.width - 32, 390};
    // the stage behind the trophy: the competition's colours, softly
    draw::rounded(pv, 10, Color{14, 18, 32, 255});
    DrawRectangleGradientV(static_cast<int>(pv.x), static_cast<int>(pv.y + pv.height * 0.5f), static_cast<int>(pv.width),
                           static_cast<int>(pv.height * 0.5f), Color{0, 0, 0, 0}, theme::fromRgb(comp_.primary, 70));
    if (stage_.hasImage()) render::drawStageTexture(stage_.texture(), pv);
    float y = pv.y + pv.height + 16;
    drawTextBox(comp_.name.empty() ? std::string("Sem nome") : comp_.name, {kSide.x + 20, y, kSide.width - 40, 40},
                ts(Face::Heading, 30, theme::text), HAlign::Left, VAlign::Middle, 18);
    y += 42;
    drawTextBox(std::string(render::trophyModelName(comp_.trophy)) + "  •  " + comp::formatName(comp_.rules.format),
                {kSide.x + 20, y, kSide.width - 40, 30}, ts(Face::BodySemi, 21, theme::limeText), HAlign::Left, VAlign::Middle, 14);
    y += 40;
    const int n = static_cast<int>(comp_.clubs.size());
    std::string summary = str::fmt("%d participante%s", n, n == 1 ? "" : "s");
    if (!human_.empty()) summary += str::fmt("  •  você controla %zu", human_.size());
    drawTextBox(summary, {kSide.x + 20, y, kSide.width - 40, 30}, ts(Face::Body, 21, theme::textSoft), HAlign::Left, VAlign::Middle, 14);
    y += 40;
    Rectangle note{kSide.x + 20, y, kSide.width - 40, kSide.y + kSide.height - 100 - y};
    if (why.empty())
      drawWrapped(tournament::formatSummary(comp_.rules, n) + ".", note, ts(Face::Body, 21, theme::text), 1.3f);
    else
      drawWrapped(why, note, ts(Face::Body, 21, theme::warning), 1.3f);
    if (widgets::button(wid("tc.create"), {kSide.x + 16, kSide.y + kSide.height - 84, kSide.width - 32, 68}, "Criar torneio",
                        {widgets::Style::Primary, Icon::Trophy, why.empty(), why, 26}))
      create(app);
  }

  void create(App& app) {
    TournamentSave t;
    t.preset = presetKey_;
    t.comp = comp_;
    t.humanClubs = human_;
    std::string err;
    if (!tournament::create(app.db(), t, &err)) {
      app.error("Não foi possível criar o torneio", err);
      return;
    }
    if (!app.tournaments().save(t, &err)) {
      app.error("Não foi possível salvar o torneio", err);
      return;
    }
    ui().cue(Cue::Confirm);
    app.toast("Torneio criado: " + t.comp.name + ".", ToastKind::Success);
    app.replace(makeTournamentHubScreen(t.id));
  }

  std::string startKey_;
  bool loaded_ = false;
  std::vector<tournament::Preset> presets_;
  comp::Competition comp_;
  std::string presetKey_;
  std::vector<std::string> human_;
  std::map<std::string, int> overall_;
  std::vector<const Stadium*> stadiums_;
  int tab_ = 0;
  int source_ = 0;
  bool dirty_ = false;
  widgets::ListState modelList_, tieList_, availList_, partList_, humanList_, venueList_;
  render::PreviewStage stage_;
  std::vector<std::pair<std::string, int>> tour_;
};

}  // namespace

std::unique_ptr<Screen> makeTournamentCreatorScreen(const std::string& presetKey, int tab) {
  return std::make_unique<TournamentCreatorScreen>(presetKey, tab);
}

}  // namespace rsf
