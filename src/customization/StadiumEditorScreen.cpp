#include "customization/StadiumEditorScreen.hpp"

#include <algorithm>
#include <cmath>

#include "app/App.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "customization/ColorPicker.hpp"
#include "customization/EditorWidgets.hpp"
#include "customization/MediaDialogs.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Text.hpp"
#include "graphics/TextureCache.hpp"
#include "graphics/Theme.hpp"
#include "matchday/MatchBuilder.hpp"
#include "render/PreviewStage.hpp"
#include "render/StadiumModel.hpp"
#include "render/VenuePreview.hpp"
#include "ui/Widgets.hpp"

namespace rsf {

namespace {

constexpr float kPvX = 64, kPvY = 160, kPvW = 1168, kPvH = 657;  // 16:9 preview
constexpr float kEdX = 1264, kEdW = 592;                         // editor column
constexpr int kPreviewW = 1168, kPreviewH = 657;
constexpr float kStadiumLength = 230.0f;  // metres: typical outer length used by "ajustar"

const char* sizeName(int s) { return s == 0 ? "pequeno" : s == 1 ? "médio" : "grande"; }
const char* roofName(int r) { return r == 0 ? "sem cobertura" : r == 1 ? "cobertura parcial" : "coberto"; }
std::string distanceName(float d) {
  return d < 9.0f ? "próximo do campo" : d >= 14.0f ? "distante, com pista" : "padrão";
}

// Club whose colours the preview uses (seats in club colours, home fans).
Club neutralClub(const Stadium& st) {
  Club c;
  c.id = "rsf-preview-" + (st.id.empty() ? std::string("novo") : st.id);
  c.name = st.name.empty() ? std::string("Estádio") : st.name;
  c.primary = Rgb{34, 66, 150};
  c.secondary = Rgb{240, 242, 246};
  return c;
}

std::string scaleText(float s) {
  std::string t = s >= 10.0f ? str::fmt("%.0f", s) : s >= 1.0f ? str::fmt("%.2f", s) : s >= 0.1f ? str::fmt("%.3f", s) : str::fmt("%.4f", s);
  return "\xC3\x97" + str::replaceAll(t, ".", ",");
}

}  // namespace

// Short description of a stadium (used by the list and the club editor).
std::string stadiumSummary(const Stadium& st) {
  render::StadiumSpec sp = render::resolveStadium(st.layout, st.capacity, Rgb{}, Rgb{}, st.layout.model);
  std::string s = str::thousands(st.capacity) + " lugares  \xC2\xB7  " + surfaceLabel(st.surface);
  if (!st.layout.model.empty() && st.layout.modelOnly) return s + "  \xC2\xB7  modelo 3D importado";
  s += str::fmt("  \xC2\xB7  %s, %s", sizeName(sp.size), roofName(sp.roof));
  if (!st.layout.model.empty()) s += " + modelo 3D";
  return s;
}

namespace {

// ---------------------------------------------------------------------------
// Editor
// ---------------------------------------------------------------------------
class StadiumEditorScreen : public Screen {
 public:
  StadiumEditorScreen(std::string stadiumId, std::string clubId, std::function<void(const std::string&)> onSaved)
      : stadiumId_(std::move(stadiumId)), clubId_(std::move(clubId)), onSaved_(std::move(onSaved)) {}
  const char* name() const override { return "stadium-editor"; }
  Backdrop backdrop() const override { return Backdrop::Hub; }

  void onEnter(App& app) override {
    if (!loaded_) {
      loaded_ = true;
      load(app);
    }
    std::string note;
    quality_ = std::min(matchday::resolveQuality(app.settings(), &note), render::Quality::High);
  }
  void onLeave(App& app) override {
    preview_.shutdown();
    requestedKey_.clear();
    if (!st_.layout.ambience.empty() && app.audio().previewIsFile(app.paths().resolveSavesRelative(st_.layout.ambience)))
      app.audio().previewClose();
  }

  bool tourCommand(std::string_view name, int value) override {
    if (name == "view") view_ = std::clamp(value, 0, render::kVenueViewCount - 1);
    else if (name == "tab") tab_ = std::clamp(value, 0, 2);
    else if (name == "night") night_ = value != 0;
    else return false;
    return true;
  }

  void drawWorld(App& app) override {
    Club neutral;
    const Club* home = previewClub(app);
    if (!home) {
      neutral = neutralClub(st_);
      home = &neutral;
    }
    std::string key = stadiumToJson(st_).dump() + "|" + clubToJson(*home).dump() + (night_ ? "|n|" : "|d|") +
                      std::to_string(static_cast<int>(quality_));
    if (key != requestedKey_) {
      requestedKey_ = key;
      preview_.request(matchday::venuePreviewScene(&st_, *home, night_, quality_, app.paths(), &app.db().ads()), key);
    }
    preview_.render(kPreviewW, kPreviewH, static_cast<render::VenueView>(view_), app.time(), GetFrameTime());
  }

  void frame(App& app) override {
    Ui& u = ui();
    if (st_.layout.model != lastModel_) {
      // a model chosen now: when its size in the file's units is far from a
      // stadium (centimetres, inches...), start from a fitting scale
      lastModel_ = st_.layout.model;
      if (const MediaItem* m = lastModel_.empty() ? nullptr : app.media().findByFile(lastModel_)) {
        float len = std::max(m->sizeX, m->sizeZ) * st_.layout.modelScale;
        if (len > 0.0f && (len < 60.0f || len > 600.0f)) fitScale(*m, true, &app);
      }
    }
    widgets::header(isNew_ ? "Novo estádio" : "Editor de estádio", st_.name.empty() ? "Sem nome" : st_.name,
                    dirty() ? "Alterações não salvas" : "");
    previewPanel(app);
    actions(app);

    static const std::vector<std::string> kTabs{"Dados", "Estrutura", "Modelo 3D e som"};
    widgets::tabs(wid("st.tabs"), {kEdX, 160, kEdW, 64}, kTabs, tab_);
    if (tab_ == 0) dataTab(app);
    else if (tab_ == 1) structureTab(app);
    else modelTab(app);

    widgets::hintBar({{Action::PrevTab, "Aba anterior"}, {Action::NextTab, "Próxima aba"}, {Action::Back, "Voltar"}});
    if (u.interactive() && !widgets::isEditingText() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      if (dirty())
        app.confirm("Sair sem salvar?", "As alterações deste estádio ainda não foram salvas.", "Sair sem salvar", [&app] { app.pop(); });
      else app.pop();
    }
  }

 private:
  void load(App& app) {
    if (const Stadium* s = app.db().stadium(stadiumId_)) {
      st_ = *s;
      isNew_ = false;
      saved_ = stadiumToJson(st_).dump();
      lastModel_ = st_.layout.model;
      return;
    }
    isNew_ = true;
    st_ = Stadium{};
    st_.name = "Novo estádio";
    st_.capacity = 20000;
    st_.country = "BRA";
    if (const Club* c = app.db().club(clubId_)) {
      st_.name = "Estádio do " + c->name;
      st_.city = c->city;
      st_.region = c->region;
      st_.country = c->country;
    }
    saved_.clear();
  }

  bool dirty() const { return isNew_ || stadiumToJson(st_).dump() != saved_; }

  const Club* previewClub(App& app) const {
    if (const Club* c = app.db().club(clubId_)) return c;
    auto users = app.db().clubsAtStadium(st_.id);
    return users.empty() ? nullptr : users.front();
  }

  // ---- left: preview and actions ----
  void previewPanel(App& app) {
    Rectangle pv{kPvX, kPvY, kPvW, kPvH};
    widgets::panel(pv);
    Rectangle img = draw::shrink(pv, 4);
    if (preview_.hasImage()) {
      render::drawStageTexture(preview_.texture(), img);
    } else if (!preview_.failure().empty()) {
      drawWrapped(preview_.failure(), draw::shrink(pv, 60), ts(Face::Body, 24, theme::danger), 1.3f, HAlign::Center);
    } else {
      widgets::loadingSpinner({pv.x + pv.width / 2, pv.y + pv.height / 2 - 20}, 28, theme::lime);
      drawTextBox("Montando a prévia 3D...", {pv.x, pv.y + pv.height / 2 + 30, pv.width, 40}, ts(Face::Body, 24, theme::textSoft),
                  HAlign::Center);
    }
    if (preview_.hasImage() && preview_.updating())
      widgets::badge({pv.x + pv.width - 196, pv.y + 16, 180, 34}, "ATUALIZANDO", theme::warning, theme::textOnLime);
    // caption over a dark strip at the bottom
    draw::gradientV({img.x, img.y + img.height - 70, img.width, 70}, Color{0, 0, 0, 0}, Color{0, 0, 0, 170});
    drawTextBox(std::string("PRÉVIA 3D  \xC2\xB7  MESMA CENA DAS PARTIDAS  \xC2\xB7  QUALIDADE ") + utf8::upper(render::qualityLabel(quality_)),
                {pv.x + 22, pv.y + pv.height - 46, pv.width - 44, 32}, ts(Face::Label, 19, theme::textSoft), HAlign::Left);
    if (preview_.ready())
      drawTextBox(str::thousands(static_cast<long long>(preview_.stats().spectators)) + " torcedores na prévia",
                  {pv.x + 22, pv.y + pv.height - 46, pv.width - 44, 32}, ts(Face::Label, 19, theme::textSoft), HAlign::Right);
    std::string warn = preview_.warning();
    if (!st_.layout.model.empty() && preview_.ready() && !preview_.importedModelLoaded() && warn.empty())
      warn = "O modelo 3D não foi encontrado; o estádio gerado é mostrado.";
    if (!warn.empty())
      drawWrapped(warn, {pv.x + 22, pv.y + 18, pv.width - 260, 90}, ts(Face::BodySemi, 21, theme::warning), 1.25f);

    float y = kPvY + kPvH + 14;
    int d = widgets::selector(wid("st.view"), {kPvX, y, 520, 62}, "Vista", render::venueViewLabel(static_cast<render::VenueView>(view_)));
    if (d) view_ = (view_ + d + render::kVenueViewCount) % render::kVenueViewCount;
    widgets::toggle(wid("st.night"), {kPvX + 536, y, 330, 62}, "Noite (refletores)", night_);
    const Club* home = previewClub(app);
    drawWrapped(home ? "Cores de " + home->name : std::string("Nenhum clube joga aqui: cores neutras"),
                {kPvX + 882, y, kPvW - 882, 62}, ts(Face::Body, 19, theme::textMuted), 1.2f);
  }

  void actions(App& app) {
    float y = kPvY + kPvH + 92;
    widgets::ButtonOpts save;
    save.style = widgets::Style::Primary;
    save.icon = Icon::Save;
    save.enabled = dirty();
    save.disabledReason = "Nada para salvar.";
    if (widgets::button(wid("st.save"), {kPvX, y, 260, 64}, "Salvar", save)) this->save(app);

    widgets::ButtonOpts restore;
    restore.icon = Icon::Refresh;
    restore.enabled = !isNew_ && app.db().isStadiumModified(st_.id);
    restore.disabledReason = isNew_ || st_.custom ? "Estádios criados no editor não têm dados originais." : "Este estádio não foi alterado.";
    if (widgets::button(wid("st.restore"), {kPvX + 276, y, 340, 64}, "Restaurar original", restore)) {
      app.confirm("Restaurar original", "As alterações salvas de \xE2\x80\x9C" + st_.name + "\xE2\x80\x9D serão descartadas e os dados originais voltam a valer.",
                  "Restaurar", [this, &app] {
                    std::string err;
                    if (!app.db().restoreStadium(st_.id, &err)) {
                      app.toast("Não foi possível restaurar: " + err, ToastKind::Error);
                      return;
                    }
                    if (const Stadium* s = app.db().stadium(st_.id)) st_ = *s;
                    saved_ = stadiumToJson(st_).dump();
                    app.toast("Dados originais restaurados.", ToastKind::Success);
                  }, true);
    }

    widgets::ButtonOpts del;
    del.style = widgets::Style::Danger;
    del.icon = Icon::Trash;
    auto users = app.db().clubsAtStadium(st_.id);
    del.enabled = !isNew_ && st_.custom && users.empty();
    del.disabledReason = isNew_ ? "Este estádio ainda não foi salvo." : !st_.custom ? "Estádios originais não podem ser excluídos."
                                                                                     : "Este estádio é a casa de um clube.";
    if (widgets::button(wid("st.delete"), {kPvX + 632, y, 240, 64}, "Excluir", del)) {
      app.confirm("Excluir estádio", "\xE2\x80\x9C" + st_.name + "\xE2\x80\x9D será excluído.", "Excluir", [this, &app] {
        std::string err;
        if (!app.db().deleteCustomStadium(st_.id, &err)) app.toast("Não foi possível excluir: " + err, ToastKind::Error);
        else {
          app.toast("Estádio excluído.", ToastKind::Success);
          app.pop();
        }
      }, true);
    }
  }

  bool save(App& app) {
    st_.name = str::trim(st_.name);
    st_.city = str::trim(st_.city);
    if (st_.name.empty()) {
      app.toast("O estádio precisa de um nome.", ToastKind::Warning);
      return false;
    }
    if (isNew_) st_.id = app.db().makeStadiumId(st_.name);
    std::string err;
    if (!app.db().saveStadium(st_, &err)) {
      if (isNew_) st_.id.clear();
      app.toast("Não foi possível salvar: " + err, ToastKind::Error);
      return false;
    }
    isNew_ = false;
    stadiumId_ = st_.id;
    if (const Stadium* s = app.db().stadium(st_.id)) st_ = *s;
    saved_ = stadiumToJson(st_).dump();
    if (onSaved_) onSaved_(st_.id);
    app.toast("Estádio salvo: vale a partir da próxima partida.", ToastKind::Success);
    return true;
  }

  // ---- right: tabs ----
  float labelRow(const char* label, float y) {
    drawTextBox(label, {kEdX, y, 150, 62}, ts(Face::Label, 20, theme::textSoft), HAlign::Left);
    return y;
  }

  void dataTab(App& app) {
    Ui& u = ui();
    float x = kEdX, w = kEdW, y = 244;
    labelRow("NOME", y);
    WidgetId nameId = wid("st.name");
    u.setDefaultFocus(nameId);
    widgets::textField(nameId, {x + 150, y, w - 150, 62}, st_.name, "Nome do estádio", 48);
    y += 74;
    labelRow("CIDADE", y);
    widgets::textField(wid("st.city"), {x + 150, y, w - 150, 62}, st_.city, "Cidade", 40);
    y += 74;
    labelRow("PAÍS", y);
    widgets::ButtonOpts cb;
    cb.icon = Icon::Flag;
    cb.align = HAlign::Left;
    cb.textSize = 22;
    std::string cname = app.db().countryName(st_.country);
    if (widgets::button(wid("st.country"), {x + 150, y, w - 150, 62}, cname.empty() ? st_.country : cname, cb)) {
      std::vector<PickerItem> items;
      for (const Country& c : app.db().countries()) items.push_back({c.code, c.name, c.code});
      std::string* target = &st_.country;
      app.openDialog(makeListPicker("País do estádio", Icon::Flag, std::move(items), st_.country,
                                    [target](const std::string& code) { *target = code; }));
    }
    y += 74;
    float cap = static_cast<float>(std::clamp(st_.capacity, 0, 150000));
    if (widgets::slider(wid("st.capacity"), {x, y, w, 62}, "Lugares", cap, 1000, 120000, 500, str::thousands(static_cast<long long>(cap))))
      st_.capacity = static_cast<int>(cap);
    y += 74;
    static const std::vector<std::string> kSurf{"natural", "hybrid", "artificial"};
    static const std::vector<std::string> kSurfL{surfaceLabel("natural"), surfaceLabel("hybrid"), surfaceLabel("artificial")};
    optionSelector(wid("st.surface"), {x, y, w, 62}, "Gramado", st_.surface, kSurf, kSurfL);
    y += 82;
    mediaField(app, "st.photo", {x, y, w, 90}, "Foto do estádio (fundo do pré-jogo)", st_.image, {MediaKind::StadiumPhoto},
               "Nenhuma");
    y += 102;
    // photo thumbnail and clubs that play here
    Rectangle thumb{x, y, 220, 124};
    draw::rounded(thumb, 8, Color{0, 0, 0, 80});
    const Texture2D* t = st_.image.empty() ? nullptr : textures().get(st_.image, 512);
    if (t) draw::textureFit(*t, draw::shrink(thumb, 4), WHITE, true);
    else drawIcon(Icon::Stadium, draw::center(thumb, 56, 56), theme::textMuted);
    auto users = app.db().clubsAtStadium(st_.id);
    std::string home = "Casa de: ";
    if (users.empty()) home += "nenhum clube";
    for (size_t i = 0; i < users.size() && i < 4; ++i) home += (i ? ", " : "") + users[i]->name;
    if (users.size() > 4) home += str::fmt(" e mais %zu", users.size() - 4);
    drawWrapped(home, {x + 240, y + 4, w - 240, 120}, ts(Face::Body, 21, theme::textSoft), 1.3f);
  }

  void structureTab(App& app) {
    (void)app;
    float x = kEdX, w = kEdW, y = 244;
    render::StadiumSpec sp = render::resolveStadium(st_.layout, st_.capacity, Rgb{}, Rgb{}, st_.layout.model);
    bool generated = !(st_.layout.modelOnly && !st_.layout.model.empty());
    const char* why = "Com \xE2\x80\x9CSó o modelo\xE2\x80\x9D ativo, as arquibancadas geradas não são usadas.";
    auto autoLabel = [](const std::string& what) { return "Automático (" + what + ")"; };
    StadiumLayout& l = st_.layout;
    optionSelector(wid("st.size"), {x, y, w, 62}, "Tamanho", l.size, {"auto", "small", "medium", "large"},
                   {autoLabel(sizeName(sp.size)), "Pequeno", "Médio", "Grande"}, generated);
    y += 74;
    optionSelector(wid("st.distance"), {x, y, w, 62}, "Distância", l.distance, {"auto", "close", "standard", "distant"},
                   {autoLabel(distanceName(sp.distance)), "Próximo do campo", "Padrão", "Distante (com pista)"}, generated);
    y += 74;
    optionSelector(wid("st.roof"), {x, y, w, 62}, "Cobertura", l.roof, {"auto", "open", "partial", "covered"},
                   {autoLabel(roofName(sp.roof)), "Sem cobertura", "Cobertura parcial", "Coberto"}, generated);
    y += 74;
    optionSelector(wid("st.corners"), {x, y, w, 62}, "Cantos", l.corners, {"auto", "open", "closed"},
                   {autoLabel(sp.closedCorners ? "fechados" : "abertos"), "Abertos", "Fechados"}, generated);
    y += 74;
    optionSelector(wid("st.lights"), {x, y, w, 62}, "Refletores", l.lights, {"auto", "masts", "roof"},
                   {autoLabel(sp.masts ? "torres" : "no teto"), "Torres", "No teto"}, generated);
    y += 74;
    optionSelector(wid("st.pitch"), {x, y, w, 62}, "Corte da grama", l.pitchPattern, {"stripes", "checker", "circles", "diagonal", "plain"},
                   {"Listras", "Xadrez", "Círculos", "Diagonal", "Liso"});
    y += 74;
    widgets::toggle(wid("st.clubseats"), {x, y, w, 62}, "Cadeiras nas cores do clube", l.clubSeats);
    y += 74;
    if (colorField(wid("st.seatcolor"), {x, y, w, 62}, "Cor das cadeiras", l.seatColor, !l.clubSeats)) {
      Rgb* target = &l.seatColor;
      app.openDialog(makeColorPicker("Cor das cadeiras", l.seatColor, [target](Rgb c) { *target = c; }, {}));
    }
    y += 74;
    std::string note;
    if (!generated) note = why;
    else if (l.lights == "roof" && sp.roof == 0) note = "Sem cobertura não há teto: os refletores ficam em torres.";
    else note = "\xE2\x80\x9C" "Automático\xE2\x80\x9D segue a capacidade. A prévia ao lado mostra o resultado.";
    drawWrapped(note, {x, y + 4, w, 80}, ts(Face::Body, 20, theme::textMuted), 1.3f);
  }

  void modelTab(App& app) {
    float x = kEdX, w = kEdW, y = 244;
    StadiumLayout& l = st_.layout;
    mediaField(app, "st.model", {x, y, w, 90}, "Modelo 3D (GLB, GLTF ou OBJ)", l.model, {MediaKind::StadiumModel},
               "Nenhum (estádio gerado)");
    y += 98;
    const MediaItem* item = l.model.empty() ? nullptr : app.media().findByFile(l.model);
    if (l.model.empty()) {
      drawWrapped("Importe um modelo de estádio para somar ao estádio gerado (cobertura, fachada, prédios em volta) ou para "
                  "substituí-lo por completo. O centro do campo deve ficar na origem do arquivo (0, 0, 0), com o eixo Y para "
                  "cima; o campo do jogo tem 105 \xC3\x97 68 m.",
                  {x, y + 6, w, 200}, ts(Face::Body, 21, theme::textMuted), 1.35f);
      y += 232;
    } else {
      float len = item ? std::max(item->sizeX, item->sizeZ) * l.modelScale : 0.0f;
      std::string info = item ? mediaItemDetails(*item) : std::string("Arquivo não encontrado na biblioteca");
      drawTextBox(info, {x, y, w, 30}, ts(Face::Body, 20, item ? theme::textSoft : theme::warning), HAlign::Left, VAlign::Middle, 14);
      y += 38;
      float sv = std::round(std::log10(std::max(l.modelScale, 0.0001f)) * 50.0f);
      std::string vt = scaleText(l.modelScale) + (item && len > 0 ? str::fmt("  \xC2\xB7  %.0f m", len) : std::string());
      if (widgets::slider(wid("st.mscale"), {x, y, w, 62}, "Escala", sv, -150, 100, 1, vt))
        l.modelScale = std::pow(10.0f, sv / 50.0f);
      y += 74;
      widgets::ButtonOpts fit;
      fit.icon = Icon::Refresh;
      fit.enabled = item && std::max(item->sizeX, item->sizeZ) > 0.0f;
      fit.disabledReason = "O tamanho do modelo não é conhecido.";
      fit.textSize = 22;
      if (widgets::button(wid("st.mfit"), {x, y, w, 58}, str::fmt("Ajustar ao tamanho de um estádio (%.0f m)", kStadiumLength), fit) && item)
        fitScale(*item, true, &app);
      y += 70;
      int d = widgets::selector(wid("st.myaw"), {x, y, w, 62}, "Giro", str::fmt("%d°", static_cast<int>(std::lround(l.modelYaw))));
      if (d) l.modelYaw = std::fmod(std::fmod(std::round(l.modelYaw / 15.0f) * 15.0f + 15.0f * d, 360.0f) + 360.0f, 360.0f);
      y += 74;
      float oy = std::round(l.modelOffsetY * 2.0f) / 2.0f;
      if (widgets::slider(wid("st.moffset"), {x, y, w, 62}, "Altura", oy, -20, 20, 0.5f, str::decimal(oy, 1) + " m"))
        l.modelOffsetY = oy;
      y += 74;
      widgets::toggle(wid("st.monly"), {x, y, w, 62}, "Só o modelo (sem arquibancadas geradas)", l.modelOnly);
      y += 82;
    }
    mediaField(app, "st.ambience", {x, y, w - 200, 90}, "Som ambiente da torcida", l.ambience, {MediaKind::Crowd},
               "Padrão do jogo");
    listenButton(app, "st.ambience", {x + w - 184, y + 28, 184, 74}, l.ambience);
  }

  void fitScale(const MediaItem& m, bool announce, App* app = nullptr) {
    float d = std::max(m.sizeX, m.sizeZ);
    if (d <= 0.0f) return;
    st_.layout.modelScale = std::clamp(kStadiumLength / d, 0.001f, 100.0f);
    if (announce && app) app->toast(str::fmt("Escala ajustada: o modelo fica com %.0f m de comprimento.", kStadiumLength), ToastKind::Info);
  }

  std::string stadiumId_, clubId_;
  std::function<void(const std::string&)> onSaved_;
  bool loaded_ = false;
  bool isNew_ = false;
  Stadium st_;
  std::string saved_;
  int tab_ = 0;
  int view_ = 0;
  bool night_ = false;
  render::Quality quality_ = render::Quality::Medium;
  render::VenuePreview preview_;
  std::string requestedKey_;
  std::string lastModel_;
};

// ---------------------------------------------------------------------------
// List
// ---------------------------------------------------------------------------
class StadiumListScreen : public Screen {
 public:
  const char* name() const override { return "stadium-list"; }
  Backdrop backdrop() const override { return Backdrop::Hub; }

  void frame(App& app) override {
    Ui& u = ui();
    Database& db = app.db();
    std::vector<const Stadium*> shown;
    for (const Stadium* s : db.stadiums())
      if (query_.empty() || utf8::containsFolded(s->name + " " + s->city + " " + db.countryName(s->country), query_)) shown.push_back(s);
    size_t created = 0, edited = 0;
    for (const Stadium* s : db.stadiums()) {
      if (s->custom) ++created;
      else if (db.isStadiumModified(s->id)) ++edited;
    }
    widgets::header("Estádios", str::fmt("%zu estádios  \xC2\xB7  %zu criados  \xC2\xB7  %zu editados", db.stadiums().size(), created, edited),
                    "Salvo automaticamente em saves/");

    std::string before = query_;
    widgets::textField(wid("sl.search"), {64, 160, 560, 62}, query_, "Buscar estádio, cidade ou país", 40);
    if (query_ != before) list_ = widgets::ListState{};
    widgets::ButtonOpts add;
    add.style = widgets::Style::Primary;
    add.icon = Icon::Plus;
    if (widgets::button(wid("sl.new"), {640, 160, 184, 62}, "Novo", add)) app.push(makeStadiumEditorScreen({}));

    Rectangle listR{64, 238, 760, 762};
    WidgetId listId = wid("sl.list");
    u.setDefaultFocus(listId);
    const Stadium* sel = nullptr;
    if (shown.empty()) {
      widgets::panel(listR);
      drawTextBox("Nenhum estádio encontrado.", listR, ts(Face::Body, 24, theme::textMuted), HAlign::Center);
    } else {
      list_.selected = std::clamp(list_.selected, 0, static_cast<int>(shown.size()) - 1);
      auto res = widgets::list(listId, listR, static_cast<int>(shown.size()), 84, list_, [&](int i, Rectangle row, bool s, bool foc) {
        const Stadium* st = shown[static_cast<size_t>(i)];
        draw::rounded({row.x, row.y + 3, row.width, row.height - 6}, 8,
                      s && foc ? Color{255, 255, 255, 22} : (i % 2 ? theme::rowAlt : Color{0, 0, 0, 0}));
        if (s) draw::rect({row.x, row.y + 10, 4, row.height - 20}, theme::lime);
        drawTextBox(st->name, {row.x + 20, row.y + 8, row.width - 190, 38}, ts(Face::BodySemi, 24, theme::text), HAlign::Left,
                    VAlign::Middle, 16);
        std::string where = st->city.empty() ? db.countryName(st->country) : st->city + ", " + db.countryName(st->country);
        drawTextBox(where + "  \xC2\xB7  " + str::thousands(st->capacity) + " lugares", {row.x + 20, row.y + 46, row.width - 190, 28},
                    ts(Face::Body, 19, theme::textMuted), HAlign::Left, VAlign::Middle, 14);
        if (st->custom) widgets::badge({row.x + row.width - 156, row.y + 26, 140, 32}, "CRIADO", theme::lime, theme::textOnLime);
        else if (db.isStadiumModified(st->id))
          widgets::badge({row.x + row.width - 156, row.y + 26, 140, 32}, "EDITADO", theme::cyan, theme::textOnLime);
      });
      sel = shown[static_cast<size_t>(list_.selected)];
      if (res.activated >= 0) app.push(makeStadiumEditorScreen(shown[static_cast<size_t>(res.activated)]->id));
    }

    // ---- card of the selected stadium ----
    Rectangle card{856, 160, 1000, 840};
    widgets::panel(card);
    if (sel) {
      Rectangle photo{card.x + 24, card.y + 24, card.width - 48, 430};
      draw::rounded(photo, 8, Color{0, 0, 0, 90});
      const Texture2D* t = sel->image.empty() ? nullptr : textures().get(sel->image, 1024);
      if (t) {
        draw::textureFit(*t, draw::shrink(photo, 4), WHITE, true);
      } else {
        drawIcon(Icon::Stadium, draw::center(photo, 120, 120), Color{255, 255, 255, 40});
        drawTextBox("Sem foto: importe uma no editor", {photo.x, photo.y + photo.height - 60, photo.width, 40},
                    ts(Face::Body, 20, theme::textMuted), HAlign::Center);
      }
      float y = photo.y + photo.height + 20;
      drawTextBox(sel->name, {card.x + 24, y, card.width - 48, 56}, ts(Face::Display, 46, theme::text), HAlign::Left, VAlign::Middle, 28);
      y += 60;
      std::string where = sel->city.empty() ? db.countryName(sel->country) : sel->city + ", " + db.countryName(sel->country);
      drawTextBox(where, {card.x + 24, y, card.width - 48, 34}, ts(Face::Body, 24, theme::textSoft), HAlign::Left);
      y += 40;
      drawTextBox(stadiumSummary(*sel), {card.x + 24, y, card.width - 48, 34}, ts(Face::Body, 22, theme::textSoft), HAlign::Left,
                  VAlign::Middle, 16);
      y += 40;
      auto users = db.clubsAtStadium(sel->id);
      std::string home = "Casa de: ";
      if (users.empty()) home += "nenhum clube";
      for (size_t i = 0; i < users.size() && i < 5; ++i) home += (i ? ", " : "") + users[i]->name;
      if (users.size() > 5) home += str::fmt(" e mais %zu", users.size() - 5);
      drawTextBox(home, {card.x + 24, y, card.width - 48, 34}, ts(Face::Body, 22, theme::textMuted), HAlign::Left, VAlign::Middle, 16);
      widgets::ButtonOpts edit;
      edit.style = widgets::Style::Primary;
      edit.icon = Icon::Edit;
      if (widgets::button(wid("sl.edit"), {card.x + 24, card.y + card.height - 88, 320, 64}, "Editar estádio", edit))
        app.push(makeStadiumEditorScreen(sel->id));
    }

    widgets::hintBar({{Action::Confirm, "Editar"}, {Action::Back, "Voltar"}});
    if (u.interactive() && !widgets::isEditingText() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      app.pop();
    }
  }

 private:
  std::string query_;
  widgets::ListState list_;
};

}  // namespace

std::unique_ptr<Screen> makeStadiumListScreen() { return std::make_unique<StadiumListScreen>(); }

std::unique_ptr<Screen> makeStadiumEditorScreen(std::string stadiumId, std::string clubId,
                                                std::function<void(const std::string&)> onSaved) {
  return std::make_unique<StadiumEditorScreen>(std::move(stadiumId), std::move(clubId), std::move(onSaved));
}

}  // namespace rsf
