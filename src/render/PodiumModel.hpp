#pragma once
// The stage where a champion is crowned (official Etapa 3, item 5; its
// measurements are in render/Ceremony.hpp, podium): a platform with a step
// along its front, steps up at both ends and a riser for the second row,
// under an arch as wide as its middle through which the stands are seen,
// between two low wings and two towers of lamps. Built in code in the
// competition's colours; CAMPEÕES, the competition's name and the match that
// decided it are painted from the match's own data: nothing here belongs to
// one competition.
#include <array>
#include <cstddef>
#include <string>

#include "raylib.h"
#include "render/Ceremony.hpp"
#include "render/CeremonyStage.hpp"
#include "render/Shaders.hpp"

namespace rsf::render {

class GroundShadows;
class SceneFont;

class PodiumModel {
 public:
  PodiumModel() = default;
  PodiumModel(const PodiumModel&) = delete;
  PodiumModel& operator=(const PodiumModel&) = delete;
  ~PodiumModel() { shutdown(); }

  // `font`: for the words (its letters are painted up to 140 pixels high);
  // `printWidth`: of the picture on the arch, a power of two.
  void init(const CeremonySetup& s, const CeremonyPalette& pal, const SceneFont& font, int printWidth);
  void shutdown();
  bool ready() const { return floor_.vaoId != 0; }
  size_t triangles() const { return triangles_; }

  // The stage, opaque. The shadows of the people and of the arch fall on its
  // floor (`shadows`: the scene's, none: null); `lamps` 0..1 is how much the
  // lamps of its towers light it (little by day).
  void draw(const ShaderLib& lib, const GroundShadows* shadows, float lamps) const;
  // What stands on it and behind it, in the ground shadow texture.
  void drawShadow(const ShaderLib& lib, const Matrix& flatten) const;
  // The beams of the lamps in the air: after the opaque world.
  void drawBeams(const Camera3D& cam, float lamps) const;

  // The pictures printed on it (to unload). On the arch, unrolled along the
  // middle of its band, an eighth as high as wide: CAMPEÕES over the
  // competition's name in the crown, its emblem on both sides, and under the
  // band what goes on the plate. On the fronts of the steps: the same words
  // in one line, 2048 x 64.
  static Image archPrint(const CeremonySetup& s, const CeremonyPalette& pal, const SceneFont& font, int width);
  static Image frontPrint(const std::string& name, const CeremonyPalette& pal, const SceneFont& font);
  // What the floor looks like from above (its colour; alpha: how much light
  // reaches it, 128 = as much as the open air).
  static Image floorPrint(const CeremonyPalette& pal);

  // The lamps of the towers and the confetti cannons: where each one is and
  // where it points.
  struct Mount {
    Vector3 at{}, dir{0, 1, 0};
  };
  static std::array<Mount, 6> lamps();
  static std::array<Mount, 6> cannons();

 private:
  Mesh floor_{};   // what one stands on (shader "stage")
  Mesh solid_{};   // enamel, gold, stone and aluminium (metal shader)
  Mesh light_{};   // the strips of light, the lamps, the stripes (lit shader)
  Mesh arch_{};    // the front of the arch and its plate (lit shader, archPrint)
  Mesh fronts_{};  // the fronts of the steps (lit shader, frontPrint)
  Mesh crest_{};   // the emblem on top of the arch (lit shader)
  Mesh cast_{};    // what throws a shadow
  Texture2D floorTex_{}, archTex_{}, frontTex_{}, crestTex_{}, shadeTex_{}, beamTex_{};
  Material material_{};
  bool materialOk_ = false;
  Color beam_{255, 255, 255, 255};
  size_t triangles_ = 0;
};

}  // namespace rsf::render
