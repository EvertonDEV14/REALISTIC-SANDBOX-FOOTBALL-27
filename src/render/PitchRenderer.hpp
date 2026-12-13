#pragma once
#include <string>

#include "raylib.h"
#include "render/GroundShadows.hpp"
#include "render/Shaders.hpp"

namespace rsf::render {

struct PitchLook {
  int pattern = 0;  // 0 stripes, 1 checker, 2 circles, 3 diagonal, 4 plain
  Vector3 grassA{0.372f, 0.571f, 0.208f};  // light and dark stripes (the match sets them from the weather)
  Vector3 grassB{0.296f, 0.49f, 0.146f};
  Vector3 lines{0.93f, 0.94f, 0.92f};
  bool technicalAreas = true;
};

// Pitch name from the stadium layout ("stripes", "checker"...).
int pitchPatternFromKey(const std::string& key);

// Turf detail texture for the pitch shader, size x size RGBA: r blade
// brightness, g blade tint, b blade height, 128 = no change (see
// tools/textures/make_grass_detail.py). Read from file (a photo-based CC0
// texture); when the file is missing or unreadable a procedural grain with the
// same encoding is made instead and *fromFile is false.
Image grassDetailImage(const std::string& file, int size, bool* fromFile);

// The playing surface and its surroundings up to the stands, drawn with the
// pitch shader (mowing pattern, turf detail, sharp markings, wear, wetness and
// the ground shadow texture).
class PitchRenderer {
 public:
  // grassTexture: side of the turf detail texture (QualityProfile), 0 for flat
  // colours only; from 512 on the shader adds a second, larger and turned
  // layer of it for the far camera. A missing texture file is replaced by a
  // procedural grain and reported in *warning.
  bool init(const PitchLook& look, int grassTexture, bool anisotropic, const std::string& textureFile,
            std::string* warning);
  void shutdown();
  // wear 0..1 (grows during the match), shadows may be null or disabled.
  void draw(const ShaderLib& lib, const GroundShadows* shadows, float wear) const;
  void setLook(const PitchLook& look) { look_ = look; }

  // What was loaded (diagnostics and tests).
  int detailSize() const { return detail_.id ? detail_.width : 0; }
  bool detailFromFile() const { return detailFromFile_; }
  bool macroLayer() const { return macro_; }

 private:
  PitchLook look_;
  bool macro_ = false;
  bool detailFromFile_ = false;
  Mesh mesh_{};
  Texture2D noise_{};
  Texture2D detail_{};
  Material material_{};
};

}  // namespace rsf::render
