#include "storage/Settings.hpp"

#include <algorithm>

#include "core/Version.hpp"
#include "storage/Migrations.hpp"

namespace rsf {

void Settings::clamp() {
  windowWidth = std::clamp(windowWidth, 960, 7680);
  windowHeight = std::clamp(windowHeight, 540, 4320);
  if (fpsLimit != 0) fpsLimit = std::clamp(fpsLimit, 30, 360);
  masterVolume = std::clamp(masterVolume, 0.0f, 1.0f);
  musicVolume = std::clamp(musicVolume, 0.0f, 1.0f);
  effectsVolume = std::clamp(effectsVolume, 0.0f, 1.0f);
  halfLengthMinutes = std::clamp(halfLengthMinutes, 3, 20);
  difficulty = std::clamp(difficulty, 0, 4);
  if (weather != "clear" && weather != "cloudy" && weather != "rain") weather = "clear";
  if (timeOfDay != "day" && timeOfDay != "evening" && timeOfDay != "night") timeOfDay = "night";
}

const char* windowModeKey(WindowMode m) {
  switch (m) {
    case WindowMode::Windowed: return "windowed";
    case WindowMode::Borderless: return "borderless";
    case WindowMode::Fullscreen: return "fullscreen";
  }
  return "windowed";
}

const char* windowModeLabel(WindowMode m) {
  switch (m) {
    case WindowMode::Windowed: return "Janela";
    case WindowMode::Borderless: return "Tela cheia sem bordas";
    case WindowMode::Fullscreen: return "Tela cheia exclusiva";
  }
  return "";
}

const char* hintStyleLabel(HintStyle h) {
  switch (h) {
    case HintStyle::Auto: return "Automático";
    case HintStyle::Keyboard: return "Teclado";
    case HintStyle::Gamepad: return "Controle";
  }
  return "";
}

const char* difficultyLabel(int d) {
  static const char* k[] = {"Amador", "Semiprofissional", "Profissional", "Classe mundial", "Lendário"};
  return k[std::clamp(d, 0, 4)];
}

const char* weatherLabel(const std::string& k) {
  if (k == "cloudy") return "Nublado";
  if (k == "rain") return "Chuva";
  return "Céu limpo";
}

const char* timeOfDayLabel(const std::string& k) {
  if (k == "day") return "Dia";
  if (k == "evening") return "Fim de tarde";
  return "Noite";
}

Json settingsToJson(const Settings& s) {
  return Json{{"schemaVersion", kSettingsSchemaVersion},
              {"gameVersion", kGameVersion},
              {"display",
               {{"windowMode", windowModeKey(s.windowMode)},
                {"windowWidth", s.windowWidth},
                {"windowHeight", s.windowHeight},
                {"vsync", s.vsync},
                {"fpsLimit", s.fpsLimit},
                {"showFps", s.showFps},
                {"reduceMotion", s.reduceMotion}}},
              {"audio",
               {{"master", s.masterVolume},
                {"music", s.musicVolume},
                {"effects", s.effectsVolume},
                {"muteWhenUnfocused", s.muteWhenUnfocused}}},
              {"controls", {{"hints", s.hints == HintStyle::Keyboard ? "keyboard" : s.hints == HintStyle::Gamepad ? "gamepad" : "auto"}}},
              {"match",
               {{"halfLengthMinutes", s.halfLengthMinutes},
                {"difficulty", s.difficulty},
                {"weather", s.weather},
                {"timeOfDay", s.timeOfDay}}}};
}

Settings settingsFromJson(const Json& j, const Settings& base) {
  Settings s = base;
  if (const Json* d = jobj(j, "display")) {
    std::string mode = jstr(*d, "windowMode", windowModeKey(s.windowMode));
    s.windowMode = mode == "borderless" ? WindowMode::Borderless : mode == "fullscreen" ? WindowMode::Fullscreen : WindowMode::Windowed;
    s.windowWidth = jint(*d, "windowWidth", s.windowWidth);
    s.windowHeight = jint(*d, "windowHeight", s.windowHeight);
    s.vsync = jbool(*d, "vsync", s.vsync);
    s.fpsLimit = jint(*d, "fpsLimit", s.fpsLimit);
    s.showFps = jbool(*d, "showFps", s.showFps);
    s.reduceMotion = jbool(*d, "reduceMotion", s.reduceMotion);
  }
  if (const Json* a = jobj(j, "audio")) {
    s.masterVolume = static_cast<float>(jnum(*a, "master", s.masterVolume));
    s.musicVolume = static_cast<float>(jnum(*a, "music", s.musicVolume));
    s.effectsVolume = static_cast<float>(jnum(*a, "effects", s.effectsVolume));
    s.muteWhenUnfocused = jbool(*a, "muteWhenUnfocused", s.muteWhenUnfocused);
  }
  if (const Json* c = jobj(j, "controls")) {
    std::string h = jstr(*c, "hints", "auto");
    s.hints = h == "keyboard" ? HintStyle::Keyboard : h == "gamepad" ? HintStyle::Gamepad : HintStyle::Auto;
  }
  if (const Json* m = jobj(j, "match")) {
    s.halfLengthMinutes = jint(*m, "halfLengthMinutes", s.halfLengthMinutes);
    s.difficulty = jint(*m, "difficulty", s.difficulty);
    s.weather = jstr(*m, "weather", s.weather);
    s.timeOfDay = jstr(*m, "timeOfDay", s.timeOfDay);
  }
  s.clamp();
  return s;
}

Settings loadSettings(const AppPaths& paths, std::string* warning) {
  Settings defaults;
  Json dj;
  std::string err;
  if (loadJsonFile(paths.config() / "default_settings.json", dj, &err)) defaults = settingsFromJson(dj, defaults);
  else if (warning) *warning = "Configurações padrão não encontradas (" + err + ")";

  std::filesystem::path userFile = paths.saves / "settings.json";
  std::error_code ec;
  if (!std::filesystem::exists(userFile, ec)) return defaults;
  Json uj;
  if (!loadJsonFile(userFile, uj, &err)) {
    backupBrokenFile(userFile);
    if (warning) *warning = "Configurações corrompidas foram redefinidas (cópia salva como .corrompido).";
    return defaults;
  }
  MigrationResult mr = migrateSettings(uj);
  if (mr == MigrationResult::TooNew) {
    if (warning) *warning = "Configurações criadas por uma versão mais nova do jogo; usando valores compatíveis.";
  }
  return settingsFromJson(uj, defaults);
}

bool saveSettings(const AppPaths& paths, const Settings& s, std::string* err) {
  return saveJsonFile(paths.saves / "settings.json", settingsToJson(s), err);
}

}  // namespace rsf
