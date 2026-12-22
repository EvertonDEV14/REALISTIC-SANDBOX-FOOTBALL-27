#pragma once
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "app/Dialogs.hpp"
#include "app/Screen.hpp"
#include "audio/AudioManager.hpp"
#include "career/CareerStore.hpp"
#include "core/Paths.hpp"
#include "equipment/Equipment.hpp"
#include "imports/MediaLibrary.hpp"
#include "leagues/Database.hpp"
#include "storage/Settings.hpp"
#include "scenario/Scenario.hpp"
#include "tournament/Tournament.hpp"
#include "ui/Input.hpp"

namespace rsf {

enum class ToastKind { Info, Success, Warning, Error };

struct AppOptions {
  std::optional<std::filesystem::path> screenshotTour;  // capture the main screens into this folder and exit
  int forceWidth = 0, forceHeight = 0;                  // window size override (tests / tour)
};

// Automated walk through the screens used to verify the layout (--screenshot-tour).
class AppDriver {
 public:
  virtual ~AppDriver() = default;
  // Called once per frame after everything is drawn (before presenting).
  // Return false to quit.
  virtual bool afterDraw(class App& app) = 0;
};

// Owns the window loop, the services shared by every screen (data, media,
// careers, audio, settings) and the screen stack with transitions, dialogs
// and notifications.
class App {
 public:
  App(AppPaths paths, AppOptions options);
  ~App();
  App(const App&) = delete;
  App& operator=(const App&) = delete;

  int run();

  // ---- Services ----
  const AppPaths& paths() const { return paths_; }
  Settings& settings() { return settings_; }
  bool saveSettings();
  void applyDisplaySettings(const Settings& previous);
  Database& db() { return db_; }
  MediaLibrary& media() { return media_; }
  EquipmentLibrary& equipment() { return equipment_; }
  CareerStore& careers() { return careers_; }
  TournamentStore& tournaments() { return tournaments_; }
  ScenarioStore& scenarios() { return scenarios_; }
  AudioManager& audio() { return audio_; }
  Input& input() { return input_; }
  float time() const { return time_; }
  void* nativeWindow() const;
  // Applies media library slots (menu music, menu background, interface sounds).
  void refreshMediaSlots();
  const Texture2D* menuBackground();

  // ---- Navigation (applied after a short fade) ----
  void push(std::unique_ptr<Screen> s);
  void pop();
  void replace(std::unique_ptr<Screen> s);
  void resetTo(std::unique_ptr<Screen> s);
  void popUntil(const std::string& screenName);
  Screen* top() const { return screens_.empty() ? nullptr : screens_.back().get(); }
  bool navigating() const { return !pendingNav_.empty() || phase_ != Phase::Idle; }

  // ---- Dialogs and notifications ----
  void openDialog(std::unique_ptr<Dialog> d);
  void message(std::string title, std::string body, Icon icon = Icon::Info);
  void error(std::string title, std::string body);
  void confirm(std::string title, std::string body, std::string confirmLabel, std::function<void()> onConfirm,
               bool danger = false, std::string cancelLabel = "Cancelar");
  void toast(std::string text, ToastKind kind = ToastKind::Info);
  bool hasDialog() const { return !dialogs_.empty(); }
  void closeDialogs() { dialogs_.clear(); }  // between frames only (screenshot tour)
  Dialog* topDialog() const { return dialogs_.empty() ? nullptr : dialogs_.back().get(); }  // (screenshot tour)

  void requestQuit() { quit_ = true; }
  void setDriver(std::unique_ptr<AppDriver> d) { driver_ = std::move(d); }
  bool captureScreen(const std::filesystem::path& file, std::string* err);  // call while drawing

 private:
  enum class Phase { Idle, Out, In };
  struct NavOp {
    enum class Kind { Push, Pop, Replace, Reset, PopUntil } kind;
    std::unique_ptr<Screen> screen;
    std::string name;
  };
  struct Toast {
    std::string text;
    ToastKind kind;
    float age = 0.0f;
  };

  bool initWindow();
  void frame(float dt);
  void requestNav(NavOp op);
  void applyNav();
  void drawToasts(float dt);
  void drawOverlay();
  void handleShortcuts();
  void takeUserScreenshot();

  AppPaths paths_;
  AppOptions options_;
  Settings settings_;
  Database db_;
  MediaLibrary media_;
  EquipmentLibrary equipment_;
  CareerStore careers_;
  TournamentStore tournaments_;
  ScenarioStore scenarios_;
  AudioManager audio_;
  Input input_;
  std::vector<std::unique_ptr<Screen>> screens_;
  std::vector<std::unique_ptr<Dialog>> dialogs_;
  std::vector<NavOp> pendingNav_;
  std::vector<Toast> toasts_;
  std::unique_ptr<AppDriver> driver_;
  Phase phase_ = Phase::In;
  float fade_ = 1.0f;
  float time_ = 0.0f;
  bool quit_ = false;
  bool fontsOk_ = false;
  std::string menuBackgroundFile_;
  bool screenshotRequested_ = false;
};

}  // namespace rsf
