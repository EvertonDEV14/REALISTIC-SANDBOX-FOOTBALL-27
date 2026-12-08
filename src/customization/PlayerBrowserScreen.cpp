#include <algorithm>

#include "app/App.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "customization/EditorWidgets.hpp"
#include "customization/PlayerEditorScreen.hpp"
#include "customization/SquadActions.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Icons.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "players/RatingModel.hpp"
#include "ui/Widgets.hpp"

namespace rsf {

namespace {

constexpr const char* kCreatedScope = "@created";

struct Scope {
  std::string id;  // "" every player, league id, or kCreatedScope
  std::string label;
};

struct Entry {
  std::string playerId, clubId;
  std::string key;  // folded name + club, for the search
  std::string sortKey;
};

const Kit* kitFor(const Club* c, const Player& p) {
  if (!c) return nullptr;
  if (p.isGoalkeeper())
    if (const Kit* gk = c->goalkeeperKit()) return gk;
  return &c->homeKit();
}

class PlayerBrowserScreen : public Screen {
 public:
  const char* name() const override { return "player-browser"; }
  Backdrop backdrop() const override { return Backdrop::Hub; }
  void onEnter(App&) override { stale_ = true; }  // back from the editor: names, clubs or squads may have changed

  void frame(App& app) override {
    Ui& u = ui();
    Database& db = app.db();
    std::vector<Scope> scopes{{"", "Todos os jogadores"}};
    for (const League& l : db.leagues()) scopes.push_back({l.id, l.name});
    scopes.push_back({kCreatedScope, "Criados no editor"});
    scope_ = std::clamp(scope_, 0, static_cast<int>(scopes.size()) - 1);
    if (stale_ || builtScope_ != scope_ || builtQuery_ != query_) rebuild(db, scopes[static_cast<size_t>(scope_)].id);

    widgets::header("Jogadores", str::fmt("%zu jogadores  \xC2\xB7  %zu criados no editor", total_, created_), "Salvo automaticamente em saves/");
    int d = widgets::selector(wid("pb.scope"), {64, 160, 560, 62}, "Mostrar", scopes[static_cast<size_t>(scope_)].label);
    if (d) {
      scope_ = (scope_ + d + static_cast<int>(scopes.size())) % static_cast<int>(scopes.size());
      list_ = widgets::ListState{};
    }
    widgets::ButtonOpts add;
    add.style = widgets::Style::Primary;
    add.icon = Icon::Plus;
    if (widgets::button(wid("pb.new"), {640, 160, 184, 62}, "Novo", add)) pickClubForNewPlayer(app);
    std::string before = query_;
    widgets::textField(wid("pb.search"), {64, 234, 760, 62}, query_, "Buscar jogador ou clube", 40);
    if (query_ != before) list_ = widgets::ListState{};

    Rectangle listR{64, 312, 760, 688};
    WidgetId listId = wid("pb.list");
    u.setDefaultFocus(listId);
    const Player* sel = nullptr;
    if (shown_.empty()) {
      widgets::panel(listR);
      bool createdScope = scopes[static_cast<size_t>(scope_)].id == kCreatedScope;
      drawWrapped(createdScope && query_.empty() ? "Nenhum jogador criado ainda. Use \xE2\x80\x9CNovo\xE2\x80\x9D para criar o primeiro."
                                                 : "Nenhum jogador encontrado.",
                  draw::shrink(listR, 60), ts(Face::Body, 24, theme::textMuted), 1.35f, HAlign::Center);
    } else {
      list_.selected = std::clamp(list_.selected, 0, static_cast<int>(shown_.size()) - 1);
      auto res = widgets::list(listId, listR, static_cast<int>(shown_.size()), 86, list_, [&](int i, Rectangle row, bool s, bool foc) {
        const Entry& e = shown_[static_cast<size_t>(i)];
        const Player* p = db.player(e.playerId);
        if (!p) return;
        const Club* c = db.club(e.clubId);
        draw::rounded({row.x, row.y + 3, row.width, row.height - 6}, 8,
                      s && foc ? Color{255, 255, 255, 22} : (i % 2 ? theme::rowAlt : Color{0, 0, 0, 0}));
        if (s) draw::rect({row.x, row.y + 10, 4, row.height - 20}, theme::lime);
        drawPlayerAvatar(*p, kitFor(c, *p), {row.x + 16, row.y + 10, 66, 66});
        drawTextBox(p->name, {row.x + 98, row.y + 8, row.width - 300, 38}, ts(Face::BodySemi, 24, theme::text), HAlign::Left,
                    VAlign::Middle, 16);
        std::string sub = (c ? c->name : std::string("Sem clube")) + "  \xC2\xB7  " + ratingModel().position(p->mainPos()).name;
        drawTextBox(sub, {row.x + 98, row.y + 46, row.width - 300, 28}, ts(Face::Body, 19, theme::textMuted), HAlign::Left, VAlign::Middle, 14);
        if (isGenericPlayer(*p)) widgets::badge({row.x + row.width - 220, row.y + 27, 136, 32}, "GENÉRICO", theme::warning, theme::textOnLime);
        else if (p->custom) widgets::badge({row.x + row.width - 220, row.y + 27, 136, 32}, "CRIADO", theme::lime, theme::textOnLime);
        widgets::ratingPill({row.x + row.width - 72, row.y + 26, 56, 34}, p->overall());
      });
      const Entry& e = shown_[static_cast<size_t>(list_.selected)];
      sel = db.player(e.playerId);
      if (res.activated >= 0) {
        const Entry& a = shown_[static_cast<size_t>(res.activated)];
        app.push(makePlayerEditorScreen(a.clubId, a.playerId));
        return;
      }
    }
    card(app, sel);

    widgets::hintBar({{Action::Confirm, "Editar"}, {Action::Back, "Voltar"}});
    if (u.interactive() && !widgets::isEditingText() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      app.pop();
    }
  }

 private:
  void rebuild(Database& db, const std::string& scope) {
    stale_ = false;
    builtScope_ = scope_;
    builtQuery_ = query_;
    shown_.clear();
    total_ = created_ = 0;
    std::string needle = utf8::fold(str::trim(query_));
    for (const Club* c : db.allClubs()) {
      bool inScope = scope.empty() || scope == kCreatedScope || c->leagueId == scope;
      for (const Player& p : db.squad(c->id)) {
        ++total_;
        if (p.custom) ++created_;
        if (!inScope || (scope == kCreatedScope && !p.custom)) continue;
        Entry e{p.id, c->id, utf8::fold(p.name + " " + p.fullName + " " + c->name), utf8::fold(p.name)};
        if (!needle.empty() && e.key.find(needle) == std::string::npos) continue;
        shown_.push_back(std::move(e));
      }
    }
    std::stable_sort(shown_.begin(), shown_.end(), [](const Entry& a, const Entry& b) { return a.sortKey < b.sortKey; });
  }

  void pickClubForNewPlayer(App& app) {
    std::vector<PickerItem> items;
    for (const Club* c : app.db().allClubs()) {
      const League* l = app.db().league(c->leagueId);
      items.push_back({c->id, c->name, str::fmt("%zu jogadores  \xC2\xB7  ", app.db().squad(c->id).size()) + (l ? l->name : std::string("Clube criado"))});
    }
    App* a = &app;
    app.openDialog(makeListPicker("Clube do novo jogador", Icon::Shield, std::move(items), {},
                                  [a](const std::string& clubId) { a->push(makePlayerEditorScreen(clubId, {})); }));
  }

  void card(App& app, const Player* p) {
    Database& db = app.db();
    Rectangle r{856, 160, 1000, 840};
    widgets::panel(r);
    if (!p) return;
    const Club* c = db.club(p->clubId);
    const RatingModel& rm = ratingModel();
    Rectangle av{r.x + 28, r.y + 28, 200, 200};
    draw::rounded(av, 12, Color{0, 0, 0, 70});
    drawPlayerAvatar(*p, kitFor(c, *p), draw::shrink(av, 6));
    float x = r.x + 256, w = r.width - 280;
    drawTextBox(p->name, {x, r.y + 30, w - 150, 58}, ts(Face::Display, 50, theme::text), HAlign::Left, VAlign::Middle, 28);
    widgets::ratingBox({r.x + r.width - 156, r.y + 28, 128, 128}, p->overall(), "GERAL", true);
    drawTextBox(p->fullName.empty() ? p->name : p->fullName, {x, r.y + 92, w - 150, 32}, ts(Face::Body, 22, theme::textSoft), HAlign::Left,
                VAlign::Middle, 16);
    if (c) {
      drawClubCrest(*c, {x, r.y + 134, 40, 40});
      drawTextBox(c->name, {x + 52, r.y + 134, w - 200, 40}, ts(Face::BodySemi, 23, theme::text), HAlign::Left, VAlign::Middle, 16);
    }
    const Country* country = db.country(p->nationality);
    drawFlag(country, {x, r.y + 188, 46, 30});
    drawTextBox(country ? country->name : p->nationality, {x + 58, r.y + 182, w - 200, 40}, ts(Face::Body, 22, theme::textSoft), HAlign::Left);

    // details
    float y = r.y + 262;
    std::vector<std::string> positions;
    for (Pos q : p->positions) positions.push_back(rm.position(q).shortLabel);
    std::string age = "idade desconhecida";
    if (std::optional<int> a = p->age(db.universe().referenceDate)) age = str::fmt("%d anos", *a);
    std::string facts = str::join(positions, " / ") + "  \xC2\xB7  " + age;
    if (p->heightCm > 0) facts += str::fmt("  \xC2\xB7  %d cm", p->heightCm);
    if (p->number > 0) facts += str::fmt("  \xC2\xB7  camisa %d", p->number);
    drawTextBox(facts, {r.x + 28, y, r.width - 56, 36}, ts(Face::Body, 23, theme::textSoft), HAlign::Left, VAlign::Middle, 16);
    y += 52;
    bool keeper = p->isGoalkeeper();
    widgets::sectionTitle({r.x + 28, y, r.width - 56, 36}, keeper ? "Resumo do goleiro" : "Resumo");
    y += 46;
    const auto& faces = rm.faces(keeper);
    float colW = (r.width - 56 - 24) / 2;
    for (size_t i = 0; i < faces.size(); ++i) {
      Rectangle sr{r.x + 28 + static_cast<float>(i % 2) * (colW + 24), y + static_cast<float>(i / 2) * 44, colW, 36};
      widgets::statBar(sr, faces[i].label, rm.faceStat(p->attributes, i, keeper));
    }
    y += 3 * 44 + 18;
    std::string origin = p->custom ? (isGenericPlayer(*p) ? std::string("Jogador genérico e fictício, criado para completar o elenco.")
                                                          : std::string("Criado no editor do RSF27."))
                                   : "Dados originais" + (p->source.empty() ? std::string(".") : ": " + p->source);
    drawWrapped(origin, {r.x + 28, y, r.width - 56, 64}, ts(Face::Body, 20, theme::textMuted));
    if (p->look.custom)
      drawTextBox("Aparência personalizada no editor.", {r.x + 28, y + 64, r.width - 56, 30}, ts(Face::Body, 20, theme::limeText), HAlign::Left);

    // actions
    float by = r.y + r.height - 88;
    widgets::ButtonOpts edit;
    edit.style = widgets::Style::Primary;
    edit.icon = Icon::Edit;
    if (widgets::button(wid("pb.edit"), {r.x + 28, by, 320, 64}, "Editar jogador", edit)) {
      app.push(makePlayerEditorScreen(p->clubId, p->id));
      return;
    }
    widgets::ButtonOpts del;
    del.style = widgets::Style::Danger;
    del.icon = Icon::Trash;
    del.enabled = p->custom;
    del.disabledReason = "Só jogadores criados no editor podem ser removidos; os originais podem ser editados.";
    if (widgets::button(wid("pb.delete"), {r.x + 364, by, 300, 64}, "Remover", del) && p->custom) {
      std::string id = p->id, nm = p->name;
      bool* stale = &stale_;
      app.confirm("Remover jogador", "\xE2\x80\x9C" + nm + "\xE2\x80\x9D sai do elenco e é excluído.", "Remover",
                  [&app, id, stale] {
                    std::string err;
                    if (!removeCustomPlayer(app.db(), id, &err)) app.toast("Não foi possível remover: " + err, ToastKind::Error);
                    else app.toast("Jogador removido.", ToastKind::Success);
                    *stale = true;
                  },
                  true);
    }
  }

  int scope_ = 0;
  std::string query_;
  widgets::ListState list_;
  std::vector<Entry> shown_;
  size_t total_ = 0, created_ = 0;
  bool stale_ = true;
  int builtScope_ = -1;
  std::string builtQuery_;
};

}  // namespace

std::unique_ptr<Screen> makePlayerBrowserScreen() { return std::make_unique<PlayerBrowserScreen>(); }

}  // namespace rsf
