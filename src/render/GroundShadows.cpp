#include "render/GroundShadows.hpp"

#include <algorithm>

#include "raymath.h"
#include "rlgl.h"

namespace rsf::render {

namespace {
constexpr float kHalfX = 64.0f;  // area covered by the shadow texture
constexpr float kHalfZ = 45.0f;
}  // namespace

Matrix planarShadowMatrix(const ShadowLight& light) {
  // L = light in homogeneous coordinates (towards the light for the sun).
  float lx, ly, lz, lw;
  if (light.directional) {
    Vector3 d = Vector3Normalize(light.pos);
    lx = -d.x;
    ly = -d.y;
    lz = -d.z;
    lw = 0.0f;
  } else {
    lx = light.pos.x;
    ly = light.pos.y;
    lz = light.pos.z;
    lw = 1.0f;
  }
  // M = (P.L) I - L P^T with the ground plane P = (0, 1, 0, 0).
  Matrix m{};
  float dot = ly;
  m.m0 = dot;  m.m4 = -lx; m.m8 = 0.0f;  m.m12 = 0.0f;
  m.m1 = 0.0f; m.m5 = 0.0f; m.m9 = 0.0f;  m.m13 = 0.0f;
  m.m2 = 0.0f; m.m6 = -lz; m.m10 = dot;  m.m14 = 0.0f;
  m.m3 = 0.0f; m.m7 = -lw; m.m11 = 0.0f; m.m15 = dot;
  return m;
}

bool GroundShadows::init(int size) {
  shutdown();
  if (size <= 0) return false;
  int w = std::clamp(size, 256, 4096);
  int h = static_cast<int>(w * kHalfZ / kHalfX);
  rt_ = LoadRenderTexture(w, h);
  if (rt_.id == 0) return false;
  SetTextureFilter(rt_.texture, TEXTURE_FILTER_BILINEAR);
  SetTextureWrap(rt_.texture, TEXTURE_WRAP_CLAMP);
  return true;
}

void GroundShadows::shutdown() {
  if (rt_.id) UnloadRenderTexture(rt_);
  rt_ = RenderTexture2D{};
  lights_.clear();
  weights_ = {0, 0, 0, 0};
}

void GroundShadows::setLights(const std::vector<ShadowLight>& lights) {
  lights_.assign(lights.begin(), lights.begin() + static_cast<long>(std::min<size_t>(4, lights.size())));
  float w[4] = {0, 0, 0, 0};
  for (size_t i = 0; i < lights_.size(); ++i) w[i] = std::clamp(lights_[i].weight, 0.0f, 1.0f);
  weights_ = {w[0], w[1], w[2], w[3]};
}

Vector4 GroundShadows::light(int i) const {
  if (i < 0 || i >= static_cast<int>(lights_.size())) return {0.0f, 1.0f, 0.0f, 0.0f};
  const ShadowLight& l = lights_[static_cast<size_t>(i)];
  if (!l.directional) return {l.pos.x, l.pos.y, l.pos.z, 1.0f};
  const Vector3 d = Vector3Normalize(l.pos);
  return {-d.x, -d.y, -d.z, 0.0f};
}

void GroundShadows::render(const std::function<void(const Matrix& flatten)>& drawCasters) {
  if (!enabled()) return;
  BeginTextureMode(rt_);
  ClearBackground(BLANK);
  Camera3D cam{};
  cam.position = {0.0f, 150.0f, 0.0f};
  cam.target = {0.0f, 0.0f, 0.0f};
  cam.up = {0.0f, 0.0f, -1.0f};
  cam.fovy = 2.0f * kHalfZ;
  cam.projection = CAMERA_ORTHOGRAPHIC;
  BeginMode3D(cam);
  viewProj_ = MatrixMultiply(rlGetMatrixModelview(), rlGetMatrixProjection());
  rlDisableDepthTest();
  rlDisableBackfaceCulling();
  for (size_t i = 0; i < lights_.size(); ++i) {
    rlDrawRenderBatchActive();
    rlColorMask(i == 0, i == 1, i == 2, i == 3);
    drawCasters(planarShadowMatrix(lights_[i]));
  }
  rlDrawRenderBatchActive();
  rlColorMask(true, true, true, true);
  rlEnableBackfaceCulling();
  rlEnableDepthTest();
  EndMode3D();
  EndTextureMode();
}

}  // namespace rsf::render
