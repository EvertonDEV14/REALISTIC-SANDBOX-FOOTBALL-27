#include "menus/SettingsScreen.hpp"

#include <algorithm>
#include <cmath>
#include <array>
#include <functional>
#include <optional>

#include "app/App.hpp"
#include "app/Window.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "core/Version.hpp"
#include "core/SystemInfo.hpp"
#include "customization/MediaManagerScreen.hpp"
#include "matchday/MatchBuilder.hpp"
#include "matchday/ViewOptions.hpp"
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
const char* kIntros[] = {"off", "short", "normal", "long"};
const char* kCinematics[] = {"off", "essential", "full"};
const char* kReplays[] = {"off", "goals", "all"};
const char* kExtended[] = {"off", "important", "always"};

enum Tab { kVideo, kGraphics, kAudio, kControls, kMatch, kViewTab, kAbout, kTabCount };

// "1920 × 1080 (1080p, monitor)"
std::string resolutionText(int w, int h, int mw, int mh) {
  std::string tag;
  if (h == 720) tag = "720p";
  else if (h == 900) tag = "900p";
  else if (h == 1080) tag = "1080p";
  else if (h == 1440) tag = "1440p";
  else if (h == 2160) tag = "4K";
  if (w == mw && h == mh) tag += tag.empty() ? "monitor" : ", monitor";
  std::string s = window::resolutionLabel(w, h);
  return tag.empty() ? s : s + " (" + tag + ")";
}

std::string memoryText(long long mb) {
  if (mb <= 0) return "não informada";
  if (mb >= 1024) return str::fmt("%.1f GB", static_cast<double>(mb) / 1024.0);
  return str::fmt("%lld MB", mb);
}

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
    static const std::vector<std::string> kTabs{"Vídeo", "Gráficos", "Áudio", "Controles", "Partida", "Câmera e HUD", "Sobre"};
    widgets::tabs(wid("settings.tabs"), {theme::margin, 160, 1500, 64}, kTabs, tab_);
    help_.clear();
    helpTitle_.clear();
    row_ = 0;
    Rectangle list{theme::margin, 250, 1120, 740};
    float helpHeight = 420;
    switch (tab_) {
      case kVideo: video(app, list); break;
      case kGraphics: graphics(app, list); helpHeight = 300; break;
      case kAudio: audio(app, list); break;
      case kControls: controls(app, list); break;
      case kMatch: match(app, list); helpHeight = 736; break;  // (its descriptions are the longest; the rows reach as far)
      case kViewTab: viewTab(app, list); helpHeight = 300; break;
      default: about(app, list); break;
    }
    if (tab_ != kAbout) drawHelp(helpHeight);

    widgets::hintBar({{Action::PrevTab, "Aba anterior"}, {Action::NextTab, "Próxima aba"}, {Action::Back, "Voltar"}});
    if (u.interactive() && !widgets::isEditingText() && u.in().pressed(Action::Back)) {
      u.in().consume(Action::Back);
      app.pop();
    }
  }

 private:
  Rectangle nextRow(const Rectangle& list, float h = 72, float gap = 12) {
    Rectangle r{list.x, list.y + rowY_, list.width, h};
    rowY_ += h + gap;
    ++row_;
    return r;
  }

  void describe(WidgetId id, const char* title, const char* text) {
    if (ui().isFocused(id)) {
      helpTitle_ = title;
      help_ = text;
    }
  }

  void drawHelp(float height) {
    Rectangle r{1220, 250, 636, height};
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
    int mon = GetCurrentMonitor();
    int mw = GetMonitorWidth(mon), mh = GetMonitorHeight(mon);
    if (mw > 0 && mh > 0 &&
        std::none_of(res.begin(), res.end(), [&](const window::Resolution& r) { return r.width == mw && r.height == mh; }))
      res.push_back({mw, mh});
    int ri = 0;
    for (size_t i = 0; i < res.size(); ++i)
      if (res[i].width == pendingW_ && res[i].height == pendingH_) ri = static_cast<int>(i);
    WidgetId idRes = wid("set.res");
    bool windowed = pendingMode_ == WindowMode::Windowed;
    std::string resText = windowed ? resolutionText(pendingW_, pendingH_, mw, mh)
                                   : (mw > 0 ? "Do monitor: " + window::resolutionLabel(mw, mh) : std::string("Do monitor"));
    if (int d = widgets::selector(idRes, nextRow(list), "Resolução", resText, windowed)) {
      ri = (ri + d + static_cast<int>(res.size())) % static_cast<int>(res.size());
      pendingW_ = res[static_cast<size_t>(ri)].width;
      pendingH_ = res[static_cast<size_t>(ri)].height;
    }
    describe(idRes, "Resolução",
             "No modo Janela: 720p, 900p, 1080p ou a resolução do monitor (só aparecem as que cabem na tela). Nos modos de "
             "tela cheia a imagem usa a resolução do monitor; para aliviar a placa de vídeo, reduza a escala de renderização 3D. "
             "A interface se adapta a qualquer tamanho e a janela também pode ser redimensionada com o mouse.");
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
    WidgetId idScale = wid("set.rscale");
    {
      float pct = std::round(s.renderScale * 100.0f);
      int sw = static_cast<int>(GetScreenWidth() * s.renderScale), sh = static_cast<int>(GetScreenHeight() * s.renderScale);
      if (widgets::slider(idScale, nextRow(list), "Escala de renderização 3D", pct, 50, 100, 5, str::fmt("%d%%", static_cast<int>(pct)))) {
        s.renderScale = pct / 100.0f;
        app.saveSettings();
      }
      std::string help = str::fmt("Resolução interna da cena da partida (gramado, estádio, torcida e jogadores) em relação à janela: "
                                  "agora %d × %d. Valores menores aliviam a placa de vídeo; o HUD e os menus continuam nítidos na "
                                  "resolução da janela. Vale a partir da próxima partida.",
                                  sw, sh);
      describe(idScale, "Escala de renderização 3D", help.c_str());
    }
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
    slider(app, list, "set.music", "Música", s.musicVolume,
           "Música do menu (importada em Personalização > Mídia) e hino do clube na entrada dos times.");
    slider(app, list, "set.effects", "Efeitos", s.effectsVolume,
           "Sons da interface e, nas partidas, apito do árbitro, chutes, passes, defesas, rede e traves.");
    slider(app, list, "set.ambience", "Ambiente do estádio", s.ambienceVolume,
           "Som de fundo do estádio durante a partida (sintetizado pelo jogo ou o arquivo importado para o estádio).");
    slider(app, list, "set.crowd", "Torcida", s.crowdVolume,
           "Murmúrio, cantos, gritos de gol, vaias e reações da torcida, vindos do lado do estádio onde cada torcida está.");
    WidgetId idNarr = wid("set.narration");
    widgets::selector(idNarr, nextRow(list), "Narração", "Sem narração nesta versão", false);
    describe(idNarr, "Narração",
             "Reservado para uma narração futura. O jogo ainda não tem narração, por isso este volume não pode ser ajustado por enquanto.");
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
      app.push(makeMediaManagerScreen(MediaManagerTab::System));
    describe(idMedia, "Gerenciar mídia",
             "Abre a biblioteca de mídia para importar músicas e sons (WAV, OGG, MP3, FLAC) e definir a música do menu, o apito, o efeito de gol, o ambiente da torcida e os sons da interface.");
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
    // (ten options: rows a little lower than the other tabs' so that all fit
    // above the hint bar; each description says where the option applies)
    auto row = [this](const Rectangle& l) { return nextRow(l, 64, 10); };
    Settings& s = app.settings();
    WidgetId idHalf = wid("set.half");
    ui().setDefaultFocus(idHalf);
    if (int d = widgets::selector(idHalf, row(list), "Duração de cada tempo", str::fmt("%d minutos", s.halfLengthMinutes))) {
      s.halfLengthMinutes = std::clamp(s.halfLengthMinutes + d, 3, 10);
      app.saveSettings();
    }
    describe(idHalf, "Duração de cada tempo",
             "Tempo real de cada metade da partida (o relógio do jogo corre proporcionalmente até 45 minutos). É o padrão do "
             "pré-jogo de cada Partida Rápida, onde ainda pode ser trocada.");
    WidgetId idDiff = wid("set.diff");
    if (int d = widgets::selector(idDiff, row(list), "Dificuldade", difficultyLabel(s.difficulty))) {
      s.difficulty = (s.difficulty + d + 5) % 5;
      app.saveSettings();
    }
    describe(idDiff, "Dificuldade",
             "Nível do time controlado pelo computador: velocidade de decisão, precisão e agressividade. É o padrão do pré-jogo "
             "de cada Partida Rápida, onde ainda pode ser trocada.");
    WidgetId idWeather = wid("set.weather");
    if (int d = widgets::selector(idWeather, row(list), "Clima", weatherLabel(s.weather))) {
      int i = (indexOfStr(kWeathers, 3, s.weather) + d + 3) % 3;
      s.weather = kWeathers[i];
      app.saveSettings();
    }
    describe(idWeather, "Clima", "Condição do tempo padrão das partidas rápidas. Ainda pode ser trocada no pré-jogo.");
    WidgetId idTime = wid("set.time");
    if (int d = widgets::selector(idTime, row(list), "Horário", timeOfDayLabel(s.timeOfDay))) {
      int i = (indexOfStr(kTimes, 4, s.timeOfDay) + d + 4) % 4;
      s.timeOfDay = kTimes[i];
      app.saveSettings();
    }
    describe(idTime, "Horário", "Horário padrão das partidas rápidas. Ainda pode ser trocado no pré-jogo.");
    WidgetId idOff = wid("set.offside");
    if (widgets::toggle(idOff, row(list), "Impedimento", s.offside)) app.saveSettings();
    describe(idOff, "Impedimento",
             "Liga ou desliga a marcação de impedimento. Ligado, o assistente levanta a bandeira e o time adversário cobra um tiro "
             "livre indireto. Vale para todas as partidas.");
    WidgetId idIntro = wid("set.intro");
    if (int d = widgets::selector(idIntro, row(list), "Apresentação da partida", introLengthLabel(s.introLength))) {
      int i = (indexOfStr(kIntros, 4, s.introLength) + d + 4) % 4;
      s.introLength = kIntros[i];
      app.saveSettings();
    }
    describe(idIntro, "Apresentação da partida",
             "Cena antes do apito inicial: o estádio, a entrada dos times pelo túnel e as escalações com formação, números e "
             "jogador em destaque. Curta (10 s), normal (18 s), longa (30 s) ou desligada. Sempre pode ser pulada com Enter, "
             "Espaço ou clique. Vale para todas as partidas (numa final, com as Cenas estendidas, a entrada é completa).");
    WidgetId idNet = wid("set.net");
    if (widgets::selector(idNet, row(list), "Rede do gol", netTensionLabel(s.netTension))) {
      s.netTension = s.netTension == "firm" ? "loose" : "firm";
      app.saveSettings();
    }
    describe(idNet, "Rede do gol",
             "Como as redes estão presas. Firme: a rede cede pouco, volta rápido e quase não balança. Solta: a bola entra mais "
             "fundo, a rede balança mais e volta devagar. Vale para a bola dentro do gol e para o movimento da rede em todas "
             "as partidas.");
    WidgetId idCine = wid("set.cine");
    if (int d = widgets::selector(idCine, row(list), "Cenas cinematográficas", cinematicsLabel(s.cinematics))) {
      int i = (indexOfStr(kCinematics, 3, s.cinematics) + d + 3) % 3;
      s.cinematics = kCinematics[i];
      app.saveSettings();
    }
    describe(idCine, "Cenas cinematográficas",
             "Câmeras de transmissão nas paradas do jogo. Completas: cartões (o árbitro, a reação, a saída do expulso), a "
             "comemoração do gol e a torcida, as chances perdidas e a preparação de faltas, escanteios, laterais, tiros de "
             "meta e pênaltis. Essenciais: só cartões, gols, chances decisivas e pênaltis. Desligadas: a câmera da partida "
             "mostra tudo. "
             "Pule uma cena com a tecla Pular cena (o cartão, só depois de 2,5 s); a partida continua do ponto certo. Vale "
             "para todas as partidas.");
    WidgetId idReplays = wid("set.replays");
    if (int d = widgets::selector(idReplays, row(list), "Replays", replaysLabel(s.replays))) {
      int i = (indexOfStr(kReplays, 3, s.replays) + d + 3) % 3;
      s.replays = kReplays[i];
      app.saveSettings();
    }
    describe(idReplays, "Replays",
             "Depois de um gol: a transição com o logotipo da competição e o lance de novo por câmeras escolhidas pela jogada "
             "(principal, atrás do gol, lateral, close na finalização, cinematográfica), com câmera lenta. Gols e faltas: também "
             "a falta que valeu cartão (e, nas Cenas estendidas, a do pênalti). A partida fica parada durante o replay e volta "
             "exatamente de onde estava. Vale para todas as partidas.");
    WidgetId idExtended = wid("set.extended");
    if (int d = widgets::selector(idExtended, row(list), "Cenas estendidas", extendedScenesLabel(s.extendedScenes))) {
      int i = (indexOfStr(kExtended, 3, s.extendedScenes) + d + 3) % 3;
      s.extendedScenes = kExtended[i];
      app.saveSettings();
    }
    describe(idExtended, "Cenas estendidas",
             "Cenas completas nos lances importantes, um pouco mais longas, sem deixar a partida lenta. Gol: a comemoração e a "
             "torcida por mais tempo, a reação de quem sofreu o gol e o replay com uma câmera a mais. Pênalti: o lance de novo "
             "depois da reclamação. Escanteio: a área esperando a cobrança. Falta de frente para o gol: a barreira vista do "
             "gol. Cartão: mais um ângulo da falta. Final ou jogo que decide título: tudo isso e a entrada dos times completa. "
             "Nos momentos importantes: pênaltis, expulsões, a reta final de jogos equilibrados e gols que empatam ou "
             "desempatam depois dos 70 minutos. Tudo pode ser pulado com a tecla Pular cena. Vale para todas as partidas.");
  }

  // ---- Gráficos ----------------------------------------------------------
  void ensureGpu() {
    if (gpu_) return;
    gpu_ = render::detectGpu();
    rec_ = render::recommendQuality(*gpu_);
  }

  static std::string levelSummary(render::Quality q) {
    render::QualityProfile p = render::profileFor(q);
    std::string shadows = p.shadowLights == 0 ? std::string("manchas simples de sombra")
                                              : str::fmt("sombras de %d refletor%s", p.shadowLights, p.shadowLights > 1 ? "es" : "");
    return str::fmt("%s, torcida %d%% %s, redes %s, estádio %s%s%s.", shadows.c_str(), static_cast<int>(p.crowdDensity * 100 + 0.5f),
                    p.crowdDetailed ? "detalhada" : "simplificada", p.clothSim ? "animadas" : "estáticas",
                    p.stadiumDetail == 0 ? "básico" : p.stadiumDetail == 1 ? "normal" : "completo", p.flags ? ", bandeiras na torcida" : "",
                    p.glow ? ", brilho dos refletores" : "");
  }

  void graphics(App& app, const Rectangle& list) {
    using render::Quality;
    rowY_ = 0;
    Settings& s = app.settings();
    ensureGpu();
    Settings autoSettings = s;
    autoSettings.quality = "auto";
    Quality autoQ = matchday::resolveQuality(autoSettings, *gpu_, nullptr);
    bool isAuto = s.quality == "auto";
    Quality current = isAuto ? autoQ : render::qualityFromKey(s.quality, Quality::Medium);

    WidgetId idQ = wid("set.quality");
    ui().setDefaultFocus(idQ);
    std::string qLabel = isAuto ? str::fmt("Automática (%s)", render::qualityLabel(autoQ)) : std::string(render::qualityLabel(current));
    if (int d = widgets::selector(idQ, nextRow(list), "Qualidade gráfica", qLabel)) {
      int idx = isAuto ? 0 : 1 + static_cast<int>(current);
      idx = (idx + d + 1 + render::kQualityCount) % (1 + render::kQualityCount);
      s.quality = idx == 0 ? "auto" : render::qualityKey(static_cast<Quality>(idx - 1));
      app.saveSettings();
      isAuto = s.quality == "auto";
      current = isAuto ? autoQ : render::qualityFromKey(s.quality, Quality::Medium);
    }
    if (ui().isFocused(idQ)) {
      helpTitle_ = isAuto ? "Qualidade automática" : std::string("Qualidade ") + render::qualityLabel(current);
      help_ = isAuto ? str::fmt("Nível escolhido pelo hardware deste computador (agora: %s), nunca Ultra. Se uma partida ficar "
                                "abaixo da meta de quadros, as próximas usam um nível abaixo. ",
                                render::qualityLabel(autoQ))
                     : std::string(render::qualityLabel(current)) + ": " + levelSummary(current) + " ";
      if (!isAuto && current == Quality::Ultra && !rec_.ultraAllowed)
        help_ += "Não recomendada para este computador: pode deixar a partida lenta. ";
      help_ += "Só muda o que é desenhado (a física é a mesma). Vale a partir da próxima partida.";
    }

    WidgetId idDiag = wid("set.diag");
    if (widgets::toggle(idDiag, nextRow(list), "Diagnóstico de desempenho na partida", s.diagnostics)) app.saveSettings();
    describe(idDiag, "Diagnóstico de desempenho",
             "Mostra durante a partida o FPS, o tempo de cada quadro (lógica e cena), a resolução da cena, triângulos, torcedores, "
             "sombras, o áudio e o nível de qualidade em uso. A tecla F3 liga e desliga o painel a qualquer momento.");

    if (!s.autoQualityCap.empty()) {
      Rectangle card = nextRow(list, 76);
      widgets::card(card, Color{70, 52, 16, 210});
      drawIcon(Icon::Warning, {card.x + 18, card.y + 21, 34, 34}, theme::warning);
      bool applies = matchday::autoCapApplies(s, *gpu_);
      std::string text = str::fmt("Limite por desempenho: %s (partida medida a %.0f FPS)",
                                  render::qualityLabel(render::qualityFromKey(s.autoQualityCap, Quality::Low)), s.autoQualityFps);
      if (!applies) text += " — medido em outra placa de vídeo";
      drawTextBox(text, {card.x + 66, card.y, card.width - 66 - 300, card.height}, ts(Face::BodySemi, 23, theme::text), HAlign::Left,
                  VAlign::Middle, 16);
      WidgetId idClear = wid("set.clearcap");
      widgets::ButtonOpts bo;
      bo.icon = Icon::Refresh;
      if (widgets::button(idClear, {card.x + card.width - 284, card.y + 10, 270, 56}, "Remover limite", bo)) {
        s.autoQualityCap.clear();
        s.autoQualityFps = 0.0f;
        s.autoQualityGpu.clear();
        app.saveSettings();
        app.toast("A qualidade automática volta a seguir só a recomendação do hardware.", ToastKind::Success);
      }
      describe(idClear, "Remover limite",
               "Uma partida com qualidade automática ficou abaixo da meta de quadros, então as próximas usam um nível abaixo. "
               "Remova o limite depois de trocar de placa de vídeo, atualizar drivers ou fechar programas pesados.");
    }
    drawQualityTable({list.x, list.y + rowY_, list.width, list.height - rowY_}, current, autoQ);
    drawHardware(app, {1220, 570, 636, 420});
  }

  void drawQualityTable(Rectangle area, render::Quality current, render::Quality recommended) {
    using render::Quality;
    const float labelW = 300, headH = 56, rowH = 31;
    float colW = (area.width - labelW) / render::kQualityCount;
    std::array<render::QualityProfile, render::kQualityCount> p;
    for (int i = 0; i < render::kQualityCount; ++i) p[static_cast<size_t>(i)] = render::profileFor(static_cast<Quality>(i));
    auto yesNo = [](bool b) { return std::string(b ? "Sim" : "Não"); };
    struct Row {
      const char* label;
      std::function<std::string(const render::QualityProfile&)> value;
    };
    const Row rows[] = {
        {"Sombras dos jogadores",
         [](const render::QualityProfile& q) {
           return q.shadowLights == 0 ? std::string("Manchas") : str::fmt("%d luz%s · %d", q.shadowLights, q.shadowLights > 1 ? "es" : "", q.shadowMapSize);
         }},
        {"Atualização das sombras",
         [](const render::QualityProfile& q) {
           return q.shadowLights == 0 ? std::string("\xE2\x80\x94") : q.shadowEvery <= 1 ? std::string("Todo quadro") : str::fmt("1 a cada %d", q.shadowEvery);
         }},
        {"Torcida", [](const render::QualityProfile& q) {
           return str::fmt("%d%% %s", static_cast<int>(q.crowdDensity * 100 + 0.5f), q.crowdDetailed ? "detalhada" : "simples");
         }},
        {"Bandeiras na torcida", [&](const render::QualityProfile& q) { return yesNo(q.flags); }},
        {"Redes do gol", [](const render::QualityProfile& q) {
           return q.clothSim ? str::fmt("Tecido 3D, nós a %d cm", static_cast<int>(std::lround(q.netSpacing * 100.0f)))
                             : std::string("Estáticas");
         }},
        {"Estrutura do estádio", [](const render::QualityProfile& q) {
           return std::string(q.stadiumDetail == 0 ? "Básica" : q.stadiumDetail == 1 ? "Normal" : "Completa");
         }},
        {"Brilho dos refletores", [&](const render::QualityProfile& q) { return yesNo(q.glow); }},
        {"Nuvens no céu", [&](const render::QualityProfile& q) { return yesNo(q.clouds); }},
        {"Textura do gramado", [](const render::QualityProfile& q) {
           return q.grassTexture > 0 ? str::fmt("%d px%s", q.grassTexture, q.grassTexture >= 512 ? " · 2 camadas" : "")
                                     : std::string("Cores lisas");
         }},
        {"Gotas de chuva", [](const render::QualityProfile& q) { return str::fmt("%d", q.rainDrops); }},
        {"Filtro anisotrópico", [&](const render::QualityProfile& q) { return yesNo(q.anisotropic); }},
        {"Jogadores detalhados", [](const render::QualityProfile& q) { return str::fmt("a partir de %.0f px", q.figureFullAbovePx); }},
        {"Textura do rosto", [](const render::QualityProfile& q) { return str::fmt("%d px", q.headTexture); }},
    };
    float y = area.y;
    draw::rect({area.x, y, area.width, headH}, theme::panelLighter);
    drawTextBox("O QUE CADA NÍVEL MUDA", {area.x + 16, y, labelW - 20, headH}, ts(Face::Heading, 21, theme::textSoft), HAlign::Left);
    for (int i = 0; i < render::kQualityCount; ++i) {
      Quality q = static_cast<Quality>(i);
      Rectangle col{area.x + labelW + i * colW, y, colW, headH};
      if (q == current) draw::rect({col.x, y, col.width, headH + rowH * static_cast<float>(std::size(rows))}, Color{196, 255, 61, 26});
      drawTextBox(utf8::upper(render::qualityLabel(q)), {col.x, y + 4, col.width, 28}, ts(Face::Heading, 22, q == current ? theme::limeText : theme::text),
                  HAlign::Center);
      const char* tag = q == recommended ? "recomendada" : (q == Quality::Ultra && !rec_.ultraAllowed) ? "não recomendada" : "";
      Color tagColor = q == recommended ? theme::lime : theme::warning;
      if (*tag) drawTextBox(tag, {col.x, y + 30, col.width, 22}, ts(Face::BodySemi, 17, tagColor), HAlign::Center);
    }
    y += headH;
    int i = 0;
    for (const Row& r : rows) {
      draw::rect({area.x, y, area.width, rowH}, (i++ % 2) ? theme::rowAlt : theme::panelSolid);
      drawTextBox(r.label, {area.x + 16, y, labelW - 20, rowH}, ts(Face::BodySemi, 20, theme::text), HAlign::Left);
      for (int k = 0; k < render::kQualityCount; ++k)
        drawTextBox(r.value(p[static_cast<size_t>(k)]), {area.x + labelW + k * colW + 4, y, colW - 8, rowH},
                    ts(Face::Body, 19, static_cast<Quality>(k) == current ? theme::text : theme::textSoft), HAlign::Center, VAlign::Middle, 13);
      y += rowH;
    }
  }

  void drawHardware(App& app, Rectangle r) {
    widgets::panel(r);
    widgets::sectionTitle({r.x + 28, r.y + 20, r.width - 56, 40}, "Este computador");
    const render::GpuInfo& g = *gpu_;
    struct Line {
      const char* label;
      std::string value;
    };
    const Line lines[] = {
        {"Placa de vídeo", g.renderer.empty() ? std::string("não identificada") : g.renderer},
        {"Fabricante", g.vendor.empty() ? std::string("não identificado") : g.vendor},
        {"OpenGL", g.version.empty() ? std::string("não informado") : g.version},
        {"Memória de vídeo", g.vramMB > 0 ? memoryText(g.vramMB) + (g.software || g.integrated ? " (compartilhada)" : "")
                                          : std::string("não informada pelo driver")},
        {"Processador", str::fmt("%d núcleo%s lógico%s", g.cpuThreads, g.cpuThreads > 1 ? "s" : "", g.cpuThreads > 1 ? "s" : "")},
        {"Memória RAM", memoryText(g.ramMB)},
        {"Sistema", sysinfo::osName()},
    };
    float y = r.y + 66;
    for (const Line& l : lines) {
      drawTextBox(l.label, {r.x + 30, y, 200, 29}, ts(Face::BodySemi, 21, theme::textSoft), HAlign::Left);
      drawTextBox(l.value, {r.x + 230, y, r.width - 260, 29}, ts(Face::Body, 21, theme::text), HAlign::Left, VAlign::Middle, 14);
      y += 29;
    }
    y += 6;
    std::string rec = str::fmt("Recomendação: %s (%s).", render::qualityLabel(rec_.quality), rec_.reason.c_str());
    rec += rec_.ultraAllowed ? " Ultra pode ser escolhida manualmente." : " Ultra não é recomendada neste computador.";
    drawWrapped(rec, {r.x + 30, y, r.width - 60, r.y + r.height - 76 - y}, ts(Face::BodyMedium, 20, theme::textSoft), 1.25f);
    Settings& s = app.settings();
    WidgetId idUse = wid("set.useauto");
    widgets::ButtonOpts bo;
    bo.style = widgets::Style::Primary;
    bo.icon = Icon::Check;
    bo.enabled = s.quality != "auto";
    bo.disabledReason = "A qualidade automática já está em uso.";
    if (widgets::button(idUse, {r.x + 30, r.y + r.height - 70, r.width - 60, 54}, "Usar qualidade automática", bo)) {
      s.quality = "auto";
      app.saveSettings();
      app.toast("Qualidade automática ativada", ToastKind::Success);
    }
    describe(idUse, "Usar qualidade automática", "Volta a deixar o jogo escolher o nível de qualidade pelo hardware deste computador.");
  }

  // ---- Câmera e HUD ------------------------------------------------------
  void viewTab(App& app, const Rectangle& list) {
    Settings& s = app.settings();
    ui().setDefaultFocus(wid("vo.style"));
    auto tell = [this](WidgetId id, const char* title, const char* text) { describe(id, title, text); };
    if (matchday::viewOptions(s, list, tell)) app.saveSettings();
    Rectangle box{1220, 570, 636, 420};
    widgets::panel(box);
    widgets::sectionTitle({box.x + 28, box.y + 18, box.width - 56, 40}, "Prévia do HUD");
    Rectangle pr{box.x + 20, box.y + 70, box.width - 40, (box.width - 40) * 9.0f / 16.0f};
    matchday::drawHudPreview(s.hud, pr);
    std::string clash = matchday::hudOverlaps(matchday::hudLayout(s.hud));
    std::string caption = clash.empty() ? str::fmt("Tamanho %d%%  ·  opacidade %d%%  ·  nenhum elemento sobreposto",
                                                   static_cast<int>(s.hud.scale * 100 + 0.5f), static_cast<int>(s.hud.opacity * 100 + 0.5f))
                                        : "Sobrepostos: " + clash;
    drawTextBox(caption, {box.x + 20, pr.y + pr.height + 6, box.width - 40, box.y + box.height - pr.y - pr.height - 10},
                ts(Face::BodyMedium, 20, clash.empty() ? theme::textSoft : theme::warning), HAlign::Center, VAlign::Middle, 14);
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
        {"MakeHuman", "CC0 1.0 — a base do corpo humano dos jogadores."},
        {"Movimentos capturados de pessoas reais", "CC BY 4.0 — Universidade de Bath (Carter e outros, 2024) e 100STYLE (Mason, Starke e Komura, 2022), adaptados ao jogo."},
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
  std::optional<render::GpuInfo> gpu_;
  render::Recommendation rec_;
};

}  // namespace

std::unique_ptr<Screen> makeSettingsScreen(int tab) { return std::make_unique<SettingsScreen>(tab); }

}  // namespace rsf
