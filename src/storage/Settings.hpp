#pragma once
#include <string>

#include "controls/Bindings.hpp"
#include "core/Json.hpp"
#include "core/Paths.hpp"

namespace rsf {

enum class WindowMode { Windowed, Borderless, Fullscreen };
enum class HintStyle { Auto, Keyboard, Gamepad };

// Match HUD options (Configurações > HUD).
struct HudPrefs {
  bool scoreboard = true;     // clock, score and competition
  bool radar = true;
  bool playerPanel = true;    // controlled player: miniface, number, name, position, stamina
  bool opponentPanel = true;  // nearest opponent
  bool powerBar = true;
  bool passIndicator = true;  // receiver ring and aim arrow
  bool playerName = true;     // name over the controlled player
  bool messages = true;       // goal card, substitution cards, referee notes
  bool penaltyAim = true;     // the aim on the goal at the player's penalty (off: aimed without seeing it)
  float scale = 1.0f;         // 0.75 .. 1.3
  float opacity = 0.92f;      // 0.3 .. 1
  int scorePos = 0;           // 0 top left, 1 top centre, 2 top right
  int radarPos = 0;           // 0 bottom centre, 1 bottom left, 2 bottom right, 3 top right
};

struct Settings {
  // Display
  WindowMode windowMode = WindowMode::Windowed;
  int windowWidth = 1600;
  int windowHeight = 900;
  bool vsync = true;
  int fpsLimit = 60;  // 0 = unlimited
  bool showFps = false;
  bool reduceMotion = false;
  // Audio (0..1)
  float masterVolume = 0.8f;
  float musicVolume = 0.6f;
  float effectsVolume = 0.8f;
  bool muteWhenUnfocused = true;
  // Controls
  HintStyle hints = HintStyle::Auto;
  // Match preferences
  int halfLengthMinutes = 5;
  int difficulty = 2;  // 0..4
  std::string weather = "clear";   // clear | cloudy | rain
  std::string timeOfDay = "night"; // day | afternoon | evening | night
  bool offside = true;
  std::string introLength = "normal";  // off | short | normal | long
  std::string netTension = "loose";    // firm | loose: how the goal nets are hung
  // The cinematic scenes of the stoppages (matchday/Cinematics): full (cards,
  // goals, missed chances, the preparation of set pieces), essential (cards,
  // goals, decisive misses and penalties) or off; and the replays: all
  // (goals and the fouls that drew a card), goals or off.
  std::string cinematics = "full";  // full | essential | off
  std::string replays = "all";      // all | goals | off
  // The extended scenes (item 6.5 of the official Etapa 3): the scenes
  // shown in full, with more of the moment (the beaten side after a goal,
  // more replay angles, the penalty's foul again, the box before a corner,
  // the wall from the goal, the whole walk-out of a final), in the moments
  // that matter, always, or never. Missing in older files: "important".
  std::string extendedScenes = "important";  // off | important | always

  // Graphics of the match (schema 2)
  std::string quality = "auto";  // auto | minimal | low | medium | high | ultra
  float renderScale = 1.0f;      // internal resolution of the 3D scene (0.5 .. 1)
  bool diagnostics = false;      // performance overlay in matches (F3)
  // Automatic quality fallback: when a match with the automatic level ran
  // clearly below the target frame rate, the next matches on the same video
  // card use at most the level below ("" = no limit). Cleared in
  // Configurações > Gráficos.
  std::string autoQualityCap;
  float autoQualityFps = 0.0f;   // average frame rate measured when the limit was set
  std::string autoQualityGpu;    // video card the measurement was made on
  // Extra volumes (schema 2), 0..1
  float ambienceVolume = 0.8f;
  float crowdVolume = 0.85f;
  float narrationVolume = 0.8f;  // reserved: the game has no narration yet
  // Camera (schema 2)
  int cameraStyle = 0;  // 0 transmissão, 1 alta, 2 próxima
  float cameraHeight = 0.5f, cameraZoom = 0.5f, cameraSpeed = 0.5f;
  HudPrefs hud;
  // Keyboard and mouse bindings of the match (schema 2)
  controls::ControlMap bindings = controls::defaultControls();

  void clamp();
};

const char* windowModeKey(WindowMode m);
const char* windowModeLabel(WindowMode m);
const char* hintStyleLabel(HintStyle h);
const char* difficultyLabel(int d);
const char* weatherLabel(const std::string& key);
const char* timeOfDayLabel(const std::string& key);
const char* introLengthLabel(const std::string& key);
const char* netTensionLabel(const std::string& key);  // "Firme" / "Solta"
const char* cinematicsLabel(const std::string& key);  // "Completas" / "Essenciais" / "Desligadas"
const char* replaysLabel(const std::string& key);     // "Gols e faltas" / "Só gols" / "Desligados"
const char* extendedScenesLabel(const std::string& key);  // "Nos momentos importantes" / "Sempre" / "Desligadas"
float introSeconds(const std::string& key);  // 0 = no presentation
// The length of a match's presentation: the setting's, or the long one (the
// whole walk-out) when the extended scenes ask for it: always, or in a big
// match (a final, a title at stake) in the moments that matter. Never when
// the presentation is off.
float introSecondsFor(const Settings& s, bool bigMatch);

Json settingsToJson(const Settings& s);
// Reads known fields over `base` (unknown or invalid values keep the base value).
Settings settingsFromJson(const Json& j, const Settings& base);

// Loads config/default_settings.json, then saves/settings.json on top of it.
// Problems are reported in `warning` and never prevent the game from starting.
Settings loadSettings(const AppPaths& paths, std::string* warning);
bool saveSettings(const AppPaths& paths, const Settings& s, std::string* err);

}  // namespace rsf
