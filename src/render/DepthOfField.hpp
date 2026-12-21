// Depth of field of the cinematic shots (Etapa 3, items 2.4 and 3.2): the
// subject of the shot (the scorer, the player shown a card, the taker
// putting the ball down) stays sharp and what is far behind or in front of
// him goes out of focus, as with a long lens. The scene is drawn into a
// texture with its depth, then copied to the screen through a blur that
// grows with the distance from the plane in focus (a disc of samples; a
// sharp thing in front never spreads over what is behind it).
//
// It follows the graphics level (QualityProfile::dof): Ultra full, Alta
// optimised, Média reduced, Baixa and Mínima off. It needs textures that
// keep depth: always there with OpenGL 3.3; with OpenGL ES 2 / WebGL 1 it
// stays off (the shot is simply sharp everywhere).
#pragma once
#include <string>

#include "raylib.h"

namespace rsf::render {

struct DofParams {
  bool on = false;
  float focus = 12.0f;    // distance from the camera to what is in focus (m)
  float range = 2.0f;     // half the depth that stays sharp around it (m)
  float ramp = 8.0f;      // metres beyond the sharp zone to the full blur
  float strength = 1.0f;  // 0..1 (eased in and out with the shot)
};

// Samples and blur of each level (1 reduced, 2 optimised, 3 full).
struct DofLevel {
  int taps = 0;
  float maxBlurPx = 0.0f;  // at 1080 lines (scaled with the picture's height)
};
DofLevel dofLevel(int level);

// The fragment shader of a level (its body: the version header is added
// when it is compiled); exposed for the tests.
std::string dofFragmentBody(int taps);

class DepthOfField {
 public:
  // level from QualityProfile::dof (0: off, nothing is created).
  bool init(int level);
  void shutdown();
  bool available() const { return level_ > 0 && shader_.id != 0; }
  int level() const { return level_; }
  // The scene is drawn between begin and end into a texture of w x h (with
  // depth); false when it cannot be (then draw it as usual).
  bool begin(int w, int h);
  void end();
  // Copies the texture to `dst` on the screen through the blur. near / far:
  // the clip planes the scene was drawn with.
  void present(const DofParams& p, float nearPlane, float farPlane, Rectangle dst);
  int width() const { return target_.texture.width; }
  int height() const { return target_.texture.height; }

 private:
  bool makeTarget(int w, int h);

  int level_ = 0;
  Shader shader_{};
  int locDepth_ = -1, locTexel_ = -1, locPlanes_ = -1, locFocus_ = -1, locMaxBlur_ = -1;
  RenderTexture2D target_{};
  Texture2D depth_{};
  bool drawing_ = false;
};

}  // namespace rsf::render
