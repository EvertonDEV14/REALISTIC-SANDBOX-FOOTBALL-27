#include "app/App.hpp"

#include <algorithm>
#include <chrono>
#include <ctime>

#include "app/Window.hpp"
#include "core/Log.hpp"
#include "core/Strings.hpp"
#include "core/Version.hpp"
#include "graphics/Canvas.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Fonts.hpp"
#include "graphics/Text.hpp"
#include "graphics/TextureCache.hpp"
#include "graphics/Theme.hpp"
#include "menus/LoadingScreen.hpp"
#include "render/Minifaces.hpp"
#include "render/ModelFile.hpp"
#include "render/Motion.hpp"
#include "rlgl.h"
#include "ui/Widgets.hpp"

namespace rsf {

namespace {
sfx::Builtin builtinFor(Cue c) {
  switch (c) {
    case Cue::Navigate: return sfx::Builtin::Navigate;
    case Cue::Confirm: return sfx::Builtin::Confirm;
    case Cue::Back: return sfx::Builtin::Back;
    case Cue::Error: return sfx::Builtin::Error;
    case Cue::Toggle: return sfx::Builtin::Toggle;
  }
  return sfx::Builtin::Navigate;
}

std::string timestampForFile() {
  std::time_t t = std::time(nullptr);
  std::tm tm{};
#if defined(_WIN32)
  localtime_s(&tm, &t);
#else
  localtime_r(&t, &tm);
#endif
  char buf[32];
  std::strftime(buf, sizeof buf, "%Y%m%d-%H%M%S", &tm);
  return buf;
}
}  // namespace

App::App(AppPaths paths, AppOptions options) : paths_(std::move(paths)), options_(std::move(options)), careers_(paths_), tournaments_(paths_.tournaments()), scenarios_(paths_.scenarios()) {}

App::~App() {
  dialogs_.clear();
  screens_.clear();
  render::minifaces().shutdown();
  textures().clear();
  Fonts::shutdown();
  audio_.shutdown();
  if (IsWindowReady()) CloseWindow();
  log::shutdown();
}

void* App::nativeWindow() const { return GetWindowHandle(); }

bool App::initWindow() {
  std::string warning;
  settings_ = loadSettings(paths_, &warning);
  if (!warning.empty()) log::warn("%s", warning.c_str());
  int w = options_.forceWidth > 0 ? options_.forceWidth : settings_.windowWidth;
  int h = options_.forceHeight > 0 ? options_.forceHeight : settings_.windowHeight;
  SetConfigFlags(window::initialFlags(settings_));
  InitWindow(w, h, kGameName);
  if (!IsWindowReady()) {
    log::error("Não foi possível criar a janela do jogo.");
    return false;
  }
  SetWindowMinSize(960, 540);
  SetExitKey(KEY_NULL);  // Esc is "back", never "quit"
  rlDisableBackfaceCulling();  // vector shapes are drawn with either winding
  if (options_.forceWidth <= 0 && !options_.screenshotTour) window::applyDisplay(settings_, nullptr);
  else window::applyFrameRate(settings_);
  return true;
}

int App::run() {
  log::init(paths_.logs() / "rsf27.log");
  log::hookRaylib();
  log::info("%s %s (%s)", kGameName, kGameVersion, kStageLabel);
  log::info("Recursos: %s | Dados do jogador: %s", pathToUtf8(paths_.root).c_str(), pathToUtf8(paths_.saves).c_str());
  if (!initWindow()) return 1;

  std::string err;
  fontsOk_ = Fonts::init(paths_.assets() / "fonts", &err);
  if (!fontsOk_) log::error("%s", err.c_str());
  textures().setRoot(paths_);
  render::figure::setAssetFolder(pathToUtf8(paths_.assets() / "models"));
  render::motion::setAssetFolder(pathToUtf8(paths_.assets() / "models"));
  audio_.init();
  std::string mediaWarning;
  media_.load(paths_, &mediaWarning);
  if (!mediaWarning.empty()) log::warn("%s", mediaWarning.c_str());
  std::string equipmentWarning;
  equipment_.load(paths_, &equipmentWarning);
  if (!equipmentWarning.empty()) log::warn("%s", equipmentWarning.c_str());
  render::installFileCallbacks();

  Ui& u = ui();
  u.onCue = [this](Cue c) { audio_.play(builtinFor(c)); };
  widgets::setNotifier([this](const std::string& text) { toast(text, ToastKind::Warning); });

  screens_.push_back(makeStartupLoadingScreen());
  screens_.back()->onEnter(*this);
  if (!fontsOk_)
    message("Fontes não encontradas", "Os arquivos de fonte em assets/fonts não foram encontrados. O jogo usará a fonte padrão.",
            Icon::Warning);

  while (!quit_) {
    if (WindowShouldClose()) {
      quit_ = true;
      break;
    }
    float dt = std::min(GetFrameTime(), 0.1f);
    frame(dt);
  }
  // Leave screens cleanly (they may save state).
  while (!screens_.empty()) {
    screens_.back()->onLeave(*this);
    screens_.pop_back();
  }
  saveSettings();
  log::info("Jogo encerrado.");
  return 0;
}

void App::frame(float dt) {
  time_ += dt;
  canvas::update();
  Fonts::update(dt);
  input_.update(dt);
  audio_.setVolumes(settings_.masterVolume, settings_.musicVolume, settings_.effectsVolume);
  audio_.setMuted(settings_.muteWhenUnfocused && !IsWindowFocused());
  audio_.update(dt);
  bool pad = settings_.hints == HintStyle::Gamepad ||
             (settings_.hints == HintStyle::Auto && input_.device() == Device::Gamepad);
  widgets::setGamepadHints(pad);
  handleShortcuts();

  // Transitions
  if (phase_ == Phase::Out) {
    fade_ += settings_.reduceMotion ? 1.0f : dt / 0.12f;
    if (fade_ >= 1.0f) {
      fade_ = 1.0f;
      applyNav();
      phase_ = Phase::In;
    }
  } else if (phase_ == Phase::In) {
    fade_ -= settings_.reduceMotion ? 1.0f : dt / 0.2f;
    if (fade_ <= 0.0f) {
      fade_ = 0.0f;
      phase_ = Phase::Idle;
    }
  }

  if (Screen* live = top()) live->update(*this, dt);

  BeginDrawing();
  ClearBackground(theme::bgDeep);
  if (Screen* live = top()) live->drawWorld(*this);
  // minifaces asked for by the interface last frame (outside the 2D canvas)
  render::minifaces().process(pathToUtf8(paths_.saves), pathToUtf8(paths_.assets() / "fonts" / "BarlowCondensed-ExtraBold.ttf"), 0.003,
                              2);
  rlDrawRenderBatchActive();
  rlDisableBackfaceCulling();  // whatever a 3D pass left, interface shapes need culling off
  canvas::begin();
  Ui& u = ui();
  u.beginFrame(input_, dt, time_, static_cast<int>(dialogs_.size()));
  u.setEnabled(phase_ != Phase::Out && pendingNav_.empty());
  widgets::beginFrame();

  Screen* s = top();
  drawBackdrop(s ? s->backdrop() : Backdrop::Calm, time_, !settings_.reduceMotion, menuBackground());
  if (s) s->frame(*this);
  if (fade_ > 0.0f) draw::rect(canvas::visibleArea(), theme::withAlpha(theme::bgDeep, fade_));

  // Dialogs (each in its own layer; new ones opened now start next frame)
  size_t count = dialogs_.size();
  std::vector<size_t> closed;
  for (size_t i = 0; i < count; ++i) {
    u.pushLayer();  // dialog i lives in layer i + 1
    if (!dialogs_[i]->frame(*this)) closed.push_back(i);
  }
  for (size_t i = 0; i < count; ++i) u.popLayer();
  for (auto it = closed.rbegin(); it != closed.rend(); ++it) dialogs_.erase(dialogs_.begin() + static_cast<long>(*it));

  drawToasts(dt);
  widgets::endFrame();
  u.endFrame();
  canvas::end();
  drawOverlay();

  if (driver_ && !driver_->afterDraw(*this)) quit_ = true;
  if (screenshotRequested_) {
    screenshotRequested_ = false;
    takeUserScreenshot();
  }
  EndDrawing();
}

void App::handleShortcuts() {
  if (IsKeyPressed(KEY_F11) || ((IsKeyDown(KEY_LEFT_ALT) || IsKeyDown(KEY_RIGHT_ALT)) && IsKeyPressed(KEY_ENTER))) {
    Settings prev = settings_;
    settings_.windowMode = settings_.windowMode == WindowMode::Windowed ? WindowMode::Fullscreen : WindowMode::Windowed;
    window::applyDisplay(settings_, &prev);
    saveSettings();
    input_.consume(Action::Confirm);
  }
  if (IsKeyPressed(KEY_F12)) screenshotRequested_ = true;
}

bool App::captureScreen(const std::filesystem::path& file, std::string* err) {
  rlDrawRenderBatchActive();
  Image img = LoadImageFromScreen();
  if (!img.data) {
    if (err) *err = "Falha ao ler a tela.";
    return false;
  }
  int size = 0;
  unsigned char* png = ExportImageToMemory(img, ".png", &size);
  UnloadImage(img);
  if (!png || size <= 0) {
    if (err) *err = "Falha ao gerar PNG.";
    return false;
  }
  std::error_code ec;
  std::filesystem::create_directories(file.parent_path(), ec);
  bool ok = writeFileBytes(file, png, static_cast<size_t>(size), err);
  MemFree(png);
  return ok;
}

void App::takeUserScreenshot() {
  std::filesystem::path file = paths_.saves / "screenshots" / ("rsf27-" + timestampForFile() + ".png");
  std::string err;
  if (captureScreen(file, &err)) toast("Captura de tela salva em saves/screenshots", ToastKind::Success);
  else toast("Não foi possível salvar a captura: " + err, ToastKind::Error);
}

void App::drawOverlay() {
  if (!settings_.showFps) return;
  std::string fps = str::fmt("%d FPS", GetFPS());
  int fs = std::max(14, GetScreenHeight() / 60);
  DrawRectangle(GetScreenWidth() - fs * 6 - 8, 6, fs * 6, fs + 8, Color{0, 0, 0, 160});
  DrawText(fps.c_str(), GetScreenWidth() - fs * 6, 10, fs, theme::lime);
}

bool App::saveSettings() {
  std::string err;
  if (!rsf::saveSettings(paths_, settings_, &err)) {
    log::warn("Configurações não salvas: %s", err.c_str());
    return false;
  }
  return true;
}

void App::applyDisplaySettings(const Settings& previous) { window::applyDisplay(settings_, &previous); }

void App::refreshMediaSlots() {
  std::string err;
  std::string music = media_.slot(slots::kMenuMusic);
  if (!audio_.setMenuMusic(music.empty() ? std::filesystem::path() : paths_.resolveSavesRelative(music), &err))
    toast("Música do menu não pôde ser reproduzida: " + err, ToastKind::Warning);
  struct SlotMap {
    const char* slot;
    sfx::Builtin which;
  };
  static const SlotMap kSfx[] = {{slots::kSfxNavigate, sfx::Builtin::Navigate},
                                 {slots::kSfxConfirm, sfx::Builtin::Confirm},
                                 {slots::kSfxBack, sfx::Builtin::Back},
                                 {slots::kSfxError, sfx::Builtin::Error}};
  for (const auto& m : kSfx) {
    std::string f = media_.slot(m.slot);
    std::string e;
    if (!audio_.setEffectOverride(m.which, f.empty() ? std::filesystem::path() : paths_.resolveSavesRelative(f), &e) && !f.empty())
      log::warn("Efeito sonoro importado ignorado (%s): %s", m.slot, e.c_str());
  }
  menuBackgroundFile_ = media_.slot(slots::kMenuBackground);
}

const Texture2D* App::menuBackground() {
  if (menuBackgroundFile_.empty()) return nullptr;
  return textures().get(menuBackgroundFile_, 2048);
}

// ---------------------------------------------------------------------------
// Navigation
// ---------------------------------------------------------------------------
void App::requestNav(NavOp op) {
  pendingNav_.push_back(std::move(op));
  if (phase_ != Phase::Out) phase_ = Phase::Out;
}

void App::push(std::unique_ptr<Screen> s) { requestNav({NavOp::Kind::Push, std::move(s), {}}); }
void App::pop() {
  ui().cue(Cue::Back);
  requestNav({NavOp::Kind::Pop, nullptr, {}});
}
void App::replace(std::unique_ptr<Screen> s) { requestNav({NavOp::Kind::Replace, std::move(s), {}}); }
void App::resetTo(std::unique_ptr<Screen> s) { requestNav({NavOp::Kind::Reset, std::move(s), {}}); }
void App::popUntil(const std::string& name) { requestNav({NavOp::Kind::PopUntil, nullptr, name}); }

void App::applyNav() {
  auto leaveTop = [this](bool removing) {
    if (screens_.empty()) return;
    Screen* t = screens_.back().get();
    t->savedFocus = ui().focusOf(0);
    t->onLeave(*this);
    if (removing) screens_.pop_back();
  };
  bool changed = false;
  for (auto& op : pendingNav_) {
    switch (op.kind) {
      case NavOp::Kind::Push:
        leaveTop(false);
        screens_.push_back(std::move(op.screen));
        ui().setFocusOf(0, 0);
        changed = true;
        break;
      case NavOp::Kind::Pop:
        if (screens_.size() > 1) {
          leaveTop(true);
          ui().setFocusOf(0, screens_.back()->savedFocus);
          changed = true;
        }
        break;
      case NavOp::Kind::Replace:
        leaveTop(true);
        screens_.push_back(std::move(op.screen));
        ui().setFocusOf(0, 0);
        changed = true;
        break;
      case NavOp::Kind::Reset:
        while (!screens_.empty()) leaveTop(true);
        screens_.push_back(std::move(op.screen));
        ui().setFocusOf(0, 0);
        changed = true;
        break;
      case NavOp::Kind::PopUntil:
        while (screens_.size() > 1 && op.name != screens_.back()->name()) leaveTop(true);
        ui().setFocusOf(0, screens_.back()->savedFocus);
        changed = true;
        break;
    }
  }
  pendingNav_.clear();
  widgets::cancelEditing();
  if (changed && !screens_.empty()) screens_.back()->onEnter(*this);
}

// ---------------------------------------------------------------------------
// Dialogs and toasts
// ---------------------------------------------------------------------------
void App::openDialog(std::unique_ptr<Dialog> d) {
  widgets::cancelEditing();
  dialogs_.push_back(std::move(d));
}

void App::message(std::string title, std::string body, Icon icon) {
  openDialog(std::make_unique<MessageDialog>(std::move(title), std::move(body),
                                             std::vector<DialogChoice>{{"OK", widgets::Style::Primary, nullptr, true}}, icon,
                                             theme::lime));
}

void App::error(std::string title, std::string body) {
  ui().cue(Cue::Error);
  openDialog(std::make_unique<MessageDialog>(std::move(title), std::move(body),
                                             std::vector<DialogChoice>{{"OK", widgets::Style::Primary, nullptr, true}},
                                             Icon::Warning, theme::danger));
}

void App::confirm(std::string title, std::string body, std::string confirmLabel, std::function<void()> onConfirm, bool danger,
                  std::string cancelLabel) {
  std::vector<DialogChoice> choices{{std::move(cancelLabel), widgets::Style::Secondary, nullptr, true},
                                    {std::move(confirmLabel), danger ? widgets::Style::Danger : widgets::Style::Primary,
                                     std::move(onConfirm), false}};
  openDialog(std::make_unique<MessageDialog>(std::move(title), std::move(body), std::move(choices),
                                             danger ? Icon::Warning : Icon::Info, danger ? theme::danger : theme::lime,
                                             danger ? 0 : 1));
}

void App::toast(std::string text, ToastKind kind) {
  if (!toasts_.empty() && toasts_.back().text == text) {
    toasts_.back().age = 0.0f;
    return;
  }
  toasts_.push_back({std::move(text), kind, 0.0f});
  if (toasts_.size() > 4) toasts_.erase(toasts_.begin());
}

void App::drawToasts(float dt) {
  const float life = 3.6f;
  float y = canvas::kHeight - theme::hintBarHeight - 28;
  for (auto it = toasts_.rbegin(); it != toasts_.rend(); ++it) {
    it->age += dt;
    float a = std::min({1.0f, it->age / 0.15f, (life - it->age) / 0.4f});
    if (a <= 0) continue;
    Color accent = it->kind == ToastKind::Success ? theme::success
                   : it->kind == ToastKind::Warning ? theme::warning
                   : it->kind == ToastKind::Error   ? theme::danger
                                                    : theme::info;
    Icon icon = it->kind == ToastKind::Success ? Icon::Check : it->kind == ToastKind::Info ? Icon::Info : Icon::Warning;
    TextStyle st = ts(Face::BodySemi, 25, theme::withAlpha(theme::text, a));
    float w = std::min(1100.0f, textWidth(it->text, st) + 110);
    float h = 62;
    y -= h;
    Rectangle r{(canvas::kWidth - w) * 0.5f, y + (1.0f - a) * 12.0f, w, h};
    draw::shadow(r, 8, 16, Color{0, 0, 0, static_cast<unsigned char>(150 * a)});
    draw::rounded(r, 8, theme::withAlpha(Color{18, 24, 40, 248}, a));
    draw::rect({r.x, r.y + 10, 5, r.height - 20}, theme::withAlpha(accent, a));
    drawIcon(icon, {r.x + 24, r.y + 17, 28, 28}, theme::withAlpha(accent, a));
    drawTextBox(it->text, {r.x + 66, r.y, r.width - 86, r.height}, st, HAlign::Left, VAlign::Middle, 18);
    y -= 12;
  }
  toasts_.erase(std::remove_if(toasts_.begin(), toasts_.end(), [&](const Toast& t) { return t.age >= life; }), toasts_.end());
}

}  // namespace rsf
