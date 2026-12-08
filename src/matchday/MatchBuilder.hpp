#pragma once
#include <array>
#include <string>
#include <vector>

#include "core/Paths.hpp"
#include "equipment/Equipment.hpp"
#include "imports/MediaLibrary.hpp"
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
  // System sounds from the media library (empty = synthesized).
  std::string whistle, goalEffect;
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
  bool autoQuality = false;            // level chosen automatically (may be lowered after measuring)
  std::string gpuRenderer;             // video card the match runs on
  float renderScale = 1.0f;
};

// Graphics level to use: the setting, or the automatic recommendation for
// this computer ("auto" never picks Ultra on hardware without headroom, and
// respects the limit set after a match ran below the target frame rate).
render::Quality resolveQuality(const Settings& s, const render::GpuInfo& gpu, std::string* note);
render::Quality resolveQuality(const Settings& s, std::string* note);  // detects the GPU (needs the window)
// The performance limit applies only on the video card it was measured on.
bool autoCapApplies(const Settings& s, const render::GpuInfo& gpu);

MatchBundle buildMatch(const Database& db, const MatchSetup& setup, const Settings& prefs, const AppPaths& paths);

// Ball and boots from the equipment library: the chosen match ball, and for
// every player the boots picked in the player editor, else the default boots.
// Returns notes about designs whose files are missing.
std::vector<std::string> applyEquipment(MatchBundle& b, const EquipmentLibrary& eq, const AppPaths& paths);
// System sounds imported in the media library: whistle, goal effect, and the
// crowd ambience when the stadium has none of its own.
void applySystemSounds(MatchBundle& b, const MediaLibrary& media);

}  // namespace rsf::matchday
