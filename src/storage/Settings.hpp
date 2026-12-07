#pragma once
#include <string>

#include "core/Json.hpp"
#include "core/Paths.hpp"

namespace rsf {

enum class WindowMode { Windowed, Borderless, Fullscreen };
enum class HintStyle { Auto, Keyboard, Gamepad };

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
  // Match preferences (stored now, used by the match engine in Etapa 2)
  int halfLengthMinutes = 5;
  int difficulty = 2;  // 0..4
  std::string weather = "clear";
  std::string timeOfDay = "night";

  void clamp();
};

const char* windowModeKey(WindowMode m);
const char* windowModeLabel(WindowMode m);
const char* hintStyleLabel(HintStyle h);
const char* difficultyLabel(int d);
const char* weatherLabel(const std::string& key);
const char* timeOfDayLabel(const std::string& key);

Json settingsToJson(const Settings& s);
// Reads known fields over `base` (unknown or invalid values keep the base value).
Settings settingsFromJson(const Json& j, const Settings& base);

// Loads config/default_settings.json, then saves/settings.json on top of it.
// Problems are reported in `warning` and never prevent the game from starting.
Settings loadSettings(const AppPaths& paths, std::string* warning);
bool saveSettings(const AppPaths& paths, const Settings& s, std::string* err);

}  // namespace rsf
