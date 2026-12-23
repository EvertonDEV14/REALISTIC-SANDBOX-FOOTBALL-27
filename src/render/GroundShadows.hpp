#pragma once
#include <functional>
#include <vector>

#include "raylib.h"

namespace rsf::render {

// A light that casts ground shadows: a floodlight (point) or the sun
// (directional). `weight` is how dark its shadow is (0..1).
struct ShadowLight {
  Vector3 pos{0, 50, 0};  // point light position, or direction the light travels for the sun
  bool directional = false;
  float weight = 0.25f;
};

// Planar projection of geometry onto the ground (y = 0) away from a light.
Matrix planarShadowMatrix(const ShadowLight& light);

// Ground shadow texture seen from above: up to four lights, one per colour
// channel, so the classic four floodlight shadows of a night match overlap
// correctly. The pitch shader samples it with viewProj() and weights().
class GroundShadows {
 public:
  // size = texture width (0 disables the shadows); covers the pitch and its surroundings.
  bool init(int size);
  void shutdown();
  bool enabled() const { return rt_.id != 0; }

  void setLights(const std::vector<ShadowLight>& lights);
  // drawCasters draws every shadow caster with the given flattening matrix
  // (output colour must be white). Called once per light.
  void render(const std::function<void(const Matrix& flatten)>& drawCasters);

  const Texture2D& texture() const { return rt_.texture; }
  const Matrix& viewProj() const { return viewProj_; }
  Vector4 weights() const { return weights_; }
  // Where light `i` is (w = 1) or the direction towards it (w = 0): what a
  // floor over the grass needs to find its shadows in the texture.
  Vector4 light(int i) const;
  int lightCount() const { return static_cast<int>(lights_.size()); }

 private:
  RenderTexture2D rt_{};
  std::vector<ShadowLight> lights_;
  Matrix viewProj_{};
  Vector4 weights_{0, 0, 0, 0};
};

}  // namespace rsf::render
