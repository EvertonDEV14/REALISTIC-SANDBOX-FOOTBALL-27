#pragma once
#include <functional>
#include <string>

#include "raylib.h"
#include "storage/Settings.hpp"
#include "ui/Ui.hpp"

namespace rsf::matchday {

// Receives every option with its id, title and help text (the settings
// screen shows the help of the focused option).
using DescribeFn = std::function<void(WidgetId id, const char* title, const char* help)>;

// Camera and HUD options in two columns, edited in place. Used by the pause
// menu of a match (applied live) and by Configurações > Câmera e HUD.
// Returns true when a value changed.
bool viewOptions(Settings& s, Rectangle area, const DescribeFn& describe = {});

// HUD rectangles in canvas coordinates (1920 x 1080), computed exactly as the
// match HUD lays them out for these preferences.
struct HudLayout {
  bool scoreboard = false, radar = false, playerPanel = false, opponentPanel = false, powerBar = false, messages = false;
  Rectangle score{}, radarBox{}, player{}, playerCrest{}, opponent{}, opponentCrest{}, power{}, message{};
};
HudLayout hudLayout(const HudPrefs& hud);
// Scoreboard box (clock, team names, score) and the area under it where the
// goal card and the referee notes open (also when the scoreboard is hidden).
// Shared by the match HUD and its preview.
Rectangle hudScoreboardBox(const HudPrefs& hud);
Rectangle hudEventArea(const HudPrefs& hud);
// Width of the bottom player panels (number, name, position and stamina).
float hudPlayerPanelWidth(const HudPrefs& hud);
// Names of HUD elements that cover each other ("Placar e radar"), empty when none.
std::string hudOverlaps(const HudLayout& l);

// Miniature of the match screen with the enabled HUD elements where the
// match draws them, at the chosen size and opacity.
void drawHudPreview(const HudPrefs& hud, Rectangle r);

}  // namespace rsf::matchday
