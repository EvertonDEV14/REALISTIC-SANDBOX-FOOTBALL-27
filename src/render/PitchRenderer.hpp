#pragma once
#include <string>

#include "raylib.h"
#include "render/GroundShadows.hpp"
#include "render/Shaders.hpp"

namespace rsf::render {

struct PitchLook {
  int pattern = 0;  // 0 stripes, 1 checker, 2 circles, 3 diagonal, 4 plain
  Vector3 grassA{0.25f, 0.47f, 0.18f};
  Vector3 grassB{0.21f, 0.41f, 0.15f};
  Vector3 lines{0.93f, 0.94f, 0.92f};
  bool technicalAreas = true;
};

// Pitch name from the stadium layout ("stripes", "checker"...).
int pitchPatternFromKey(const std::string& key);

// The playing surface and its surroundings up to the stands, drawn with the
// pitch shader (mowing pattern, sharp markings, wear, wetness and the ground
// shadow texture).
class PitchRenderer {
 public:
  bool init(const PitchLook& look, bool grassDetail, bool anisotropic);
  void shutdown();
  // wear 0..1 (grows during the match), shadows may be null or disabled.
  void draw(const ShaderLib& lib, const GroundShadows* shadows, float wear) const;
  void setLook(const PitchLook& look) { look_ = look; }

 private:
  PitchLook look_;
  bool detail_ = true;
  Mesh mesh_{};
  Texture2D noise_{};
  Material material_{};
};

}  // namespace rsf::render
