#include "customization/ClubEditorScreen.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

#include "app/App.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "customization/ColorPicker.hpp"
#include "customization/EditorWidgets.hpp"
#include "customization/MediaDialogs.hpp"
#include "customization/PlayerEditorScreen.hpp"
#include "customization/SquadActions.hpp"
#include "customization/StadiumEditorScreen.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/TextureCache.hpp"
#include "graphics/Theme.hpp"
#include "matchday/MatchBuilder.hpp"
#include "players/PlayerFactory.hpp"
#include "players/RatingModel.hpp"
#include "render/PreviewStage.hpp"
#include "render/VenuePreview.hpp"
#include "ui/Widgets.hpp"

namespace rsf {

namespace {

constexpr int kMaxBanners = 6;
constexpr int kMaxKits = 8;
constexpr int kFoundedUnknown = 1849;  // slider value shown as a dash (year unknown)

const std::vector<std::string>& tabLabels() {
  static const std::vector<std::string> t{"Identidade", "Uniformes", "Estádio", "Torcida", "Sons", "Elenco"};
  return t;
}

// Colour button without a label (banners).
bool swatchButton(WidgetId id, Rectangle r, Rgb c, bool enabled = true) {
  widgets::ButtonOpts o;
  o.enabled = enabled;
  bool hit = widgets::button(id, r, "", o);
  draw::rounded(draw::shrink(r, 10), 5, theme::fromRgb(c));
  draw::roundedOutline(draw::shrink(r, 10), 5, 1, Color{255, 255, 255, 70});
  return hit;
}

class ClubEditorScreen : public Screen {
 public:
  ClubEditorScreen(std::string clubId, ClubEditorTab tab) : clubId_(std::move(clubId)), tab_(static_cast<int>(tab)) {}
  const char* name() const override { return "club-editor"; }
  Backdrop backdrop() const override { return Backdrop::Hub; }

  void onEnter(App& app) override {
    app_ = &app;
    if (!loaded_) {
      loaded_ = true;
      load(app);
    }
    stage_.setFontFile(pathToUtf8(app.paths().assets() / "fonts" / "BarlowCondensed-ExtraBold.ttf"));
    std::string note;
    quality_ = std::min(matchday::resolveQuality(app.settings(), &note), render::Quality::High);
  }
  void onLeave(App& app) override {
    stage_.shutdown();
    stageKey_.clear();
    venue_.shutdown();
    venueKey_.clear();
    app.audio().previewClose();
  }

  bool tourCommand(std::string_view name, int value) override {
    if (name == "tab") tab_ = std::clamp(value, 0, static_cast<int>(tabLabels().size()) - 1);
    else if (name == "kit") kitSel_ = std::clamp(value, 0, static_cast<int>(club_.kits.size()) - 1);
    else if (name == "night") night_ = value != 0;
    else if (name == "view") (tab_ == 3 ? crowdView_ : stadiumView_) = std::clamp(value, 0, render::kVenueViewCount - 1);
    else if (name == "add-banner") addBanner();
    else if (name == "banner-image") return tourBannerPicture(value);
    else return false;
    return true;
  }

  void drawWorld(App& app) override {
    if (tab_ == 1) drawKitStage(app);
    else if (tab_ == 2 || tab_ == 3) drawVenue(app);
  }

  void frame(App& app) override {
    Ui& u = ui();
    widgets::header(isNew_ ? "Novo clube" : "Editor de clube", club_.name.empty() ? "Sem nome" : club_.name,
                    dirty() ? "Alterações não salvas" : "");
    widgets::tabs(wid("ce.tabs"), {64, 160, 1500, 64}, tabLabels(), tab_);
    widgets::ButtonOpts save;
    save.style = widgets::Style::Primary;
    save.icon = Icon::Save;
    save.enabled = dirty();
    save.disabledReason = "Nada para salvar.";
    if (widgets::button(wid("ce.save"), {1596, 160, 260, 64}, "Salvar", save)) this->save(app);

    switch (tab_) {
      case 0: identityTab(app); break;
      case 1: kitsTab(app); break;
      case 2: stadiumTab(app); break;
      case 3: supportersTab(app); break;
      case 4: soundsTab(app); break;
      default: squadTab(app); break;
    }

    widgets::hintBar({{Action::PrevTab, "Aba anterior"}, {Action::NextTab, "Próxima aba"}, {Action::Back, "Voltar"}});
    if (u.interactive() && !widgets::isEditingText() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      if (dirty())
        app.confirm("Sair sem salvar?", "As alterações deste clube ainda não foram salvas.", "Sair sem salvar", [&app] { app.pop(); });
      else app.pop();
    }
  }

 private:
  // ---------------------------------------------------------------------------
  // Data
  // ---------------------------------------------------------------------------
  void load(App& app) {
    if (const Club* c = app.db().club(clubId_)) {
      club_ = *c;
      isNew_ = false;
    } else {
      isNew_ = true;
      club_ = Club{};
      club_.name = "Novo clube";
      club_.fullName = "Novo Clube";
      club_.shortName = "NOV";
      club_.country = "BRA";
      club_.primary = Rgb{24, 92, 60};
      club_.secondary = Rgb{246, 246, 240};
      club_.crest.primary = club_.primary;
      club_.crest.secondary = club_.secondary;
      club_.crest.accent = Rgb{240, 200, 60};
      club_.crest.text = "NC";
      ensureDefaultKits(club_);
    }
    saved_ = isNew_ ? std::string() : clubToJson(club_).dump();
  }

  bool dirty() const { return isNew_ || clubToJson(club_).dump() != saved_; }

  bool save(App& app) {
    club_.name = str::trim(club_.name);
    club_.fullName = str::trim(club_.fullName);
    club_.shortName = utf8::upper(str::trim(club_.shortName));
    club_.city = str::trim(club_.city);
    for (Kit& k : club_.kits) k.name = str::trim(k.name).empty() ? std::string(kitTypeLabel(k.type)) : str::trim(k.name);
    for (BannerSpec& b : club_.matchday.banners) b.text = str::trim(b.text);
    // a banner needs a text or a picture
    club_.matchday.banners.erase(std::remove_if(club_.matchday.banners.begin(), club_.matchday.banners.end(),
                                                [](const BannerSpec& b) { return b.text.empty() && b.image.empty(); }),
                                 club_.matchday.banners.end());
    if (club_.name.empty()) {
      app.toast("O clube precisa de um nome.", ToastKind::Warning);
      tab_ = 0;
      return false;
    }
    std::string err;
    if (isNew_) {
      auto id = app.db().createClub(club_, &err);
      if (!id) {
        app.toast("Não foi possível criar o clube: " + err, ToastKind::Error);
        return false;
      }
      clubId_ = *id;
      isNew_ = false;
    } else if (!app.db().saveClub(club_, &err)) {
      app.toast("Não foi possível salvar: " + err, ToastKind::Error);
      return false;
    }
    if (const Club* c = app.db().club(clubId_)) club_ = *c;
    saved_ = clubToJson(club_).dump();
    kitSel_ = std::clamp(kitSel_, 0, static_cast<int>(club_.kits.size()) - 1);
    app.toast("Clube salvo: vale a partir da próxima partida.", ToastKind::Success);
    return true;
  }

  void openColor(App& app, const char* title, Rgb* target) {
    app.openDialog(makeColorPicker(title, *target, [target](Rgb c) { *target = c; }, {club_.primary, club_.secondary}));
  }

  // ---------------------------------------------------------------------------
  // Identity and crest
  // ---------------------------------------------------------------------------
  void identityTab(App& app) {
    Ui& u = ui();
    float x = 64, w = 936, y = 244, lw = 220;
    auto label = [&](const char* t) { drawTextBox(t, {x, y, lw, 62}, ts(Face::Label, 20, theme::textSoft), HAlign::Left); };
    label("NOME");
    WidgetId nameId = wid("ce.name");
    u.setDefaultFocus(nameId);
    widgets::textField(nameId, {x + lw, y, w - lw, 62}, club_.name, "Nome do clube", 40);
    y += 74;
    label("NOME COMPLETO");
    widgets::textField(wid("ce.fullname"), {x + lw, y, w - lw, 62}, club_.fullName, "Nome oficial completo", 80);
    y += 74;
    label("SIGLA (ATÉ 4)");
    widgets::textField(wid("ce.short"), {x + lw, y, 200, 62}, club_.shortName, "ABC", 4);
    club_.shortName = utf8::upper(club_.shortName);
    drawTextBox("Usada no placar da partida.", {x + lw + 220, y, w - lw - 220, 62}, ts(Face::Body, 20, theme::textMuted), HAlign::Left);
    y += 74;
    label("CIDADE");
    widgets::textField(wid("ce.city"), {x + lw, y, w - lw, 62}, club_.city, "Cidade", 40);
    y += 74;
    label("PAÍS");
    widgets::ButtonOpts cb;
    cb.icon = Icon::Flag;
    cb.align = HAlign::Left;
    cb.textSize = 22;
    std::string cname = app.db().countryName(club_.country);
    if (widgets::button(wid("ce.country"), {x + lw, y, w - lw, 62}, cname.empty() ? club_.country : cname, cb)) {
      std::vector<PickerItem> items;
      for (const Country& c : app.db().countries()) items.push_back({c.code, c.name, c.code});
      std::string* target = &club_.country;
      app.openDialog(makeListPicker("País do clube", Icon::Flag, std::move(items), club_.country,
                                    [target](const std::string& code) { *target = code; }));
    }
    y += 74;
    float f = club_.info.founded <= 0 ? static_cast<float>(kFoundedUnknown) : static_cast<float>(club_.info.founded);
    if (widgets::slider(wid("ce.founded"), {x, y, w, 62}, "Fundação", f, kFoundedUnknown, 2026, 1,
                        f <= kFoundedUnknown ? std::string("\xE2\x80\x94") : std::to_string(static_cast<int>(f))))
      club_.info.founded = f <= kFoundedUnknown ? 0 : static_cast<int>(f);
    y += 74;
    float half = (w - 16) / 2;
    if (colorField(wid("ce.primary"), {x, y, half, 62}, "Cor principal", club_.primary)) openColor(app, "Cor principal do clube", &club_.primary);
    if (colorField(wid("ce.secondary"), {x + half + 16, y, half, 62}, "Cor secundária", club_.secondary))
      openColor(app, "Cor secundária do clube", &club_.secondary);
    y += 74;
    drawWrapped("As cores do clube aparecem nas cadeiras do estádio (quando a opção está ligada), na torcida, nas placas de LED e "
                "no placar. As cores dos uniformes são definidas na aba Uniformes.",
                {x, y + 6, w, 90}, ts(Face::Body, 20, theme::textMuted), 1.35f);

    // ---- crest ----
    float cx = 1032, cw = 824;
    Rectangle preview{cx, 244, 240, 240};
    draw::rounded(preview, 10, Color{0, 0, 0, 70});
    drawClubCrest(club_, draw::shrink(preview, 16));
    mediaField(app, "ce.crestimg", {cx + 264, 244, cw - 264, 90}, "Escudo importado", club_.crestImage, {MediaKind::Crest},
               "Nenhum (escudo provisório)");
    drawWrapped(club_.crestImage.empty() ? "Sem imagem, o jogo desenha um escudo provisório com as opções abaixo."
                                         : "A imagem importada substitui o escudo provisório em todas as telas.",
                {cx + 264, 346, cw - 264, 120}, ts(Face::Body, 20, theme::textMuted), 1.35f);
    bool drawn = club_.crestImage.empty();
    const char* why = "Com um escudo importado, o provisório não é usado.";
    float yy = 508;
    CrestSpec& cr = club_.crest;
    int d = widgets::selector(wid("ce.crestshape"), {cx, yy, cw, 62}, "Formato", crestShapeLabel(cr.shape), drawn);
    if (d) cr.shape = static_cast<CrestShape>((static_cast<int>(cr.shape) + d + kCrestShapeCount) % kCrestShapeCount);
    yy += 74;
    d = widgets::selector(wid("ce.crestpattern"), {cx, yy, cw, 62}, "Desenho", crestPatternLabel(cr.pattern), drawn);
    if (d) cr.pattern = static_cast<CrestPattern>((static_cast<int>(cr.pattern) + d + kCrestPatternCount) % kCrestPatternCount);
    yy += 74;
    float third = (cw - 32) / 3;
    if (colorField(wid("ce.crest1"), {cx, yy, third, 62}, "Cor 1", cr.primary, drawn)) openColor(app, "Cor 1 do escudo", &cr.primary);
    if (colorField(wid("ce.crest2"), {cx + third + 16, yy, third, 62}, "Cor 2", cr.secondary, drawn))
      openColor(app, "Cor 2 do escudo", &cr.secondary);
    if (colorField(wid("ce.crest3"), {cx + 2 * (third + 16), yy, third, 62}, "Detalhe", cr.accent, drawn))
      openColor(app, "Detalhe do escudo", &cr.accent);
    yy += 74;
    drawTextBox("TEXTO", {cx, yy, 110, 62}, ts(Face::Label, 20, drawn ? theme::textSoft : theme::textDisabled), HAlign::Left);
    widgets::textField(wid("ce.cresttext"), {cx + 110, yy, 200, 62}, cr.text, "ABC", 4, drawn);
    cr.text = utf8::upper(cr.text);
    widgets::ButtonOpts same;
    same.icon = Icon::Palette;
    same.enabled = drawn;
    same.disabledReason = why;
    same.textSize = 22;
    if (widgets::button(wid("ce.crestcolors"), {cx + 330, yy, cw - 330, 62}, "Usar as cores do clube", same)) {
      cr.primary = club_.primary;
      cr.secondary = club_.secondary;
    }
  }

  // ---------------------------------------------------------------------------
  // Kits
  // ---------------------------------------------------------------------------
  void drawKitStage(App& app) {
    if (club_.kits.empty()) return;
    kitSel_ = std::clamp(kitSel_, 0, static_cast<int>(club_.kits.size()) - 1);
    const Kit& kit = club_.kits[static_cast<size_t>(kitSel_)];
    bool keeper = kit.type == KitType::Goalkeeper;
    std::string key = kitToJson(kit).dump() + (keeper ? "|gk" : "|out");
    if (key != stageKey_) {
      stageKey_ = key;
      std::string w;
      Appearance look = generatedAppearance("rsf-kit-preview-" + club_.id);
      stage_.setFigure(kit, look, keeper ? 1 : 10, keeper ? 188 : 181, keeper ? render::FigureRole::Keeper : render::FigureRole::Outfield,
                       "rsf-kit-preview", pathToUtf8(app.paths().saves), render::BootSpec{}, &w);
      stageNote_ = w;
    }
    // slow turn with a pause facing the camera and one showing the back
    float t = app.time();
    float yaw = std::fmod(t * 24.0f, 360.0f);
    if (stage_.begin(1120, 1360, {0, 0.98f, 0}, 4.3f, yaw, 4.0f, Color{46, 56, 84, 255}, Color{14, 18, 32, 255})) {
      stage_.drawFloor(0.75f, Color{255, 255, 255, 16});
      stage_.drawFigure(0.0f, t, GetFrameTime());
      stage_.end();
    }
  }

  void kitsTab(App& app) {
    Ui& u = ui();
    if (club_.kits.empty()) ensureDefaultKits(club_);
    kitSel_ = std::clamp(kitSel_, 0, static_cast<int>(club_.kits.size()) - 1);
    // ---- list ----
    Rectangle listR{64, 244, 400, 560};
    WidgetId listId = wid("ce.kits");
    u.setDefaultFocus(listId);
    kitList_.selected = kitSel_;
    auto res = widgets::list(listId, listR, static_cast<int>(club_.kits.size()), 84, kitList_, [&](int i, Rectangle row, bool sel, bool foc) {
      const Kit& k = club_.kits[static_cast<size_t>(i)];
      draw::rounded({row.x, row.y + 3, row.width, row.height - 6}, 8,
                    sel && foc ? Color{255, 255, 255, 22} : (i % 2 ? theme::rowAlt : Color{0, 0, 0, 0}));
      if (sel) draw::rect({row.x, row.y + 10, 4, row.height - 20}, theme::lime);
      drawShirt(k, {row.x + 16, row.y + 10, 64, 64});
      drawTextBox(k.name, {row.x + 96, row.y + 8, row.width - 110, 38}, ts(Face::BodySemi, 24, theme::text), HAlign::Left, VAlign::Middle, 16);
      // second line: the kit type, or its design when the name already says the type
      std::string sub = kitTypeLabel(k.type);
      if (utf8::lower(k.name) == utf8::lower(sub)) sub = k.texture.empty() ? kitPatternLabel(k.pattern) : "Textura importada";
      drawTextBox(sub, {row.x + 96, row.y + 46, row.width - 110, 28}, ts(Face::Body, 19, theme::textMuted), HAlign::Left);
    });
    // only a real choice (arrows, click, Enter) picks another kit: the mouse
    // passing over the rows on its way to the editor does not
    bool click = u.in().mousePressed() || u.in().mouseReleased();
    if (res.activated >= 0) kitSel_ = res.activated;
    else if (res.changed && (click || !u.in().mouseMoved())) kitSel_ = kitList_.selected;
    Kit& kit = club_.kits[static_cast<size_t>(kitSel_)];

    widgets::ButtonOpts add;
    add.icon = Icon::Plus;
    add.enabled = static_cast<int>(club_.kits.size()) < kMaxKits;
    add.disabledReason = "Limite de uniformes atingido.";
    add.textSize = 22;
    if (widgets::button(wid("ce.kitadd"), {64, 818, 400, 60}, "Novo uniforme alternativo", add)) {
      Kit k = kit;
      k.type = KitType::Alternative;
      int n = 1;
      auto taken = [&](const std::string& id) {
        return std::any_of(club_.kits.begin(), club_.kits.end(), [&](const Kit& o) { return o.id == id; });
      };
      while (taken("alt-" + std::to_string(n))) ++n;
      k.id = "alt-" + std::to_string(n);
      k.name = "Alternativo " + std::to_string(n);
      club_.kits.push_back(k);
      kitSel_ = static_cast<int>(club_.kits.size()) - 1;
    }
    widgets::ButtonOpts del;
    del.icon = Icon::Trash;
    del.style = widgets::Style::Danger;
    bool removable = kit.type == KitType::Third || kit.type == KitType::Alternative;
    del.enabled = removable;
    del.disabledReason = "Principal, reserva e goleiro são obrigatórios.";
    del.textSize = 22;
    if (widgets::button(wid("ce.kitdel"), {64, 890, 400, 60}, "Excluir uniforme", del)) {
      int idx = kitSel_;
      std::string nm = kit.name;
      app.confirm("Excluir uniforme", "\xE2\x80\x9C" + nm + "\xE2\x80\x9D será removido ao salvar o clube.", "Excluir", [this, idx] {
        if (idx >= 0 && idx < static_cast<int>(club_.kits.size())) club_.kits.erase(club_.kits.begin() + idx);
        kitSel_ = std::clamp(idx - 1, 0, static_cast<int>(club_.kits.size()) - 1);
      }, true);
    }

    // ---- 3D preview ----
    Rectangle pv{484, 244, 560, 706};
    widgets::panel(pv);
    if (stage_.hasImage()) render::drawStageTexture(stage_.texture(), draw::shrink(pv, 6));
    else if (!stage_.failure().empty())
      drawWrapped(stage_.failure(), draw::shrink(pv, 40), ts(Face::Body, 22, theme::danger), 1.3f, HAlign::Center);
    drawTextBox("PRÉVIA 3D  \xC2\xB7  JOGADOR DA PARTIDA", {pv.x + 20, pv.y + pv.height - 44, pv.width - 160, 32},
                ts(Face::Label, 19, theme::textSoft), HAlign::Left);
    // the same kit as drawn by the menus (2D)
    Rectangle mini{pv.x + pv.width - 128, pv.y + pv.height - 196, 112, 180};
    draw::rounded(mini, 8, Color{0, 0, 0, 90});
    drawKitFull(kit, draw::shrink(mini, 8));
    drawTextBox("MENUS", {mini.x, mini.y - 26, mini.width, 24}, ts(Face::Label, 16, theme::textMuted), HAlign::Center);
    if (!stageNote_.empty()) drawWrapped(stageNote_, {pv.x + 20, pv.y + 16, pv.width - 40, 60}, ts(Face::BodySemi, 19, theme::warning), 1.25f);
    // clash warning against the home kit
    const Kit* home = club_.kitByType(KitType::Home);
    if (home && &kit != home && kit.type != KitType::Goalkeeper && kitsClash(kit, *home))
      drawWrapped("Parecido demais com o uniforme principal: em partidas contra clubes de cores parecidas pode haver confusão.",
                  {64, 962, 980, 40}, ts(Face::BodySemi, 19, theme::warning), 1.2f);

    // ---- editor ----
    float x = 1068, w = 788, y = 244;
    drawTextBox("NOME", {x, y, 120, 62}, ts(Face::Label, 20, theme::textSoft), HAlign::Left);
    widgets::textField(wid("ce.kitname"), {x + 120, y, w - 120, 62}, kit.name, "Nome do uniforme", 28);
    y += 74;
    bool painted = kit.texture.empty();
    int d = widgets::selector(wid("ce.kitpattern"), {x, y, w, 62}, "Desenho", kitPatternLabel(kit.pattern), painted);
    if (d) kit.pattern = static_cast<KitPattern>((static_cast<int>(kit.pattern) + d + kKitPatternCount) % kKitPatternCount);
    y += 74;
    float half = (w - 16) / 2;
    auto color = [&](const char* key, const char* lbl, Rgb& value, float cx, bool enabled = true) {
      if (colorField(wid(key), {cx, y, half, 62}, lbl, value, enabled)) {
        Rgb* target = &value;
        app.openDialog(makeColorPicker(std::string(lbl) + " do uniforme", value, [target](Rgb c) { *target = c; },
                                       {club_.primary, club_.secondary, kit.primary, kit.secondary}));
      }
    };
    color("ce.kitc1", "Principal", kit.primary, x, painted);
    color("ce.kitc2", "Secundária", kit.secondary, x + half + 16, painted);
    y += 74;
    color("ce.kitc3", "Detalhe", kit.tertiary, x, painted);
    color("ce.kitshorts", "Calção", kit.shorts, x + half + 16);
    y += 74;
    color("ce.kitsocks", "Meias", kit.socks, x);
    y += 74;
    bool numberAuto = kit.numberAuto;
    if (widgets::toggle(wid("ce.kitnumauto"), {x, y, half, 62}, "Número automático", numberAuto)) kit.numberAuto = numberAuto;
    color("ce.kitnum", "Cor do número", kit.numberColor, x + half + 16, !kit.numberAuto);
    y += 74;
    bool sleevesAuto = kit.sleevesAuto;
    if (widgets::toggle(wid("ce.kitsleevesauto"), {x, y, half, 62}, "Mangas automáticas", sleevesAuto)) kit.sleevesAuto = sleevesAuto;
    color("ce.kitsleeves", "Cor das mangas", kit.sleeves, x + half + 16, !kit.sleevesAuto);
    y += 74;
    mediaField(app, "ce.kittex", {x, y, w, 90}, "Textura 3D da camisa (substitui o desenho)", kit.texture, {MediaKind::Texture}, "Nenhuma");
    y += 102;
    mediaField(app, "ce.kitimg", {x, y, w, 90}, "Imagem da camisa nos menus", kit.image, {MediaKind::KitImage}, "Nenhuma (desenho do jogo)");
  }

  // ---------------------------------------------------------------------------
  // Stadium and supporters (3D venue)
  // ---------------------------------------------------------------------------
  void drawVenue(App& app) {
    const Stadium* st = app.db().stadium(club_.stadiumId);
    std::string key = (st ? stadiumToJson(*st).dump() : std::string("default")) + "|" + clubToJson(club_).dump() + (night_ ? "|n|" : "|d|") +
                      std::to_string(static_cast<int>(quality_));
    if (key != venueKey_) {
      venueKey_ = key;
      venue_.request(matchday::venuePreviewScene(st, club_, night_, quality_, app.paths(), &app.db().ads()), key);
    }
    bool crowd = tab_ == 3;
    int view = crowd ? crowdView_ : stadiumView_;
    venue_.render(crowd ? 1000 : 1060, crowd ? 562 : 596, static_cast<render::VenueView>(view), app.time(), GetFrameTime());
  }

  void venuePanel(App& app, Rectangle pv, int& view, const char* key) {
    widgets::panel(pv);
    Rectangle img = draw::shrink(pv, 4);
    if (venue_.hasImage()) render::drawStageTexture(venue_.texture(), img);
    else if (!venue_.failure().empty())
      drawWrapped(venue_.failure(), draw::shrink(pv, 60), ts(Face::Body, 24, theme::danger), 1.3f, HAlign::Center);
    else {
      widgets::loadingSpinner({pv.x + pv.width / 2, pv.y + pv.height / 2 - 20}, 28, theme::lime);
      drawTextBox("Montando a prévia 3D...", {pv.x, pv.y + pv.height / 2 + 30, pv.width, 40}, ts(Face::Body, 24, theme::textSoft),
                  HAlign::Center);
    }
    if (venue_.hasImage() && venue_.updating())
      widgets::badge({pv.x + pv.width - 196, pv.y + 16, 180, 34}, "ATUALIZANDO", theme::warning, theme::textOnLime);
    draw::gradientV({img.x, img.y + img.height - 64, img.width, 64}, Color{0, 0, 0, 0}, Color{0, 0, 0, 170});
    drawTextBox(std::string("PRÉVIA 3D  \xC2\xB7  MESMA CENA DAS PARTIDAS  \xC2\xB7  QUALIDADE ") + utf8::upper(render::qualityLabel(quality_)),
                {pv.x + 20, pv.y + pv.height - 42, pv.width - 40, 30}, ts(Face::Label, 18, theme::textSoft), HAlign::Left);
    if (!venue_.warning().empty())
      drawWrapped(venue_.warning(), {pv.x + 20, pv.y + 16, pv.width - 240, 80}, ts(Face::BodySemi, 20, theme::warning), 1.25f);
    float y = pv.y + pv.height + 12;
    int d = widgets::selector(wid(std::string(key) + ".view"), {pv.x, y, 500, 62}, "Vista",
                              render::venueViewLabel(static_cast<render::VenueView>(view)));
    if (d) view = (view + d + render::kVenueViewCount) % render::kVenueViewCount;
    widgets::toggle(wid(std::string(key) + ".night"), {pv.x + 516, y, 330, 62}, "Noite (refletores)", night_);
    (void)app;
  }

  void stadiumTab(App& app) {
    Database& db = app.db();
    const Stadium* st = db.stadium(club_.stadiumId);
    Rectangle card{64, 244, 700, 756};
    widgets::panel(card);
    Rectangle photo{card.x + 20, card.y + 20, card.width - 40, 340};
    draw::rounded(photo, 8, Color{0, 0, 0, 90});
    const Texture2D* t = st && !st->image.empty() ? textures().get(st->image, 1024) : nullptr;
    if (t) draw::textureFit(*t, draw::shrink(photo, 4), WHITE, true);
    else drawIcon(Icon::Stadium, draw::center(photo, 110, 110), Color{255, 255, 255, 40});
    float y = photo.y + photo.height + 16;
    drawTextBox(st ? st->name : std::string("Sem estádio próprio"), {card.x + 24, y, card.width - 48, 52}, ts(Face::Display, 40, theme::text),
                HAlign::Left, VAlign::Middle, 24);
    y += 56;
    std::string sub = st ? (st->city.empty() ? db.countryName(st->country) : st->city + ", " + db.countryName(st->country))
                         : std::string("Partidas em casa usam um estádio padrão de 30.000 lugares.");
    drawTextBox(sub, {card.x + 24, y, card.width - 48, 32}, ts(Face::Body, 22, theme::textSoft), HAlign::Left, VAlign::Middle, 16);
    y += 36;
    if (st) {
      drawTextBox(stadiumSummary(*st), {card.x + 24, y, card.width - 48, 32}, ts(Face::Body, 21, theme::textMuted), HAlign::Left,
                  VAlign::Middle, 14);
      y += 36;
      auto users = db.clubsAtStadium(st->id);
      std::vector<std::string> others;
      for (const Club* c : users)
        if (c->id != club_.id) others.push_back(c->name);
      if (!others.empty())
        drawTextBox("Também é a casa de: " + str::join(others, ", "), {card.x + 24, y, card.width - 48, 32}, ts(Face::Body, 21, theme::textMuted),
                    HAlign::Left, VAlign::Middle, 14);
    }
    float by = card.y + card.height - 158;
    widgets::ButtonOpts pick;
    pick.icon = Icon::Swap;
    pick.textSize = 22;
    if (widgets::button(wid("ce.stpick"), {card.x + 24, by, card.width - 48, 62}, "Trocar estádio", pick)) {
      std::vector<PickerItem> items{{"", "Sem estádio próprio", "Estádio padrão de 30.000 lugares"}};
      for (const Stadium* s : db.stadiums())
        items.push_back({s->id, s->name, (s->city.empty() ? db.countryName(s->country) : s->city) + "  \xC2\xB7  " + str::thousands(s->capacity) + " lugares"});
      std::string* target = &club_.stadiumId;
      app.openDialog(makeListPicker("Estádio do clube", Icon::Stadium, std::move(items), club_.stadiumId,
                                    [target](const std::string& id) { *target = id; }));
    }
    by += 74;
    float half = (card.width - 48 - 16) / 2;
    widgets::ButtonOpts edit;
    edit.icon = Icon::Edit;
    edit.enabled = st != nullptr;
    edit.disabledReason = "O clube não tem estádio próprio.";
    edit.textSize = 22;
    std::string clubId = isNew_ ? std::string() : club_.id;
    if (widgets::button(wid("ce.stedit"), {card.x + 24, by, half, 62}, "Editar estádio", edit) && st)
      app.push(makeStadiumEditorScreen(st->id, clubId));
    widgets::ButtonOpts nw;
    nw.icon = Icon::Plus;
    nw.textSize = 22;
    if (widgets::button(wid("ce.stnew"), {card.x + 24 + half + 16, by, half, 62}, "Novo estádio", nw)) {
      // the editor below stays on the stack, so `this` outlives the stadium editor
      app.push(makeStadiumEditorScreen({}, clubId, [this](const std::string& id) { club_.stadiumId = id; }));
    }

    venuePanel(app, {796, 244, 1060, 596}, stadiumView_, "ce.st");
    drawWrapped("A prévia usa as cores e a torcida deste clube, inclusive alterações ainda não salvas.",
                {796, 934, 1060, 40}, ts(Face::Body, 19, theme::textMuted), 1.25f);
  }

  void supportersTab(App& app) {
    Ui& u = ui();
    venuePanel(app, {64, 244, 1000, 562}, crowdView_, "ce.cr");
    float x = 1096, w = 760, y = 244;
    CrowdLook& c = club_.matchday.crowd;
    float share = std::round(c.clubShare * 100.0f);
    WidgetId first = wid("ce.crshare");
    u.setDefaultFocus(first);
    if (widgets::slider(first, {x, y, w, 62}, "Com as cores do clube", share, 0, 100, 5, str::fmt("%d%%", static_cast<int>(share))))
      c.clubShare = share / 100.0f;
    y += 74;
    widgets::toggle(wid("ce.crcustom"), {x, y, w, 62}, "Cores próprias da torcida", c.customColors);
    y += 74;
    float half = (w - 16) / 2;
    if (colorField(wid("ce.crA"), {x, y, half, 62}, "Cor 1", c.customColors ? c.colorA : club_.primary, c.customColors))
      openColor(app, "Cor 1 da torcida", &c.colorA);
    if (colorField(wid("ce.crB"), {x + half + 16, y, half, 62}, "Cor 2", c.customColors ? c.colorB : club_.secondary, c.customColors))
      openColor(app, "Cor 2 da torcida", &c.colorB);
    y += 74;
    float flags = std::round(c.flags * 1000.0f) / 10.0f;
    if (widgets::slider(wid("ce.crflags"), {x, y, w, 62}, "Bandeiras", flags, 0, 20, 0.5f, str::decimal(flags, 1) + "%"))
      c.flags = flags / 100.0f;
    y += 74;
    int d = widgets::selector(wid("ce.crpattern"), {x, y, w, 62}, "Desenho da bandeira", flagPatternLabel(club_.matchday.flagPattern));
    if (d) club_.matchday.flagPattern = (club_.matchday.flagPattern + d + kFlagPatternCount) % kFlagPatternCount;
    y += 82;

    // ---- banners ----
    auto& banners = club_.matchday.banners;
    widgets::sectionTitle({x, y, w - 200, 44}, "Faixas", str::fmt("%zu de %d", banners.size(), kMaxBanners));
    widgets::ButtonOpts add;
    add.icon = Icon::Plus;
    add.enabled = static_cast<int>(banners.size()) < kMaxBanners;
    add.disabledReason = "Limite de faixas atingido.";
    add.textSize = 22;
    if (widgets::button(wid("ce.bnadd"), {x + w - 184, y - 4, 184, 54}, "Adicionar", add)) addBanner();
    y += 58;
    if (banners.empty()) {
      drawWrapped("Sem faixas próprias: o jogo pendura faixas com o nome do clube nas cores dele. Uma faixa pode ter texto, "
                  "imagem ou os dois.",
                  {x, y + 4, w, 90}, ts(Face::Body, 20, theme::textMuted), 1.3f);
    }
    int remove = -1;
    for (size_t i = 0; i < banners.size(); ++i) {
      BannerSpec& b = banners[i];
      float rowY = y + static_cast<float>(i) * 62;
      if (rowY + 56 > 1004) break;
      widgets::textField(wid("ce.bntext", static_cast<int>(i)), {x, rowY, w - 304, 56}, b.text,
                         b.image.empty() ? "Texto da faixa" : "Texto (opcional)", 28);
      if (pictureButton(wid("ce.bnimg", static_cast<int>(i)), {x + w - 296, rowY, 60, 56}, b.image))
        pickBannerPicture(app, static_cast<int>(i));
      if (swatchButton(wid("ce.bnbg", static_cast<int>(i)), {x + w - 228, rowY, 76, 56}, b.background)) openColor(app, "Fundo da faixa", &b.background);
      if (swatchButton(wid("ce.bnfg", static_cast<int>(i)), {x + w - 144, rowY, 76, 56}, b.color)) openColor(app, "Texto da faixa", &b.color);
      widgets::ButtonOpts rm;
      rm.icon = Icon::Close;
      if (widgets::button(wid("ce.bnrm", static_cast<int>(i)), {x + w - 60, rowY, 60, 56}, "", rm)) remove = static_cast<int>(i);
    }
    if (remove >= 0) banners.erase(banners.begin() + remove);
    drawWrapped("Cores, bandeiras e faixas valem para a torcida deste clube em todas as partidas (em casa e fora).",
                {64, 892, 1000, 60}, ts(Face::Body, 19, theme::textMuted), 1.25f);
  }

  // Picture button of a banner row: the picture itself when there is one
  // (whole, centred), else the image icon.
  bool pictureButton(WidgetId id, Rectangle r, const std::string& file) {
    widgets::ButtonOpts o;
    o.icon = file.empty() ? Icon::Image : Icon::None;
    bool hit = widgets::button(id, r, "", o);
    if (!file.empty()) {
      Rectangle box = draw::shrink(r, 8);
      if (const Texture2D* t = textures().get(file, 256)) {
        float s = std::min(box.width / static_cast<float>(t->width), box.height / static_cast<float>(t->height));
        Rectangle dst{box.x + (box.width - t->width * s) / 2, box.y + (box.height - t->height * s) / 2, t->width * s, t->height * s};
        DrawTexturePro(*t, {0, 0, static_cast<float>(t->width), static_cast<float>(t->height)}, dst, {0, 0}, 0, WHITE);
      } else {
        drawIcon(Icon::Warning, draw::shrink(r, 14), theme::warning);  // the file is gone: the banner shows its text only
      }
    }
    return hit;
  }

  // Picture of banner `index` from the media library ("Nenhum" removes it).
  // The callback finds the banner again by position (the picker is modal).
  void pickBannerPicture(App& app, int index) {
    auto& banners = club_.matchday.banners;
    if (index < 0 || index >= static_cast<int>(banners.size())) return;
    pickMedia(app, "Imagem da faixa", {MediaKind::BannerImage, MediaKind::Crest, MediaKind::AdBoard, MediaKind::LeagueLogo,
                                       MediaKind::Background, MediaKind::StadiumPhoto},
              banners[static_cast<size_t>(index)].image, true, [this, index](const MediaItem* m) {
                auto& list = club_.matchday.banners;
                if (index >= static_cast<int>(list.size())) return;
                list[static_cast<size_t>(index)].image = m ? m->file : std::string();
              });
  }

  // Tour: the first banner picture of the library on banner `index`.
  bool tourBannerPicture(int index) {
    auto& banners = club_.matchday.banners;
    if (!app_ || index < 0 || index >= static_cast<int>(banners.size())) return false;
    std::vector<const MediaItem*> items = app_->media().items(MediaKind::BannerImage);
    if (items.empty()) return false;
    banners[static_cast<size_t>(index)].image = items.front()->file;
    return true;
  }

  // New banner with the club name in its colours (alternating with the
  // inverted colours, so neighbouring banners differ).
  void addBanner() {
    auto& banners = club_.matchday.banners;
    if (static_cast<int>(banners.size()) >= kMaxBanners) return;
    BannerSpec b;
    b.text = utf8::upper(club_.name);
    bool flip = banners.size() % 2 == 1;
    b.background = flip ? club_.secondary : club_.primary;
    b.color = flip ? club_.primary : club_.secondary;
    banners.push_back(b);
  }

  // ---------------------------------------------------------------------------
  // Sounds
  // ---------------------------------------------------------------------------
  void soundsTab(App& app) {
    float x = 64, w = 1100, y = 244;
    struct Row {
      const char* key;
      const char* title;
      const char* help;
      std::string* file;
      std::vector<MediaKind> kinds;
    };
    Row rows[] = {
        {"ce.anthem", "Hino", "Toca na apresentação das partidas em que o clube é o mandante.", &club_.audio.anthem, {MediaKind::Anthem}},
        {"ce.chant", "Canto da torcida", "Repete durante as partidas do clube (em casa e fora), no lugar do canto sintetizado.",
         &club_.audio.chant, {MediaKind::Chant}},
        {"ce.goal", "Som de gol", "Toca depois de cada gol do clube.", &club_.audio.goal, {MediaKind::Effect, MediaKind::Music}},
    };
    for (Row& r : rows) {
      widgets::panel({x, y, w, 210});
      drawTextBox(r.title, {x + 24, y + 16, w - 48, 40}, ts(Face::Heading, 30, theme::text), HAlign::Left);
      drawTextBox(r.help, {x + 24, y + 56, w - 48, 30}, ts(Face::Body, 21, theme::textMuted), HAlign::Left, VAlign::Middle, 15);
      mediaField(app, r.key, {x + 24, y + 96, w - 48 - 220, 90}, "Arquivo", *r.file, r.kinds, "Som do jogo");
      listenButton(app, r.key, {x + w - 224, y + 124, 200, 74}, *r.file);
      y += 226;
    }
    Rectangle note{1196, 244, 660, 662};
    widgets::panel(note);
    drawTextBox("Onde cada som toca", {note.x + 24, note.y + 18, note.width - 48, 40}, ts(Face::Heading, 28, theme::text), HAlign::Left);
    const Stadium* st = app.db().stadium(club_.stadiumId);
    std::string amb = st && !st->layout.ambience.empty() ? "O estádio do clube tem som ambiente próprio (editor de estádio)."
                                                         : "O som ambiente da torcida vem do estádio (editor de estádio) ou dos sons do sistema.";
    drawWrapped("Arquivos importados ficam em saves/media/ e entram automaticamente nas partidas do clube. "
                "Sem arquivo, o jogo usa os sons sintetizados próprios dele.\n\n" + amb +
                    "\n\nUse somente gravações que você tem direito de usar.",
                {note.x + 24, note.y + 72, note.width - 48, note.height - 96}, ts(Face::Body, 22, theme::textSoft), 1.4f);
  }

  // ---------------------------------------------------------------------------
  // Squad (saved at once: the player editor and these actions write the
  // squad file directly)
  // ---------------------------------------------------------------------------
  void squadTab(App& app) {
    Ui& u = ui();
    if (isNew_) {
      Rectangle r{64, 244, 1792, 260};
      widgets::panel(r);
      drawWrapped("Salve o clube primeiro. Depois disso você pode criar jogadores, editar cada um deles e completar o elenco com "
                  "jogadores genéricos.",
                  draw::shrink(r, 48), ts(Face::Body, 26, theme::textSoft), 1.35f, HAlign::Center);
      return;
    }
    Database& db = app.db();
    const std::vector<Player>& squad = db.squad(clubId_);
    // goalkeepers first, then defenders, midfielders and forwards; by number
    std::vector<size_t> order(squad.size());
    std::iota(order.begin(), order.end(), size_t{0});
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
      const Player& pa = squad[a];
      const Player& pb = squad[b];
      int la = static_cast<int>(posLine(pa.mainPos())), lb = static_cast<int>(posLine(pb.mainPos()));
      if (la != lb) return la < lb;
      int na = pa.number > 0 ? pa.number : 1000, nb = pb.number > 0 ? pb.number : 1000;
      return na < nb;
    });
    const Kit& home = club_.homeKit();
    const Kit* keeperKit = club_.goalkeeperKit();
    const RatingModel& rm = ratingModel();

    Rectangle listR{64, 244, 1100, 744};
    WidgetId listId = wid("ce.squad");
    u.setDefaultFocus(listId);
    const Player* sel = nullptr;
    if (squad.empty()) {
      widgets::panel(listR);
      drawWrapped("O clube ainda não tem jogadores. Crie jogadores um a um ou use \xE2\x80\x9C" "Completar elenco\xE2\x80\x9D para gerar "
                  "jogadores genéricos e fictícios.",
                  draw::shrink(listR, 70), ts(Face::Body, 24, theme::textMuted), 1.35f, HAlign::Center);
    } else {
      squadList_.selected = std::clamp(squadList_.selected, 0, static_cast<int>(order.size()) - 1);
      auto res = widgets::list(listId, listR, static_cast<int>(order.size()), 78, squadList_, [&](int i, Rectangle row, bool s, bool foc) {
        const Player& p = squad[order[static_cast<size_t>(i)]];
        draw::rounded({row.x, row.y + 3, row.width, row.height - 6}, 8,
                      s && foc ? Color{255, 255, 255, 22} : (i % 2 ? theme::rowAlt : Color{0, 0, 0, 0}));
        if (s) draw::rect({row.x, row.y + 10, 4, row.height - 20}, theme::lime);
        const Kit* kit = p.isGoalkeeper() && keeperKit ? keeperKit : &home;
        drawPlayerAvatar(p, kit, {row.x + 16, row.y + 8, 62, 62});
        drawTextBox(p.number > 0 ? std::to_string(p.number) : std::string("\xE2\x80\x94"), {row.x + 88, row.y, 60, row.height},
                    ts(Face::Heading, 30, theme::textSoft), HAlign::Center);
        drawTextBox(p.name, {row.x + 160, row.y + 8, row.width - 460, 36}, ts(Face::BodySemi, 24, theme::text), HAlign::Left,
                    VAlign::Middle, 16);
        const PositionDef& pd = rm.position(p.mainPos());
        std::string sub = pd.name;
        std::string country = db.countryName(p.nationality);
        if (!country.empty()) sub += "  \xC2\xB7  " + country;
        if (std::optional<int> age = p.age(db.universe().referenceDate)) sub += str::fmt("  \xC2\xB7  %d anos", *age);
        drawTextBox(sub, {row.x + 160, row.y + 44, row.width - 460, 26}, ts(Face::Body, 19, theme::textMuted), HAlign::Left,
                    VAlign::Middle, 14);
        if (isGenericPlayer(p)) widgets::badge({row.x + row.width - 290, row.y + 23, 150, 32}, "GENÉRICO", theme::warning, theme::textOnLime);
        else if (p.custom) widgets::badge({row.x + row.width - 290, row.y + 23, 150, 32}, "CRIADO", theme::lime, theme::textOnLime);
        drawTextBox(pd.shortLabel, {row.x + row.width - 128, row.y, 50, row.height}, ts(Face::Heading, 22, theme::textSoft), HAlign::Right);
        widgets::ratingPill({row.x + row.width - 70, row.y + 22, 56, 34}, p.overall());
      });
      sel = &squad[order[static_cast<size_t>(squadList_.selected)]];
      if (res.activated >= 0) {
        app.push(makePlayerEditorScreen(clubId_, squad[order[static_cast<size_t>(res.activated)]].id));
        return;
      }
    }

    // ---- summary and actions ----
    float x = 1196, w = 660;
    Rectangle sum{x, 244, w, 236};
    widgets::panel(sum);
    int byLine[4] = {0, 0, 0, 0};
    for (const Player& p : squad) ++byLine[static_cast<int>(posLine(p.mainPos()))];
    drawTextBox(squad.size() == 1 ? std::string("1 jogador") : str::fmt("%zu jogadores", squad.size()), {sum.x + 24, sum.y + 16, w - 48, 52},
                ts(Face::Display, 44, theme::text), HAlign::Left);
    drawTextBox(str::fmt("GOL %d  \xC2\xB7  DEF %d  \xC2\xB7  MEI %d  \xC2\xB7  ATA %d", byLine[0], byLine[1], byLine[2], byLine[3]),
                {sum.x + 24, sum.y + 74, w - 48, 34}, ts(Face::Heading, 24, theme::textSoft), HAlign::Left);
    int level = squadLevel(squad);
    drawTextBox(level > 0 ? str::fmt("Geral médio dos 14 melhores: %d", level) : std::string("Sem jogadores."), {sum.x + 24, sum.y + 112, w - 48, 32},
                ts(Face::Body, 21, theme::textMuted), HAlign::Left);
    std::string warn;
    if (squad.size() < 11) warn = "Partidas exigem pelo menos 11 jogadores.";
    else if (byLine[0] == 0) warn = "Nenhum goleiro: um jogador de linha vai para o gol.";
    if (!warn.empty()) drawTextBox(warn, {sum.x + 24, sum.y + 150, w - 48, 32}, ts(Face::Body, 21, theme::warning), HAlign::Left);
    else drawTextBox("Pronto para as partidas.", {sum.x + 24, sum.y + 150, w - 48, 32}, ts(Face::Body, 21, theme::success), HAlign::Left);

    float by = 500;
    widgets::ButtonOpts add;
    add.style = widgets::Style::Primary;
    add.icon = Icon::Plus;
    if (widgets::button(wid("ce.playernew"), {x, by, w, 64}, "Novo jogador", add)) {
      app.push(makePlayerEditorScreen(clubId_, {}));
      return;
    }
    by += 76;
    widgets::ButtonOpts edit;
    edit.icon = Icon::Edit;
    edit.enabled = sel != nullptr;
    edit.disabledReason = "Nenhum jogador selecionado.";
    if (widgets::button(wid("ce.playeredit"), {x, by, w, 64}, "Editar jogador", edit) && sel) {
      app.push(makePlayerEditorScreen(clubId_, sel->id));
      return;
    }
    by += 76;
    widgets::ButtonOpts del;
    del.style = widgets::Style::Danger;
    del.icon = Icon::Trash;
    del.enabled = sel && sel->custom;
    del.disabledReason = "Só jogadores criados no editor podem ser removidos; os originais podem ser editados.";
    if (widgets::button(wid("ce.playerdel"), {x, by, w, 64}, "Remover do elenco", del) && sel && sel->custom) {
      std::string id = sel->id, nm = sel->name;
      app.confirm("Remover jogador", "\xE2\x80\x9C" + nm + "\xE2\x80\x9D sai do elenco e é excluído.", "Remover",
                  [&app, id] {
                    std::string err;
                    if (!removeCustomPlayer(app.db(), id, &err)) app.toast("Não foi possível remover: " + err, ToastKind::Error);
                    else app.toast("Jogador removido do elenco.", ToastKind::Success);
                  },
                  true);
    }
    by += 76;
    std::vector<Pos> missing = missingSquadPositions(squad);
    widgets::ButtonOpts fill;
    fill.icon = Icon::Users;
    fill.enabled = !missing.empty();
    fill.disabledReason = "O elenco já tem goleiros, defensores, meio-campistas e atacantes suficientes.";
    std::string fillLabel = missing.empty() ? std::string("Completar elenco") : str::fmt("Completar elenco (+%zu)", missing.size());
    if (widgets::button(wid("ce.squadfill"), {x, by, w, 64}, fillLabel, fill) && !missing.empty()) {
      std::string id = clubId_;
      app.confirm("Completar elenco",
                  str::fmt("Serão criados %zu jogadores genéricos e fictícios (\xE2\x80\x9CGenérico 1\xE2\x80\x9D, "
                           "\xE2\x80\x9CGenérico 2\xE2\x80\x9D...) até o elenco ter 2 goleiros, 6 defensores, 6 meio-campistas e 4 "
                           "atacantes. Eles podem ser editados ou removidos depois.",
                           missing.size()),
                  "Completar", [&app, id] {
                    std::string err;
                    int n = completeSquad(app.db(), id, &err);
                    if (n < 0) app.toast("Não foi possível completar: " + err, ToastKind::Error);
                    else app.toast(str::fmt("%d jogadores genéricos adicionados ao elenco.", n), ToastKind::Success);
                  });
    }
    by += 84;
    drawWrapped("O elenco é salvo na hora (não depende do botão Salvar) e vale a partir da próxima partida. Jogadores originais "
                "editados voltam ao original com \xE2\x80\x9CRestaurar original\xE2\x80\x9D na lista de clubes.",
                {x, by, w, 1000 - by}, ts(Face::Body, 20, theme::textMuted), 1.35f);
  }

  std::string clubId_;
  int tab_ = 0;
  bool loaded_ = false;
  App* app_ = nullptr;  // set on enter (tour commands)
  bool isNew_ = false;
  Club club_;
  std::string saved_;
  int kitSel_ = 0;
  widgets::ListState kitList_;
  render::PreviewStage stage_;
  std::string stageKey_, stageNote_;
  render::VenuePreview venue_;
  std::string venueKey_;
  render::Quality quality_ = render::Quality::Medium;
  bool night_ = false;
  int stadiumView_ = 0;
  int crowdView_ = static_cast<int>(render::VenueView::HomeStand);
  widgets::ListState squadList_;
};

}  // namespace

std::unique_ptr<Screen> makeClubEditorScreen(std::string clubId, ClubEditorTab tab) {
  return std::make_unique<ClubEditorScreen>(std::move(clubId), tab);
}

}  // namespace rsf
