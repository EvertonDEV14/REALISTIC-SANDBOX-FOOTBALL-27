#pragma once
#include <string>

#include "core/Color.hpp"
#include "equipment/Equipment.hpp"
#include "match/Ball.hpp"
#include "raylib.h"
#include "render/Shaders.hpp"

namespace rsf::render {

// Look of the match ball: built-in generic design in two colours, an
// optional imported texture (PNG/JPG, equirectangular) or an imported model
// (GLB/GLTF/OBJ, scaled to the regulation size).
struct BallLook {
  BallPattern pattern = BallPattern::Swoosh;
  Rgb primary{245, 245, 245};
  Rgb secondary{30, 90, 200};
  Rgb accent{230, 60, 60};
  std::string texture;  // absolute path (optional)
  std::string model;    // absolute path (optional)
};

class BallModel {
 public:
  // `warning` receives a message when an imported file could not be used.
  bool init(const BallLook& look, int segments, std::string* warning);
  void shutdown();

  void draw(const ShaderLib& lib, const match::BallState& ball) const;
  void drawShadow(const ShaderLib& lib, const match::BallState& ball, const Matrix& shadowMatrix) const;
  // Soft contact shadow under the ball (used at every quality).
  void drawBlob(const ShaderLib& lib, const match::BallState& ball) const;
  bool importedModel() const { return modelLoaded_; }

 private:
  Matrix transform(const match::BallState& ball) const;
  Mesh mesh_{};
  Mesh blob_{};
  Texture2D tex_{};
  Texture2D blobTex_{};
  Material material_{};
  Model model_{};
  bool modelLoaded_ = false;
  float modelScale_ = 1.0f;
  Vector3 modelCenter_{0, 0, 0};
};

// Radial soft shadow texture (white, alpha falloff) shared by blob shadows.
Image blobImage(int size);

}  // namespace rsf::render
