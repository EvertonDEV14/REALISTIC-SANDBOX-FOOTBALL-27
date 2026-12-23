#pragma once
// Draws what a final shows besides the people (render/Ceremony.hpp): the
// stage of its ceremony (render/PodiumModel), the trophy's pedestal, the
// trophy, the medals, and the particles of the presentation and of the title
// ceremony.
#include <cstdint>
#include <vector>

#include "raylib.h"
#include "render/Ceremony.hpp"
#include "render/CeremonyStage.hpp"
#include "render/PodiumModel.hpp"
#include "render/Quality.hpp"
#include "render/Shaders.hpp"
#include "render/TrophyModel.hpp"

namespace rsf::render {

class GroundShadows;
class SceneFont;
class StadiumModel;
struct Pose;

class CeremonyRenderer {
 public:
  CeremonyRenderer() = default;
  CeremonyRenderer(const CeremonyRenderer&) = delete;
  CeremonyRenderer& operator=(const CeremonyRenderer&) = delete;
  ~CeremonyRenderer() { shutdown(); }

  // Builds the stage (the competition's name painted on it with `font`), the
  // pedestal, the trophy and the medal; sets up as many confetti flakes,
  // sparks, smoke puffs and paper scraps as the graphics level allows, and
  // the spots in the stands (`stadium`) they come from. Nothing when the
  // setup is off.
  void init(const CeremonySetup& setup, const SceneFont& font, const StadiumModel& stadium, Quality q, uint32_t seed);
  void shutdown();
  bool ready() const { return ready_; }

  // Once a frame, before drawing: the trophy's ribbons as `f` has them.
  void prepare(const CeremonyFrame& f);
  // The stage, the pedestal, the trophy (on the pedestal or between the
  // hands of its holder) and the medals; `poses` / `drawn`: the scene's
  // figures; `shadows`: the ground shadows, which fall on the stage too
  // (null: none); `lamps`: how much the stage's own lamps light it (0..1).
  void drawOpaque(const ShaderLib& lib, const CeremonyFrame& f, const Pose* poses, const bool* drawn, int count, const GroundShadows* shadows,
                  float lamps) const;
  // The shadows of the stage, the pedestal and the trophy in the ground
  // shadow texture (see GroundShadows::render).
  void drawShadows(const ShaderLib& lib, const CeremonyFrame& f, const Pose* poses, const bool* drawn, int count, const Matrix& flatten) const;
  // After the opaque world: the beams of the stage's lamps, the confetti,
  // the paper, the smoke, the flares, the fireworks and the flashes.
  void drawEffects(const Camera3D& cam, const CeremonyFrame& f, float time, float lamps) const;
  size_t triangles(const CeremonyFrame& f) const;
  int particlesDrawn() const { return particlesDrawn_; }  // in the last frame
  int confettiCount() const { return static_cast<int>(flakes_.size()); }

  // The trophy: its height and its grip (TrophyModel), and where it stands
  // in the hands of a figure (the foot of the trophy).
  float trophyHeight() const { return trophy_.ready() ? trophy_.height() : 0.5f; }
  Vector2 trophyGrip() const { return trophy_.grip(); }
  const TrophyModel& trophy() const { return trophy_; }
  Vector3 trophyInHands(const Pose& holder, float lift) const;
  // A confetti flake `age` seconds after the cannons fired: where it is and
  // whether it has come to rest on the grass or on the podium (the tests).
  Vector3 flakeAt(int i, float age, bool* landed = nullptr) const;

 private:
  struct Flake {
    Vector3 o{}, v0{};        // where it is fired from, how
    float tau = 0.3f;         // drag: the time it takes to lose its launch speed
    float fall = 0.9f;        // speed it comes down at, fluttering
    float delay = 0.0f;       // after the first salvo
    float swayA = 0.2f, swayW = 2.0f, swayPh = 0.0f;
    Vector3 axis{1, 0, 0}, p1{0, 1, 0}, p2{0, 0, 1};  // tumbling: round `axis`
    float spin = 6.0f, spinPh = 0.0f;
    float land = 1e9f;        // seconds after launch it comes to rest
    Vector3 landAt{};
    bool rests = false;       // (found where it lands)
    float restYaw = 0.0f;
    float w = 0.03f, h = 0.02f;
    uint8_t color = 0;        // 0..2 the champions' colours, 3 gold, 4 silver
  };
  static Vector3 flakePath(const Flake& f, float t);
  struct Burst {
    Vector3 from{}, at{};     // the rocket's start and where it bursts
    float t0 = 0.0f;          // the rocket goes up
    float rise = 1.1f;
    int sparks = 60;
    float speed = 12.0f;
    uint8_t color = 0;
    uint32_t seed = 1;
  };
  struct Spot {
    Vector3 at{};
    Vector3 out{0, 0, 1};     // towards the pitch
    int side = 0;
    bool flare = true;        // a flare (bright red); else a smoke pot in the club's colours
  };
  struct Scrap {
    Vector3 o{}, v{};
    float period = 6.0f, phase = 0.0f;
    float swayA = 0.15f, swayW = 2.0f;
    float spin = 5.0f;
    Vector3 axis{1, 0, 0}, p1{0, 1, 0}, p2{0, 0, 1};
    int side = 0;
    uint8_t color = 0;
  };

  // Where the trophy stands this frame (its foot) and how it is turned; false: nowhere.
  bool trophyPlace(const CeremonyFrame& f, const Pose* poses, const bool* drawn, int count, Vector3* at, float* yawDeg) const;
  void drawPedestal(const ShaderLib& lib, const CeremonyFrame& f) const;

  void buildPedestal(const CeremonySetup& s, const SceneFont& font);
  void buildMedal(const CeremonySetup& s);
  void makeFlakes(int n, uint32_t seed);
  void makeBursts(int n, const StadiumModel& stadium, uint32_t seed);
  void makeSpots(const StadiumModel& stadium, int perSide, uint32_t seed);
  void makeScraps(int n, const StadiumModel& stadium, uint32_t seed);
  void drawFlakes(const Camera3D& cam, const CeremonyFrame& f) const;
  void drawScraps(const Camera3D& cam, const CeremonyFrame& f) const;
  void drawSmoke(const Camera3D& cam, const CeremonyFrame& f, float time) const;
  void drawSparks(const Camera3D& cam, const CeremonyFrame& f, float time) const;
  void drawGlints(const Camera3D& cam, const CeremonyFrame& f) const;

  bool ready_ = false;
  CeremonySetup setup_;
  TrophyModel trophy_;
  CeremonyPalette palette_;
  PodiumModel podium_;
  Mesh medal_{};
  // the pedestal and the dais: enamel, stone and gold (metal shader), their
  // rings of light and what is printed on the pedestal (lit shader)
  Mesh pedestal_{}, pedestalLight_{}, pedestalPrint_{}, dais_{}, daisLight_{};
  Texture2D printTex_{}, contactTex_{};
  Texture2D dotTex_{}, smokeTex_{}, starTex_{};
  Material material_{};
  bool materialOk_ = false;
  size_t pedestalTris_ = 0, daisTris_ = 0;
  std::vector<Flake> flakes_;
  std::vector<Burst> bursts_;
  std::vector<Spot> spots_;
  std::vector<Scrap> scraps_;
  int smokePuffs_ = 12;  // puffs alive per smoke pot
  mutable int particlesDrawn_ = 0;
};

}  // namespace rsf::render
