#include "customization/PlayerEditorScreen.hpp"

#include <algorithm>
#include <cmath>

#include "app/App.hpp"
#include "core/Random.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "customization/ColorPicker.hpp"
#include "customization/EditorWidgets.hpp"
#include "customization/FaceAi.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Icons.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/TextureCache.hpp"
#include "graphics/Theme.hpp"
#include "matchday/MatchBuilder.hpp"
#include "players/HairPaint.hpp"
#include "players/PlayerFactory.hpp"
#include "players/RatingModel.hpp"
#include "render/PreviewStage.hpp"
#include "ui/Widgets.hpp"

namespace rsf {

namespace {

const std::vector<std::string>& tabLabels() {
  static const std::vector<std::string> t{"Dados", "Atributos", "Rosto", "Cabelo e barba", "Corpo e chuteiras"};
  return t;
}

const char* const kFaceShapes[] = {"Oval", "Redondo", "Largo", "Alongado"};
const char* const kEyes[] = {"Padrão", "Estreitos", "Grandes", "Baixos"};
const char* const kBrows[] = {"Retas", "Longas", "Arqueadas", "Grossas"};
const char* const kNoses[] = {"Pequeno", "Médio", "Grande"};
const char* const kMouths[] = {"Média", "Larga", "Pequena", "Lábios cheios"};
const char* const kFaceModes[] = {"Desenhado pelo jogo", "Foto importada", "Feito com IA"};

constexpr int kMaxLayers = 5;
constexpr size_t kMaxUndo = 30;
constexpr size_t kMaxSecondary = 4;
constexpr int kHeightUnknown = 149;  // slider value shown as a dash
constexpr int kPotentialUnknown = 29;
constexpr float kPreviewX = 1268, kPreviewW = 588;

const char* groupLabel(const std::string& g) {
  if (g == "pace") return "Ritmo";
  if (g == "shooting") return "Finalização";
  if (g == "passing") return "Passe";
  if (g == "dribbling") return "Drible";
  if (g == "defending") return "Defesa";
  if (g == "physical") return "Físico";
  if (g == "goalkeeping") return "Goleiro";
  return "Outros";
}

const char* buildLabel(float b) { return b < 0.95f ? "Magro" : (b < 1.05f ? "Médio" : "Forte"); }

std::string dash() { return "\xE2\x80\x94"; }

// Last word of the name ("Giorgian de Arrascaeta" -> "Arrascaeta").
std::string defaultShortName(const std::string& name) {
  std::vector<std::string> words;
  for (const std::string& w : str::split(str::trim(name), ' '))
    if (!w.empty()) words.push_back(w);
  return words.empty() ? std::string() : words.back();
}

// "DD/MM/AAAA" (also D/M/AAAA); nullopt when it is not a real date.
std::optional<Date> parseBrDate(const std::string& text) {
  std::vector<std::string> parts = str::split(str::trim(text), '/');
  if (parts.size() != 3) return std::nullopt;
  int v[3] = {0, 0, 0};
  for (size_t i = 0; i < 3; ++i) {
    const std::string& p = parts[i];
    if (p.empty() || p.size() > 4) return std::nullopt;
    for (char c : p) {
      if (c < '0' || c > '9') return std::nullopt;
      v[i] = v[i] * 10 + (c - '0');
    }
  }
  if (parts[2].size() != 4 || !Date::valid(v[2], v[1], v[0])) return std::nullopt;
  return Date{v[2], v[1], v[0]};
}

// Colour button without a label.
bool swatch(WidgetId id, Rectangle r, Rgb c, bool selected) {
  widgets::ButtonOpts o;
  bool hit = widgets::button(id, r, "", o);
  Rectangle in = draw::shrink(r, 8);
  draw::rounded(in, 5, theme::fromRgb(c));
  draw::roundedOutline(in, 5, selected ? 3.0f : 1.0f, selected ? theme::lime : Color{255, 255, 255, 60});
  return hit;
}

std::vector<Rgb> hairSuggestions() {
  std::vector<Rgb> out;
  for (int i = 0; i < kHairPaletteCount; ++i) out.push_back(hairPalette(i));
  return out;
}

class PlayerEditorScreen : public Screen {
 public:
  PlayerEditorScreen(std::string clubId, std::string playerId, PlayerEditorTab tab)
      : clubId_(std::move(clubId)), playerId_(std::move(playerId)), tab_(static_cast<int>(tab)) {}
  ~PlayerEditorScreen() override {
    faceAi_.cancel();
    releasePaintTexture();
  }
  const char* name() const override { return "player-editor"; }
  Backdrop backdrop() const override { return Backdrop::Hub; }

  void onEnter(App& app) override {
    if (!loaded_) {
      loaded_ = true;
      load(app);
    }
    stage_.setFontFile(pathToUtf8(app.paths().assets() / "fonts" / "BarlowCondensed-ExtraBold.ttf"));
  }
  void onLeave(App&) override {
    stage_.shutdown();
    stageKey_.clear();
    releasePaintTexture();
  }

  void update(App&, float) override { faceAi_.update(); }

  bool tourCommand(std::string_view name, int value) override {
    if (name == "tab") tab_ = std::clamp(value, 0, static_cast<int>(tabLabels().size()) - 1);
    else if (name == "view") view_ = std::clamp(value, 0, 1);
    else if (name == "yaw") yaw_ = static_cast<float>(value);
    else if (name == "pitch") pitch_ = static_cast<float>(value);
    else if (name == "face-mode") pickFacePanel(std::clamp(value, 0, 2));
    else if (name == "paint-demo") paintDemo();
    else if (name == "demo-player") demoPlayer();
    else if (name == "save") pendingSave_ = true;  // done in the next frame (needs the app)
    else return false;
    return true;
  }

  void drawWorld(App& app) override {
    if (tab_ != 1) drawStage(app);
  }

  void frame(App& app) override {
    Ui& u = ui();
    parseBirth();
    if (pendingSave_) {
      pendingSave_ = false;
      save(app);
    }
    std::string title = isNew_ ? "Novo jogador" : "Editor de jogador";
    std::string sub = p_.name.empty() ? std::string("Sem nome") : p_.name;
    if (const Club* c = app.db().club(clubId_)) sub += "  \xC2\xB7  " + c->name;
    widgets::header(title, sub, dirty() ? "Alterações não salvas" : "");
    widgets::tabs(wid("pe.tabs"), {64, 160, 1500, 64}, tabLabels(), tab_);
    widgets::ButtonOpts save;
    save.style = widgets::Style::Primary;
    save.icon = Icon::Save;
    save.enabled = dirty();
    save.disabledReason = "Nada para salvar.";
    if (widgets::button(wid("pe.save"), {1596, 160, 260, 64}, "Salvar", save)) this->save(app);

    switch (tab_) {
      case 0: dataTab(app); break;
      case 1: attributesTab(app); break;
      case 2: faceTab(app); break;
      case 3: hairTab(app); break;
      default: bodyTab(app); break;
    }
    if (tab_ == 1) attributesSummary(app);
    else previewPanel(app);

    widgets::hintBar({{Action::PrevTab, "Aba anterior"}, {Action::NextTab, "Próxima aba"}, {Action::Back, "Voltar"}});
    if (u.interactive() && !widgets::isEditingText() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      if (dirty())
        app.confirm("Sair sem salvar?", "As alterações deste jogador ainda não foram salvas.", "Sair sem salvar", [&app] { app.pop(); });
      else app.pop();
    }
  }

 private:
  // ---------------------------------------------------------------------------
  // Data
  // ---------------------------------------------------------------------------
  void load(App& app) {
    faceAi_.load(app.paths());
    faceAiSaves_ = app.paths().saves;
    const Player* found = playerId_.empty() ? nullptr : app.db().player(playerId_);
    if (found) {
      p_ = *found;
      isNew_ = false;
      storedLook_ = p_.look;
      p_.look = found->appearance();
    } else {
      isNew_ = true;
      const std::vector<Player>& squad = app.db().squad(clubId_);
      const Club* club = app.db().club(clubId_);
      tempId_ = makeUniqueId("novo-jogador");
      int level = squadLevel(squad);
      if (level <= 0) level = 65;
      p_ = Player{};
      p_.nationality = club ? club->country : std::string("BRA");
      p_.positions = {Pos::CM};
      p_.number = freeShirtNumber(squad, Pos::CM);
      p_.heightCm = 178;
      p_.attributes = profileAttributes(Pos::CM, level, static_cast<uint32_t>(hashString(tempId_)));
      p_.potential = std::min(99, level + 6);
      p_.look = generatedAppearance(tempId_);
      p_.look.custom = true;
      storedLook_ = p_.look;
    }
    origLookJson_ = appearanceToJson(p_.look).dump();
    facePanel_ = static_cast<int>(p_.look.faceMode);
    birthText_ = p_.birthDate ? p_.birthDate->br() : std::string();
    profileTarget_ = static_cast<float>(std::clamp(p_.overall(), 40, 95));
    saved_ = isNew_ ? std::string() : playerToJson(finalized()).dump();
  }

  const std::string& seedKey() const { return p_.id.empty() ? tempId_ : p_.id; }

  // The player as it is saved: an untouched look stays generated from the id.
  Player finalized() const {
    Player out = p_;
    bool lookChanged = appearanceToJson(p_.look).dump() != origLookJson_;
    if (isNew_ || lookChanged || storedLook_.custom) out.look.custom = true;
    else out.look = storedLook_;
    return out;
  }

  bool dirty() const { return isNew_ || birthError_ || playerToJson(finalized()).dump() != saved_; }

  void parseBirth() {
    std::string t = str::trim(birthText_);
    birthError_ = false;
    if (t.empty()) {
      p_.birthDate.reset();
      return;
    }
    std::optional<Date> d = parseBrDate(t);
    if (!d) {
      birthError_ = true;
      return;
    }
    p_.birthDate = *d;
  }

  bool save(App& app) {
    parseBirth();
    Player out = finalized();
    out.name = str::trim(out.name);
    out.shortName = str::trim(out.shortName);
    out.fullName = str::trim(out.fullName);
    if (out.name.empty()) {
      app.toast("O jogador precisa de um nome.", ToastKind::Warning);
      tab_ = 0;
      return false;
    }
    if (birthError_) {
      app.toast("Data de nascimento inválida: use DD/MM/AAAA ou deixe em branco.", ToastKind::Warning);
      tab_ = 0;
      return false;
    }
    if (out.shortName.empty()) out.shortName = defaultShortName(out.name);
    if (out.fullName.empty()) out.fullName = out.name;
    if (out.positions.empty()) out.positions = {Pos::CM};
    std::vector<Player> squad = app.db().squad(clubId_);
    if (isNew_) {
      out.foot = shownFoot();  // (the one he was shown with, whatever his new id draws)
      out.penStyle = shownPenaltyStyle();
      out.id = app.db().makePlayerId(out.name);
      out.custom = true;
      if (out.source.empty()) out.source = "Criado no editor do RSF27";
      squad.push_back(out);
    } else {
      auto it = std::find_if(squad.begin(), squad.end(), [&](const Player& q) { return q.id == out.id; });
      if (it == squad.end()) {
        app.toast("Este jogador não está mais no elenco do clube.", ToastKind::Error);
        return false;
      }
      *it = out;
    }
    std::string err;
    if (!app.db().saveSquad(clubId_, squad, &err)) {
      app.toast("Não foi possível salvar: " + err, ToastKind::Error);
      return false;
    }
    isNew_ = false;
    playerId_ = out.id;
    if (const Player* saved = app.db().player(out.id)) {
      p_ = *saved;
      storedLook_ = p_.look;
      p_.look = saved->appearance();
    }
    origLookJson_ = appearanceToJson(p_.look).dump();
    saved_ = playerToJson(finalized()).dump();
    app.toast("Jogador salvo: vale a partir da próxima partida.", ToastKind::Success);
    return true;
  }

  void openColor(App& app, const char* title, Rgb* target, std::vector<Rgb> suggestions = {}) {
    app.openDialog(makeColorPicker(title, *target, [target](Rgb c) { *target = c; }, std::move(suggestions)));
  }

  const Kit& previewKit(App& app) const {
    static const Kit kNone{};
    const Club* c = app.db().club(clubId_);
    if (!c) return kNone;
    if (p_.isGoalkeeper())
      if (const Kit* gk = c->goalkeeperKit()) return *gk;
    return c->homeKit();
  }

  // ---------------------------------------------------------------------------
  // 3D preview (same player model and head texture as the match)
  // ---------------------------------------------------------------------------
  void drawStage(App& app) {
    const Kit& kit = previewKit(app);
    bool keeper = p_.isGoalkeeper();
    Appearance look = p_.look;
    render::BootSpec boots = matchday::bootsFor(look, app.equipment(), app.paths(), nullptr);
    const render::PersonFacts facts = render::factsOf(p_);
    std::string key = appearanceToJson(look).dump() + kitToJson(kit).dump() +
                      str::fmt("|%d|%d|%d|%d|%.2f|%.2f|", p_.heightCm, p_.number, keeper ? 1 : 0, facts.age, facts.strength, facts.pace) +
                      boots.model;
    float now = app.time();
    // editors rebuild the figure on every change: at most ~12 times a second while painting
    if (key != stageKey_ && (stageKey_.empty() || now - stageBuiltAt_ > 0.08f || now < stageBuiltAt_)) {
      stageKey_ = key;
      stageBuiltAt_ = now;
      std::string w;
      stage_.setFigure(kit, look, p_.number, p_.heightCm, keeper ? render::FigureRole::Keeper : render::FigureRole::Outfield, seedKey(),
                       pathToUtf8(app.paths().saves), boots, &w, facts);
      stageNote_ = w;
    }
    if (!stage_.hasFigure()) return;
    float h = stage_.figureHeight();
    float yaw = yaw_ + (spin_ ? std::fmod(now * 24.0f, 360.0f) : 0.0f);
    Color top{46, 56, 84, 255}, bottom{14, 18, 32, 255};
    if (view_ == 0) {
      const auto head = stage_.head();
      const float size = head.size() / render::PreviewStage::HeadSpan{}.size();
      if (stage_.begin(1176, 1120, {0, head.crown - 0.138f * size, 0}, 1.2f * size, yaw, pitch_, top, bottom, 22.0f)) {
        stage_.drawFigure(0.0f, 0.4f, 0.0f);
        stage_.end();
      }
    } else if (stage_.begin(1176, 1120, {0, h * 0.52f, 0}, 4.0f, yaw, std::clamp(pitch_ * 0.5f + 2.0f, -6.0f, 30.0f), top, bottom, 30.0f)) {
      stage_.drawFloor(0.75f, Color{255, 255, 255, 16});
      stage_.drawFigure(0.0f, now, GetFrameTime());
      stage_.end();
    }
  }

  void previewPanel(App& app) {
    Ui& u = ui();
    Rectangle area{kPreviewX, 244, kPreviewW, 560};
    widgets::panel(area);
    if (stage_.hasImage()) render::drawStageTexture(stage_.texture(), draw::shrink(area, 2));
    else if (!stage_.failure().empty())
      drawWrapped("Prévia 3D indisponível: " + stage_.failure(), draw::shrink(area, 24), ts(Face::Body, 20, theme::textMuted));
    // drag to turn the camera around the player (and up to see the top of the head)
    WidgetId sid = wid("pe.stage");
    u.focusable(sid, area, false);
    if (u.pressedOn(sid, area)) {
      dragFrom_ = u.in().mouse();
      dragYaw_ = yaw_ + (spin_ ? std::fmod(app.time() * 24.0f, 360.0f) : 0.0f);
      dragPitch_ = pitch_;
      spin_ = false;
    }
    if (u.dragging(sid) && u.interactive()) {
      Vector2 m = u.in().mouse();
      yaw_ = dragYaw_ - (m.x - dragFrom_.x) * 0.5f;
      pitch_ = std::clamp(dragPitch_ + (m.y - dragFrom_.y) * 0.3f, -12.0f, 70.0f);
    }
    drawTextBox("Arraste para girar", {area.x + 16, area.y + area.height - 40, 300, 32}, ts(Face::Body, 18, Color{255, 255, 255, 120}),
                HAlign::Left);
    if (!stageNote_.empty())
      drawTextBox(stageNote_, {area.x + 16, area.y + 10, area.width - 32, 30}, ts(Face::Body, 18, theme::warning), HAlign::Left);

    // view buttons
    float bw = (kPreviewW - 2 * 10 - 64) / 2;
    for (int i = 0; i < 2; ++i) {
      widgets::ButtonOpts o;
      o.style = view_ == i ? widgets::Style::Primary : widgets::Style::Secondary;
      o.icon = i == 0 ? Icon::User : Icon::Users;
      o.textSize = 22;
      if (widgets::button(wid("pe.view", i), {kPreviewX + i * (bw + 10), 814, bw, 56}, i == 0 ? "Rosto" : "Corpo inteiro", o)) view_ = i;
    }
    widgets::ButtonOpts sp;
    sp.style = spin_ ? widgets::Style::Primary : widgets::Style::Secondary;
    sp.icon = Icon::Refresh;
    if (widgets::button(wid("pe.spin"), {kPreviewX + kPreviewW - 64, 814, 64, 56}, "", sp)) {
      spin_ = !spin_;
      if (!spin_) {
        yaw_ = 0.0f;
        pitch_ = 4.0f;
      }
    }

    // the miniface the game shows in lineups and on the match HUD
    const Kit& kit = previewKit(app);
    Player shown = p_;
    shown.look.custom = true;
    if (shown.id.empty()) shown.id = tempId_;
    Rectangle mini{kPreviewX, 884, 112, 112};
    widgets::panel(mini);
    drawPlayerAvatar(shown, &kit, draw::shrink(mini, 4), true);
    float tx = kPreviewX + 128;
    drawTextBox("MINIFACE", {tx, 884, 300, 26}, ts(Face::Label, 18, theme::textMuted), HAlign::Left);
    std::string shortName = str::trim(p_.shortName).empty() ? defaultShortName(p_.name) : str::trim(p_.shortName);
    drawTextBox(shortName.empty() ? std::string("Sem nome") : utf8::upper(shortName), {tx, 910, 330, 40},
                ts(Face::Heading, 30, theme::text), HAlign::Left, VAlign::Middle, 20);
    const PositionDef& pd = ratingModel().position(p_.mainPos());
    std::string line = pd.shortLabel + "  \xC2\xB7  " + pd.name + (p_.number > 0 ? str::fmt("  \xC2\xB7  %d", p_.number) : std::string());
    drawTextBox(line, {tx, 952, 330, 34}, ts(Face::Body, 20, theme::textSoft), HAlign::Left);
    widgets::ratingBox({kPreviewX + kPreviewW - 108, 888, 108, 104}, p_.overall(), "GERAL", true);
  }

  // ---------------------------------------------------------------------------
  // Personal data and positions
  // ---------------------------------------------------------------------------
  void dataTab(App& app) {
    Ui& u = ui();
    const float x = 64, lw = 250, fx = x + lw, fw = 1172 - lw;
    float y = 244;
    auto label = [&](const char* t) { drawTextBox(t, {x, y, lw - 16, 62}, ts(Face::Label, 20, theme::textSoft), HAlign::Left); };
    label("NOME");
    WidgetId nameId = wid("pe.name");
    u.setDefaultFocus(nameId);
    widgets::textField(nameId, {fx, y, fw, 62}, p_.name, "Nome do jogador", 40);
    y += 72;
    label("NOME CURTO");
    std::string shortHint = defaultShortName(p_.name);
    widgets::textField(wid("pe.short"), {fx, y, 400, 62}, p_.shortName, shortHint.empty() ? "Nome na camisa" : shortHint, 18);
    drawTextBox("No placar, nas escalações e no painel da partida.", {fx + 420, y, fw - 420, 62}, ts(Face::Body, 19, theme::textMuted),
                HAlign::Left);
    y += 72;
    label("NOME COMPLETO");
    widgets::textField(wid("pe.full"), {fx, y, fw, 62}, p_.fullName, "Nome completo (opcional)", 80);
    y += 72;
    label("NACIONALIDADE");
    {
      widgets::ButtonOpts o;
      o.align = HAlign::Left;
      o.textSize = 22;
      Rectangle br{fx, y, 520, 62};
      std::string cname = app.db().countryName(p_.nationality);
      if (widgets::button(wid("pe.nat"), br, cname.empty() ? std::string("Escolher país") : cname, o)) {
        std::vector<PickerItem> items;
        for (const Country& c : app.db().countries()) items.push_back({c.code, c.name, c.code});
        std::string* target = &p_.nationality;
        app.openDialog(makeListPicker("Nacionalidade", Icon::Flag, std::move(items), p_.nationality,
                                      [target](const std::string& code) { *target = code; }));
      }
      drawFlag(app.db().country(p_.nationality), {br.x + br.width - 68, br.y + 16, 46, 30});
    }
    y += 72;
    label("NASCIMENTO");
    widgets::textField(wid("pe.birth"), {fx, y, 260, 62}, birthText_, "DD/MM/AAAA", 10);
    {
      std::string info;
      Color col = theme::textMuted;
      if (birthError_) {
        info = "Data inválida: use DD/MM/AAAA (ou deixe em branco se não souber).";
        col = theme::danger;
      } else if (p_.birthDate) {
        const Date& ref = app.db().universe().referenceDate;
        info = str::fmt("%d anos em %s.", ageOn(*p_.birthDate, ref), ref.br().c_str());
      } else {
        info = "Desconhecida (opcional).";
      }
      drawTextBox(info, {fx + 280, y, fw - 280, 62}, ts(Face::Body, 20, col), HAlign::Left);
    }
    y += 72;
    // the height and the shirt number side by side
    float hcm = p_.heightCm >= 150 ? static_cast<float>(p_.heightCm) : static_cast<float>(kHeightUnknown);
    if (widgets::slider(wid("pe.height"), {x, y, 578, 60}, "Altura", hcm, kHeightUnknown, 210, 1,
                        hcm < 150 ? dash() : str::fmt("%d cm", static_cast<int>(hcm))))
      p_.heightCm = hcm < 150 ? 0 : static_cast<int>(std::lround(hcm));
    float num = static_cast<float>(std::clamp(p_.number, 0, 99));
    if (widgets::slider(wid("pe.number"), {x + 594, y, 578, 60}, "Número da camisa", num, 0, 99, 1,
                        num < 1 ? dash() : std::to_string(static_cast<int>(num))))
      p_.number = static_cast<int>(std::lround(num));
    y += 64;
    {
      std::string clash;
      if (p_.number > 0)
        for (const Player& q : app.db().squad(clubId_))
          if (q.number == p_.number && q.id != p_.id) clash = q.shortName.empty() ? q.name : q.shortName;
      if (!clash.empty())
        drawTextBox(str::fmt("O número %d já é de %s neste elenco.", p_.number, clash.c_str()), {x + 20, y, 1152, 26},
                    ts(Face::Body, 19, theme::warning), HAlign::Left);
    }
    y += 32;
    const RatingModel& rm = ratingModel();
    const PositionDef& main = rm.position(p_.mainPos());
    int d = widgets::selector(wid("pe.pos"), {x, y, 700, 62}, "Posição principal", main.shortLabel + "  \xC2\xB7  " + main.name);
    if (d != 0) setMainPos(posAt((static_cast<int>(p_.mainPos()) + d + kPosCount) % kPosCount));
    // the foot he kicks with: free kicks, penalties, the angle of his run-up
    // (not chosen: the game draws one, and says so)
    Foot foot = shownFoot();
    std::string footText = std::string(footNamePt(foot)) + (p_.foot ? "" : " (gerado)");
    if (widgets::selector(wid("pe.foot"), {x + 716, y, 456, 62}, "Pé preferido", footText) != 0)
      p_.foot = foot == Foot::Right ? Foot::Left : Foot::Right;
    y += 74;
    // how he takes a penalty: the run-up he goes to and the way he comes to
    // the ball (not chosen: the game draws one for him, and says so)
    PenaltyStyle pen = shownPenaltyStyle();
    std::string penText = std::string(penaltyStyleName(pen)) + (p_.penStyle ? "" : " (gerado)");
    if (int dp = widgets::selector(wid("pe.penalty"), {x, y, 700, 62}, "Pênalti", penText); dp != 0)
      p_.penStyle = static_cast<PenaltyStyle>((static_cast<int>(pen) + dp + kPenaltyStyleCount) % kPenaltyStyleCount);
    drawWrapped(penaltyStyleAbout(shownPenaltyStyle()), {x + 716, y + 2, 456, 60}, ts(Face::Body, 18, theme::textMuted), 1.2f);
    y += 74;
    drawTextBox("OUTRAS POSIÇÕES", {x, y, lw - 16, 56}, ts(Face::Label, 20, theme::textSoft), HAlign::Left);
    float cw = (fw - 13 * 6) / 14.0f;
    for (int i = 0; i < kPosCount; ++i) {
      Pos p = posAt(i);
      Rectangle r{fx + i * (cw + 6), y, cw, 56};
      const PositionDef& pd = rm.position(p);
      if (p == p_.mainPos()) {
        draw::rounded(r, theme::radiusSmall, theme::lime);
        drawTextBox(pd.shortLabel, r, ts(Face::Heading, 20, theme::bgDeep), HAlign::Center);
        continue;
      }
      bool has = p_.positions.size() > 1 && std::find(p_.positions.begin() + 1, p_.positions.end(), p) != p_.positions.end();
      widgets::ButtonOpts o;
      o.style = has ? widgets::Style::Primary : widgets::Style::Secondary;
      o.textSize = 20;
      o.enabled = has || p_.positions.size() < kMaxSecondary + 1;
      o.disabledReason = "No máximo 4 posições além da principal.";
      if (widgets::button(wid("pe.secpos", i), r, pd.shortLabel, o)) toggleSecondary(p);
    }
    y += 64;
    drawTextBox("Posição principal em destaque; clique nas outras posições em que ele também joga.", {fx, y, fw, 30},
                ts(Face::Body, 18, theme::textMuted), HAlign::Left);
  }

  // The preferred foot as the editor shows it: the one chosen, otherwise the
  // one the game draws for him (a new player: from the id he has until saved).
  Foot shownFoot() const { return p_.foot ? *p_.foot : generatedFoot(p_.id.empty() ? tempId_ : p_.id); }
  // The penalty style likewise.
  PenaltyStyle shownPenaltyStyle() const {
    if (p_.penStyle) return *p_.penStyle;
    return generatedPenaltyStyle(p_.id.empty() ? tempId_ : p_.id, p_.attributes.get(Attr::Composure),
                                 p_.attributes.get(Attr::ShotPower));
  }

  void setMainPos(Pos p) {
    if (p_.positions.empty()) p_.positions.push_back(p);
    auto it = std::find(p_.positions.begin() + 1, p_.positions.end(), p);
    if (it != p_.positions.end()) p_.positions.erase(it);
    p_.positions.front() = p;
  }

  void toggleSecondary(Pos p) {
    if (p_.positions.empty()) p_.positions.push_back(Pos::CM);
    auto it = std::find(p_.positions.begin() + 1, p_.positions.end(), p);
    if (it != p_.positions.end()) p_.positions.erase(it);
    else if (p_.positions.size() < kMaxSecondary + 1) p_.positions.push_back(p);
  }

  // ---------------------------------------------------------------------------
  // Attributes
  // ---------------------------------------------------------------------------
  void attributesTab(App&) {
    Ui& u = ui();
    const RatingModel& rm = ratingModel();
    bool keeper = p_.isGoalkeeper();
    auto column = [&](float x, std::initializer_list<const char*> groups) {
      float y = 244;
      for (const char* g : groups) {
        int sum = 0, n = 0;
        for (const AttrDef& a : rm.attributes())
          if (a.group == g) sum += p_.attributes.get(a.attr), ++n;
        widgets::sectionTitle({x, y, 572, 30}, utf8::upper(groupLabel(g)), n ? str::fmt("MÉDIA %d", (sum + n / 2) / n) : std::string());
        y += 36;
        for (const AttrDef& a : rm.attributes()) {
          if (a.group != g) continue;
          float v = static_cast<float>(p_.attributes.get(a.attr));
          WidgetId id = wid("pe.attr", static_cast<int>(a.attr));
          if (a.attr == Attr::Acceleration) u.setDefaultFocus(id);
          if (widgets::slider(id, {x, y, 572, 36}, a.label, v, 1, 99, 1, std::to_string(static_cast<int>(v))))
            p_.attributes.set(a.attr, static_cast<int>(std::lround(v)));
          y += 40;
        }
        y += 6;
      }
    };
    column(64, {"pace", "shooting", "passing", "dribbling"});
    if (keeper) column(664, {"goalkeeping", "defending", "physical"});
    else column(664, {"defending", "physical", "goalkeeping"});
  }

  void attributesSummary(App&) {
    const RatingModel& rm = ratingModel();
    float x = kPreviewX, w = kPreviewW;
    int ovr = p_.overall();
    widgets::ratingBox({x, 244, 150, 150}, ovr, "GERAL", true);
    const PositionDef& pd = rm.position(p_.mainPos());
    drawTextBox(pd.name, {x + 170, 250, w - 170, 44}, ts(Face::Heading, 32, theme::text), HAlign::Left, VAlign::Middle, 22);
    drawTextBox(rm.bandLabel(ovr), {x + 170, 296, w - 170, 34}, ts(Face::Body, 22, theme::textSoft), HAlign::Left);
    drawTextBox(p_.potential > 0 ? str::fmt("Potencial %d", p_.potential) : std::string("Potencial não informado"),
                {x + 170, 334, w - 170, 34}, ts(Face::Body, 22, theme::textMuted), HAlign::Left);

    float y = 410;
    bool keeper = p_.isGoalkeeper();
    widgets::sectionTitle({x, y, w, 30}, keeper ? "RESUMO DO GOLEIRO" : "RESUMO");
    y += 38;
    const auto& faces = rm.faces(keeper);
    for (size_t i = 0; i < faces.size(); ++i) {
      widgets::statBar({x, y, w, 32}, faces[i].label, rm.faceStat(p_.attributes, i, keeper));
      y += 36;
    }
    y += 8;
    // best other positions
    widgets::sectionTitle({x, y, w, 30}, "EM OUTRAS POSIÇÕES");
    y += 38;
    std::vector<std::pair<int, Pos>> others;
    for (int i = 0; i < kPosCount; ++i)
      if (posAt(i) != p_.mainPos()) others.push_back({p_.overallAt(posAt(i)), posAt(i)});
    std::stable_sort(others.begin(), others.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    float cw = (w - 2 * 10) / 3;
    for (size_t i = 0; i < 3 && i < others.size(); ++i) {
      Rectangle r{x + i * (cw + 10), y, cw, 52};
      widgets::card(r, theme::panelLight, 8);
      drawTextBox(rm.position(others[i].second).shortLabel, {r.x + 16, r.y, cw - 90, 52}, ts(Face::Heading, 24, theme::textSoft), HAlign::Left);
      widgets::ratingPill({r.x + cw - 70, r.y + 10, 56, 32}, others[i].first);
    }
    y += 66;
    float pot = p_.potential > 0 ? static_cast<float>(p_.potential) : static_cast<float>(kPotentialUnknown);
    if (widgets::slider(wid("pe.potential"), {x, y, w, 52}, "Potencial", pot, kPotentialUnknown, 99, 1,
                        pot <= kPotentialUnknown ? dash() : std::to_string(static_cast<int>(pot))))
      p_.potential = pot <= kPotentialUnknown ? 0 : static_cast<int>(std::lround(pot));
    y += 64;
    widgets::sectionTitle({x, y, w, 30}, "GERAR ATRIBUTOS");
    y += 38;
    widgets::slider(wid("pe.level"), {x, y, 392, 52}, "Nível", profileTarget_, 40, 95, 1, std::to_string(static_cast<int>(profileTarget_)));
    widgets::ButtonOpts gen;
    gen.icon = Icon::Bolt;
    gen.textSize = 22;
    if (widgets::button(wid("pe.generate"), {x + 404, y, w - 404, 52}, "Gerar", gen)) {
      std::string seed = seedKey() + str::fmt("#%d", ++generated_);
      p_.attributes = profileAttributes(p_.mainPos(), static_cast<int>(profileTarget_), static_cast<uint32_t>(hashString(seed)));
    }
    y += 58;
    drawTextBox("Distribui os atributos pelos pesos da posição principal até o geral escolhido.", {x, y, w, 26},
                ts(Face::Body, 17, theme::textMuted), HAlign::Left);
  }

  // ---------------------------------------------------------------------------
  // Face
  // ---------------------------------------------------------------------------
  void faceTab(App& app) {
    Appearance& a = p_.look;
    for (int i = 0; i < 3; ++i) {
      widgets::ButtonOpts o;
      o.style = facePanel_ == i ? widgets::Style::Primary : widgets::Style::Secondary;
      o.icon = i == 0 ? Icon::User : (i == 1 ? Icon::Image : Icon::Bolt);
      o.textSize = 23;
      WidgetId id = wid("pe.fmode", i);
      if (i == facePanel_) ui().setDefaultFocus(id);
      Rectangle r{64 + i * 396.0f, 244, 380, 62};
      if (widgets::button(id, r, kFaceModes[i], o)) pickFacePanel(i);
      // the face the matches use
      if (static_cast<int>(a.faceMode) == i) widgets::badge({r.x + r.width - 92, r.y - 12, 84, 26}, "EM USO", theme::lime, theme::textOnLime);
    }
    switch (facePanel_) {
      case 0: generatedFace(app); break;
      case 1: photoFace(app); break;
      default: aiFace(app); break;
    }
  }

  // Shows a face panel; the picture modes are used only when there is a picture.
  void pickFacePanel(int i) {
    facePanel_ = i;
    Appearance& a = p_.look;
    if (i == 0) a.faceMode = FaceMode::Generated;
    else if (!a.face.file.empty()) a.faceMode = i == 1 ? FaceMode::Photo : FaceMode::Ai;
  }

  void generatedFace(App& app) {
    Appearance& a = p_.look;
    float y = 330;
    drawTextBox("COR DA PELE", {64, y, 400, 30}, ts(Face::Label, 20, theme::textSoft), HAlign::Left);
    y += 34;
    for (int i = 0; i < kSkinToneCount; ++i)
      if (swatch(wid("pe.skin", i), {64 + i * 117.6f, y, 109, 62}, skinTone(i), a.skin == i)) a.skin = i;
    y += 80;
    const float half = 578;
    auto opt = [&](const char* key, float xx, float yy, const char* label, int& v, const char* const* labels, int n) {
      int d = widgets::selector(wid(key), {xx, yy, half, 62}, label, labels[std::clamp(v, 0, n - 1)]);
      if (d != 0) v = (std::clamp(v, 0, n - 1) + d + n) % n;
    };
    opt("pe.shape", 64, y, "Formato", a.faceShape, kFaceShapes, 4);
    opt("pe.eyes", 658, y, "Olhos", a.eyes, kEyes, 4);
    y += 74;
    opt("pe.brows", 64, y, "Sobrancelhas", a.brows, kBrows, 4);
    opt("pe.nose", 658, y, "Nariz", a.nose, kNoses, 3);
    y += 74;
    opt("pe.mouth", 64, y, "Boca", a.mouth, kMouths, 4);
    if (colorField(wid("pe.eyecolor"), {658, y, half, 62}, "Cor dos olhos", a.eyeColor))
      openColor(app, "Cor dos olhos", &a.eyeColor, {{70, 50, 35}, {50, 35, 25}, {90, 110, 60}, {70, 110, 160}, {110, 80, 50}, {60, 70, 80}});
    y += 86;
    widgets::ButtonOpts rnd;
    rnd.icon = Icon::Refresh;
    rnd.textSize = 23;
    if (widgets::button(wid("pe.random"), {64, y, 380, 62}, "Rosto aleatório", rnd)) randomFace();
    drawWrapped("O rosto é desenhado pelo jogo na textura da cabeça do mesmo modelo 3D usado nas partidas. A barba e o cabelo ficam "
                "na aba Cabelo e barba.",
                {464, y, 772, 90}, ts(Face::Body, 19, theme::textMuted));
  }

  void randomFace() {
    Appearance g = generatedAppearance(seedKey() + str::fmt("#rosto-%d", ++randomFaces_));
    Appearance& a = p_.look;
    a.skin = g.skin;
    a.faceShape = g.faceShape;
    a.eyes = g.eyes;
    a.eyeColor = g.eyeColor;
    a.brows = g.brows;
    a.nose = g.nose;
    a.mouth = g.mouth;
  }

  // Scale, position, proportion and opacity of the face picture.
  float framingSliders(float y, bool compact) {
    FaceImage& f = p_.look.face;
    const float h = compact ? 52 : 56, step = compact ? 60 : 64;
    auto pct = [](float v) { return str::fmt("%d%%", static_cast<int>(std::lround(v * 100))); };
    auto signedPct = [](float v) {
      int n = static_cast<int>(std::lround(v * 100));
      return n == 0 ? std::string("0") : str::fmt("%+d", n);
    };
    widgets::slider(wid("pe.fscale"), {64, y, 1172, h}, "Tamanho", f.scale, 0.5f, 2.0f, 0.02f, pct(f.scale));
    y += step;
    widgets::slider(wid("pe.fx"), {64, y, 1172, h}, "Posição horizontal", f.offsetX, -0.5f, 0.5f, 0.01f, signedPct(f.offsetX));
    y += step;
    widgets::slider(wid("pe.fy"), {64, y, 1172, h}, "Posição vertical", f.offsetY, -0.5f, 0.5f, 0.01f, signedPct(f.offsetY));
    y += step;
    if (!compact) {
      widgets::slider(wid("pe.faspect"), {64, y, 1172, h}, "Proporção", f.aspect, 0.6f, 1.6f, 0.02f, str::fmt("%.2f", f.aspect));
      y += step;
      widgets::slider(wid("pe.fopacity"), {64, y, 1172, h}, "Opacidade", f.opacity, 0.0f, 1.0f, 0.05f, pct(f.opacity));
      y += step;
    }
    widgets::ButtonOpts o;
    o.icon = Icon::Refresh;
    o.textSize = 22;
    if (widgets::button(wid("pe.freset"), {64, y, 380, 54}, "Redefinir enquadramento", o)) {
      f.scale = 1.0f;
      f.offsetX = f.offsetY = 0.0f;
      f.aspect = 1.0f;
      f.opacity = 1.0f;
    }
    return y + 62;
  }

  void photoFace(App& app) {
    Appearance& a = p_.look;
    float y = 330;
    std::string before = a.face.file;
    if (mediaField(app, "pe.photo", {64, y, 1172, 88}, "IMAGEM DO ROSTO", a.face.file, {MediaKind::PlayerPhoto},
                   "Nenhuma imagem escolhida") &&
        a.face.file != before) {
      a.face.source = "import";
      a.faceMode = a.face.file.empty() ? FaceMode::Generated : FaceMode::Photo;
    }
    y += 104;
    if (a.face.file.empty()) {
      drawWrapped("Escolha ou importe uma foto de frente, com o rosto centralizado. Ela é aplicada na frente da cabeça do modelo 3D "
                  "(com a borda suavizada) e pode ser ajustada aqui. Sem imagem, o jogo usa o rosto desenhado.",
                  {64, y, 1172, 120}, ts(Face::Body, 21, theme::textMuted));
      return;
    }
    if (str::startsWith(a.face.source, "ai:"))
      drawTextBox("Imagem gerada por IA (" + a.face.source.substr(3) + ").", {64, y - 14, 1172, 24}, ts(Face::Body, 18, theme::textMuted),
                  HAlign::Left);
    y = framingSliders(y + 12, false);
    drawWrapped("A imagem cobre a frente da cabeça; o cabelo, a barba e as camadas pintadas continuam por cima dela.", {64, y, 1172, 60},
                ts(Face::Body, 19, theme::textMuted));
  }

  void aiFace(App& app) {
    Appearance& a = p_.look;
    FaceAiStatus st = faceAi_.status();
    if (st == FaceAiStatus::Finished && aiSeen_ != FaceAiStatus::Finished) textures().invalidate(aiResultRelative());
    aiSeen_ = st;

    float y = 330;
    Rectangle box{64, y, 1172, 88};
    widgets::card(box, theme::panelLight, 10);
    bool ok = st == FaceAiStatus::Ready || st == FaceAiStatus::Running || st == FaceAiStatus::Finished;
    drawIcon(ok ? Icon::Bolt : Icon::Info, {box.x + 18, box.y + 24, 40, 40}, ok ? theme::lime : theme::warning);
    drawWrapped(faceAi_.statusText(), {box.x + 74, box.y + 12, box.width - 90, box.height - 16}, ts(Face::Body, 20, theme::text));
    y += 100;

    bool running = st == FaceAiStatus::Running;
    widgets::textField(wid("pe.aiprompt"), {64, y, 1172, 62}, aiPrompt_, "Descreva o rosto: idade, traços, pele, cabelo, barba...", 280,
                       faceAi_.canGenerate() && !running);
    y += 72;
    bool hasImage = !a.face.file.empty();
    if (!hasImage) aiReference_ = false;
    bool ref = aiReference_;
    widgets::toggle(wid("pe.airef"), {64, y, 760, 54}, "Usar a imagem atual do rosto como referência", ref);
    if (hasImage) aiReference_ = ref;
    else if (ref) app.toast("Importe ou gere uma imagem do rosto primeiro.", ToastKind::Info);
    widgets::ButtonOpts rl;
    rl.icon = Icon::Refresh;
    rl.textSize = 21;
    rl.enabled = !running;
    rl.disabledReason = "Aguarde a geração terminar.";
    if (widgets::button(wid("pe.aireload"), {840, y, 396, 54}, "Recarregar configuração", rl)) {
      faceAi_.load(app.paths());
      app.toast(faceAi_.statusText(), faceAi_.status() == FaceAiStatus::Ready ? ToastKind::Success : ToastKind::Info);
    }
    y += 66;

    widgets::ButtonOpts gen;
    gen.style = widgets::Style::Primary;
    gen.icon = Icon::Bolt;
    gen.textSize = 23;
    gen.enabled = faceAi_.canGenerate() && !str::trim(aiPrompt_).empty() && !running;
    gen.disabledReason = !faceAi_.canGenerate() ? faceAi_.statusText() : (running ? "Já existe uma geração em andamento." : "Descreva o rosto primeiro.");
    if (widgets::button(wid("pe.aigen"), {64, y, 340, 62}, "Gerar rosto", gen)) {
      FaceAiRequest r;
      r.prompt = str::trim(aiPrompt_);
      r.size = 512;
      if (aiReference_ && hasImage) r.reference = app.paths().saves / pathFromUtf8(a.face.file);
      std::string err;
      if (!faceAi_.start(r, &err)) app.toast("Não foi possível gerar: " + err, ToastKind::Error);
    }
    if (running) {
      widgets::ButtonOpts c;
      c.icon = Icon::Close;
      c.textSize = 22;
      if (widgets::button(wid("pe.aicancel"), {420, y, 220, 62}, "Cancelar", c)) faceAi_.cancel();
      widgets::loadingSpinner({680, y + 31}, 16, theme::lime);
      drawTextBox(str::fmt("Gerando... %d s", static_cast<int>(faceAi_.elapsedSeconds())), {712, y, 500, 62}, ts(Face::Body, 21, theme::textSoft),
                  HAlign::Left);
    }
    y += 78;

    if (st == FaceAiStatus::Finished) {
      Rectangle img{64, y, 170, 170};
      widgets::panel(img);
      if (const Texture2D* t = textures().get(aiResultRelative(), 512)) draw::textureFit(*t, draw::shrink(img, 4));
      widgets::ButtonOpts use;
      use.style = widgets::Style::Primary;
      use.icon = Icon::Check;
      use.textSize = 22;
      if (widgets::button(wid("pe.aiuse"), {254, y, 330, 62}, "Usar este rosto", use)) useAiResult(app);
      widgets::ButtonOpts drop;
      drop.icon = Icon::Trash;
      drop.textSize = 22;
      if (widgets::button(wid("pe.aidrop"), {254, y + 74, 330, 62}, "Descartar", drop)) {
        textures().invalidate(aiResultRelative());
        faceAi_.acknowledge();
      }
      drawWrapped("O resultado vem do provedor configurado. Ao usar, a imagem entra na biblioteca de mídia como foto de jogador.",
                  {604, y, 632, 120}, ts(Face::Body, 19, theme::textMuted));
      return;
    }
    if (st == FaceAiStatus::Failed && !faceAi_.error().empty()) {
      drawWrapped("A última geração falhou: " + faceAi_.error(), {64, y, 1172, 56}, ts(Face::Body, 20, theme::danger));
      y += 60;
    }
    if (hasImage && str::startsWith(a.face.source, "ai:")) {
      drawTextBox("ENQUADRAMENTO DO ROSTO GERADO", {64, y, 1172, 28}, ts(Face::Label, 19, theme::textSoft), HAlign::Left);
      framingSliders(y + 34, true);
    } else if (!hasImage) {
      drawWrapped("Nenhum rosto gerado ainda para este jogador. Enquanto isso, o jogo usa o rosto desenhado.", {64, y, 1172, 60},
                  ts(Face::Body, 19, theme::textMuted));
    }
  }

  std::string aiResultRelative() const {
    std::error_code ec;
    std::filesystem::path rel = std::filesystem::relative(faceAi_.result(), faceAiSaves_, ec);
    return ec ? std::string() : pathToUtf8(rel);
  }

  void useAiResult(App& app) {
    std::string err;
    std::optional<std::string> rel = importFaceImage(app.media(), faceAi_.result(), &err);
    if (!rel) {
      app.toast("Não foi possível usar a imagem: " + err, ToastKind::Error);
      return;
    }
    Appearance& a = p_.look;
    a.face = FaceImage{};
    a.face.file = *rel;
    a.face.source = "ai:" + faceAi_.providerName();
    a.faceMode = FaceMode::Ai;
    facePanel_ = 2;
    textures().invalidate(aiResultRelative());
    faceAi_.acknowledge();
    app.toast("Rosto aplicado. Ajuste o enquadramento se precisar.", ToastKind::Success);
  }

  // ---------------------------------------------------------------------------
  // Hair, beard and painted layers
  // ---------------------------------------------------------------------------
  void hairTab(App& app) {
    Ui& u = ui();
    Appearance& a = p_.look;
    const float half = 578;
    WidgetId styleId = wid("pe.hair");
    u.setDefaultFocus(styleId);
    int d = widgets::selector(styleId, {64, 244, half, 62}, "Corte", hairStyleLabel(a.hair));
    if (d != 0) a.hair = static_cast<HairStyle>((static_cast<int>(a.hair) + d + kHairStyleCount) % kHairStyleCount);
    if (colorField(wid("pe.haircolor"), {658, 244, half, 62}, "Cor do cabelo", a.hairColor)) {
      Appearance* look = &p_.look;
      Rgb old = a.hairColor;
      app.openDialog(makeColorPicker("Cor do cabelo", a.hairColor,
                                     [look, old](Rgb c) {
                                       if (look->beardColor == old) look->beardColor = c;  // beard follows the hair
                                       look->hairColor = c;
                                     },
                                     hairSuggestions()));
    }
    d = widgets::selector(wid("pe.beard"), {64, 318, half, 62}, "Barba", beardStyleLabel(a.beard));
    if (d != 0) a.beard = static_cast<BeardStyle>((static_cast<int>(a.beard) + d + kBeardStyleCount) % kBeardStyleCount);
    if (colorField(wid("pe.beardcolor"), {658, 318, half, 62}, "Cor da barba", a.beardColor))
      openColor(app, "Cor da barba", &a.beardColor, hairSuggestions());
    widgets::sectionTitle({64, 392, 1172, 30}, "CAMADAS PINTADAS", "MECHAS, RISCOS E DESENHOS SOBRE O CABELO");
    layerPanel(app);
    paintPanel(app);
  }

  HairLayer* selectedLayer() {
    auto& layers = p_.look.hairLayers;
    if (layers.empty()) return nullptr;
    layerSel_ = std::clamp(layerSel_, 0, static_cast<int>(layers.size()) - 1);
    return &layers[static_cast<size_t>(layerSel_)];
  }

  void pushUndo() {
    undo_.push_back(p_.look.hairLayers);
    if (undo_.size() > kMaxUndo) undo_.erase(undo_.begin());
  }

  HairLayer& addLayer() {
    auto& layers = p_.look.hairLayers;
    HairLayer l;
    l.name = str::fmt("Camada %d", static_cast<int>(layers.size()) + 1);
    // highlights that stand out from the hair colour
    l.color = p_.look.hairColor.isLight() ? Rgb{40, 28, 20} : Rgb{214, 180, 110};
    hairpaint::ensureMask(l.mask);
    layers.push_back(std::move(l));
    layerSel_ = static_cast<int>(layers.size()) - 1;
    return layers.back();
  }

  void layerPanel(App& app) {
    Ui& u = ui();
    auto& layers = p_.look.hairLayers;
    Rectangle listR{64, 430, 340, 260};
    if (layers.empty()) {
      widgets::panel(listR);
      drawWrapped("Nenhuma camada. Pinte no mapa ao lado (ou use Nova camada) para começar.", draw::shrink(listR, 20),
                  ts(Face::Body, 20, theme::textMuted));
    } else {
      // the top row is the layer drawn over the others
      const int n = static_cast<int>(layers.size());
      layerSel_ = std::clamp(layerSel_, 0, n - 1);
      layerList_.selected = n - 1 - layerSel_;
      auto res = widgets::list(wid("pe.layers"), listR, n, 52, layerList_,
                               [&](int i, Rectangle row, bool sel, bool foc) {
                                 const HairLayer& l = layers[static_cast<size_t>(n - 1 - i)];
                                 draw::rounded({row.x, row.y + 2, row.width, row.height - 4}, 8,
                                               sel && foc ? Color{255, 255, 255, 22} : (i % 2 ? theme::rowAlt : Color{0, 0, 0, 0}));
                                 if (sel) draw::rect({row.x, row.y + 8, 4, row.height - 16}, theme::lime);
                                 Rectangle sw{row.x + 14, row.y + 12, 28, 28};
                                 draw::rounded(sw, 5, theme::fromRgb(l.color));
                                 draw::roundedOutline(sw, 5, 1, Color{255, 255, 255, 70});
                                 drawTextBox(l.name, {row.x + 54, row.y, row.width - 150, row.height},
                                             ts(Face::BodySemi, 21, l.visible ? theme::text : theme::textMuted), HAlign::Left);
                                 std::string info = l.visible ? str::fmt("%d%%", static_cast<int>(std::lround(hairpaint::coverage(l.mask) * 100)))
                                                              : std::string("oculta");
                                 drawTextBox(info, {row.x + row.width - 96, row.y, 84, row.height}, ts(Face::Body, 18, theme::textMuted),
                                             HAlign::Right);
                               });
      bool click = u.in().mousePressed() || u.in().mouseReleased();
      if (res.activated >= 0) layerSel_ = n - 1 - res.activated;
      else if (res.changed && (click || !u.in().mouseMoved())) layerSel_ = n - 1 - layerList_.selected;
    }
    HairLayer* sel = selectedLayer();
    const float bw = 165;
    widgets::ButtonOpts add;
    add.icon = Icon::Plus;
    add.textSize = 21;
    add.enabled = static_cast<int>(layers.size()) < kMaxLayers;
    add.disabledReason = "No máximo 5 camadas.";
    if (widgets::button(wid("pe.layeradd"), {64, 700, bw, 52}, "Nova", add)) {
      pushUndo();
      addLayer();
    }
    widgets::ButtonOpts rm;
    rm.icon = Icon::Trash;
    rm.textSize = 21;
    rm.enabled = sel != nullptr;
    rm.disabledReason = "Nenhuma camada selecionada.";
    if (widgets::button(wid("pe.layerdel"), {64 + bw + 10, 700, bw, 52}, "Remover", rm) && sel) {
      pushUndo();
      layers.erase(layers.begin() + layerSel_);
      layerSel_ = std::max(0, layerSel_ - 1);
      sel = selectedLayer();
    }
    widgets::ButtonOpts up;
    up.icon = Icon::ChevronUp;
    up.textSize = 21;
    up.enabled = sel && layerSel_ + 1 < static_cast<int>(layers.size());
    up.disabledReason = "A camada já está por cima das outras.";
    if (widgets::button(wid("pe.layerup"), {64, 760, bw, 52}, "Subir", up) && up.enabled) {
      pushUndo();
      std::swap(layers[static_cast<size_t>(layerSel_)], layers[static_cast<size_t>(layerSel_ + 1)]);
      ++layerSel_;
      sel = selectedLayer();
    }
    widgets::ButtonOpts dn;
    dn.icon = Icon::ChevronDown;
    dn.textSize = 21;
    dn.enabled = sel && layerSel_ > 0;
    dn.disabledReason = "A camada já está por baixo das outras.";
    if (widgets::button(wid("pe.layerdown"), {64 + bw + 10, 760, bw, 52}, "Descer", dn) && dn.enabled) {
      pushUndo();
      std::swap(layers[static_cast<size_t>(layerSel_)], layers[static_cast<size_t>(layerSel_ - 1)]);
      --layerSel_;
      sel = selectedLayer();
    }
    if (sel) {
      if (colorField(wid("pe.layercolor"), {64, 820, 340, 62}, "Cor", sel->color)) openColor(app, "Cor da camada", &sel->color, hairSuggestions());
      widgets::slider(wid("pe.layeropacity"), {64, 890, 340, 52}, "Opacid.", sel->opacity, 0.05f, 1.0f, 0.05f,
                      str::fmt("%d%%", static_cast<int>(std::lround(sel->opacity * 100))));
      widgets::toggle(wid("pe.layervisible"), {64, 950, 340, 50}, "Visível", sel->visible);
    }
  }

  void paintPanel(App& app) {
    (void)app;
    Ui& u = ui();
    const float cell = 11.0f;
    Rectangle cv{424, 456, kHairMaskW * cell, kHairMaskH * cell};
    // labels around the map
    struct Mark {
      float x;
      const char* text;
      HAlign align;
    };
    const Mark marks[] = {{0, "NUCA", HAlign::Left},          {16, "LADO DIREITO", HAlign::Center}, {32, "TESTA", HAlign::Center},
                          {48, "LADO ESQUERDO", HAlign::Center}, {64, "NUCA", HAlign::Right}};
    for (const Mark& m : marks) {
      float mx = cv.x + m.x * cell;
      Rectangle r = m.align == HAlign::Left ? Rectangle{mx, 428, 160, 26}
                                            : (m.align == HAlign::Right ? Rectangle{mx - 160, 428, 160, 26} : Rectangle{mx - 90, 428, 180, 26});
      drawTextBox(m.text, r, ts(Face::Label, 17, theme::textMuted), m.align);
    }
    drawTextBox("TOPO", {cv.x + cv.width + 10, cv.y, 100, 24}, ts(Face::Label, 17, theme::textMuted), HAlign::Left);
    drawTextBox("QUEIXO", {cv.x + cv.width + 10, cv.y + cv.height - 24, 100, 24}, ts(Face::Label, 17, theme::textMuted), HAlign::Left);

    updatePaintTexture();
    draw::rect(draw::shrink(cv, -2), theme::panelBorder);
    if (paintTex_.id)
      DrawTexturePro(paintTex_, {0, 0, static_cast<float>(kHairMaskW), static_cast<float>(kHairMaskH)}, cv, {0, 0}, 0.0f, WHITE);
    for (int gx = 8; gx < kHairMaskW; gx += 8) draw::rect({cv.x + gx * cell, cv.y, 1, cv.height}, Color{0, 0, 0, static_cast<unsigned char>(gx % 16 ? 20 : 45)});
    for (int gy = 8; gy < kHairMaskH; gy += 8) draw::rect({cv.x, cv.y + gy * cell, cv.width, 1}, Color{0, 0, 0, 30});
    // where the face picture / drawn face sits on the front of the head
    Rectangle face{cv.x + 20.5f * cell, cv.y + 7 * cell, 23 * cell, 21 * cell};
    draw::outline(face, 1.5f, Color{255, 255, 255, 90});
    drawTextBox("ROSTO", {face.x, face.y + face.height - 26, face.width, 24}, ts(Face::Label, 16, Color{255, 255, 255, 120}), HAlign::Center);
    if (mirror_) draw::rect({cv.x + 32 * cell - 1, cv.y, 2, cv.height}, Color{196, 240, 66, 110});

    // painting
    WidgetId cid = wid("pe.canvas");
    u.focusable(cid, cv, false);
    auto cellAt = [&](Vector2 m) {
      return Vector2{(m.x - cv.x) / cell, std::clamp((m.y - cv.y) / cell, 0.0f, kHairMaskH - 0.001f)};
    };
    if (u.pressedOn(cid, cv)) {
      pushUndo();
      HairLayer* l = selectedLayer();
      if (!l) l = &addLayer();
      hairpaint::ensureMask(l->mask);
      Vector2 c = cellAt(u.in().mouse());
      if (tool_ == hairpaint::Tool::Fill) {
        hairpaint::fill(l->mask, static_cast<int>(c.x), static_cast<int>(c.y), static_cast<uint8_t>(std::lround(strength_ * 255.0f)), 40,
                        mirror_);
        painting_ = false;
      } else {
        hairpaint::dab(l->mask, c.x, c.y, stroke());
        lastPaint_ = c;
        painting_ = true;
      }
    } else if (painting_ && u.dragging(cid)) {
      if (HairLayer* l = selectedLayer()) {
        Vector2 c = cellAt(u.in().mouse());
        if (std::fabs(c.x - lastPaint_.x) + std::fabs(c.y - lastPaint_.y) > 0.05f) {
          hairpaint::line(l->mask, lastPaint_.x, lastPaint_.y, c.x, c.y, stroke());
          lastPaint_ = c;
        }
      }
    }
    if (!u.in().mouseDown()) painting_ = false;
    if (u.hovered(cv) && tool_ != hairpaint::Tool::Fill) {
      Vector2 m = u.in().mouse();
      float r = std::max(3.0f, radius_ * cell);
      draw::ring(m, r - 1.5f, r + 1.5f, Color{255, 255, 255, 200});
      if (mirror_) draw::ring({cv.x + (kHairMaskW * cell - (m.x - cv.x)), m.y}, r - 1.5f, r + 1.5f, Color{196, 240, 66, 160});
    }

    // tools
    float y = cv.y + cv.height + 12;
    const struct {
      hairpaint::Tool tool;
      const char* label;
      Icon icon;
    } tools[] = {{hairpaint::Tool::Brush, "Pincel", Icon::Edit}, {hairpaint::Tool::Eraser, "Borracha", Icon::Close},
                 {hairpaint::Tool::Fill, "Balde", Icon::Palette}};
    float x = cv.x;
    for (int i = 0; i < 3; ++i) {
      widgets::ButtonOpts o;
      o.style = tool_ == tools[i].tool ? widgets::Style::Primary : widgets::Style::Secondary;
      o.icon = tools[i].icon;
      o.textSize = 21;
      if (widgets::button(wid("pe.tool", i), {x, y, 140, 52}, tools[i].label, o)) tool_ = tools[i].tool;
      x += 148;
    }
    widgets::ButtonOpts un;
    un.icon = Icon::ArrowLeft;
    un.textSize = 21;
    un.enabled = !undo_.empty();
    un.disabledReason = "Nada para desfazer.";
    if (widgets::button(wid("pe.undo"), {x, y, 132, 52}, "Desfazer", un) && !undo_.empty()) {
      p_.look.hairLayers = std::move(undo_.back());
      undo_.pop_back();
      selectedLayer();
    }
    x += 140;
    HairLayer* sel = selectedLayer();
    widgets::ButtonOpts cl;
    cl.icon = Icon::Trash;
    cl.textSize = 21;
    cl.enabled = sel && !hairpaint::isEmpty(sel->mask);
    cl.disabledReason = "A camada já está vazia.";
    if (widgets::button(wid("pe.clear"), {x, y, cv.x + cv.width - x, 52}, "Limpar", cl) && sel) {
      pushUndo();
      std::fill(sel->mask.begin(), sel->mask.end(), uint8_t{0});
    }
    y += 62;
    widgets::slider(wid("pe.brush"), {cv.x, y, 346, 52}, "Tamanho", radius_, 0.5f, 8.0f, 0.5f, str::fmt("%.1f", radius_));
    widgets::slider(wid("pe.strength"), {cv.x + 358, y, 346, 52}, "Força", strength_, 0.1f, 1.0f, 0.05f,
                    str::fmt("%d%%", static_cast<int>(std::lround(strength_ * 100))));
    y += 60;
    widgets::toggle(wid("pe.mirror"), {cv.x, y, 346, 50}, "Espelhar", mirror_);
    drawTextBox("Pinte direto no mapa; a prévia 3D mostra o resultado.", {cv.x + 358, y, 346, 50}, ts(Face::Body, 17, theme::textMuted),
                HAlign::Left);
  }

  hairpaint::Stroke stroke() const {
    hairpaint::Stroke s;
    s.tool = tool_ == hairpaint::Tool::Eraser ? hairpaint::Tool::Eraser : hairpaint::Tool::Brush;
    s.radius = radius_;
    s.hardness = 0.6f;
    s.strength = strength_;
    s.mirror = mirror_;
    return s;
  }

  // The map with the scalp in the player's skin tone and every visible layer.
  void updatePaintTexture() {
    const Appearance& a = p_.look;
    uint64_t key = 1469598103934665603ull;
    auto mixIn = [&key](const void* data, size_t n) {
      const unsigned char* b = static_cast<const unsigned char*>(data);
      for (size_t i = 0; i < n; ++i) {
        key ^= b[i];
        key *= 1099511628211ull;
      }
    };
    mixIn(&a.skin, sizeof a.skin);
    for (const HairLayer& l : a.hairLayers) {
      mixIn(&l.color, sizeof l.color);
      mixIn(&l.opacity, sizeof l.opacity);
      mixIn(&l.visible, sizeof l.visible);
      if (!l.mask.empty()) mixIn(l.mask.data(), l.mask.size());
    }
    if (paintTex_.id && key == paintKey_) return;
    paintKey_ = key;
    Image img = GenImageColor(kHairMaskW, kHairMaskH, BLANK);
    Color* px = static_cast<Color*>(img.data);
    Rgb skin = shade(skinTone(a.skin), -0.12f);
    const size_t n = static_cast<size_t>(kHairMaskW) * kHairMaskH;
    for (size_t i = 0; i < n; ++i) {
      float r = skin.r, g = skin.g, b = skin.b;
      for (const HairLayer& l : a.hairLayers) {
        if (!l.visible || l.mask.size() != n) continue;
        float t = l.mask[i] / 255.0f * std::clamp(l.opacity, 0.0f, 1.0f);
        r += (l.color.r - r) * t;
        g += (l.color.g - g) * t;
        b += (l.color.b - b) * t;
      }
      px[i] = Color{static_cast<unsigned char>(r), static_cast<unsigned char>(g), static_cast<unsigned char>(b), 255};
    }
    if (!paintTex_.id) {
      paintTex_ = LoadTextureFromImage(img);
      SetTextureFilter(paintTex_, TEXTURE_FILTER_POINT);
    } else {
      UpdateTexture(paintTex_, img.data);
    }
    UnloadImage(img);
  }

  void releasePaintTexture() {
    if (paintTex_.id) UnloadTexture(paintTex_);
    paintTex_ = Texture2D{};
    paintKey_ = 0;
  }

  // Screenshot tour: a two-colour design painted with the tools.
  void paintDemo() {
    Appearance& a = p_.look;
    a.hair = HairStyle::Buzz;
    a.hairLayers.clear();
    HairLayer& stripes = addLayer();
    stripes.name = "Riscos";
    stripes.color = Rgb{235, 235, 230};
    hairpaint::Stroke s;
    s.radius = 0.9f;
    s.strength = 1.0f;
    s.mirror = true;
    hairpaint::line(stripes.mask, 22, 6, 12, 14, s);
    hairpaint::line(stripes.mask, 24, 9, 15, 17, s);
    HairLayer& top = addLayer();
    top.name = "Mechas";
    top.color = Rgb{214, 170, 90};
    hairpaint::Stroke t;
    t.radius = 3.0f;
    t.strength = 0.8f;
    t.mirror = true;
    hairpaint::line(top.mask, 26, 1, 38, 1, t);
    hairpaint::line(top.mask, 28, 3, 36, 3, t);
    top.opacity = 0.9f;
  }

  // Screenshot tour: an example player filled in through the editor.
  void demoPlayer() {
    p_.name = "Jogador Exemplo";
    p_.shortName = "Exemplo";
    p_.fullName = "Jogador Exemplo da Silva";
    birthText_ = "14/03/2002";
    p_.heightCm = 176;
    setMainPos(Pos::CAM);
    toggleSecondary(Pos::CM);
    p_.look.hair = HairStyle::Curly;
    p_.look.beard = BeardStyle::Stubble;
  }

  // ---------------------------------------------------------------------------
  // Body, boots, gloves and miniface
  // ---------------------------------------------------------------------------
  void bodyTab(App& app) {
    Ui& u = ui();
    Appearance& a = p_.look;
    const EquipmentLibrary& eq = app.equipment();
    WidgetId buildId = wid("pe.build");
    u.setDefaultFocus(buildId);
    widgets::slider(buildId, {64, 244, 1172, 62}, "Físico", a.build, 0.88f, 1.14f, 0.01f, buildLabel(a.build));

    float y = 326;
    widgets::sectionTitle({64, y, 1172, 30}, "CHUTEIRAS");
    y += 40;
    const BootDesign* own = a.bootModel.empty() ? nullptr : eq.boot(a.bootModel);
    const BootDesign* fallback = eq.boot(eq.defaultBoots());
    std::string current;
    if (own) current = own->name;
    else if (!a.bootModel.empty()) current = "Chuteira removida da biblioteca";
    else current = fallback ? "Padrão: " + fallback->name : std::string("Padrão do jogo");
    widgets::ButtonOpts pick;
    pick.icon = Icon::Edit;
    pick.align = HAlign::Left;
    pick.textSize = 22;
    if (widgets::button(wid("pe.boots"), {64, y, 578, 62}, current, pick)) {
      std::vector<PickerItem> items{{"", "Padrão do jogo",
                                     fallback ? "Usa a chuteira padrão da biblioteca: " + fallback->name : std::string("Modelo do jogo na cor escolhida")}};
      for (const BootDesign& b : eq.boots())
        items.push_back({b.id, b.name, b.model.empty() ? std::string("Modelo do jogo") : std::string("Modelo 3D importado")});
      std::string* target = &a.bootModel;
      app.openDialog(makeListPicker("Chuteiras do jogador", Icon::Edit, std::move(items), a.bootModel,
                                    [target](const std::string& id) { *target = id; }));
    }
    const BootDesign* worn = own ? own : fallback;
    bool colorFree = worn == nullptr;
    if (colorField(wid("pe.bootcolor"), {658, y, 578, 62}, "Cor da chuteira", worn ? worn->color : a.bootColor, colorFree))
      openColor(app, "Cor da chuteira", &a.bootColor, {{25, 25, 30}, {245, 245, 245}, {230, 60, 40}, {40, 110, 230}, {250, 200, 30}, {60, 200, 120}});
    y += 70;
    drawTextBox(colorFree ? "Cadastre modelos e cores de chuteiras em Personalização > Equipamentos."
                          : "A cor vem da chuteira escolhida (edite-a em Personalização > Equipamentos).",
                {64, y, 1172, 28}, ts(Face::Body, 19, theme::textMuted), HAlign::Left);
    y += 46;
    widgets::sectionTitle({64, y, 1172, 30}, "LUVAS");
    y += 40;
    if (colorField(wid("pe.gloves"), {64, y, 578, 62}, "Cor das luvas", a.gloveColor))
      openColor(app, "Cor das luvas", &a.gloveColor, {{240, 240, 240}, {30, 30, 34}, {240, 200, 30}, {60, 170, 80}, {230, 90, 40}});
    drawTextBox(p_.isGoalkeeper() ? "Usadas quando ele joga no gol." : "Usadas se ele precisar jogar no gol.", {658, y, 578, 62},
                ts(Face::Body, 20, theme::textMuted), HAlign::Left);
    y += 84;
    widgets::sectionTitle({64, y, 1172, 30}, "MINIFACE");
    y += 40;
    mediaField(app, "pe.mini", {64, y, 1172, 88}, "IMAGEM PRÓPRIA (OPCIONAL)", p_.miniface, {MediaKind::Miniface},
               "Gerada pelo jogo a partir da aparência");
    y += 100;
    drawWrapped("Sem imagem própria, a miniface é gerada pelo jogo com o modelo 3D do jogador (rosto, cabelo e uniforme do clube) e "
                "aparece nas escalações e no painel da partida.",
                {64, y, 1172, 60}, ts(Face::Body, 19, theme::textMuted));
  }

  // ---------------------------------------------------------------------------
  std::string clubId_, playerId_, tempId_;
  int tab_ = 0;
  bool loaded_ = false;
  bool isNew_ = false;
  bool pendingSave_ = false;
  Player p_;
  Appearance storedLook_;
  std::string origLookJson_, saved_;
  std::string birthText_;
  bool birthError_ = false;
  float profileTarget_ = 65.0f;
  int generated_ = 0, randomFaces_ = 0;

  // preview
  render::PreviewStage stage_;
  std::string stageKey_, stageNote_;
  float stageBuiltAt_ = 0.0f;
  int view_ = 0;
  float yaw_ = 0.0f, pitch_ = 4.0f;
  bool spin_ = false;
  Vector2 dragFrom_{};
  float dragYaw_ = 0.0f, dragPitch_ = 0.0f;

  // face AI
  FaceAiService faceAi_;
  int facePanel_ = 0;
  std::filesystem::path faceAiSaves_;
  FaceAiStatus aiSeen_ = FaceAiStatus::NotConfigured;
  std::string aiPrompt_;
  bool aiReference_ = false;

  // hair painting
  widgets::ListState layerList_;
  int layerSel_ = 0;
  hairpaint::Tool tool_ = hairpaint::Tool::Brush;
  float radius_ = 2.0f, strength_ = 1.0f;
  bool mirror_ = true;
  bool painting_ = false;
  Vector2 lastPaint_{};
  std::vector<std::vector<HairLayer>> undo_;
  Texture2D paintTex_{};
  uint64_t paintKey_ = 0;
};

}  // namespace

std::unique_ptr<Screen> makePlayerEditorScreen(std::string clubId, std::string playerId, PlayerEditorTab tab) {
  return std::make_unique<PlayerEditorScreen>(std::move(clubId), std::move(playerId), tab);
}

}  // namespace rsf
