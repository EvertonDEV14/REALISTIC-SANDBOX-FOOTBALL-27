#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "core/Color.hpp"
#include "raylib.h"
#include "render/CrowdMood.hpp"
#include "render/Gfx.hpp"
#include "render/SceneText.hpp"
#include "render/Shaders.hpp"
#include "render/StadiumModel.hpp"

namespace rsf::render {

struct CrowdBanner {
  std::string text;
  Rgb background{20, 40, 120};
  Rgb color{255, 255, 255};
  std::string image;  // picture file (absolute UTF-8 path); "" = text only
};

// One cell of the banners texture: a banner and the size of the cloth it
// hangs on (metres), so its picture keeps its proportions in 3D.
struct BannerCell {
  CrowdBanner banner;
  float width = 8.0f, height = 1.0f;
};
inline constexpr int kBannerCellPixels = 512, kBannerCellHeightPixels = 64;

// The banners texture, one 512×64 cell per banner from the top (the height
// padded to a power of two by repeating the last row). A text
// banner: its background, a stripe near each edge and the text. A picture
// alone is the whole banner: shown entire and undistorted, centred, with
// bands of the background colour. Picture and text: the stripes, the
// picture as a logo at the left and the text beside it. A picture that
// cannot be read leaves the text (or the plain cloth). Pictures are decoded
// once per file. Needs no GPU; the text needs a loaded font.
Image paintBannerAtlas(const std::vector<BannerCell>& cells, const SceneFont& font);

// Supporters of one club (from the club's match-day identity).
struct CrowdSide {
  std::string name;
  Rgb colorA{200, 30, 40}, colorB{255, 255, 255};
  float clubShare = 0.7f;  // fans wearing the club colours
  float flags = 0.035f;    // fans waving flags
  int flagPattern = 0;     // 0 vertical, 1 horizontal, 2 diagonal, 3 quarters, 4 cross
  std::vector<CrowdBanner> banners;  // empty = generated from the name
};

struct CrowdSetup {
  CrowdSide home, away;
  float fill = 0.85f;      // occupancy of the home and neutral areas
  float awayFill = 0.6f;   // occupancy of the away block
  float density = 1.0f;    // share of the occupied seats actually drawn (quality)
  bool detailed = true;    // spectators with limbs and heads near the camera (boxes only otherwise)
  float nearPx = 80.0f;    // spectators at least this tall on screen: face, hands (QualityProfile::crowdNearPx)
  float middlePx = 24.0f;  // at least this tall: rounded limbs; boxes below
  bool flags = true;
  int maxFlags = 300;
  uint32_t seed = 1;
};

// One spectator: the per-instance data of the crowd shader (64 bytes,
// instA..instD).
struct CrowdInstance {
  float px, py, pz, yaw;                // on the seat, facing the pitch
  float r, g, b, phase;                 // shirt colour, animation phase (0..1)
  float skin, side, scale, standing;    // skin tone 0..1, 0 home / 1 away / 2 neutral, height, standing area
  float build, hair, hairTone, clothes;  // width, hair style (0 short, 1 medium, 2 long, 3 shaved, 4 cap),
                                         // hair colour 0..1, +1 long sleeves +2 scarf +4 jacket
                                         // +8 claps (rather than pumping the fists)
};

// Pieces of a spectator mesh (vertex uv.x; uv.y = the hair style of a hair
// piece) and their materials (vertex colour r): the crowd shader poses and
// colours each one.
enum CrowdPart : int { kPartHips = 0, kPartTorso = 1, kPartHead = 2, kPartUpperArmL = 3, kPartUpperArmR = 4, kPartForearmL = 5,
                       kPartForearmR = 6, kPartThighL = 7, kPartThighR = 8, kPartShinL = 9, kPartShinR = 10, kPartHair = 11,
                       kPartScarf = 12, kCrowdPartCount = 13 };
enum CrowdMat : unsigned char { kMatShirt = 0, kMatSkin = 1, kMatTrousers = 2, kMatShoes = 3, kMatHair = 4, kMatScarfA = 5,
                                kMatFace = 6, kMatCap = 7, kMatSleeve = 8, kMatLips = 9, kMatScarfB = 10, kMatBrow = 11,
                                kMatInner = 12, kCrowdMatCount = 13 };
constexpr float kCrowdAnyHair = 9.0f;  // a hair piece every style but the shaved head has

// Hair styles of the spectators.
enum CrowdHair : int { kCrowdHairShort = 0, kCrowdHairMedium = 1, kCrowdHairLong = 2, kCrowdHairShaved = 3, kCrowdHairCap = 4,
                       kCrowdHairStyles = 5 };

// The spectators of a stadium, grouped by section and tier, each group in
// small blocks of neighbouring seats (a few metres across): the level of
// detail is chosen per block from its size on screen, and a block out of
// view is not drawn.
struct CrowdLayout {
  struct Range {
    uint32_t first = 0, count = 0;
  };
  struct Block {
    uint32_t first = 0, count = 0;  // spectators
    Vector3 centre{};
    float radius = 0.0f;
  };
  std::vector<CrowdInstance> spectators;
  std::vector<Block> blocks;
  std::array<std::array<Range, 2>, kSectionCount> groups{};  // blocks of [section][0 lower tier, 1 upper tiers]
  std::vector<std::pair<size_t, int>> flagSeats;            // seats of the fans with a flag (seat index, 0 home / 1 away)
};
CrowdLayout layoutCrowd(const std::vector<Seat>& seats, const CrowdSetup& setup);

// Level of detail of spectators `heightPx` tall on screen: 0 near (faces,
// hands, scarves), 1 middle, 2 far (boxes); always 2 without
// `setup.detailed` (low qualities). `current` is the level they had in the
// last frame (-1: not drawn): staying at it takes 8 % less than switching
// to it, so a block near a limit does not switch back and forth.
constexpr int kCrowdLevels = 3;
int crowdLevel(int current, float heightPx, const CrowdSetup& setup);

// The spectator meshes of the three levels (CPU side; the renderer uploads
// them): 0 near, with a face, hands, five hair styles and a scarf; 1 middle,
// fewer sides, no face or hands; 2 far, boxes showing only the faces seen
// from the pitch side.
void buildCrowdMeshes(std::array<gfx::MeshBuilder, kCrowdLevels>& out);

// Whether a sphere is at least partly inside the view of a perspective
// camera (the four side planes and the camera plane; `aspect` = width /
// height). Orthographic cameras see everything.
bool sphereInView(const Camera3D& cam, float aspect, Vector3 centre, float radius);

// What the crowd is seen from.
// A waving flag's cloth: its vertices (5 along the flag from the pole, 3 down
// it, row by row) and the normal it is lit with: across the cloth (never the
// "up" of a roof, which left a flag seen from below black).
struct FlagCloth {
  std::array<Vector3, 15> p;
  Vector3 normal;
};
FlagCloth waveFlag(Vector3 hand, Vector3 forward, Vector3 right, float phase, float rate, float clock, float wind);

struct CrowdView {
  Camera3D cam{};
  int width = 1280, height = 720;  // viewport (pixels)
  Vector3 ball{0.0f, 0.11f, 0.0f};  // the spectators watch it
};

// Spectators drawn with GPU instancing (one draw per run of neighbouring
// blocks at the same level of detail). Every figure is animated in the
// vertex shader from the shared CrowdMood: sitting (on the seat, thighs
// forward), getting up when the play excites them, clapping or pumping the
// fists, arms up and jumping at a goal, dejection (heads down, some hold
// their heads), the head following the ball. Each one has a build, a height, a hair style and
// colour, clothes (sleeves, jacket, scarf in the club colours) and a skin
// tone of its own. Flags are cloth strips animated on the CPU; banners hang
// on the tier fronts. Without instancing support (GLSL ES 1.0) a static,
// simplified crowd is baked into ordinary meshes instead.
class CrowdRenderer {
 public:
  bool init(const StadiumModel& stadium, const CrowdSetup& setup, const SceneFont& font, const ShaderLib& lib,
            std::string* warning);
  void shutdown();

  void update(float dt, float time, float wind, const CrowdMood& mood, const std::array<bool, kSectionCount>& visible);
  void draw(const ShaderLib& lib, const CrowdMood& mood, const std::array<bool, kSectionCount>& visible, const CrowdView& view) const;

  size_t spectators() const { return layout_.spectators.size(); }
  size_t flagCount() const { return flags_.size(); }
  size_t trianglesDrawn() const { return drawnTriangles_; }
  // spectators drawn at each level in the last frame
  const std::array<size_t, kCrowdLevels>& drawnByLevel() const { return drawnByLevel_; }
  bool instanced() const { return instanced_; }
  size_t levelTriangles(int level) const {  // triangles of one spectator at a level of detail
    return level >= 0 && level < kCrowdLevels ? static_cast<size_t>(meshes_[static_cast<size_t>(level)].triangleCount) : 0;
  }

 private:
  using Instance = CrowdInstance;
  using Range = CrowdLayout::Range;
  struct Flag {
    Vector3 hand;     // top of the pole
    Vector3 forward;  // towards the pitch
    Vector3 right;
    float phase, rate;
    int side;
    uint8_t section;
  };

  void buildMeshes();
  void buildFallback(const ShaderLib& lib);
  void buildFlags(const CrowdSetup& setup);
  void buildBanners(const StadiumModel& stadium, const CrowdSetup& setup, const SceneFont& font);

  bool instanced_ = false;
  CrowdLayout layout_;
  std::array<Mesh, kCrowdLevels> meshes_{};
  unsigned int instVbo_ = 0;
  int locs_[4] = {-1, -1, -1, -1};
  CrowdSetup lod_;  // limits of the levels of detail (detailed, nearPx, middlePx)
  std::array<Vector3, 3> colA_{}, colB_{};  // scarves and caps: home, away, neutral
  mutable std::vector<int8_t> blockLevel_, blockNext_;  // per block in the last frame (-1: out of view), and this one
  mutable std::array<size_t, kCrowdLevels> drawnByLevel_{};

  std::array<gfx::MeshBatch, kSectionCount> fallback_;  // static crowd (no instancing)

  std::vector<Flag> flags_;
  Mesh flagMesh_{};
  std::vector<float> flagVerts_;
  std::vector<float> flagNormals_;  // (the cloth's normal, per vertex: buffer 2)
  Texture2D flagTex_{};
  float flagClock_[2]{0.0f, 0.0f};

  Mesh bannerMesh_{};
  Texture2D bannerTex_{};
  Material material_{};
  mutable size_t drawnTriangles_ = 0;
};

}  // namespace rsf::render
