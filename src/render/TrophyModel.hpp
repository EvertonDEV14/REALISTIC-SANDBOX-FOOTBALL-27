#pragma once
// The three trophy models of the competitions (official Etapa 3, items 3.2
// and 5.2): metal trophies built in code (surfaces of revolution, handles
// swept along curves, ribbons), drawn with the metal shader, which reflects
// a procedural photo studio. No imported asset and no copy of a real
// trophy: generic shapes, the competition's colours on the base's band and
// on the ribbons.
//   0 "Taça clássica": a wide silver cup with two loop handles on a plinth.
//   1 "Copa alta": a tall golden vase with a lid, a finial and long handles.
//   2 "Esfera armilar": a silver globe inside three golden rings on a stand.
#include <array>
#include <string>

#include "raylib.h"
#include "render/Shaders.hpp"

namespace rsf::render {

inline constexpr int kTrophyModels = 3;
const char* trophyModelName(int model);         // "Taça clássica"...
const char* trophyModelDescription(int model);  // a line about it

// How a trophy is handled, in metres from the middle of its foot: what a
// ceremony needs to put it between somebody's hands. A hold is half the
// width between the middles of the two hands and their height on it.
struct TrophyHandling {
  float height = 0.49f;
  Vector2 handles{0.267f, 0.405f};  // by the handles (the stem of the globe): to take it, to show it
  Vector2 base{0.189f, 0.05f};      // the palms against its base: overhead, clear of the face
  // Where the lips of whoever kisses it meet it (how far from its axis, how
  // high) and how far its top leans towards them then (radians).
  Vector2 kiss{0.184f, 0.478f};
  float kissTilt = 0.2f;
};

class TrophyModel {
 public:
  TrophyModel() = default;
  TrophyModel(const TrophyModel&) = delete;
  TrophyModel& operator=(const TrophyModel&) = delete;
  ~TrophyModel() { shutdown(); }

  // Builds the meshes of a model in the competition's colours (rebuilt only
  // when something changed).
  void set(int model, Color primary, Color secondary);
  // The ribbons on its handles in other colours than the competition's (which
  // set() gives them): two for the handle at -x, two for the one at +x. A
  // final has each finalist's on one side; then the champions' on both.
  void setRibbons(const std::array<Color, 4>& colors);
  const std::array<Color, 4>& ribbonColors() const { return ribbon_; }
  void shutdown();
  bool ready() const { return mesh_.vaoId != 0; }
  int model() const { return model_; }
  // Its height in metres (standing on y = 0) and how far it reaches from
  // its axis (the handles, the ribbons): for framing it.
  float height() const;
  float radius() const { return radius_; }
  static TrophyHandling handling(int model);
  TrophyHandling handling() const { return handling(model_); }
  int triangles() const { return triangles_; }

  // Draws it standing at `pos`, turned `yawDeg` (both faces of the thin
  // parts), `scale` times its size, its top leaning back by `tilt` (radians,
  // away from its front) about its foot.
  void draw(const ShaderLib& lib, Vector3 pos, float yawDeg, float scale = 1.0f, float tilt = 0.0f) const;
  // Its shadow in the ground shadow texture (white, flattened by `flatten`).
  void drawShadow(const ShaderLib& lib, Vector3 pos, float yawDeg, const Matrix& flatten, float tilt = 0.0f) const;

  // The outline of a model from the front, white on nothing (size x size,
  // to unload): what the emblems of a competition show. From one side: its
  // body without the handles.
  static Image silhouette(int model, int size, bool fromTheSide = false);

 private:
  static Matrix place(Vector3 pos, float yawDeg, float scale, float tilt);

  Mesh mesh_{}, ribbonMesh_{};
  Material material_{};
  bool material_ok_ = false;
  int model_ = -1;
  Color primary_{}, secondary_{};
  std::array<Color, 4> ribbon_{};
  int triangles_ = 0, bodyTriangles_ = 0;
  float radius_ = 0.2f;
};

}  // namespace rsf::render
