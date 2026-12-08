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
};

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
  bool detailed = true;    // detailed figures in the lower tier
  bool flags = true;
  int maxFlags = 300;
  uint32_t seed = 1;
};

// Spectators drawn with GPU instancing (one draw per stand section and
// level of detail). Every figure is animated in the vertex shader from the
// shared CrowdMood: sitting, standing, arms up, jumping, dejection. Flags
// are cloth strips animated on the CPU; banners hang on the tier fronts.
// Without instancing support (GLSL ES 1.0) a static, simplified crowd is
// baked into ordinary meshes instead.
class CrowdRenderer {
 public:
  bool init(const StadiumModel& stadium, const CrowdSetup& setup, const SceneFont& font, const ShaderLib& lib,
            std::string* warning);
  void shutdown();

  void update(float dt, float time, float wind, const CrowdMood& mood, const std::array<bool, kSectionCount>& visible);
  void draw(const ShaderLib& lib, const CrowdMood& mood, const std::array<bool, kSectionCount>& visible) const;

  size_t spectators() const { return instances_.size(); }
  size_t flagCount() const { return flags_.size(); }
  size_t trianglesDrawn() const { return drawnTriangles_; }
  bool instanced() const { return instanced_; }

 private:
  struct Instance {  // 48 bytes, matches instA/instB/instC of the crowd shader
    float px, py, pz, yaw;
    float r, g, b, phase;
    float skin, side, scale, standing;
  };
  struct Range {
    uint32_t first = 0, count = 0;
  };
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
  std::vector<Instance> instances_;
  std::array<std::array<Range, 2>, kSectionCount> ranges_{};  // [section][0 lower tier, 1 upper tiers]
  Mesh detailed_{}, simple_{};
  unsigned int instVbo_ = 0;
  int locA_ = -1, locB_ = -1, locC_ = -1;
  bool useDetailed_ = true;

  std::array<gfx::MeshBatch, kSectionCount> fallback_;  // static crowd (no instancing)

  std::vector<Flag> flags_;
  Mesh flagMesh_{};
  std::vector<float> flagVerts_;
  Texture2D flagTex_{};
  float flagClock_[2]{0.0f, 0.0f};

  Mesh bannerMesh_{};
  Texture2D bannerTex_{};
  Material material_{};
  mutable size_t drawnTriangles_ = 0;
};

}  // namespace rsf::render
