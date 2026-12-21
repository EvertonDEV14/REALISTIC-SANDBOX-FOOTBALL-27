#include "customization/AdBoardsScreen.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "app/App.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "customization/ColorPicker.hpp"
#include "customization/EditorWidgets.hpp"
#include "customization/MediaDialogs.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "matchday/MatchBuilder.hpp"
#include "render/SceneText.hpp"
#include "render/StadiumModel.hpp"
#include "ui/Widgets.hpp"

namespace rsf {

namespace {

// Proportion of a board slot in the stadium (8 m by 0.908 m): previews use
// it, so pictures look exactly as undistorted as on the boards.
constexpr float kSlotAspect = render::kBoardSlotMetres / render::kBoardFaceMetres;

const std::vector<std::string>& tabLabels() {
  static const std::vector<std::string> t{"Padrão", "Competições", "Clubes", "Estádios"};
  return t;
}

AdScope scopeOfTab(int tab) {
  switch (tab) {
    case 1: return AdScope::Competition;
    case 2: return AdScope::Club;
    case 3: return AdScope::Stadium;
    default: return AdScope::Default;
  }
}

// Pictures a board can show: ads first, then the other images of the library.
const std::vector<MediaKind>& pictureKinds() {
  static const std::vector<MediaKind> k{MediaKind::AdBoard,    MediaKind::Crest,        MediaKind::LeagueLogo,
                                        MediaKind::BannerImage, MediaKind::Background, MediaKind::StadiumPhoto};
  return k;
}

struct Target {
  AdScope scope = AdScope::Default;
  std::string id;
  std::string label;
  std::string detail;
};

void unloadTex(Texture2D& t) {
  if (t.id) UnloadTexture(t);
  t = Texture2D{};
}

Texture2D textureOf(Image& img) {
  Texture2D t = LoadTextureFromImage(img);
  if (t.id) SetTextureFilter(t, TEXTURE_FILTER_BILINEAR);
  return t;
}

// Draws slot `i` of a board atlas into r (r has the slot's proportion).
void drawSlot(const Texture2D& atlas, int i, Rectangle r) {
  Rectangle src{static_cast<float>(i * render::kBoardSlotPixels), 0.0f, static_cast<float>(render::kBoardSlotPixels),
                static_cast<float>(render::kBoardSlotHeightPixels)};
  DrawTexturePro(atlas, src, r, {0, 0}, 0.0f, WHITE);
}

const char* scopeShort(AdScope s) {
  switch (s) {
    case AdScope::Competition: return "COMPETIÇÃO";
    case AdScope::Club: return "CLUBE";
    case AdScope::Stadium: return "ESTÁDIO";
    default: return "PADRÃO";
  }
}

Color scopeColor(AdScope s) {
  switch (s) {
    case AdScope::Competition: return theme::cyan;
    case AdScope::Club: return theme::lime;
    case AdScope::Stadium: return theme::warning;
    default: return theme::textMuted;
  }
}

class AdBoardsScreen : public Screen {
 public:
  AdBoardsScreen(int tab, std::string id) : tab_(std::clamp(tab, 0, 3)), wantId_(std::move(id)) {}
  ~AdBoardsScreen() override {
    unloadTex(listTex_);
    unloadTex(matchTex_);
    font_.unload();
  }
  const char* name() const override { return "ad-boards"; }
  Backdrop backdrop() const override { return Backdrop::Hub; }

  void onEnter(App& app) override {
    app_ = &app;
    if (!font_.ok()) font_.load(pathToUtf8(app.paths().assets() / "fonts" / "BarlowCondensed-ExtraBold.ttf"), 64);
    if (!loaded_) {
      loaded_ = true;
      catalog_ = app.db().ads();
      selectTab(app, tab_, wantId_);
    }
    dirtyPreview_ = true;
  }

  void onLeave(App& app) override { commit(app); }

  void frame(App& app) override {
    app_ = &app;
    Ui& u = ui();
    widgets::header("Placas de publicidade", "Anúncios das placas de LED em volta do campo, por competição, clube e estádio",
                    "Salvo automaticamente");
    if (!widgets::isEditingText()) commit(app);
    if (dirtyPreview_) rebuildPreviews(app);

    targetsColumn(app);
    adsColumn(app);
    editorColumn(app);
    matchStrip(app);

    widgets::hintBar({{Action::Confirm, "Escolher"}, {Action::Back, "Voltar"}});
    if (u.interactive() && !widgets::isEditingText() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      commit(app);
      app.pop();
    }
  }

  // Tour: "tab" (0-3), "select" (row of the list), "slot" (ad of the list).
  bool tourCommand(std::string_view name, int value) override {
    if (!app_) return false;
    if (name == "tab") {
      selectTab(*app_, value, {});
      return true;
    }
    if (name == "select") {
      std::vector<Target> t = targets(*app_);
      if (value < 0 || value >= static_cast<int>(t.size())) return false;
      list_.selected = value;
      selectTarget(*app_, t[static_cast<size_t>(value)]);
      return true;
    }
    if (name == "slot") {
      if (value < 0 || value >= static_cast<int>(edit_.ads.size())) return false;
      slot_ = value;
      return true;
    }
    return false;
  }

 private:
  // ---------------------------------------------------------------------------
  // State
  // ---------------------------------------------------------------------------
  std::vector<Target> targets(App& app) const {
    const Database& db = app.db();
    std::vector<Target> out;
    std::string q = utf8::fold(str::trim(query_));
    auto match = [&](const std::string& a, const std::string& b) {
      return q.empty() || utf8::containsFolded(a, q) || utf8::containsFolded(b, q);
    };
    switch (tab_) {
      case 0:
        out.push_back({AdScope::Default, "", "Todas as partidas", "Completa as posições que as outras listas deixam livres"});
        break;
      case 1:
        out.push_back({AdScope::Competition, kFriendlyCompetitionId, "Amistosos", "Clubes de ligas diferentes ou fora das ligas"});
        for (const League& l : db.leagues())
          out.push_back({AdScope::Competition, l.id, l.name + " " + l.season, db.countryName(l.country)});
        break;
      case 2:
        for (const Club* c : db.allClubs()) {
          const League* l = db.league(c->leagueId);
          std::string detail = l ? l->name : std::string("Fora das ligas");
          if (match(c->name, c->city)) out.push_back({AdScope::Club, c->id, c->name, detail});
        }
        break;
      default:
        for (const Stadium* s : db.stadiums())
          if (match(s->name, s->city)) out.push_back({AdScope::Stadium, s->id, s->name, s->city.empty() ? s->country : s->city});
        break;
    }
    return out;
  }

  void selectTab(App& app, int tab, const std::string& id) {
    commit(app);
    tab_ = std::clamp(tab, 0, 3);
    query_.clear();
    list_ = {};
    std::vector<Target> t = targets(app);
    for (size_t i = 0; i < t.size(); ++i)
      if (!id.empty() && t[i].id == id) list_.selected = static_cast<int>(i);
    revealSelected_ = list_.selected > 0;
    if (!t.empty()) selectTarget(app, t[static_cast<size_t>(std::clamp(list_.selected, 0, static_cast<int>(t.size()) - 1))]);
  }

  void selectTarget(App& app, const Target& t) {
    commit(app);
    target_ = t;
    const AdList* l = catalog_.find(t.scope, t.id);
    edit_ = l ? *l : AdList{};
    edit_.scope = t.scope;
    edit_.id = t.scope == AdScope::Default ? std::string() : t.id;
    saved_ = edit_;
    slot_ = 0;
    example_ = exampleFor(app, t);
    dirtyPreview_ = true;
  }

  // Saves the edited list when it changed (at once; texts once typing ends).
  void commit(App& app) {
    if (edit_ == saved_) return;
    AdCatalog next = catalog_;
    next.put(edit_);
    std::string err;
    if (!app.db().saveAds(next, &err)) {
      app.toast("Não foi possível salvar as placas: " + err, ToastKind::Error);
      saved_ = edit_;  // do not retry every frame; the next change tries again
      return;
    }
    catalog_ = next;
    saved_ = edit_;
    dirtyPreview_ = true;
  }

  // A match the lists of the target apply to: its club at home, a stadium,
  // a visitor and a competition, so names and club colours can be shown.
  AdMatch exampleFor(App& app, const Target& t) const {
    const Database& db = app.db();
    const Club* home = nullptr;
    const Club* away = nullptr;
    const Stadium* st = nullptr;
    std::vector<const Club*> all = db.allClubs();
    if (t.scope == AdScope::Club) home = db.club(t.id);
    if (t.scope == AdScope::Stadium) {
      st = db.stadium(t.id);
      std::vector<const Club*> there = db.clubsAtStadium(t.id);
      if (!there.empty()) home = there.front();
    }
    if (t.scope == AdScope::Competition && t.id != kFriendlyCompetitionId) {
      std::vector<const Club*> in = db.clubsInLeague(t.id);
      if (!in.empty()) home = in.front();
      if (in.size() > 1) away = in[1];
    }
    if (!home && !all.empty()) home = all.front();
    bool friendly = t.scope == AdScope::Competition && t.id == kFriendlyCompetitionId;
    if (home && !away)
      for (const Club* c : all)
        if (c != home && (friendly ? c->leagueId != home->leagueId : (home->leagueId.empty() || c->leagueId == home->leagueId))) {
          away = c;
          break;
        }
    if (home && !st) st = db.stadium(home->stadiumId);
    AdMatch m;
    m.competitionId = kFriendlyCompetitionId;
    m.competitionName = "Amistoso";
    if (t.scope == AdScope::Competition) m.competitionId = t.id;
    else if (home && away && !home->leagueId.empty() && home->leagueId == away->leagueId) m.competitionId = home->leagueId;
    if (const League* l = db.league(m.competitionId)) m.competitionName = l->name + " " + l->season;
    if (home) {
      m.homeClubId = home->id;
      m.homeName = home->name;
      m.homeA = home->primary;
      m.homeB = home->secondary;
    }
    if (away) {
      m.awayName = away->name;
      m.awayA = away->primary;
      m.awayB = away->secondary;
    }
    m.stadiumId = st ? st->id : std::string();
    m.stadiumName = st ? st->name : std::string("Estádio");
    return m;
  }

  std::string exampleLabel() const {
    std::string s = example_.homeName + (example_.awayName.empty() ? std::string() : " x " + example_.awayName);
    return s + "  \xC2\xB7  " + example_.stadiumName + "  \xC2\xB7  " + example_.competitionName;
  }

  void rebuildPreviews(App& app) {
    dirtyPreview_ = false;
    unloadTex(listTex_);
    unloadTex(matchTex_);
    if (!IsWindowReady()) return;
    // the list as its slots look (names and colours of the example match)
    if (!edit_.ads.empty()) {
      render::BoardContent bc;
      for (const AdSpec& a : edit_.ads) {
        ResolvedAd r;
        if (!resolveAd(a, edit_.scope, example_, r)) {
          r.ad = a;  // a name the example lacks: show the text as typed
        }
        render::BoardAd b;
        b.text = r.ad.text;
        b.image = r.ad.image.empty() ? std::string() : pathToUtf8(app.paths().resolveSavesRelative(r.ad.image));
        b.background = r.ad.background;
        b.color = r.ad.color;
        b.cover = r.ad.fit == AdFit::Cover;
        bc.ads.push_back(b);
      }
      Image img = render::paintBoardAtlas(bc, font_);
      listTex_ = textureOf(img);
      UnloadImage(img);
    }
    // the example match with every list combined (the edited one included)
    AdCatalog withEdit = catalog_;
    withEdit.put(edit_);
    matchSlots_ = resolveAds(withEdit, example_);
    render::BoardContent match = matchday::boardsFor(&withEdit, example_, app.paths());
    Image img = render::paintBoardAtlas(match, font_);
    matchTex_ = textureOf(img);
    UnloadImage(img);
  }

  // ---------------------------------------------------------------------------
  // Columns
  // ---------------------------------------------------------------------------
  void targetsColumn(App& app) {
    Ui& u = ui();
    const float x = 64, w = 520;
    std::vector<int> badges;
    for (int t = 0; t < 4; ++t) badges.push_back(static_cast<int>(catalog_.countFor(scopeOfTab(t))));
    int tab = tab_;
    if (widgets::tabs(wid("ab.tabs"), {x, 234, w, 56}, tabLabels(), tab, badges) && tab != tab_) selectTab(app, tab, {});
    float y = 302;
    if (tab_ >= 2) {
      std::string before = query_;
      widgets::textField(wid("ab.search"), {x, y, w, 56}, query_, tab_ == 2 ? "Buscar clube ou cidade" : "Buscar estádio ou cidade", 40);
      if (query_ != before) list_ = {};
      y += 68;
    }
    std::vector<Target> shown = targets(app);
    Rectangle listR{x, y, w, 1004 - y};
    widgets::panel(listR);
    if (shown.empty()) {
      drawTextBox("Nada encontrado.", draw::shrink(listR, 24), ts(Face::Body, 22, theme::textMuted), HAlign::Center);
      return;
    }
    list_.selected = std::clamp(list_.selected, 0, static_cast<int>(shown.size()) - 1);
    WidgetId id = wid("ab.list");
    u.setDefaultFocus(id);
    const float rowH = 66;
    Rectangle inner = draw::shrink(listR, 8);
    if (revealSelected_) {
      // a target chosen from outside (an editor's shortcut, the tour) starts
      // in view, centred when the list is long (the list clamps the scroll)
      list_.scroll = std::max(0.0f, list_.selected * rowH - (inner.height - rowH) * 0.5f);
      revealSelected_ = false;
    }
    auto res = widgets::list(id, inner, static_cast<int>(shown.size()), rowH, list_, [&](int i, Rectangle row, bool s, bool foc) {
      const Target& t = shown[static_cast<size_t>(i)];
      draw::rounded({row.x, row.y + 3, row.width, row.height - 6}, 8,
                    s && foc ? Color{255, 255, 255, 22} : (i % 2 ? theme::rowAlt : Color{0, 0, 0, 0}));
      if (s) draw::rect({row.x, row.y + 10, 4, row.height - 20}, theme::lime);
      const AdList* l = catalog_.find(t.scope, t.id);
      float right = l ? 132.0f : 12.0f;
      drawTextBox(t.label, {row.x + 18, row.y + 6, row.width - 30 - right, 30}, ts(Face::BodySemi, 22, theme::text), HAlign::Left,
                  VAlign::Middle, 15);
      drawTextBox(t.detail, {row.x + 18, row.y + 36, row.width - 30 - right, 24}, ts(Face::Body, 17, theme::textMuted), HAlign::Left,
                  VAlign::Middle, 13);
      if (l)
        widgets::badge({row.x + row.width - 124, row.y + 17, 112, 32},
                       l->exclusive ? "EXCLUSIVA" : str::fmt("%zu %s", l->ads.size(), l->ads.size() == 1 ? "ANÚNCIO" : "ANÚNCIOS"),
                       l->exclusive ? theme::warning : theme::lime, theme::textOnLime);
    });
    (void)res;
    const Target& sel = shown[static_cast<size_t>(list_.selected)];
    if (sel.scope != target_.scope || sel.id != target_.id) selectTarget(app, sel);
  }

  void adsColumn(App& app) {
    const float x = 608, w = 600;
    std::string title = target_.scope == AdScope::Default ? std::string("Lista padrão") : target_.label;
    widgets::sectionTitle({x, 234, w, 44}, title, str::fmt("%zu de %d", edit_.ads.size(), kAdSlots));
    float y = 290;
    widgets::ButtonOpts add;
    add.icon = Icon::Plus;
    add.textSize = 22;
    add.enabled = static_cast<int>(edit_.ads.size()) < kAdSlots;
    add.disabledReason = "Cada lista tem até 8 anúncios (as 8 posições das placas).";
    if (widgets::button(wid("ab.add"), {x, y, 190, 54}, "Adicionar", add)) addAd();
    widgets::ButtonOpts pic = add;
    pic.icon = Icon::Image;
    if (widgets::button(wid("ab.addpic"), {x + 202, y, 190, 54}, "Com imagem", pic)) {
      addAd();
      pickPicture(app, slot_);
    }
    bool isDefault = target_.scope == AdScope::Default;
    widgets::ButtonOpts clear;
    clear.icon = isDefault && edit_.ads.empty() ? Icon::Refresh : Icon::Trash;
    clear.textSize = 22;
    clear.style = isDefault && edit_.ads.empty() ? widgets::Style::Secondary : widgets::Style::Danger;
    if (isDefault && edit_.ads.empty()) {
      // start from the game's own list to change it
      if (widgets::button(wid("ab.copy"), {x + 404, y, 196, 54}, "Copiar do jogo", clear)) {
        edit_.ads = builtinDefaultAds();
        slot_ = 0;
        dirtyPreview_ = true;
      }
    } else {
      clear.enabled = !edit_.ads.empty();
      clear.disabledReason = "A lista já está vazia.";
      if (widgets::button(wid("ab.clear"), {x + 404, y, 196, 54}, isDefault ? "Usar a do jogo" : "Apagar lista", clear)) {
        edit_.ads.clear();
        edit_.exclusive = false;
        slot_ = 0;
        dirtyPreview_ = true;
        app.toast(isDefault ? "As placas voltam a usar a lista padrão do jogo." : "Lista apagada: estas partidas usam as outras listas.",
                  ToastKind::Info);
      }
    }
    y += 66;
    // the 8 positions
    const float rowH = 50, previewH = 40, previewW = previewH * kSlotAspect;
    for (int i = 0; i < kAdSlots; ++i) {
      Rectangle row{x, y + i * rowH, w, rowH - 6};
      bool has = i < static_cast<int>(edit_.ads.size());
      bool sel = has && i == slot_;
      draw::rounded(row, 8, sel ? Color{255, 255, 255, 26} : Color{0, 0, 0, 70});
      if (sel) draw::roundedOutline(row, 8, 2, theme::lime);
      drawTextBox(std::to_string(i + 1), {row.x + 8, row.y, 26, row.height}, ts(Face::Heading, 22, has ? theme::text : theme::textDisabled),
                  HAlign::Center);
      Rectangle pv{row.x + 40, row.y + (row.height - previewH) * 0.5f, previewW, previewH};
      if (has) {
        widgets::ButtonOpts ghost;
        ghost.style = widgets::Style::Ghost;
        if (widgets::button(wid("ab.slot", i), row, "", ghost)) slot_ = i;
        if (listTex_.id) drawSlot(listTex_, i, pv);
        else draw::rect(pv, theme::fromRgb(edit_.ads[static_cast<size_t>(i)].background));
        const AdSpec& a = edit_.ads[static_cast<size_t>(i)];
        std::string kind = a.image.empty() ? "Texto" : a.text.empty() ? "Imagem" : "Imagem + texto";
        drawTextBox(kind, {pv.x + pv.width + 12, row.y, row.x + row.width - (pv.x + pv.width + 20), row.height},
                    ts(Face::Body, 17, theme::textMuted), HAlign::Left, VAlign::Middle, 12);
      } else {
        draw::roundedOutline(pv, 4, 1, Color{255, 255, 255, 40});
        const char* free = isDefault ? "livre" : edit_.exclusive ? "repete os anúncios desta lista" : "livre: outras listas e a padrão";
        drawTextBox(free, pv, ts(Face::Body, 16, theme::textDisabled), HAlign::Center, VAlign::Middle, 12);
      }
    }
    y += kAdSlots * rowH + 4;
    if (!isDefault) {
      bool ex = edit_.exclusive;
      if (widgets::toggle(wid("ab.exclusive"), {x, y, w, 56}, "Só esta lista nas placas (substitui as outras)", ex) && !edit_.ads.empty())
        edit_.exclusive = ex;
      if (edit_.ads.empty()) edit_.exclusive = false;
    } else {
      drawWrapped(edit_.ads.empty() ? "Sem lista própria: as posições livres mostram a lista do jogo (nomes dos clubes, estádio, "
                                      "competição, FAIR PLAY, RESPEITO)."
                                    : "Esta lista completa as posições livres em todas as partidas.",
                  {x, y + 4, w, 56}, ts(Face::Body, 18, theme::textMuted), 1.25f);
    }
  }

  void editorColumn(App& app) {
    const float x = 1240, w = 616;
    Rectangle panel{x, 234, w, 572};
    widgets::panel(panel);
    float ix = x + 24, iw = w - 48, y = 252;
    if (edit_.ads.empty()) {
      drawTextBox("Nenhum anúncio nesta lista", {ix, y, iw, 40}, ts(Face::Heading, 28, theme::text), HAlign::Left);
      drawWrapped("Adicione um anúncio de texto ou com imagem. Qualquer imagem serve: PNG, JPG, BMP, TGA, GIF, QOI ou PSD, em qualquer "
                  "proporção. A imagem nunca é esticada: ela cabe inteira na placa (com faixas na cor de fundo) ou preenche a placa "
                  "cortando as bordas.\n\nNos textos, {casa}, {visitante}, {estadio} e {competicao} viram os nomes da partida.",
                  {ix, y + 52, iw, 400}, ts(Face::Body, 21, theme::textSoft), 1.4f);
      return;
    }
    slot_ = std::clamp(slot_, 0, static_cast<int>(edit_.ads.size()) - 1);
    AdSpec& a = edit_.ads[static_cast<size_t>(slot_)];
    drawTextBox(str::fmt("Anúncio %d", slot_ + 1), {ix, y, iw, 40}, ts(Face::Heading, 28, theme::text), HAlign::Left);
    y += 48;
    // text
    drawTextBox("TEXTO", {ix, y, iw, 24}, ts(Face::Label, 19, theme::textSoft), HAlign::Left);
    std::string before = a.text;
    widgets::textField(wid("ab.text", slot_), {ix, y + 26, iw, 56}, a.text, "Texto da placa (opcional com imagem)", kMaxAdText);
    if (a.text != before) dirtyPreview_ = true;
    drawTextBox("{casa} {visitante} {estadio} {competicao} viram os nomes da partida", {ix, y + 84, iw, 22},
                ts(Face::Body, 16, theme::textMuted), HAlign::Left, VAlign::Middle, 12);
    y += 114;
    // picture
    drawTextBox("IMAGEM", {ix, y, iw, 24}, ts(Face::Label, 19, theme::textSoft), HAlign::Left);
    widgets::ButtonOpts pick;
    pick.icon = Icon::Folder;
    pick.align = HAlign::Left;
    pick.textSize = 22;
    if (widgets::button(wid("ab.pick", slot_), {ix, y + 26, iw - 76, 56}, mediaFileLabel(app, a.image, "Sem imagem (só texto)"), pick))
      pickPicture(app, slot_);
    widgets::ButtonOpts clr;
    clr.icon = Icon::Close;
    clr.enabled = !a.image.empty();
    clr.disabledReason = "Nenhuma imagem escolhida.";
    if (widgets::button(wid("ab.unpick", slot_), {ix + iw - 64, y + 26, 64, 56}, "", clr)) {
      a.image.clear();
      dirtyPreview_ = true;
    }
    y += 94;
    if (!a.image.empty() && !str::trim(a.text).empty()) {
      // beside a text the picture is a logo: always whole, never cropped
      draw::rounded({ix, y, iw, 58}, 8, Color{0, 0, 0, 70});
      drawTextBox("Encaixe: logotipo inteiro à esquerda do texto", draw::shrink({ix, y, iw, 58}, 18, 0),
                  ts(Face::Body, 19, theme::textSoft), HAlign::Left, VAlign::Middle, 14);
    } else {
      std::string fit = adFitKey(a.fit);
      if (optionSelector(wid("ab.fit", slot_), {ix, y, iw, 58}, "Encaixe", fit, {"contain", "cover"},
                         {adFitLabel(AdFit::Contain), adFitLabel(AdFit::Cover)}, !a.image.empty())) {
        a.fit = adFitFromKey(fit);
        dirtyPreview_ = true;
      }
    }
    y += 68;
    std::string colors = adColorsKey(a.colors);
    if (optionSelector(wid("ab.colors", slot_), {ix, y, iw, 58}, "Cores", colors, {"custom", "home", "away"},
                       {adColorsLabel(AdColors::Custom), adColorsLabel(AdColors::Home), adColorsLabel(AdColors::Away)})) {
      a.colors = adColorsFromKey(colors);
      dirtyPreview_ = true;
    }
    y += 68;
    float half = (iw - 16) / 2;
    bool custom = a.colors == AdColors::Custom;
    if (colorField(wid("ab.bg", slot_), {ix, y, half, 58}, "Fundo", a.background, custom)) openColor(app, "Fundo da placa", true);
    if (colorField(wid("ab.fg", slot_), {ix + half + 16, y, half, 58}, "Texto", a.color, custom)) openColor(app, "Texto da placa", false);
    y += 72;
    // order and removal
    float third = (iw - 24) / 3;
    widgets::ButtonOpts left;
    left.icon = Icon::ChevronLeft;
    left.textSize = 20;
    left.enabled = slot_ > 0;
    left.disabledReason = "Já é o primeiro anúncio.";
    if (widgets::button(wid("ab.left"), {ix, y, third, 52}, "Antes", left)) {
      std::swap(edit_.ads[static_cast<size_t>(slot_)], edit_.ads[static_cast<size_t>(slot_ - 1)]);
      --slot_;
      dirtyPreview_ = true;
      return;
    }
    widgets::ButtonOpts right = left;
    right.icon = Icon::ChevronRight;
    right.enabled = slot_ + 1 < static_cast<int>(edit_.ads.size());
    right.disabledReason = "Já é o último anúncio.";
    if (widgets::button(wid("ab.right"), {ix + third + 12, y, third, 52}, "Depois", right)) {
      std::swap(edit_.ads[static_cast<size_t>(slot_)], edit_.ads[static_cast<size_t>(slot_ + 1)]);
      ++slot_;
      dirtyPreview_ = true;
      return;
    }
    widgets::ButtonOpts rm;
    rm.icon = Icon::Trash;
    rm.style = widgets::Style::Danger;
    rm.textSize = 20;
    if (widgets::button(wid("ab.remove"), {ix + 2 * (third + 12), y, third, 52}, "Remover", rm)) {
      edit_.ads.erase(edit_.ads.begin() + slot_);
      slot_ = std::max(0, slot_ - 1);
      if (edit_.ads.empty()) edit_.exclusive = false;
      dirtyPreview_ = true;
    }
  }

  void matchStrip(App&) {
    Rectangle panel{608, 822, 1248, 182};
    widgets::panel(panel);
    drawTextBox("NA PARTIDA", {panel.x + 20, panel.y + 10, 160, 30}, ts(Face::Label, 20, theme::textSoft), HAlign::Left);
    drawTextBox(exampleLabel(), {panel.x + 170, panel.y + 10, panel.width - 190, 30}, ts(Face::Body, 19, theme::textMuted), HAlign::Left,
                VAlign::Middle, 13);
    const float gap = 14, sw = (panel.width - 40 - 3 * gap) / 4, sh = sw / kSlotAspect;
    for (int i = 0; i < kAdSlots; ++i) {
      int col = i % 4, row = i / 4;
      float sx = panel.x + 20 + col * (sw + gap), sy = panel.y + 46 + row * (sh + 32);
      if (i < static_cast<int>(matchSlots_.size())) {
        AdScope from = matchSlots_[static_cast<size_t>(i)].from;
        draw::rect({sx, sy + 4, 8, 8}, scopeColor(from));
        drawTextBox(str::fmt("%d  %s", i + 1, scopeShort(from)), {sx + 14, sy - 2, sw - 14, 20}, ts(Face::Label, 15, theme::textMuted),
                    HAlign::Left);
      }
      Rectangle pv{sx, sy + 18, sw, sh};
      if (matchTex_.id) drawSlot(matchTex_, i, pv);
      else draw::rect(pv, Color{0, 0, 0, 90});
    }
  }

  // ---------------------------------------------------------------------------
  // Actions
  // ---------------------------------------------------------------------------
  void addAd() {
    if (static_cast<int>(edit_.ads.size()) >= kAdSlots) return;
    AdSpec a;
    a.text = "SUA MARCA AQUI";
    // alternate dark and light backgrounds, so neighbouring ads differ
    if (edit_.ads.size() % 2 == 1) {
      a.background = Rgb{240, 240, 240};
      a.color = Rgb{20, 24, 34};
    }
    edit_.ads.push_back(a);
    slot_ = static_cast<int>(edit_.ads.size()) - 1;
    dirtyPreview_ = true;
  }

  void pickPicture(App& app, int index) {
    if (index < 0 || index >= static_cast<int>(edit_.ads.size())) return;
    // the callback finds the ad again by list and position (the dialog is modal)
    AdScope scope = edit_.scope;
    std::string id = edit_.id;
    pickMedia(app, "Imagem da placa", pictureKinds(), edit_.ads[static_cast<size_t>(index)].image, true,
              [this, scope, id, index](const MediaItem* m) {
                if (edit_.scope != scope || edit_.id != id || index >= static_cast<int>(edit_.ads.size())) return;
                AdSpec& a = edit_.ads[static_cast<size_t>(index)];
                a.image = m ? m->file : std::string();
                // a picture alone: drop the placeholder text so the picture takes the board
                if (m && a.text == "SUA MARCA AQUI") a.text.clear();
                dirtyPreview_ = true;
              });
  }

  void openColor(App& app, const char* title, bool background) {
    AdScope scope = edit_.scope;
    std::string id = edit_.id;
    int index = slot_;
    Rgb initial = background ? edit_.ads[static_cast<size_t>(index)].background : edit_.ads[static_cast<size_t>(index)].color;
    app.openDialog(makeColorPicker(
        title, initial,
        [this, scope, id, index, background](Rgb c) {
          if (edit_.scope != scope || edit_.id != id || index >= static_cast<int>(edit_.ads.size())) return;
          AdSpec& a = edit_.ads[static_cast<size_t>(index)];
          (background ? a.background : a.color) = c;
          dirtyPreview_ = true;
        },
        {example_.homeA, example_.homeB, example_.awayA, example_.awayB}));
  }

  App* app_ = nullptr;  // for the tour hooks (they get no App)
  int tab_ = 0;
  std::string wantId_;
  bool loaded_ = false;
  std::string query_;
  widgets::ListState list_;
  AdCatalog catalog_;  // as saved
  Target target_;
  AdList edit_, saved_;
  int slot_ = 0;
  bool revealSelected_ = false;  // scroll the targets list to the selection once
  AdMatch example_;
  std::vector<ResolvedAd> matchSlots_;
  render::SceneFont font_;
  Texture2D listTex_{}, matchTex_{};
  bool dirtyPreview_ = true;
};

}  // namespace

std::unique_ptr<Screen> makeAdBoardsScreen(int tab, std::string id) { return std::make_unique<AdBoardsScreen>(tab, std::move(id)); }

}  // namespace rsf
