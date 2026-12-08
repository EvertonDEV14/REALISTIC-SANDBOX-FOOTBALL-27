#pragma once
#include <array>
#include <vector>

#include "match/Ball.hpp"
#include "raylib.h"
#include "render/Shaders.hpp"

namespace rsf::render {

// One goal: the frame (posts, crossbar and net supports) and a deformable
// net made of four membranes (back, roof and the two sides). Each membrane is
// a mass-spring sheet that moves along its normal: the ball pushes it out
// (the bulge follows the real ball position, so it matches the gameplay net
// of BallPhysics), then it swings back with damped waves. Wind adds a slight
// motion. On the lowest quality the net is static.
class GoalNet {
 public:
  // end = +1 (goal at x = +52.5) or -1.
  void init(int end, int cols, int rows, bool simulate, Color netColor);
  void shutdown();

  // Advances the membranes (call once per frame with the rendered ball).
  void update(float dt, const match::BallState& ball, float time, float wind);
  // Extra kick to the net (ball hitting it fast).
  void impulse(Vector3 point, float speed);

  void drawFrame(const ShaderLib& lib) const;
  // Nets are alpha blended: draw them after the opaque scene.
  void drawNet(const ShaderLib& lib) const;
  // Ground shadow of the frame (shadow pass of the pitch).
  void drawShadow(const ShaderLib& lib, const Matrix& shadowMatrix) const;

  int end() const { return end_; }
  bool simulated() const { return simulate_; }
  size_t triangles() const;

 private:
  struct Membrane {
    int cols = 0, rows = 0;
    std::vector<Vector3> rest;    // rest positions (world)
    std::vector<Vector3> normal;  // outward normal per particle
    std::vector<float> disp, vel; // displacement along the normal
    std::vector<uint8_t> pinned;
    float spacing = 0.3f;         // mean distance between particles (m)
    float sag = 0.0f;             // rest bulge along the normal (m)
    Mesh mesh{};
    size_t index(int i, int j) const { return static_cast<size_t>(j) * (cols + 1) + i; }
  };

  void buildMembrane(Membrane& m, int cols, int rows, const std::vector<Vector3>& points, Vector3 outward);
  void stepMembrane(Membrane& m, float dt, const match::BallState& ball, float time, float wind);
  void uploadMembrane(Membrane& m) const;

  int end_ = 1;
  bool simulate_ = true;
  Color netColor_{240, 240, 240, 255};
  std::array<Membrane, 4> nets_;  // back, roof, side (-z), side (+z)
  Mesh frame_{};
  Texture2D netTex_{};
  Material material_{};
  float accum_ = 0.0f;
};

}  // namespace rsf::render
