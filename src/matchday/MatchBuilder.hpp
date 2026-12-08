#pragma once
#include <array>
#include <string>

#include "core/Paths.hpp"
#include "leagues/Database.hpp"
#include "match/Match.hpp"
#include "quickmatch/MatchSetup.hpp"
#include "render/MatchScene.hpp"
#include "render/Quality.hpp"
#include "storage/Settings.hpp"

namespace rsf::matchday {

// Sounds of a match that come from the clubs and the stadium (absolute
// paths, empty = built-in procedural sounds).
struct MatchSounds {
  std::string homeChant, awayChant;
  std::string homeGoal, awayGoal;
  std::string homeAnthem;
  std::string stadiumAmbience;
};

// Everything needed to play a match, resolved from the database, the
// choices of the pre-match screens and the settings.
struct MatchBundle {
  match::MatchConfig config;
  render::SceneSetup scene;
  std::array<std::string, 2> clubIds;
  std::array<std::string, 2> names, shortNames;
  std::array<Rgb, 2> colors;           // HUD colours (from the kits worn)
  std::array<Rgb, 2> textColors;
  std::array<int, 2> starPlayer{0, 0}; // starter slot of the "jogador em destaque"
  std::string competition;             // "Amistoso" or the league
  std::string stadiumName;
  std::string stadiumCity;
  MatchSounds sounds;
  render::Quality quality = render::Quality::Medium;
  std::string qualityNote;             // why this level was chosen
  float renderScale = 1.0f;
};

// Graphics level to use: the setting, or the automatic recommendation for
// this computer ("auto" never picks Ultra on hardware without headroom).
render::Quality resolveQuality(const Settings& s, std::string* note);

MatchBundle buildMatch(const Database& db, const MatchSetup& setup, const Settings& prefs, const AppPaths& paths);

}  // namespace rsf::matchday
