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
  if (timeOfDay != "day" && timeOfDay != "afternoon" && timeOfDay != "evening" && timeOfDay != "night") timeOfDay = "night";
  if (introLength != "off" && introLength != "short" && introLength != "normal" && introLength != "long") introLength = "normal";
  if (netTension != "firm" && netTension != "loose") netTension = "loose";
  if (cinematics != "full" && cinematics != "essential" && cinematics != "off") cinematics = "full";
  if (replays != "all" && replays != "goals" && replays != "off") replays = "all";
  if (extendedScenes != "off" && extendedScenes != "important" && extendedScenes != "always") extendedScenes = "important";
  if (quality != "auto" && quality != "minimal" && quality != "low" && quality != "medium" && quality != "high" && quality != "ultra")
    quality = "auto";
  if (autoQualityCap != "minimal" && autoQualityCap != "low" && autoQualityCap != "medium" && autoQualityCap != "high") {
    autoQualityCap.clear();
    autoQualityFps = 0.0f;
    autoQualityGpu.clear();
  }
  autoQualityFps = std::clamp(autoQualityFps, 0.0f, 1000.0f);
  renderScale = std::clamp(renderScale, 0.5f, 1.0f);
  ambienceVolume = std::clamp(ambienceVolume, 0.0f, 1.0f);
  crowdVolume = std::clamp(crowdVolume, 0.0f, 1.0f);
  narrationVolume = std::clamp(narrationVolume, 0.0f, 1.0f);
  cameraStyle = std::clamp(cameraStyle, 0, 2);
  cameraHeight = std::clamp(cameraHeight, 0.0f, 1.0f);
  cameraZoom = std::clamp(cameraZoom, 0.0f, 1.0f);
  cameraSpeed = std::clamp(cameraSpeed, 0.0f, 1.0f);
  hud.scale = std::clamp(hud.scale, 0.75f, 1.3f);
  hud.opacity = std::clamp(hud.opacity, 0.3f, 1.0f);
  hud.scorePos = std::clamp(hud.scorePos, 0, 2);
  hud.radarPos = std::clamp(hud.radarPos, 0, 3);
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
  if (k == "afternoon") return "Tarde";
  if (k == "evening") return "Fim de tarde";
  return "Noite";
}

const char* netTensionLabel(const std::string& k) { return k == "firm" ? "Firme" : "Solta"; }

const char* cinematicsLabel(const std::string& k) {
  if (k == "essential") return "Essenciais";
  if (k == "off") return "Desligadas";
  return "Completas";
}

const char* replaysLabel(const std::string& k) {
  if (k == "goals") return "Só gols";
  if (k == "off") return "Desligados";
  return "Gols e faltas";
}

const char* extendedScenesLabel(const std::string& k) {
  if (k == "off") return "Desligadas";
  if (k == "always") return "Sempre";
  return "Nos momentos importantes";
}

const char* introLengthLabel(const std::string& k) {
  if (k == "off") return "Desligada";
  if (k == "short") return "Curta";
  if (k == "long") return "Longa";
  return "Normal";
}

float introSeconds(const std::string& k) {
  if (k == "off") return 0.0f;
  if (k == "short") return 10.0f;
  if (k == "long") return 30.0f;
  return 18.0f;
}

float introSecondsFor(const Settings& s, bool bigMatch) {
  const float secs = introSeconds(s.introLength);
  if (secs <= 0.0f) return 0.0f;
  const bool whole = s.extendedScenes == "always" || (bigMatch && s.extendedScenes == "important");
  return whole ? std::max(secs, introSeconds("long")) : secs;
}

namespace {
Json hudToJson(const HudPrefs& h) {
  return Json{{"scoreboard", h.scoreboard}, {"radar", h.radar},         {"playerPanel", h.playerPanel},
              {"opponentPanel", h.opponentPanel}, {"powerBar", h.powerBar}, {"passIndicator", h.passIndicator},
              {"playerName", h.playerName}, {"messages", h.messages},     {"scale", h.scale},
              {"opacity", h.opacity},       {"scorePos", h.scorePos},     {"radarPos", h.radarPos},
              {"penaltyAim", h.penaltyAim}};
}
HudPrefs hudFromJson(const Json& j, HudPrefs h) {
  h.scoreboard = jbool(j, "scoreboard", h.scoreboard);
  h.radar = jbool(j, "radar", h.radar);
  h.playerPanel = jbool(j, "playerPanel", h.playerPanel);
  h.opponentPanel = jbool(j, "opponentPanel", h.opponentPanel);
  h.powerBar = jbool(j, "powerBar", h.powerBar);
  h.passIndicator = jbool(j, "passIndicator", h.passIndicator);
  h.playerName = jbool(j, "playerName", h.playerName);
  h.messages = jbool(j, "messages", h.messages);
  h.penaltyAim = jbool(j, "penaltyAim", h.penaltyAim);
  h.scale = static_cast<float>(jnum(j, "scale", h.scale));
  h.opacity = static_cast<float>(jnum(j, "opacity", h.opacity));
  h.scorePos = jint(j, "scorePos", h.scorePos);
  h.radarPos = jint(j, "radarPos", h.radarPos);
  return h;
}
}  // namespace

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
              {"controls",
               {{"hints", s.hints == HintStyle::Keyboard ? "keyboard" : s.hints == HintStyle::Gamepad ? "gamepad" : "auto"},
                {"bindings", controls::controlsToJson(s.bindings)}}},
              {"match",
               {{"halfLengthMinutes", s.halfLengthMinutes},
                {"difficulty", s.difficulty},
                {"weather", s.weather},
                {"timeOfDay", s.timeOfDay},
                {"offside", s.offside},
                {"introLength", s.introLength},
                {"netTension", s.netTension},
                {"cinematics", s.cinematics},
                {"replays", s.replays},
                {"extendedScenes", s.extendedScenes}}},
              {"graphics",
               {{"quality", s.quality},
                {"renderScale", s.renderScale},
                {"diagnostics", s.diagnostics},
                {"autoCap", s.autoQualityCap},
                {"autoCapFps", s.autoQualityFps},
                {"autoCapGpu", s.autoQualityGpu}}},
              {"matchAudio", {{"ambience", s.ambienceVolume}, {"crowd", s.crowdVolume}, {"narration", s.narrationVolume}}},
              {"camera",
               {{"style", s.cameraStyle}, {"height", s.cameraHeight}, {"zoom", s.cameraZoom}, {"speed", s.cameraSpeed}}},
              {"hud", hudToJson(s.hud)}};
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
    if (const Json* b = jobj(*c, "bindings")) s.bindings = controls::controlsFromJson(*b, s.bindings);
  }
  if (const Json* m = jobj(j, "match")) {
    s.halfLengthMinutes = jint(*m, "halfLengthMinutes", s.halfLengthMinutes);
    s.difficulty = jint(*m, "difficulty", s.difficulty);
    s.weather = jstr(*m, "weather", s.weather);
    s.timeOfDay = jstr(*m, "timeOfDay", s.timeOfDay);
    s.offside = jbool(*m, "offside", s.offside);
    s.introLength = jstr(*m, "introLength", s.introLength);
    s.netTension = jstr(*m, "netTension", s.netTension);
    s.cinematics = jstr(*m, "cinematics", s.cinematics);
    s.replays = jstr(*m, "replays", s.replays);
    s.extendedScenes = jstr(*m, "extendedScenes", s.extendedScenes);
  }
  if (const Json* g = jobj(j, "graphics")) {
    s.quality = jstr(*g, "quality", s.quality);
    s.renderScale = static_cast<float>(jnum(*g, "renderScale", s.renderScale));
    s.diagnostics = jbool(*g, "diagnostics", s.diagnostics);
    s.autoQualityCap = jstr(*g, "autoCap", s.autoQualityCap);
    s.autoQualityFps = static_cast<float>(jnum(*g, "autoCapFps", s.autoQualityFps));
    s.autoQualityGpu = jstr(*g, "autoCapGpu", s.autoQualityGpu);
  }
  if (const Json* a = jobj(j, "matchAudio")) {
    s.ambienceVolume = static_cast<float>(jnum(*a, "ambience", s.ambienceVolume));
    s.crowdVolume = static_cast<float>(jnum(*a, "crowd", s.crowdVolume));
    s.narrationVolume = static_cast<float>(jnum(*a, "narration", s.narrationVolume));
  }
  if (const Json* c = jobj(j, "camera")) {
    s.cameraStyle = jint(*c, "style", s.cameraStyle);
    s.cameraHeight = static_cast<float>(jnum(*c, "height", s.cameraHeight));
    s.cameraZoom = static_cast<float>(jnum(*c, "zoom", s.cameraZoom));
    s.cameraSpeed = static_cast<float>(jnum(*c, "speed", s.cameraSpeed));
  }
  if (const Json* h = jobj(j, "hud")) s.hud = hudFromJson(*h, s.hud);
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
  int fromVersion = jint(uj, "schemaVersion", 0);
  MigrationResult mr = migrateSettings(uj);
  if (mr == MigrationResult::TooNew) {
    if (warning) *warning = "Configurações criadas por uma versão mais nova do jogo; usando valores compatíveis.";
  }
  Settings s = settingsFromJson(uj, defaults);
  if (mr == MigrationResult::Migrated) {
    // keep the old file next to the new one, then store the upgraded document
    backupBeforeMigration(userFile, fromVersion);
    std::string serr;
    saveSettings(paths, s, &serr);
  }
  return s;
}

bool saveSettings(const AppPaths& paths, const Settings& s, std::string* err) {
  return saveJsonFile(paths.saves / "settings.json", settingsToJson(s), err);
}

}  // namespace rsf
