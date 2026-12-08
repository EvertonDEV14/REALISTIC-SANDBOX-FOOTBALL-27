#include "menus/SettingsScreen.hpp"

#include <algorithm>
#include <cmath>

#include "app/App.hpp"
#include "app/Window.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "core/Version.hpp"
#include "customization/MediaManagerScreen.hpp"
#include "menus/ControlsScreen.hpp"
#include "graphics/Canvas.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "ui/Widgets.hpp"

namespace rsf {

namespace {

const int kFpsOptions[] = {30, 60, 120, 144, 240, 0};
const char* kWeathers[] = {"clear", "cloudy", "rain"};
const char* kTimes[] = {"day", "afternoon", "evening", "night"};

template <class T, size_t N>
int indexOf(const T (&arr)[N], const T& v) {
  for (size_t i = 0; i < N; ++i)
    if (arr[i] == v) return static_cast<int>(i);
  return 0;
}

int indexOfStr(const char* const* arr, int n, const std::string& v) {
  for (int i = 0; i < n; ++i)
    if (v == arr[i]) return i;
  return 0;
}

class SettingsScreen : public Screen {
 public:
  explicit SettingsScreen(int tab) : tab_(tab) {}
  const char* name() const override { return "settings"; }
  Backdrop backdrop() const override { return Backdrop::Hub; }

  void onEnter(App& app) override {
    pendingMode_ = app.settings().windowMode;
    pendingW_ = app.settings().windowWidth;
    pendingH_ = app.settings().windowHeight;
  }
  void onLeave(App& app) override { app.saveSettings(); }

  void frame(App& app) override {
    Ui& u = ui();
    widgets::header("Configurações", "Vídeo, áudio, controles e partida");
    static const std::vector<std::string> kTabs{"Vídeo", "Áudio", "Controles", "Partida", "Sobre"};
    widgets::tabs(wid("settings.tabs"), {theme::margin, 160, 1100, 64}, kTabs, tab_);
    help_.clear();
    helpTitle_.clear();
    row_ = 0;
    Rectangle list{theme::margin, 250, 1120, 740};
    switch (tab_) {
      case 0: video(app, list); break;
      case 1: audio(app, list); break;
      case 2: controls(app, list); break;
      case 3: match(app, list); break;
      default: about(app, list); break;
    }
    if (tab_ != 4) drawHelp();

    widgets::hintBar({{Action::PrevTab, "Aba anterior"}, {Action::NextTab, "Próxima aba"}, {Action::Back, "Voltar"}});
    if (u.interactive() && !widgets::isEditingText() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      app.pop();
    }
  }

 private:
  Rectangle nextRow(const Rectangle& list, float h = 72) {
    Rectangle r{list.x, list.y + rowY_, list.width, h};
    rowY_ += h + 12;
    ++row_;
    return r;
  }

  void describe(WidgetId id, const char* title, const char* text) {
    if (ui().isFocused(id)) {
      helpTitle_ = title;
      help_ = text;
    }
  }

  void drawHelp() {
    Rectangle r{1220, 250, 636, 420};
    widgets::panel(r);
    if (helpTitle_.empty()) return;
    widgets::sectionTitle({r.x + 28, r.y + 24, r.width - 56, 44}, helpTitle_);
    drawWrapped(help_, {r.x + 30, r.y + 88, r.width - 60, r.height - 110}, ts(Face::Body, 26, theme::textSoft), 1.4f);
  }

  void video(App& app, const Rectangle& list) {
    rowY_ = 0;
    Settings& s = app.settings();
    // Window mode (applied with the button below)
    WidgetId idMode = wid("set.mode");
    ui().setDefaultFocus(idMode);
    if (int d = widgets::selector(idMode, nextRow(list), "Modo de exibição", windowModeLabel(pendingMode_))) {
      int m = (static_cast<int>(pendingMode_) + d + 3) % 3;
      pendingMode_ = static_cast<WindowMode>(m);
    }
    describe(idMode, "Modo de exibição",
             "Janela, tela cheia sem bordas (ocupa o monitor sem trocar a resolução) ou tela cheia exclusiva. "
             "Use o botão Aplicar para confirmar. Atalho: F11.");
    auto res = window::windowedResolutions();
    int ri = 0;
    for (size_t i = 0; i < res.size(); ++i)
      if (res[i].width == pendingW_ && res[i].height == pendingH_) ri = static_cast<int>(i);
    WidgetId idRes = wid("set.res");
    bool windowed = pendingMode_ == WindowMode::Windowed;
    if (int d = widgets::selector(idRes, nextRow(list), "Tamanho da janela", window::resolutionLabel(pendingW_, pendingH_), windowed)) {
      ri = (ri + d + static_cast<int>(res.size())) % static_cast<int>(res.size());
      pendingW_ = res[static_cast<size_t>(ri)].width;
      pendingH_ = res[static_cast<size_t>(ri)].height;
    }
    describe(idRes, "Tamanho da janela",
             "Tamanho inicial da janela no modo Janela. A janela também pode ser redimensionada com o mouse; "
             "a interface se adapta a qualquer proporção.");
    bool changed = pendingMode_ != s.windowMode || pendingW_ != s.windowWidth || pendingH_ != s.windowHeight;
    WidgetId idApply = wid("set.apply");
    widgets::ButtonOpts bo;
    bo.style = widgets::Style::Primary;
    bo.icon = Icon::Check;
    bo.enabled = changed;
    bo.disabledReason = "Altere o modo ou o tamanho da janela antes de aplicar.";
    Rectangle ar = nextRow(list, 64);
    if (widgets::button(idApply, {ar.x, ar.y, 420, ar.height}, "Aplicar modo de vídeo", bo)) applyVideo(app);
    describe(idApply, "Aplicar", "Aplica o modo e o tamanho escolhidos. Se a imagem não ficar boa, as configurações anteriores voltam sozinhas em 12 segundos.");

    WidgetId idVsync = wid("set.vsync");
    if (widgets::toggle(idVsync, nextRow(list), "Sincronização vertical (VSync)", s.vsync)) {
      if (s.vsync) SetWindowState(FLAG_VSYNC_HINT);
      else ClearWindowState(FLAG_VSYNC_HINT);
      app.saveSettings();
    }
    describe(idVsync, "VSync", "Sincroniza os quadros com a taxa de atualização do monitor e evita cortes na imagem.");
    WidgetId idFps = wid("set.fps");
    int fi = indexOf(kFpsOptions, s.fpsLimit);
    std::string fpsLabel = s.fpsLimit == 0 ? std::string("Sem limite") : str::fmt("%d FPS", s.fpsLimit);
    if (int d = widgets::selector(idFps, nextRow(list), "Limite de quadros", fpsLabel)) {
      fi = (fi + d + 6) % 6;
      s.fpsLimit = kFpsOptions[fi];
      window::applyFrameRate(s);
      app.saveSettings();
    }
    describe(idFps, "Limite de quadros", "Quantidade máxima de quadros por segundo. Valores menores economizam energia em notebooks.");
    WidgetId idShow = wid("set.showfps");
    if (widgets::toggle(idShow, nextRow(list), "Mostrar FPS", s.showFps)) app.saveSettings();
    describe(idShow, "Mostrar FPS", "Exibe a taxa de quadros no canto superior direito da janela.");
    WidgetId idMotion = wid("set.motion");
    if (widgets::toggle(idMotion, nextRow(list), "Reduzir animações", s.reduceMotion)) app.saveSettings();
    describe(idMotion, "Reduzir animações", "Desativa transições e o movimento do cenário de fundo.");
  }

  void applyVideo(App& app) {
    Settings prev = app.settings();
    app.settings().windowMode = pendingMode_;
    app.settings().windowWidth = pendingW_;
    app.settings().windowHeight = pendingH_;
    app.applyDisplaySettings(prev);
    auto keep = [&app] {
      app.saveSettings();
      app.toast("Modo de vídeo aplicado", ToastKind::Success);
    };
    auto revert = [this, &app, prev] {
      Settings now = app.settings();
      app.settings().windowMode = prev.windowMode;
      app.settings().windowWidth = prev.windowWidth;
      app.settings().windowHeight = prev.windowHeight;
      app.applyDisplaySettings(now);
      pendingMode_ = prev.windowMode;
      pendingW_ = prev.windowWidth;
      pendingH_ = prev.windowHeight;
      app.toast("Configurações de vídeo anteriores restauradas");
    };
    auto d = std::make_unique<MessageDialog>(
        "Manter configurações?", "O novo modo de vídeo foi aplicado. Deseja mantê-lo?",
        std::vector<DialogChoice>{{"Reverter", widgets::Style::Secondary, revert, true}, {"Manter", widgets::Style::Primary, keep, false}},
        Icon::Gear, theme::lime, 1);
    d->setCountdown(12.0f, "Revertendo em %d s");
    app.openDialog(std::move(d));
  }

  void slider(App& app, const Rectangle& list, const char* key, const char* label, float& value, const char* help) {
    WidgetId id = wid(key);
    float pct = std::round(value * 100.0f);
    if (widgets::slider(id, nextRow(list), label, pct, 0, 100, 5, str::fmt("%d%%", static_cast<int>(pct)))) {
      value = pct / 100.0f;
      app.saveSettings();
    }
    describe(id, label, help);
  }

  void audio(App& app, const Rectangle& list) {
    rowY_ = 0;
    Settings& s = app.settings();
    ui().setDefaultFocus(wid("set.master"));
    slider(app, list, "set.master", "Volume geral", s.masterVolume, "Volume de todos os sons do jogo.");
    slider(app, list, "set.music", "Música", s.musicVolume, "Volume da música do menu (importada em Personalização > Mídia).");
    slider(app, list, "set.effects", "Efeitos", s.effectsVolume, "Volume dos sons da interface.");
    WidgetId idMute = wid("set.mute");
    if (widgets::toggle(idMute, nextRow(list), "Silenciar sem foco", s.muteWhenUnfocused)) app.saveSettings();
    describe(idMute, "Silenciar sem foco", "Silencia o jogo quando a janela não está em primeiro plano.");

    Rectangle info = nextRow(list, 96);
    widgets::card(info, theme::panelLight);
    std::string music = app.media().slot(slots::kMenuMusic);
    const MediaItem* item = music.empty() ? nullptr : app.media().findByFile(music);
    drawTextBox("MÚSICA DO MENU", {info.x + 20, info.y + 12, 400, 30}, ts(Face::Label, 22, theme::textSoft), HAlign::Left);
    std::string value = item ? item->label : (music.empty() ? std::string("Nenhuma música definida") : std::string("Arquivo não encontrado"));
    drawTextBox(value, {info.x + 20, info.y + 46, info.width - 420, 36}, ts(Face::BodySemi, 26, item ? theme::text : theme::textMuted),
                HAlign::Left);
    if (!app.audio().ready())
      drawTextBox("Sem dispositivo de áudio", {info.x + 20, info.y + 46, info.width - 420, 36}, ts(Face::BodySemi, 26, theme::warning),
                  HAlign::Right);
    WidgetId idMedia = wid("set.media");
    widgets::ButtonOpts bo;
    bo.icon = Icon::Music;
    if (widgets::button(idMedia, {info.x + info.width - 380, info.y + 16, 360, 64}, "Gerenciar mídia", bo))
      app.push(makeMediaManagerScreen(MediaManagerTab::Audio));
    describe(idMedia, "Gerenciar mídia",
             "Abre a biblioteca de mídia para importar músicas (WAV, OGG, MP3) e definir a música do menu e os sons da interface.");
  }

  void controls(App& app, const Rectangle& list) {
    rowY_ = 0;
    Settings& s = app.settings();
    WidgetId idHints = wid("set.hints");
    ui().setDefaultFocus(idHints);
    if (int d = widgets::selector(idHints, nextRow(list), "Ícones de botões", hintStyleLabel(s.hints))) {
      s.hints = static_cast<HintStyle>((static_cast<int>(s.hints) + d + 3) % 3);
      app.saveSettings();
    }
    describe(idHints, "Ícones de botões",
             "Automático mostra os ícones do teclado ou do controle conforme o último dispositivo usado.");
    WidgetId idMatchKeys = wid("set.matchkeys");
    {
      widgets::ButtonOpts o;
      o.style = widgets::Style::Primary;
      o.icon = Icon::Keyboard;
      if (widgets::button(idMatchKeys, nextRow(list), "Controles da partida (teclado e mouse)", o)) app.push(makeControlsScreen());
    }
    describe(idMatchKeys, "Controles da partida",
             "Veja todos os comandos da partida e troque qualquer tecla ou botão do mouse. O jogo avisa quando uma tecla já está "
             "em uso e permite restaurar o padrão (W A S D para mover, Shift para correr, mouse para mirar, botão esquerdo para "
             "chutar e direito para passar).");
    Rectangle status = nextRow(list, 64);
    widgets::card(status, theme::panelLight);
    drawIcon(Icon::Gamepad, {status.x + 20, status.y + 14, 36, 36}, app.input().gamepadConnected() ? theme::success : theme::textMuted);
    std::string pad = app.input().gamepadConnected() ? std::string("Controle conectado: ") + GetGamepadName(0)
                                                     : std::string("Nenhum controle detectado (o teclado e o mouse funcionam em todas as telas)");
    drawTextBox(pad, {status.x + 70, status.y, status.width - 90, status.height}, ts(Face::BodyMedium, 23, theme::textSoft), HAlign::Left,
                VAlign::Middle, 16);

    struct Map {
      const char* action;
      const char* key;
      const char* pad;
    };
    static const Map kMap[] = {
        {"Navegar", "Setas / WASD / Mouse", "Direcional / Analógico"},
        {"Confirmar", "Enter / Espaço / Clique", "A"},
        {"Voltar", "Esc / Backspace", "B"},
        {"Trocar aba / liga", "Q e E", "LB e RB"},
        {"Ação extra", "R", "X"},
        {"Ação especial", "F", "Y"},
        {"Página anterior / seguinte", "PgUp / PgDn", "LT / RT"},
        {"Tela cheia", "F11 ou Alt + Enter", "\xE2\x80\x94"},
        {"Captura de tela", "F12", "\xE2\x80\x94"},
    };
    Rectangle tbl{list.x, list.y + rowY_, list.width, 0};
    float y = tbl.y;
    draw::rect({tbl.x, y, tbl.width, 44}, theme::panelLighter);
    drawTextBox("AÇÃO", {tbl.x + 20, y, 360, 44}, ts(Face::Heading, 22, theme::textSoft), HAlign::Left);
    drawTextBox("TECLADO E MOUSE", {tbl.x + 400, y, 380, 44}, ts(Face::Heading, 22, theme::textSoft), HAlign::Left);
    drawTextBox("CONTROLE", {tbl.x + 800, y, 300, 44}, ts(Face::Heading, 22, theme::textSoft), HAlign::Left);
    y += 44;
    int i = 0;
    for (const auto& m : kMap) {
      draw::rect({tbl.x, y, tbl.width, 42}, (i++ % 2) ? theme::rowAlt : theme::panelSolid);
      drawTextBox(m.action, {tbl.x + 20, y, 370, 42}, ts(Face::BodySemi, 22, theme::text), HAlign::Left);
      drawTextBox(m.key, {tbl.x + 400, y, 390, 42}, ts(Face::Body, 22, theme::textSoft), HAlign::Left);
      drawTextBox(m.pad, {tbl.x + 800, y, 300, 42}, ts(Face::Body, 22, theme::textSoft), HAlign::Left);
      y += 42;
    }
  }

  void match(App& app, const Rectangle& list) {
    rowY_ = 0;
    Settings& s = app.settings();
    WidgetId idHalf = wid("set.half");
    ui().setDefaultFocus(idHalf);
    if (int d = widgets::selector(idHalf, nextRow(list), "Duração de cada tempo", str::fmt("%d minutos", s.halfLengthMinutes))) {
      s.halfLengthMinutes = std::clamp(s.halfLengthMinutes + d, 3, 10);
      app.saveSettings();
    }
    describe(idHalf, "Duração de cada tempo", "Tempo real de cada metade da partida (o relógio do jogo corre proporcionalmente até 45 minutos).");
    WidgetId idDiff = wid("set.diff");
    if (int d = widgets::selector(idDiff, nextRow(list), "Dificuldade", difficultyLabel(s.difficulty))) {
      s.difficulty = (s.difficulty + d + 5) % 5;
      app.saveSettings();
    }
    describe(idDiff, "Dificuldade", "Nível do time controlado pelo computador: velocidade de decisão, precisão e agressividade. Também aparece no pré-jogo.");
    WidgetId idWeather = wid("set.weather");
    if (int d = widgets::selector(idWeather, nextRow(list), "Clima", weatherLabel(s.weather))) {
      int i = (indexOfStr(kWeathers, 3, s.weather) + d + 3) % 3;
      s.weather = kWeathers[i];
      app.saveSettings();
    }
    describe(idWeather, "Clima", "Condição do tempo padrão das partidas rápidas.");
    WidgetId idTime = wid("set.time");
    if (int d = widgets::selector(idTime, nextRow(list), "Horário", timeOfDayLabel(s.timeOfDay))) {
      int i = (indexOfStr(kTimes, 4, s.timeOfDay) + d + 4) % 4;
      s.timeOfDay = kTimes[i];
      app.saveSettings();
    }
    describe(idTime, "Horário", "Horário padrão das partidas rápidas.");
    Rectangle note = nextRow(list, 96);
    widgets::card(note, Color{30, 40, 70, 200});
    drawIcon(Icon::Info, {note.x + 20, note.y + 30, 34, 34}, theme::info);
    drawWrapped("Estas preferências ficam salvas e são usadas como padrão no pré-jogo de cada Partida Rápida, onde ainda podem ser trocadas.",
                {note.x + 72, note.y + 16, note.width - 92, 70}, ts(Face::BodyMedium, 23, theme::textSoft), 1.3f);
  }

  void about(App& app, const Rectangle& area) {
    Rectangle r{area.x, area.y, canvas::kWidth - 2 * theme::margin, 720};
    widgets::panel(r);
    float x = r.x + 40, y = r.y + 32, w = r.width / 2 - 70;
    drawTextBox(kGameName, {x, y, w, 50}, ts(Face::Display, 46, theme::text), HAlign::Left, VAlign::Middle, 30);
    y += 56;
    drawTextBox(str::fmt("Versão %s  \xE2\x80\xA2  %s", kGameVersion, kStageLabel), {x, y, w, 32}, ts(Face::Heading, 26, theme::limeText),
                HAlign::Left);
    y += 56;
    const Universe& uni = app.db().universe();
    widgets::sectionTitle({x, y, w, 40}, "Universo de dados");
    y += 52;
    std::string dataText = uni.description.empty() ? std::string("Brasileirão 2026, Premier League 2026/27 e LaLiga 2026/27.") : uni.description;
    y += drawWrapped(dataText, {x, y, w, 120}, ts(Face::Body, 23, theme::textSoft), 1.35f) + 10;
    y += drawWrapped("Elencos, números e datas vêm de fontes públicas verificadas (ver data/SOURCES.md). As avaliações e atributos "
                     "são estimativas próprias do RSF27, aproximadas, e não são cópia de nenhum outro jogo. Escudos e uniformes "
                     "são provisórios e podem ser substituídos por arquivos importados.",
                     {x, y, w, 200}, ts(Face::Body, 23, theme::textSoft), 1.35f) +
         14;
    widgets::sectionTitle({x, y, w, 40}, "Seus arquivos");
    y += 52;
    drawWrapped("Configurações, edições, mídias importadas e carreiras ficam em: " + pathToUtf8(app.paths().saves),
                {x, y, w, 110}, ts(Face::Body, 23, theme::textSoft), 1.35f);

    float x2 = r.x + r.width / 2 + 20;
    float y2 = r.y + 32;
    widgets::sectionTitle({x2, y2, w, 40}, "Tecnologias e licenças");
    y2 += 56;
    struct Lic {
      const char* name;
      const char* text;
    };
    static const Lic kLic[] = {
        {"raylib 5.5", "Licença zlib/libpng — gráficos, janela, entrada e áudio (inclui stb, miniaudio e dr_libs)."},
        {"nlohmann/json 3.11", "Licença MIT — leitura e gravação de arquivos JSON."},
        {"Barlow e Barlow Condensed", "SIL Open Font License 1.1 — tipografia da interface."},
        {"C++20 e CMake", "Código-fonte modular, preparado para Windows e para uma futura versão WebAssembly."},
    };
    for (const auto& l : kLic) {
      drawTextBox(l.name, {x2, y2, w, 30}, ts(Face::BodyBold, 24, theme::text), HAlign::Left);
      y2 += 32;
      y2 += drawWrapped(l.text, {x2, y2, w, 64}, ts(Face::Body, 22, theme::textSoft), 1.3f) + 14;
    }
    drawWrapped("Os textos completos das licenças estão em THIRD_PARTY_NOTICES.md. RSF27 não é afiliado a nenhuma liga, clube ou "
                "fabricante de jogos.",
                {x2, y2 + 6, w, 100}, ts(Face::Body, 22, theme::textMuted), 1.3f);
    (void)app;
  }

  int tab_ = 0;
  int row_ = 0;
  float rowY_ = 0;
  std::string help_, helpTitle_;
  WindowMode pendingMode_ = WindowMode::Windowed;
  int pendingW_ = 1600, pendingH_ = 900;
};

}  // namespace

std::unique_ptr<Screen> makeSettingsScreen(int tab) { return std::make_unique<SettingsScreen>(tab); }

}  // namespace rsf
