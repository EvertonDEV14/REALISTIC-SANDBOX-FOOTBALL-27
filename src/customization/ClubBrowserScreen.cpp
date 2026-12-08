#include <algorithm>

#include "app/App.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "customization/ClubEditorScreen.hpp"
#include "customization/StadiumEditorScreen.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "ui/Widgets.hpp"

namespace rsf {

namespace {

// Browsing scope: every club, one league, or the clubs created in the editor.
struct Scope {
  std::string id;  // "" all, league id, or "@custom"
  std::string label;
};
constexpr const char* kCustomScope = "@custom";

class ClubBrowserScreen : public Screen {
 public:
  const char* name() const override { return "club-browser"; }
  Backdrop backdrop() const override { return Backdrop::Hub; }

  void frame(App& app) override {
    Ui& u = ui();
    Database& db = app.db();
    std::vector<Scope> scopes{{"", "Todas as ligas"}};
    for (const League& l : db.leagues()) scopes.push_back({l.id, l.name});
    scopes.push_back({kCustomScope, "Clubes criados"});
    scope_ = std::clamp(scope_, 0, static_cast<int>(scopes.size()) - 1);

    std::vector<const Club*> pool;
    const std::string& sid = scopes[static_cast<size_t>(scope_)].id;
    if (sid.empty()) pool = db.allClubs();
    else if (sid == kCustomScope) pool = db.customClubs();
    else pool = db.clubsInLeague(sid);
    std::vector<const Club*> shown;
    for (const Club* c : pool)
      if (query_.empty() || utf8::containsFolded(c->name + " " + c->fullName + " " + c->city + " " + c->shortName, query_)) shown.push_back(c);
    size_t created = db.customClubs().size(), edited = 0;
    for (const Club* c : db.allClubs())
      if (!c->custom && db.isModified(c->id)) ++edited;
    widgets::header("Clubes e uniformes", str::fmt("%zu clubes  \xC2\xB7  %zu criados  \xC2\xB7  %zu editados", db.allClubs().size(), created, edited),
                    "Salvo automaticamente em saves/");

    int d = widgets::selector(wid("cb.scope"), {64, 160, 560, 62}, "Liga", scopes[static_cast<size_t>(scope_)].label);
    if (d) {
      scope_ = (scope_ + d + static_cast<int>(scopes.size())) % static_cast<int>(scopes.size());
      list_ = widgets::ListState{};
    }
    widgets::ButtonOpts add;
    add.style = widgets::Style::Primary;
    add.icon = Icon::Plus;
    if (widgets::button(wid("cb.new"), {640, 160, 184, 62}, "Novo", add)) app.push(makeClubEditorScreen({}));
    std::string before = query_;
    widgets::textField(wid("cb.search"), {64, 234, 760, 62}, query_, "Buscar clube ou cidade", 40);
    if (query_ != before) list_ = widgets::ListState{};

    Rectangle listR{64, 312, 760, 688};
    WidgetId listId = wid("cb.list");
    u.setDefaultFocus(listId);
    const Club* sel = nullptr;
    if (shown.empty()) {
      widgets::panel(listR);
      drawWrapped(sid == kCustomScope && query_.empty() ? "Nenhum clube criado ainda. Use \xE2\x80\x9CNovo\xE2\x80\x9D para criar o primeiro."
                                                         : "Nenhum clube encontrado.",
                  draw::shrink(listR, 60), ts(Face::Body, 24, theme::textMuted), 1.35f, HAlign::Center);
    } else {
      list_.selected = std::clamp(list_.selected, 0, static_cast<int>(shown.size()) - 1);
      auto res = widgets::list(listId, listR, static_cast<int>(shown.size()), 86, list_, [&](int i, Rectangle row, bool s, bool foc) {
        const Club* c = shown[static_cast<size_t>(i)];
        draw::rounded({row.x, row.y + 3, row.width, row.height - 6}, 8,
                      s && foc ? Color{255, 255, 255, 22} : (i % 2 ? theme::rowAlt : Color{0, 0, 0, 0}));
        if (s) draw::rect({row.x, row.y + 10, 4, row.height - 20}, theme::lime);
        drawClubCrest(*c, {row.x + 16, row.y + 11, 64, 64});
        drawTextBox(c->name, {row.x + 96, row.y + 8, row.width - 270, 38}, ts(Face::BodySemi, 24, theme::text), HAlign::Left,
                    VAlign::Middle, 16);
        const League* l = app.db().league(c->leagueId);
        std::string sub = (c->city.empty() ? app.db().countryName(c->country) : c->city) + "  \xC2\xB7  " +
                          (l ? l->name : std::string("Fora das ligas"));
        drawTextBox(sub, {row.x + 96, row.y + 46, row.width - 270, 28}, ts(Face::Body, 19, theme::textMuted), HAlign::Left, VAlign::Middle, 14);
        if (c->custom) widgets::badge({row.x + row.width - 156, row.y + 27, 140, 32}, "CRIADO", theme::lime, theme::textOnLime);
        else if (app.db().isModified(c->id))
          widgets::badge({row.x + row.width - 156, row.y + 27, 140, 32}, "EDITADO", theme::cyan, theme::textOnLime);
      });
      sel = shown[static_cast<size_t>(list_.selected)];
      if (res.activated >= 0) app.push(makeClubEditorScreen(shown[static_cast<size_t>(res.activated)]->id));
    }
    card(app, sel);

    widgets::hintBar({{Action::Confirm, "Editar"}, {Action::Back, "Voltar"}});
    if (u.interactive() && !widgets::isEditingText() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      app.pop();
    }
  }

 private:
  void card(App& app, const Club* c) {
    Database& db = app.db();
    Rectangle r{856, 160, 1000, 840};
    widgets::panel(r);
    if (!c) return;
    drawClubCrest(*c, {r.x + 28, r.y + 28, 200, 200});
    float x = r.x + 256, w = r.width - 280;
    drawTextBox(c->name, {x, r.y + 30, w, 58}, ts(Face::Display, 50, theme::text), HAlign::Left, VAlign::Middle, 28);
    drawTextBox(c->fullName.empty() ? c->name : c->fullName, {x, r.y + 92, w, 32}, ts(Face::Body, 22, theme::textSoft), HAlign::Left,
                VAlign::Middle, 16);
    const League* l = db.league(c->leagueId);
    std::string where = (c->city.empty() ? std::string() : c->city + ", ") + db.countryName(c->country);
    drawTextBox(where + "  \xC2\xB7  " + (l ? l->name : std::string("Clube criado no editor")), {x, r.y + 128, w, 30},
                ts(Face::Body, 21, theme::textMuted), HAlign::Left, VAlign::Middle, 14);
    // colours
    draw::rounded({x, r.y + 172, 56, 40}, 6, theme::fromRgb(c->primary));
    draw::rounded({x + 66, r.y + 172, 56, 40}, 6, theme::fromRgb(c->secondary));
    draw::roundedOutline({x, r.y + 172, 122, 40}, 6, 1, Color{255, 255, 255, 50});
    if (!c->shortName.empty())
      drawTextBox(utf8::upper(c->shortName), {x + 140, r.y + 172, 200, 40}, ts(Face::Heading, 30, theme::textSoft), HAlign::Left);

    // kits
    float ky = r.y + 250;
    widgets::sectionTitle({r.x + 28, ky, r.width - 56, 40}, "Uniformes", str::fmt("%zu", c->kits.size()));
    size_t n = std::min<size_t>(c->kits.size(), 5);
    float kw = (r.width - 56) / 5.0f;
    for (size_t i = 0; i < n; ++i) {
      const Kit& k = c->kits[i];
      Rectangle kr{r.x + 28 + kw * static_cast<float>(i), ky + 50, kw - 12, 230};
      draw::rounded(kr, 8, Color{0, 0, 0, 60});
      drawKitFull(k, {kr.x + 14, kr.y + 8, kr.width - 28, kr.height - 46});
      drawTextBox(k.name, {kr.x + 6, kr.y + kr.height - 36, kr.width - 12, 30}, ts(Face::Label, 18, theme::textSoft), HAlign::Center,
                  VAlign::Middle, 12);
    }
    // stadium, squad, sounds, supporters
    float y = ky + 300;
    const Stadium* st = db.stadium(c->stadiumId);
    auto line = [&](Icon icon, const std::string& text, Color col) {
      drawIcon(icon, {r.x + 28, y + 6, 30, 30}, theme::textMuted);
      drawTextBox(text, {r.x + 72, y, r.width - 100, 42}, ts(Face::Body, 22, col), HAlign::Left, VAlign::Middle, 15);
      y += 48;
    };
    line(Icon::Stadium, st ? st->name + "  \xC2\xB7  " + stadiumSummary(*st) : std::string("Sem estádio próprio (estádio padrão de 30.000 lugares)"),
         theme::textSoft);
    size_t players = db.squad(c->id).size();
    line(Icon::Users, players >= 11 ? str::fmt("Elenco: %zu jogadores", players)
                                    : str::fmt("Elenco: %zu jogadores (partidas exigem pelo menos 11)", players),
         players >= 11 ? theme::textSoft : theme::warning);
    std::vector<std::string> sounds;
    if (!c->audio.anthem.empty()) sounds.push_back("hino");
    if (!c->audio.chant.empty()) sounds.push_back("canto da torcida");
    if (!c->audio.goal.empty()) sounds.push_back("som de gol");
    line(Icon::Music, sounds.empty() ? std::string("Sons do jogo (nenhum som próprio)") : "Sons próprios: " + str::join(sounds, ", "),
         theme::textSoft);
    const CrowdLook& cl = c->matchday.crowd;
    size_t nb = c->matchday.banners.size();
    std::string bannersText = nb == 0 ? std::string("faixas automáticas") : nb == 1 ? std::string("1 faixa") : str::fmt("%zu faixas", nb);
    line(Icon::Flag,
         str::fmt("Torcida: %d%% com as cores do clube  \xC2\xB7  bandeira: %s  \xC2\xB7  ", static_cast<int>(std::lround(cl.clubShare * 100)),
                  utf8::lower(flagPatternLabel(c->matchday.flagPattern)).c_str()) +
             bannersText,
         theme::textSoft);

    // actions
    float by = r.y + r.height - 88;
    widgets::ButtonOpts edit;
    edit.style = widgets::Style::Primary;
    edit.icon = Icon::Edit;
    if (widgets::button(wid("cb.edit"), {r.x + 28, by, 300, 64}, "Editar clube", edit)) app.push(makeClubEditorScreen(c->id));
    std::string id = c->id, nm = c->name;
    if (c->custom) {
      widgets::ButtonOpts del;
      del.style = widgets::Style::Danger;
      del.icon = Icon::Trash;
      if (widgets::button(wid("cb.delete"), {r.x + 344, by, 260, 64}, "Excluir", del))
        app.confirm("Excluir clube", "\xE2\x80\x9C" + nm + "\xE2\x80\x9D e o elenco dele serão excluídos. Um estádio criado só para ele também é excluído.",
                    "Excluir", [&app, id] {
                      std::string err;
                      if (!app.db().deleteCustomClub(id, &err)) app.toast("Não foi possível excluir: " + err, ToastKind::Error);
                      else app.toast("Clube excluído.", ToastKind::Success);
                    }, true);
    } else {
      widgets::ButtonOpts res;
      res.icon = Icon::Refresh;
      res.enabled = db.isModified(c->id);
      res.disabledReason = "Este clube não foi alterado.";
      if (widgets::button(wid("cb.restore"), {r.x + 344, by, 340, 64}, "Restaurar original", res))
        app.confirm("Restaurar original", "As alterações salvas de \xE2\x80\x9C" + nm + "\xE2\x80\x9D (clube, uniformes, torcida, sons e elenco) "
                    "serão descartadas e os dados originais voltam a valer.",
                    "Restaurar", [&app, id] {
                      std::string err;
                      if (!app.db().restoreClub(id, &err)) app.toast("Não foi possível restaurar: " + err, ToastKind::Error);
                      else app.toast("Dados originais restaurados.", ToastKind::Success);
                    }, true);
    }
  }

  int scope_ = 0;
  std::string query_;
  widgets::ListState list_;
};

}  // namespace

std::unique_ptr<Screen> makeClubBrowserScreen() { return std::make_unique<ClubBrowserScreen>(); }

}  // namespace rsf
