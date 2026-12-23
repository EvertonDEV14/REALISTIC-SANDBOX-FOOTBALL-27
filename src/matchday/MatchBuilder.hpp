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
  std::string stage;                   // which match of it: "Final", "Rodada 12" (empty: a friendly)
  std::string competitionId;           // the league's id, or kFriendlyCompetitionId (the replays' transition shows its logo)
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
// 3D figure of a player wearing `kit` (goalkeepers get the keeper's gloves).
render::SceneFigure figureFor(const Player& p, const Kit& kit, bool keeper);
// What is written on the stage of the title ceremony besides CAMPEÕES: the
// competition's name and, on the plate under it, what decided the title:
// "Final" for a final or one of its legs, the season for a league won on
// one of its matchdays (it leaves the name it ends: "Liga X 2026/27").
struct StageWords {
  std::string title, stage;
};
StageWords stageWords(const MatchContext& ctx);
// The title ceremony of a match that may decide a title (a final, a
// league's last matchday): the stage, the trophy and the competition's
// colours and name, its two authorities and each club's coach and assistant
// (official Etapa 3, item 5). Nothing for any other match.
void fillCeremony(render::SceneSetup& sc, const MatchContext& ctx, const Club& home, const Club& away, uint64_t seed);

// The venue of a match: stadium (null = default venue for 30.000), pitch,
// LED boards and the supporters of both clubs (the kits worn give the fans'
// fallback colours). Used by buildMatch and by the 3D previews of the club
// and stadium editors, so the editors show exactly what the match draws.
// `ads` (optional) gives the LED board ads of the competition, stadium and
// home club (null = the built-in default list).
void fillVenue(render::SceneSetup& sc, const Stadium* st, const Club& home, const Kit& homeKit, const Club& away,
               const Kit& awayKit, const std::string& competition, const AppPaths& paths, const AdCatalog* ads = nullptr,
               const std::string& competitionId = kFriendlyCompetitionId);
// The LED board slots of a match (see resolveAds), pictures as absolute paths.
render::BoardContent boardsFor(const AdCatalog* ads, const AdMatch& match, const AppPaths& paths);
// Supporters of one club as the crowd renderer needs them. With `paths`,
// banner pictures become absolute paths (a missing file is dropped, so its
// banner keeps only its text); without, pictures are left out. Banners with
// neither text nor picture are skipped (none left: the renderer makes them
// from the club name).
render::CrowdSide crowdSideFor(const Club& c, const Kit& kitWorn, const AppPaths* paths = nullptr);
// Venue scene of the editors' 3D previews: `home` at `st` (null = default
// venue), visiting fans in neutral colours, afternoon or night light, the
// graphics level of the settings (at most Alta: the preview shares the
// screen with the editor).
// The boards show the ads of the club's league, the stadium and the club.
render::SceneSetup venuePreviewScene(const Stadium* st, const Club& home, bool night, render::Quality quality,
                                     const AppPaths& paths, const AdCatalog* ads = nullptr);

// Ball and boots from the equipment library: the chosen match ball, and for
// every player the boots picked in the player editor, else the default boots.
// Returns notes about designs whose files are missing.
std::vector<std::string> applyEquipment(MatchBundle& b, const EquipmentLibrary& eq, const AppPaths& paths);
// Boots of one player (his own design, else the default boots, else the
// colour of his look): sets look.bootColor and returns the imported model to
// fit (empty model = built-in boots). `missing` = the model file is gone.
render::BootSpec bootsFor(Appearance& look, const EquipmentLibrary& eq, const AppPaths& paths, bool* missing);
// System sounds imported in the media library: whistle, goal effect, and the
// crowd ambience when the stadium has none of its own.
void applySystemSounds(MatchBundle& b, const MediaLibrary& media);

}  // namespace rsf::matchday
