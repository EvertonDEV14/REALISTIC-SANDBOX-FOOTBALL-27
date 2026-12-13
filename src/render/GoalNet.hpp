#pragma once
#include <array>
#include <vector>

#include "match/Ball.hpp"
#include "raylib.h"
#include "render/NetCloth.hpp"
#include "render/Shaders.hpp"

namespace rsf::render {

// Size of one mesh of the net (the references show square meshes of about
// 12 cm) and of one repeat of the net texture (4 x 4 meshes).
inline constexpr float kNetMeshCell = 0.12f;
inline constexpr float kNetTile = 4.0f * kNetMeshCell;
inline constexpr int kNetTexSize = 128;

// Square meshes of white cord with knots on a transparent background
// (level 0). netMeshMipmapped() adds the smaller levels, whose cords are kept
// thicker than a plain average so a distant net still reads as a white mesh
// instead of fading into a grey veil.
Image netMeshImage();
Image netMeshMipmapped();

// One goal as in the reference pictures: white posts and crossbar, a box net
// hung from two dark stanchions behind the goal (a cable from the top of each
// one to the back corner of the net) and pegged to a ground frame, and the
// net itself: a cloth (NetCloth) drawn with a square mesh texture and lit
// like thin cords. The cloth follows the real ball of the match; on the
// lowest quality it keeps its hung shape.
class GoalNet {
 public:
  // end = +1 (goal at x = +52.5) or -1; spacing = distance between the knots
  // of the cloth (m, from the quality level).
  void init(int end, float spacing, bool simulate, Color netColor, match::NetTension tension);
  void shutdown();

  // Advances the cloth (once per frame, with the ball as drawn).
  void update(float dt, const match::BallState& ball, float time, float wind);
  // The ball hit the net (Net / OuterNet events).
  void wake() { cloth_.wake(); }

  void drawFrame(const ShaderLib& lib) const;
  // Nets are alpha blended: draw them after the opaque scene.
  void drawNet(const ShaderLib& lib) const;
  // Ground shadow of the frame and the stanchions (shadow pass of the pitch).
  void drawShadow(const ShaderLib& lib, const Matrix& shadowMatrix) const;

  int end() const { return end_; }
  bool simulated() const { return simulate_; }
  size_t triangles() const;
  const NetCloth& cloth() const { return cloth_; }

  // Where the stanchion of one side (-1 / +1) stands and how tall it is
  // (shared with the tests that compare the goal with the references).
  static Vector3 stanchionBase(int end, int side);
  static float stanchionHeight();

 private:
  void upload();

  int end_ = 1;
  bool simulate_ = true;
  Color netColor_{255, 255, 255, 255};
  NetCloth cloth_;
  std::array<Mesh, 4> meshes_{};  // back, roof, sides (one per cloth panel)
  Mesh frame_{};
  Texture2D netTex_{};
  Material material_{};
  uint32_t uploaded_ = 0;
  std::vector<Vector3> scratchPos_, scratchNrm_;
};

}  // namespace rsf::render
