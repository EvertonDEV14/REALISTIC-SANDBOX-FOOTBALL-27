#pragma once
#include <array>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "match/Ball.hpp"
#include "match/MatchEvents.hpp"
#include "match/MatchPlayer.hpp"
#include "players/Appearance.hpp"
#include "raylib.h"
#include "render/Atmosphere.hpp"
#include "render/BallModel.hpp"
#include "render/BootModels.hpp"
#include "render/Ceremony.hpp"
#include "render/CeremonyRenderer.hpp"
#include "render/CrowdMood.hpp"
#include "render/CrowdRenderer.hpp"
#include "render/DepthOfField.hpp"
#include "render/GoalNet.hpp"
#include "render/GroundShadows.hpp"
#include "render/PitchRenderer.hpp"
#include "render/PlayerModel.hpp"
#include "render/Quality.hpp"
#include "render/SceneText.hpp"
#include "render/Shaders.hpp"
#include "render/StadiumModel.hpp"
#include "teams/Kit.hpp"

namespace rsf::render {

inline constexpr int kScenePlayers = 22;
inline constexpr int kSceneOfficials = 3;
inline constexpr int kSceneFigures = kScenePlayers + kSceneOfficials;
// The extras of a title ceremony (official Etapa 3, item 5), indexed after
// the players and the officials: two authorities of the competition, then
// the staff of each club (its coach and the coach's assistant; the
// champion's walk up for their medals and stand in the team photo).
inline constexpr int kSceneExtras = 6;
inline constexpr int kExtraAuthority = 0;  // + 0..1
inline constexpr int kExtraStaff = 2;      // + 2 * side + 0..1 (0 the coach, 1 the assistant)
inline constexpr int kSceneCast = kSceneFigures + kSceneExtras;
static_assert(kSceneCast <= kCeremonyCast, "CeremonyFrame::medal has room for every figure");

// One person on the pitch as the renderer needs it.
struct SceneFigure {
  Kit kit;
  Appearance look;
  int number = 0;
  int heightCm = 180;
  FigureRole role = FigureRole::Outfield;
  std::string seedKey;
  BootSpec boots;  // imported boots (model empty = built-in boots)
  // The foot he kicks with (a player's preferred foot); unset: drawn from
  // the seed key (officials).
  std::optional<bool> rightFooted;
  PersonFacts facts;  // what is known of him that shows in his body
};

// Everything the 3D scene of a match is built from (prepared by the match
// screen from the clubs, the stadium, the settings and the quality level).
struct SceneSetup {
  std::array<SceneFigure, kScenePlayers> players;
  std::array<SceneFigure, kSceneOfficials> officials;
  // A match that may decide a title (a final, a league's last round): the
  // podium, the trophy and the effects of the ceremony, and its extras
  // (built only then: ceremony.on).
  CeremonySetup ceremony;
  std::array<SceneFigure, kSceneExtras> extras;
  StadiumSpec stadium;
  BoardContent boards;
  PitchLook pitch;
  WeatherSetup weather;
  CrowdSetup crowd;
  BallLook ball;
  Quality quality = Quality::Medium;
  std::string fontFile;   // TTF for boards, banners and shirt numbers
  std::string grassTexture;  // turf detail of the pitch (assets/textures/grass_detail.jpg)
  std::string savesRoot;  // resolves imported faces
  Color netColor{255, 255, 255, 255};
  match::NetTension netTension = match::NetTension::Loose;  // Configurações > Partida
  Rgb homeColor{30, 60, 160}, awayColor{200, 40, 40};
};

// State of one rendered frame (interpolated from the simulation, or from a
// presentation such as the walk-out).
struct SceneFrame {
  std::array<match::Body, kScenePlayers> players{};
  std::array<bool, kScenePlayers> active{};
  std::array<match::Body, kSceneOfficials> officials{};
  bool officialsVisible = true;
  // the extras of the title ceremony (SceneSetup::extras) and what of the
  // ceremony is on show
  std::array<match::Body, kSceneExtras> extras{};
  std::array<bool, kSceneExtras> extrasActive{};
  CeremonyFrame ceremony;
  match::BallState ball;
  bool ballVisible = true;
  int controlled = -1;      // human player (ground ring)
  int controlledTeam = 0;
  int passTarget = -1;      // teammate that would receive the pass (pulsing ring)
  bool showAim = false;     // aim arrow while a kick is charged
  Vector2 aimPoint{0.0f, 0.0f};
  float power = 0.0f;       // 0..1
  // A free kick the human is aiming: the kick as it would go without its
  // error (drawn only for its first part: the line it starts on, over or
  // round the wall) and the point aimed at on the goal.
  bool freeKickAim = false;
  int aimPathCount = 0;
  std::array<Vector3, 100> aimPath{};
  Vector3 aimGoal{0.0f, 0.0f, 0.0f};
  // A penalty the human takes: the circle on the grass round the ball (its
  // radius and colour from its size, see HumanController) and the point
  // aimed at on the goal.
  bool penaltyRing = false;
  float penaltyRingRadius = 1.0f;
  Color penaltyRingColor{255, 140, 40, 230};
  bool penaltyAim = false;
  Vector3 penaltyAimPoint{0.0f, 0.0f, 0.0f};
  bool tunnelGateOpen = false;
  float wear = 0.0f;        // pitch wear 0..1
  float time = 0.0f;        // presentation clock (animation, flags, boards)
  // The moment of the match on show (Match::simTime(); in a replay the one
  // shown again), below 0 where there is none, and whether a replay may come
  // back to it (the ball in play, a kick being taken; not a celebration).
  float moment = -1.0f;
  bool mayReturn = false;
};

// The people on their feet around player `i` of a frame (AnimState::near):
// one knocked down falls by physics, which does not go through them.
void peopleNear(const SceneFrame& f, int i, AnimState& s);

struct SceneStats {
  size_t triangles = 0;
  size_t shadowTriangles = 0;  // figures drawn into the shadow texture (all lights)
  size_t spectators = 0;
  std::array<size_t, kCrowdLevels> spectatorsByLevel{};  // drawn in the last frame: near, middle, far (instanced crowd)
  size_t flags = 0;
  std::array<int, kFigureLods> figures{};  // the people on the pitch by level of detail: full, middle, light
  int shadowLights = 0;
  bool instancedCrowd = false;
  bool degradedShaders = false;
  int renderWidth = 0, renderHeight = 0;
  bool dofDrawn = false;  // the last frame went through the depth of field
  int ceremonyParticles = 0;  // confetti, sparks, smoke drawn in the last frame (a final)
};

// The clip planes the match scene is drawn with.
inline constexpr float kSceneNear = 0.25f;
inline constexpr float kSceneFar = 1600.0f;

// The 3D match scene: owns every renderer of the match and draws a frame.
class MatchScene {
 public:
  bool init(const SceneSetup& setup, std::string* warning);
  void shutdown();
  bool ready() const { return ready_; }

  // Substitution: the figure of player slot i changes.
  void setPlayerFigure(int i, const SceneFigure& f);
  // Nets wake up at once when the ball hits them (Net / OuterNet events).
  void onEvent(const match::MatchEvent& e);
  void update(const SceneFrame& frame, const CrowdMood& mood, float dt);
  // A replay shows another moment than the match's. `cut`: what the next
  // update (of `dt` seconds) draws, 0 the match itself, as it goes, another
  // number at every cut of a replay. At a cut nobody goes on from the pose of
  // the last picture: everybody is in the first one of that moment as he was
  // in the match, in the same stride and with the same foot (from the poses
  // kept of the last seconds and the frames since: `earlier` fills the one so
  // many seconds before the moment shown, false when it is not known). Back
  // at the match everybody goes on from the pose in which it was left.
  using Earlier = std::function<bool(float secs, SceneFrame& frame)>;
  void showMoment(int cut, float dt, const Earlier& earlier);
  // Draws the whole world to the screen (renderScale < 1 renders to a
  // smaller texture first). Must be called between BeginDrawing and the 2D canvas.
  // `dof` (a cinematic shot): the subject sharp, the rest out of focus, when
  // the graphics level allows it (QualityProfile::dof).
  void render(const Camera3D& cam, const SceneFrame& frame, const CrowdMood& mood,
              const std::array<bool, kSectionCount>& visible, float renderScale, const DofParams* dof = nullptr);
  // The depth of field can be drawn on this computer at this level.
  bool dofAvailable() const { return dof_.available(); }
  // Draws the whole world into `target` instead of the screen (the 3D
  // previews of the club and stadium editors). Outside the 2D canvas too.
  void renderInto(RenderTexture2D& target, const Camera3D& cam, const SceneFrame& frame, const CrowdMood& mood,
                  const std::array<bool, kSectionCount>& visible);

  // The flight of a free kick as its aim line draws it: the path (`n`
  // points along it) smoothed through its points, up to `shown` metres
  // along the pitch from the ball: one continuous line, no gaps in it.
  static std::vector<Vector3> flightLine(const Vector3* path, int n, float shown);

  const StadiumModel& stadium() const { return stadium_; }
  const PitchRenderer& pitch() const { return pitch_; }
  const QualityProfile& profile() const { return profile_; }
  const SceneStats& stats() const { return stats_; }
  const CeremonyRenderer& ceremony() const { return ceremony_; }
  // Where figure i (a player, an official or an extra) is drawn this frame:
  // its pose, false when it is not on show.
  const Pose* pose(int i) const {
    return i >= 0 && i < kSceneCast && drawn_[static_cast<size_t>(i)] ? &poses_[static_cast<size_t>(i)] : nullptr;
  }
  bool floodlightsOn() const { return atmo_.floodlightsOn(); }
  const WeatherSetup& weather() const { return atmo_.weather(); }

 private:
  void buildFigure(int slot, const SceneFigure& f);
  // The poses of the people of the frame, `dt` seconds after the last ones
  // (only of those `who` has true).
  void poseFigures(const SceneFrame& f, float dt, const std::array<bool, kSceneCast>& who);
  // Keeps how everybody was moving at this moment, now and then (showMoment).
  void keep(const SceneFrame& f);
  void drawScene(const Camera3D& cam, const SceneFrame& frame, const CrowdMood& mood,
                 const std::array<bool, kSectionCount>& visible);
  void drawDecals(const SceneFrame& frame, const Camera3D& cam) const;
  // The free kick being aimed: its direction on the grass, the first part of
  // its flight (one continuous line, flightLine) and the point aimed at on
  // the goal.
  void drawFreeKickAim(const SceneFrame& frame, const Camera3D& cam) const;
  // A ring and a dot facing the camera at `p` (the point aimed at on a goal).
  void drawGoalReticle(const Camera3D& cam, Vector3 p, Color col) const;
  void renderShadows(const SceneFrame& frame, const Environment& env);
  // The ball as drawn: in the hands of the player holding it (the point
  // between his hands from the pose), otherwise where the match puts it.
  match::BallState drawnBall(const SceneFrame& frame) const;
  // Level of detail of each figure from its height on screen.
  void chooseLods(const Camera3D& cam, int viewportHeight);
  // The body of figure i of the frame (players, officials, extras).
  static const match::Body& bodyOf(const SceneFrame& f, int i);

  bool ready_ = false;
  SceneSetup setup_;
  QualityProfile profile_;
  ShaderLib lib_;
  PlayerModel model_;
  PitchRenderer pitch_;
  std::array<GoalNet, 2> nets_;
  BallModel ball_;
  StadiumModel stadium_;
  CrowdRenderer crowd_;
  Atmosphere atmo_;
  GroundShadows shadows_;
  SceneFont font_;
  BootModels boots_;
  CeremonyRenderer ceremony_;
  bool extrasBuilt_ = false;
  std::array<int, kSceneCast> bootFit_{};
  std::vector<std::pair<std::string, Texture2D>> kitTextures_;  // by absolute path
  std::array<FigureStyle, kSceneCast> styles_{};
  std::array<AnimState, kSceneCast> anim_{};
  std::array<uint16_t, kSceneCast> placed_{};  // (CeremonyFrame::placed, the last seen)
  int cut_ = 0;                                // what the pictures show (showMoment)
  std::vector<AnimState> left_;                // the match's own, while a replay is on
  // The players and the officials at the last moments a replay may go back
  // to, every kKeepEvery seconds of them (a ring; as far as a goal's goes).
  static constexpr float kKeepEvery = 0.25f;
  static constexpr size_t kKeep = 34;
  struct Kept {
    float moment = -1.0f;
    std::vector<AnimState> anim;
  };
  std::vector<Kept> kept_;
  size_t keepAt_ = 0;  // where the next one goes (the oldest makes room for it)
  std::array<Pose, kSceneCast> poses_{};
  std::array<bool, kSceneCast> drawn_{};
  std::array<int, kSceneCast> lod_{};
  Texture2D ringTex_{};
  Texture2D arrowTex_{};
  Texture2D blobTex_{};
  Texture2D dotTex_{};   // round dot with a soft edge (free-kick trajectory)
  RenderTexture2D sceneRt_{};
  DepthOfField dof_;
  std::array<bool, kSectionCount> lastVisible_{};
  Vector3 lastCamPos_{0.0f, 30.0f, 60.0f};
  int viewW_ = 1280, viewH_ = 720;  // the viewport being drawn (crowd levels of detail)
  int frameCounter_ = 0;
  float time_ = 0.0f;
  float lastDt_ = 0.016f;
  SceneStats stats_;
};

}  // namespace rsf::render
