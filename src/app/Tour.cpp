#include "app/Tour.hpp"

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

#include "career/Career.hpp"
#include "career/CareerMenuScreen.hpp"
#include "core/Log.hpp"
#include "customization/CustomizeMenuScreen.hpp"
#include "menus/MainMenuScreen.hpp"
#include "matchday/MatchScreen.hpp"
#include "menus/ControlsScreen.hpp"
#include "menus/SettingsScreen.hpp"
#include "quickmatch/QuickMatchScreens.hpp"
#include "ui/Ui.hpp"

namespace rsf {

namespace {

std::shared_ptr<MatchSetup> sampleMatch(App& app, const char* home, const char* away) {
  auto m = std::make_shared<MatchSetup>();
  m->collection = "bra-serie-a";
  m->home.collection = m->away.collection = "bra-serie-a";
  m->home.clubId = home;
  m->away.clubId = away;
  prepareMatchDefaults(app.db(), *m, app.settings());
  return m;
}

// Creates and saves a career used by the hub screenshots.
std::string sampleCareer(App& app) {
  NewCareerOptions opt;
  opt.managerName = "Treinador RSF";
  opt.clubId = "eng-arsenal";
  CareerSave c;
  std::string err;
  if (!createCareer(app.db(), opt, c, &err) || !app.careers().save(c, &err)) {
    log::error("Tour: carreira de exemplo: %s", err.c_str());
    return {};
  }
  return c.id;
}

class ScreenshotTour : public AppDriver {
 public:
  explicit ScreenshotTour(std::filesystem::path dir) : dir_(std::move(dir)) {
    steps_ = {
        {"02-menu-principal", [](App& a) { a.resetTo(makeMainMenuScreen()); }, 1.6f},
        {"03-config-video", [](App& a) { a.resetTo(makeSettingsScreen(0)); }, 0.8f},
        {"03b-config-graficos", [](App& a) { a.resetTo(makeSettingsScreen(1)); }, 0.8f},
        {"04-config-audio", [](App& a) { a.resetTo(makeSettingsScreen(2)); }, 0.8f},
        {"05-config-controles", [](App& a) { a.resetTo(makeSettingsScreen(3)); }, 0.8f},
        {"06-config-partida", [](App& a) { a.resetTo(makeSettingsScreen(4)); }, 0.8f},
        {"06b-config-camera-hud", [](App& a) { a.resetTo(makeSettingsScreen(5)); }, 0.8f},
        {"07-config-sobre", [](App& a) { a.resetTo(makeSettingsScreen(6)); }, 0.8f},
        {"08-pr-liga", [](App& a) { a.resetTo(makeQuickMatchLeagueScreen()); }, 0.8f},
        {"09-pr-clubes", [](App& a) { a.resetTo(makeTeamSelectScreen(sampleMatch(a, "bra-flamengo", "bra-palmeiras"))); }, 0.8f},
        {"10-pr-uniformes", [](App& a) { a.resetTo(makeKitSelectScreen(sampleMatch(a, "bra-flamengo", "bra-palmeiras"))); }, 0.8f},
        {"11-pr-escalacao", [](App& a) { a.resetTo(makeLineupScreen(sampleMatch(a, "bra-flamengo", "bra-palmeiras"))); }, 0.8f},
        {"12-pr-prejogo", [](App& a) { a.resetTo(makePreMatchScreen(sampleMatch(a, "bra-flamengo", "bra-palmeiras"))); }, 0.8f},
        {"13-carreira-menu", [this](App& a) { careerId_ = sampleCareer(a); a.resetTo(makeCareerMenuScreen()); }, 0.8f},
        {"14-carreira-nova-liga", [](App& a) { a.resetTo(makeNewCareerScreen(0)); }, 0.8f},
        {"15-carreira-nova-clube", [](App& a) { a.resetTo(makeNewCareerScreen(1, "eng-arsenal")); }, 0.8f},
        {"16-carreira-nova-config", [](App& a) { a.resetTo(makeNewCareerScreen(2, "eng-arsenal")); }, 0.8f},
        {"17-hub-central", [this](App& a) { a.resetTo(makeCareerHubScreen(careerId_, CareerHubTab::Central)); }, 0.8f},
        {"18-hub-elenco", [this](App& a) { a.resetTo(makeCareerHubScreen(careerId_, CareerHubTab::Squad)); }, 0.8f},
        {"19-hub-temporada", [this](App& a) { a.resetTo(makeCareerHubScreen(careerId_, CareerHubTab::Season)); }, 0.8f},
        {"20-hub-escritorio", [this](App& a) { a.resetTo(makeCareerHubScreen(careerId_, CareerHubTab::Office)); }, 0.8f},
        {"21-hub-desenvolvimento", [this](App& a) { a.resetTo(makeCareerHubScreen(careerId_, CareerHubTab::Development)); }, 0.8f},
        {"22-personalizacao", [](App& a) { a.resetTo(makeCustomizeMenuScreen()); }, 0.8f},
        // Match: presentation (normal length), play, penalty, pause, half time, full time.
        {"23-partida-estadio",
         [this](App& a) {
           // the tour changes the presentation length; the user's value comes back at the end
           if (!introSaved_) introBefore_ = a.settings().introLength, introSaved_ = true;
           a.settings().introLength = "normal";
           a.resetTo(makeMatchScreen(sampleMatch(a, "bra-flamengo", "bra-palmeiras")));
         },
         2.0f},
        {"24-partida-entrada", [](App&) {}, 3.5f},
        {"25-partida-entrada-2", [](App&) {}, 4.5f},
        {"26-partida-escalacao", [](App&) {}, 2.5f},
        {"27-partida-escalacao-2", [](App&) {}, 3.2f},
        {"28-partida-inicio", [](App& a) { matchScreenCommand(a.top(), "skip-intro"); }, 3.0f},
        {"29-partida-jogo", [](App&) {}, 6.0f},
        {"30-partida-penalti", [](App& a) { matchScreenCommand(a.top(), "penalty"); }, 7.5f},
        {"31-partida-pausa", [](App& a) { matchScreenCommand(a.top(), "pause"); }, 0.4f},
        {"31b-partida-camera-hud", [](App& a) { matchScreenCommand(a.top(), "view-options"); }, 0.5f},
        {"32-partida-intervalo",
         [](App& a) {
           a.closeDialogs();
           matchScreenCommand(a.top(), "half-time");
         },
         3.5f},
        {"33-partida-fim", [](App& a) { matchScreenCommand(a.top(), "full-time"); }, 4.0f},
        // CPU x CPU without presentation: the match plays by itself.
        {"34-cpu-jogo-1",
         [this](App& a) {
           if (!introSaved_) introBefore_ = a.settings().introLength, introSaved_ = true;
           a.settings().introLength = "off";
           auto m = sampleMatch(a, "bra-flamengo", "bra-palmeiras");
           m->humanSide = -1;
           a.resetTo(makeMatchScreen(m));
         },
         9.0f},
        {"35-cpu-jogo-2", [](App&) {}, 10.0f},
        {"36-cpu-jogo-3", [](App&) {}, 12.0f},
        {"37-controles", [](App& a) { a.resetTo(makeControlsScreen()); }, 0.8f},
    };
    // RSF_TOUR_FROM=23 starts the tour at the first step whose name is >= "23" (quicker checks).
    if (const char* from = std::getenv("RSF_TOUR_FROM")) {
      std::string f = from;
      steps_.erase(std::remove_if(steps_.begin(), steps_.end(), [&](const Step& st) { return st.name < f; }), steps_.end());
    }
    // RSF_TOUR_TO=08 stops before the first step whose name is >= "08".
    if (const char* to = std::getenv("RSF_TOUR_TO")) {
      std::string t = to;
      steps_.erase(std::remove_if(steps_.begin(), steps_.end(), [&](const Step& st) { return st.name >= t; }), steps_.end());
    }
  }

  bool afterDraw(App& app) override {
    float dt = ui().dt();
    elapsed_ += dt;
    if (!loadingShot_ && elapsed_ > 0.35f) {
      capture(app, "01-carregando");
      loadingShot_ = true;
    }
    if (!app.db().ready()) return true;
    if (index_ >= steps_.size()) {
      if (introSaved_) restoreSettings(app);
      return false;
    }
    Step& s = steps_[index_];
    if (!started_) {
      // Wait for the startup hand-over to the main menu before driving.
      if (!app.top() || std::string(app.top()->name()) == "loading" || app.navigating()) return true;
      s.setup(app);
      started_ = true;
      wait_ = 0;
      return true;
    }
    if (app.navigating()) return true;
    wait_ += dt;
    if (wait_ >= s.wait) {
      capture(app, s.name);
      ++index_;
      started_ = false;
    }
    return true;
  }

 private:
  struct Step {
    std::string name;
    std::function<void(App&)> setup;
    float wait;
  };
  void restoreSettings(App& app) {
    app.settings().introLength = introBefore_;
    introSaved_ = false;
  }
  void capture(App& app, const std::string& name) {
    std::string err;
    auto file = dir_ / (name + ".png");
    if (!app.captureScreen(file, &err)) log::error("Tour: %s", err.c_str());
    else log::info("Tour: %s", name.c_str());
  }

  std::filesystem::path dir_;
  std::string careerId_;
  std::string introBefore_;
  bool introSaved_ = false;
  std::vector<Step> steps_;
  size_t index_ = 0;
  bool started_ = false, loadingShot_ = false;
  float wait_ = 0, elapsed_ = 0;
};

}  // namespace

std::unique_ptr<AppDriver> makeScreenshotTour(const std::filesystem::path& folder) { return std::make_unique<ScreenshotTour>(folder); }

}  // namespace rsf
