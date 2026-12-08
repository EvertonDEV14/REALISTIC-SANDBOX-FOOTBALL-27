#include "customization/EquipmentScreen.hpp"

#include <algorithm>
#include <cmath>

#include "app/App.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "customization/ColorPicker.hpp"
#include "customization/MediaDialogs.hpp"
#include "equipment/Equipment.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "render/PreviewStage.hpp"
#include "ui/Widgets.hpp"

namespace rsf {

namespace {

constexpr float kListX = 64, kListW = 560;
constexpr float kPreviewX = 652, kPreviewW = 620;
constexpr float kEditX = 1300, kEditW = 556;

std::string mediaLabel(App& app, const std::string& file, const char* none) {
  if (file.empty()) return none;
  const MediaItem* m = app.media().findByFile(file);
  return m ? m->label : std::string("Arquivo não encontrado");
}

render::BallLook lookOf(const BallDesign& b, const AppPaths& paths) {
  render::BallLook l;
  l.pattern = b.pattern;
  l.primary = b.primary;
  l.secondary = b.secondary;
  l.accent = b.accent;
  if (!b.texture.empty()) l.texture = pathToUtf8(paths.resolveSavesRelative(b.texture));
  if (!b.model.empty()) l.model = pathToUtf8(paths.resolveSavesRelative(b.model));
  return l;
}

class EquipmentScreen : public Screen {
 public:
  EquipmentScreen(int tab, std::string selectId) : tab_(tab == 1 ? 1 : 0), selectId_(std::move(selectId)) {}
  const char* name() const override { return "equipment"; }
  Backdrop backdrop() const override { return Backdrop::Hub; }

  void onEnter(App& app) override {
    stage_.setFontFile(pathToUtf8(app.paths().assets() / "fonts" / "BarlowCondensed-ExtraBold.ttf"));
    if (!loaded_) {
      loaded_ = true;
      int ball = 0, boots = 0;
      const auto& balls = app.equipment().balls();
      const auto& bootList = app.equipment().boots();
      for (size_t i = 0; i < balls.size(); ++i)
        if (!selectId_.empty() && balls[i].id == selectId_) ball = static_cast<int>(i) + 1;
      for (size_t i = 0; i < bootList.size(); ++i)
        if (!selectId_.empty() && bootList[i].id == selectId_) boots = static_cast<int>(i) + 1;
      selectBall(app, ball);
      selectBoots(app, boots);
    }
  }
  void onLeave(App&) override { stage_.shutdown(); }

  void drawWorld(App& app) override {
    float yaw = std::fmod(app.time() * 30.0f, 360.0f);
    if (tab_ == 0) {
      std::string key = ballToJson(ball_).dump();
      if (key != stageKey_) {
        stageKey_ = key;
        std::string w;
        stage_.setBall(lookOf(ball_, app.paths()), &w);
        stageNote_ = w;
      }
      if (stage_.begin(1240, 1120, {0, 0.11f, 0}, 0.95f, yaw, 14.0f, Color{46, 56, 84, 255}, Color{14, 18, 32, 255})) {
        stage_.drawFloor(0.32f, Color{255, 255, 255, 16});
        stage_.drawBall(-yaw * 2.0f);
        stage_.end();
      }
    } else {
      std::string key = bootsToJson(boots_).dump();
      if (key != stageKey_) {
        stageKey_ = key;
        Kit kit;
        kit.primary = Rgb{40, 44, 56};
        kit.secondary = Rgb{225, 242, 92};
        kit.shorts = Rgb{24, 26, 32};
        kit.socks = Rgb{235, 235, 235};
        Appearance look = generatedAppearance("rsf-boots-preview");
        look.bootColor = boots_.color;
        render::BootSpec spec;
        if (!boots_.model.empty()) spec.model = pathToUtf8(app.paths().resolveSavesRelative(boots_.model));
        spec.yaw = boots_.yaw;
        spec.zUp = boots_.zUp;
        spec.leftFoot = boots_.leftFoot;
        spec.scale = boots_.scale;
        spec.lift = boots_.lift;
        spec.tint = boots_.tint;
        spec.color = boots_.color;
        std::string w;
        stage_.setFigure(kit, look, 10, 180, render::FigureRole::Outfield, "rsf-boots-preview", pathToUtf8(app.paths().saves), spec, &w);
        stageNote_ = w;
      }
      if (stage_.begin(1240, 1120, {0, 0.36f, 0}, 2.3f, yaw, 8.0f, Color{46, 56, 84, 255}, Color{14, 18, 32, 255})) {
        stage_.drawFloor(0.7f, Color{255, 255, 255, 16});
        stage_.drawFigure(0.0f, app.time(), GetFrameTime());
        stage_.end();
      }
    }
  }

  void frame(App& app) override {
    Ui& u = ui();
    EquipmentLibrary& eq = app.equipment();
    widgets::header("Bolas e chuteiras", "Equipamentos usados automaticamente nas partidas", dirty() ? "Alterações não salvas" : "");
    static const std::vector<std::string> kTabs{"Bolas", "Chuteiras"};
    int before = tab_;
    if (widgets::tabs(wid("eq.tabs"), {theme::margin, 160, 900, 64}, kTabs, tab_)) {
      if (dirty(before)) {
        int target = tab_;
        tab_ = before;
        app.confirm("Descartar alterações?", "As alterações deste equipamento ainda não foram salvas.", "Descartar", [this, target] {
          discard();
          tab_ = target;
        });
      }
    }
    if (tab_ == 0) ballsTab(app, eq);
    else bootsTab(app, eq);

    widgets::hintBar({{Action::PrevTab, "Bolas"}, {Action::NextTab, "Chuteiras"}, {Action::Back, "Voltar"}});
    if (u.interactive() && !widgets::isEditingText() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      if (dirty())
        app.confirm("Sair sem salvar?", "As alterações deste equipamento ainda não foram salvas.", "Sair sem salvar", [&app] { app.pop(); });
      else app.pop();
    }
  }

 private:
  bool dirty(int tab = -1) const {
    if (tab < 0) tab = tab_;
    return tab == 0 ? ballToJson(ball_).dump() != ballSaved_ : bootsToJson(boots_).dump() != bootsSaved_;
  }
  void discard() {
    ball_ = ballFromSaved_;
    boots_ = bootsFromSaved_;
  }

  // ---- selection helpers ----
  void selectBall(App& app, int index) {
    const auto& balls = app.equipment().balls();
    ballIndex_ = std::clamp(index, 0, static_cast<int>(balls.size()));
    if (ballIndex_ == 0) {
      ball_ = BallDesign{};
      ball_.name = "Bola do jogo";
    } else {
      ball_ = balls[static_cast<size_t>(ballIndex_ - 1)];
    }
    ballFromSaved_ = ball_;
    ballSaved_ = ballToJson(ball_).dump();
  }
  void selectBoots(App& app, int index) {
    const auto& boots = app.equipment().boots();
    bootsIndex_ = std::clamp(index, 0, static_cast<int>(boots.size()));
    if (bootsIndex_ == 0) {
      boots_ = BootDesign{};
      boots_.name = "Chuteira de cada jogador";
    } else {
      boots_ = boots[static_cast<size_t>(bootsIndex_ - 1)];
    }
    bootsFromSaved_ = boots_;
    bootsSaved_ = bootsToJson(boots_).dump();
  }

  // Left column: list of designs with a "new" button. Index 0 is the built-in entry.
  int designList(App& app, const char* key, const std::vector<std::string>& names, const std::vector<std::string>& badges, int selected,
                 const char* newLabel, bool& createNew) {
    Ui& u = ui();
    widgets::ButtonOpts add;
    add.style = widgets::Style::Primary;
    add.icon = Icon::Plus;
    createNew = widgets::button(wid(std::string(key) + ".new"), {kListX, 244, kListW, 62}, newLabel, add);
    Rectangle listR{kListX, 322, kListW, 678};
    WidgetId id = wid(std::string(key) + ".list");
    u.setDefaultFocus(id);
    widgets::ListState& st = tab_ == 0 ? ballList_ : bootsList_;
    st.selected = std::max(selected, 0);
    auto res = widgets::list(id, listR, static_cast<int>(names.size()), 76, st, [&](int i, Rectangle row, bool sel, bool foc) {
      sel = sel && selected >= 0;  // a new design is not in the list yet
      draw::rounded({row.x, row.y + 3, row.width, row.height - 6}, 8,
                    sel && foc ? Color{255, 255, 255, 22} : (i % 2 ? theme::rowAlt : Color{0, 0, 0, 0}));
      if (sel) draw::rect({row.x, row.y + 10, 4, row.height - 20}, theme::lime);
      drawTextBox(names[static_cast<size_t>(i)], {row.x + 20, row.y, row.width - 200, row.height}, ts(Face::BodySemi, 24, theme::text),
                  HAlign::Left, VAlign::Middle, 16);
      if (!badges[static_cast<size_t>(i)].empty())
        widgets::badge({row.x + row.width - 176, row.y + 22, 160, 32}, badges[static_cast<size_t>(i)], theme::lime, theme::textOnLime);
    });
    (void)app;
    // only a real choice (arrows, click, Enter) changes the selection: the
    // mouse passing over the rows does not (it would ask to discard edits)
    if (res.activated >= 0) return res.activated;
    bool click = u.in().mousePressed() || u.in().mouseReleased();
    if (res.changed && (click || !u.in().mouseMoved())) return st.selected;
    return selected;
  }

  void previewPanel(const std::string& caption) {
    Rectangle pv{kPreviewX, 244, kPreviewW, 560};
    widgets::panel(pv);
    if (stage_.hasImage()) render::drawStageTexture(stage_.texture(), draw::shrink(pv, 6));
    else if (!stage_.failure().empty())
      drawWrapped(stage_.failure(), draw::shrink(pv, 40), ts(Face::Body, 22, theme::danger), 1.3f, HAlign::Center);
    drawTextBox(caption, {pv.x + 20, pv.y + pv.height - 44, pv.width - 40, 32}, ts(Face::Label, 19, theme::textSoft), HAlign::Left);
    if (!stageNote_.empty())
      drawWrapped(stageNote_, {pv.x + 20, pv.y + 16, pv.width - 40, 60}, ts(Face::BodySemi, 19, theme::warning), 1.25f);
  }

  // ---------------------------------------------------------------------------
  // Balls
  // ---------------------------------------------------------------------------
  void ballsTab(App& app, EquipmentLibrary& eq) {
    std::vector<std::string> names{"Bola do jogo (padrão)"}, badges{eq.matchBall().empty() ? "NAS PARTIDAS" : ""};
    for (const BallDesign& b : eq.balls()) {
      names.push_back(b.name);
      badges.push_back(eq.matchBall() == b.id ? "NAS PARTIDAS" : "");
    }
    bool createNew = false;
    int sel = designList(app, "eq.ball", names, badges, ballIndex_, "Nova bola", createNew);
    if (sel != ballIndex_) changeSelection(app, [this, &app, sel] { selectBall(app, sel); });
    if (createNew)
      changeSelection(app, [this, &app] {
        selectBall(app, 0);
        ballIndex_ = -1;  // new, not saved yet
        ball_ = BallDesign{};
        ball_.name = str::fmt("Bola %d", static_cast<int>(app.equipment().balls().size()) + 1);
        ballFromSaved_ = ball_;
        ballSaved_.clear();
      });
    bool builtin = ballIndex_ == 0;
    previewPanel(builtin ? "BOLA PADRÃO DO JOGO" : "PRÉVIA 3D  \xC2\xB7  MESMO MODELO USADO NAS PARTIDAS");

    // usage and actions under the preview
    float y = 822;
    bool inUse = builtin ? eq.matchBall().empty() : (!ball_.id.empty() && eq.matchBall() == ball_.id);
    bool use = inUse;
    if (widgets::toggle(wid("eq.ball.use"), {kPreviewX, y, kPreviewW, 62}, "Usar nas partidas", use) && use != inUse) {
      std::string err;
      if (!builtin && (ball_.id.empty() || dirty())) {
        if (!saveBall(app)) return;
      }
      if (!eq.setMatchBall(use ? (builtin ? std::string() : ball_.id) : std::string(), &err))
        app.toast("Não foi possível salvar: " + err, ToastKind::Error);
      else app.toast(use ? "Bola escolhida para as partidas." : "As partidas voltam a usar a bola padrão.", ToastKind::Success);
    }
    y += 76;
    widgets::ButtonOpts save;
    save.style = widgets::Style::Primary;
    save.icon = Icon::Save;
    save.enabled = !builtin && (dirty() || ball_.id.empty());
    save.disabledReason = builtin ? "A bola padrão não é editável: crie uma nova bola." : "Nada para salvar.";
    if (widgets::button(wid("eq.ball.save"), {kPreviewX, y, 300, 64}, "Salvar", save)) saveBall(app);
    widgets::ButtonOpts del;
    del.style = widgets::Style::Danger;
    del.icon = Icon::Trash;
    del.enabled = !builtin && !ball_.id.empty();
    del.disabledReason = builtin ? "A bola padrão não pode ser excluída." : "Esta bola ainda não foi salva.";
    if (widgets::button(wid("eq.ball.del"), {kPreviewX + 320, y, 300, 64}, "Excluir", del)) {
      std::string id = ball_.id, nm = ball_.name;
      app.confirm("Excluir bola", "\xE2\x80\x9C" + nm + "\xE2\x80\x9D será excluída. Se ela era a bola das partidas, a bola padrão volta a ser usada.",
                  "Excluir", [this, &app, id] {
                    std::string err;
                    if (!app.equipment().removeBall(id, &err)) app.toast("Não foi possível excluir: " + err, ToastKind::Error);
                    else selectBall(app, 0);
                  }, true);
    }

    // ---- editor ----
    float x = kEditX, w = kEditW;
    y = 244;
    if (builtin) {
      widgets::panel({x, y, w, 756});
      drawWrapped("Esta é a bola original do jogo. Para mudar cores, desenho, textura ou usar um modelo 3D importado, crie uma "
                  "\xE2\x80\x9CNova bola\xE2\x80\x9D: ela fica salva e pode ser escolhida para as partidas.",
                  {x + 30, y + 30, w - 60, 300}, ts(Face::Body, 24, theme::textSoft), 1.4f);
      return;
    }
    drawTextBox("NOME", {x, y, 100, 62}, ts(Face::Label, 20, theme::textSoft), HAlign::Left);
    widgets::textField(wid("eq.ball.name"), {x + 100, y, w - 100, 62}, ball_.name, "Nome da bola", 40);
    y += 74;
    // a texture replaces the printed design; a 3D model brings its own materials
    bool painted = ball_.texture.empty() && ball_.model.empty();
    int d = widgets::selector(wid("eq.ball.pattern"), {x, y, w, 62}, "Desenho", ballPatternLabel(ball_.pattern), painted);
    if (d) ball_.pattern = static_cast<BallPattern>((static_cast<int>(ball_.pattern) + d + kBallPatternCount) % kBallPatternCount);
    y += 74;
    auto colorRow = [&](const char* key, const char* label, Rgb& value) {
      if (colorField(wid(key), {x, y, w, 62}, label, value, painted)) {
        Rgb* target = &value;
        app.openDialog(makeColorPicker(label, value, [target](Rgb c) { *target = c; }, {ball_.primary, ball_.secondary, ball_.accent}));
      }
      y += 74;
    };
    colorRow("eq.ball.c1", "Cor principal", ball_.primary);
    colorRow("eq.ball.c2", "Cor secundária", ball_.secondary);
    colorRow("eq.ball.c3", "Cor de detalhe", ball_.accent);
    mediaRow(app, "eq.ball.tex", "Textura", ball_.texture, {MediaKind::Texture}, "Nenhuma (usa o desenho)", y, ball_.model.empty(),
             "Com um modelo 3D, a bola usa os materiais do próprio modelo.");
    mediaRow(app, "eq.ball.model", "Modelo 3D", ball_.model, {MediaKind::BallModel}, "Esfera do jogo", y);
    drawWrapped(ball_.model.empty() ? "Com uma textura importada, o desenho e as cores são substituídos pela imagem."
                                    : "Com um modelo 3D, os materiais do arquivo são usados e o tamanho é ajustado automaticamente.",
                {x, y + 4, w, 80}, ts(Face::Body, 20, theme::textMuted), 1.3f);
  }

  // Button that shows the chosen file of a field and opens the picker; a small clear button beside it.
  void mediaRow(App& app, const char* key, const char* label, std::string& file, std::vector<MediaKind> kinds, const char* none,
                float& y, bool enabled = true, const char* disabledReason = "") {
    float x = kEditX, w = kEditW;
    drawTextBox(utf8::upper(label), {x, y, w, 26}, ts(Face::Label, 19, enabled ? theme::textSoft : theme::textDisabled), HAlign::Left);
    widgets::ButtonOpts o;
    o.icon = Icon::Folder;
    o.align = HAlign::Left;
    o.textSize = 22;
    o.enabled = enabled;
    o.disabledReason = disabledReason;
    std::string* target = &file;
    if (widgets::button(wid(std::string(key) + ".pick"), {x, y + 28, w - 76, 58}, mediaLabel(app, file, none), o))
      pickMedia(app, std::string("Escolher: ") + label, kinds, file, true, [target](const MediaItem* m) { *target = m ? m->file : std::string(); });
    widgets::ButtonOpts clr;
    clr.icon = Icon::Close;
    clr.enabled = enabled && !file.empty();
    clr.disabledReason = enabled ? "Nenhum arquivo escolhido." : disabledReason;
    if (widgets::button(wid(std::string(key) + ".clear"), {x + w - 64, y + 28, 64, 58}, "", clr)) file.clear();
    y += 98;
  }

  bool saveBall(App& app) {
    std::string err;
    ball_.name = str::trim(ball_.name);
    std::string id = app.equipment().putBall(ball_, &err);
    if (id.empty()) {
      app.toast("Não foi possível salvar: " + err, ToastKind::Error);
      return false;
    }
    ball_.id = id;
    const auto& balls = app.equipment().balls();
    for (size_t i = 0; i < balls.size(); ++i)
      if (balls[i].id == id) selectBall(app, static_cast<int>(i) + 1);
    app.toast("Bola salva.", ToastKind::Success);
    return true;
  }

  // ---------------------------------------------------------------------------
  // Boots
  // ---------------------------------------------------------------------------
  void bootsTab(App& app, EquipmentLibrary& eq) {
    std::vector<std::string> names{"Chuteira de cada jogador"}, badges{eq.defaultBoots().empty() ? "PADRÃO" : ""};
    for (const BootDesign& b : eq.boots()) {
      names.push_back(b.name);
      badges.push_back(eq.defaultBoots() == b.id ? "PADRÃO" : "");
    }
    bool createNew = false;
    int sel = designList(app, "eq.boots", names, badges, bootsIndex_, "Nova chuteira", createNew);
    if (sel != bootsIndex_) changeSelection(app, [this, &app, sel] { selectBoots(app, sel); });
    if (createNew)
      changeSelection(app, [this, &app] {
        selectBoots(app, 0);
        bootsIndex_ = -1;
        boots_ = BootDesign{};
        boots_.name = str::fmt("Chuteira %d", static_cast<int>(app.equipment().boots().size()) + 1);
        bootsFromSaved_ = boots_;
        bootsSaved_.clear();
      });
    bool builtin = bootsIndex_ == 0;
    previewPanel(builtin ? "CHUTEIRA DE CADA JOGADOR" : "PRÉVIA 3D  \xC2\xB7  NO PÉ DE UM JOGADOR");

    float y = 822;
    bool isDefault = builtin ? eq.defaultBoots().empty() : (!boots_.id.empty() && eq.defaultBoots() == boots_.id);
    bool use = isDefault;
    if (widgets::toggle(wid("eq.boots.use"), {kPreviewX, y, kPreviewW, 62}, "Padrão para todos os jogadores", use) && use != isDefault) {
      std::string err;
      if (!builtin && (boots_.id.empty() || dirty())) {
        if (!saveBoots(app)) return;
      }
      if (!eq.setDefaultBoots(use ? (builtin ? std::string() : boots_.id) : std::string(), &err))
        app.toast("Não foi possível salvar: " + err, ToastKind::Error);
      else
        app.toast(use ? "Chuteira padrão definida para quem não tem chuteira própria." : "Cada jogador volta a usar a própria chuteira.",
                  ToastKind::Success);
    }
    y += 76;
    widgets::ButtonOpts save;
    save.style = widgets::Style::Primary;
    save.icon = Icon::Save;
    save.enabled = !builtin && (dirty() || boots_.id.empty());
    save.disabledReason = builtin ? "Crie uma nova chuteira para editar." : "Nada para salvar.";
    if (widgets::button(wid("eq.boots.save"), {kPreviewX, y, 300, 64}, "Salvar", save)) saveBoots(app);
    widgets::ButtonOpts del;
    del.style = widgets::Style::Danger;
    del.icon = Icon::Trash;
    del.enabled = !builtin && !boots_.id.empty();
    del.disabledReason = builtin ? "Esta opção não pode ser excluída." : "Esta chuteira ainda não foi salva.";
    if (widgets::button(wid("eq.boots.del"), {kPreviewX + 320, y, 300, 64}, "Excluir", del)) {
      std::string id = boots_.id, nm = boots_.name;
      app.confirm("Excluir chuteira", "\xE2\x80\x9C" + nm + "\xE2\x80\x9D será excluída. Jogadores que a usavam voltam à própria chuteira.",
                  "Excluir", [this, &app, id] {
                    std::string err;
                    if (!app.equipment().removeBoots(id, &err)) app.toast("Não foi possível excluir: " + err, ToastKind::Error);
                    else selectBoots(app, 0);
                  }, true);
    }

    float x = kEditX, w = kEditW;
    y = 244;
    if (builtin) {
      widgets::panel({x, y, w, 756});
      drawWrapped("Sem uma chuteira padrão, cada jogador usa a cor de chuteira da própria aparência (ou a escolhida no editor de "
                  "jogador). Crie uma \xE2\x80\x9CNova chuteira\xE2\x80\x9D para definir uma cor ou importar um modelo 3D.",
                  {x + 30, y + 30, w - 60, 300}, ts(Face::Body, 24, theme::textSoft), 1.4f);
      return;
    }
    drawTextBox("NOME", {x, y, 100, 58}, ts(Face::Label, 20, theme::textSoft), HAlign::Left);
    widgets::textField(wid("eq.boots.name"), {x + 100, y, w - 100, 58}, boots_.name, "Nome da chuteira", 40);
    y += 68;
    if (colorField(wid("eq.boots.color"), {x, y, w, 58}, boots_.model.empty() || boots_.tint ? "Cor" : "Cor (sem modelo)", boots_.color)) {
      Rgb* target = &boots_.color;
      app.openDialog(makeColorPicker("Cor da chuteira", boots_.color, [target](Rgb c) { *target = c; }, {}));
    }
    y += 68;
    mediaRow(app, "eq.boots.model", "Modelo 3D (uma chuteira, pé direito)", boots_.model, {MediaKind::BootModel}, "Chuteira do jogo", y);
    bool hasModel = !boots_.model.empty();
    int d = widgets::selector(wid("eq.boots.yaw"), {x, y, w, 58}, "Giro do modelo", str::fmt("%d°", boots_.yaw), hasModel);
    if (d) boots_.yaw = ((boots_.yaw + 90 * d) % 360 + 360) % 360;
    y += 66;
    if (hasModel) {
      widgets::toggle(wid("eq.boots.zup"), {x, y, w, 58}, "Modelo com eixo Z para cima", boots_.zUp);
      y += 66;
      widgets::toggle(wid("eq.boots.left"), {x, y, w, 58}, "O arquivo é do pé esquerdo", boots_.leftFoot);
      y += 66;
      float sc = std::round(boots_.scale * 100.0f);
      if (widgets::slider(wid("eq.boots.scale"), {x, y, w, 58}, "Tamanho", sc, 70, 130, 5, str::fmt("%d%%", static_cast<int>(sc))))
        boots_.scale = sc / 100.0f;
      y += 66;
      float lift = std::round(boots_.lift * 1000.0f);
      if (widgets::slider(wid("eq.boots.lift"), {x, y, w, 58}, "Altura", lift, -30, 30, 2, str::fmt("%+d mm", static_cast<int>(lift))))
        boots_.lift = lift / 1000.0f;
      y += 66;
      widgets::toggle(wid("eq.boots.tint"), {x, y, w, 58}, "Colorir o modelo com a cor", boots_.tint);
    } else {
      drawWrapped("Sem modelo, a chuteira do jogo é usada com a cor escolhida. Importe UMA chuteira (pé direito) em GLB, GLTF ou OBJ: o "
                  "jogo espelha para o outro pé e ajusta ao tamanho do pé.",
                  {x, y + 6, w, 160}, ts(Face::Body, 20, theme::textMuted), 1.3f);
    }
  }

  bool saveBoots(App& app) {
    std::string err;
    boots_.name = str::trim(boots_.name);
    std::string id = app.equipment().putBoots(boots_, &err);
    if (id.empty()) {
      app.toast("Não foi possível salvar: " + err, ToastKind::Error);
      return false;
    }
    const auto& boots = app.equipment().boots();
    for (size_t i = 0; i < boots.size(); ++i)
      if (boots[i].id == id) selectBoots(app, static_cast<int>(i) + 1);
    app.toast("Chuteira salva.", ToastKind::Success);
    return true;
  }

  // Asks before dropping unsaved edits.
  void changeSelection(App& app, std::function<void()> go) {
    if (!dirty()) {
      go();
      return;
    }
    app.confirm("Descartar alterações?", "As alterações deste equipamento ainda não foram salvas.", "Descartar", std::move(go));
  }

  bool loaded_ = false;
  int tab_ = 0;
  std::string selectId_;
  int ballIndex_ = 0, bootsIndex_ = 0;  // 0 = built-in entry, -1 = new design
  BallDesign ball_, ballFromSaved_;
  BootDesign boots_, bootsFromSaved_;
  std::string ballSaved_, bootsSaved_;
  widgets::ListState ballList_, bootsList_;
  render::PreviewStage stage_;
  std::string stageKey_;
  std::string stageNote_;
};

}  // namespace

std::unique_ptr<Screen> makeEquipmentScreen(int tab, const std::string& selectId) {
  return std::make_unique<EquipmentScreen>(tab, selectId);
}

}  // namespace rsf
