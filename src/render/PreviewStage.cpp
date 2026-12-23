#include "render/PreviewStage.hpp"

#include <algorithm>
#include <cmath>

#include "core/Paths.hpp"
#include "raymath.h"
#include "render/Gfx.hpp"
#include "rlgl.h"

namespace rsf::render {

bool PreviewStage::init() {
  if (ready_) return true;
  if (tried_) return false;
  tried_ = true;
  std::string w;
  if (!lib_.init(&w)) {
    failure_ = w.empty() ? "Não foi possível preparar os shaders da prévia 3D." : w;
    return false;
  }
  installFileCallbacks();
  ready_ = true;
  return true;
}

void PreviewStage::shutdown() {
  if (inPass_) end();
  trophy_.shutdown();
  ball_.shutdown();
  ballOk_ = false;
  clearModel();
  boots_.shutdown();
  bootFit_ = -1;
  releaseFigureStyle(style_);
  if (kitTex_.id) UnloadTexture(kitTex_);
  kitTex_ = Texture2D{};
  kitTexPath_.clear();
  if (playerInit_) player_.shutdown();
  playerInit_ = false;
  figureOk_ = false;
  if (rt_.id) UnloadRenderTexture(rt_);
  rt_ = RenderTexture2D{};
  drawn_ = false;
  if (ready_) lib_.shutdown();
  ready_ = false;
  tried_ = false;
}

Camera3D PreviewStage::orbitCamera(Vector3 target, float distance, float yawDeg, float pitchDeg, float fovy) {
  float yaw = yawDeg * DEG2RAD, pitch = pitchDeg * DEG2RAD;
  Camera3D cam{};
  cam.target = target;
  cam.position = Vector3Add(target, Vector3{distance * std::cos(pitch) * std::sin(yaw), distance * std::sin(pitch),
                                            distance * std::cos(pitch) * std::cos(yaw)});
  cam.up = {0, 1, 0};
  cam.fovy = fovy;
  cam.projection = CAMERA_PERSPECTIVE;
  return cam;
}

bool PreviewStage::begin(int w, int h, Vector3 target, float distance, float yawDeg, float pitchDeg, Color top, Color bottom,
                         float fovy) {
  if (!init() || w < 8 || h < 8) return false;
  if (rt_.id == 0 || rt_.texture.width != w || rt_.texture.height != h) {
    if (rt_.id) UnloadRenderTexture(rt_);
    rt_ = LoadRenderTexture(w, h);
    if (rt_.id == 0) return false;
    SetTextureFilter(rt_.texture, TEXTURE_FILTER_BILINEAR);
  }
  BeginTextureMode(rt_);
  inPass_ = true;
  ClearBackground(bottom);
  DrawRectangleGradientV(0, 0, w, h, top, bottom);
  Camera3D cam = orbitCamera(target, distance, yawDeg, pitchDeg, fovy);
  Environment env;
  env.sunDir = Vector3Normalize({-0.45f, -0.75f, -0.5f});
  env.sunColor = {1.05f, 1.0f, 0.95f};
  env.skyAmbient = {0.55f, 0.58f, 0.66f};
  env.groundAmbient = {0.3f, 0.3f, 0.3f};
  env.fogDensity = 0.0f;
  env.viewPos = cam.position;
  lib_.applyEnvironment(env);
  gfx::begin3D(cam, std::max(0.01f, distance * 0.02f), distance * 20.0f + 50.0f);
  return true;
}

void PreviewStage::end() {
  if (!inPass_) return;
  gfx::end3D();
  EndTextureMode();
  inPass_ = false;
  drawn_ = true;
}

void PreviewStage::drawFloor(float radius, Color c) const {
  if (!inPass_) return;
  DrawCylinder({0, -0.002f, 0}, radius, radius, 0.002f, 48, c);
}

void PreviewStage::setBall(const BallLook& look, std::string* warning) {
  if (!init()) return;
  ballOk_ = ball_.init(look, 32, warning);
}

void PreviewStage::drawBall(float spinDeg) const {
  if (!inPass_ || !ballOk_) return;
  match::BallState b;
  b.pos = {0.0f, match::kBallRadius, 0.0f};
  b.rot = QuaternionFromAxisAngle({0, 1, 0}, spinDeg * DEG2RAD);
  ball_.drawBlob(lib_, b);
  ball_.draw(lib_, b);
}

void PreviewStage::setTrophy(int model, Color primary, Color secondary) {
  if (!init()) return;
  trophy_.set(model, primary, secondary);
}

void PreviewStage::drawTrophy(float yawDeg, float envSpin) const {
  if (!inPass_ || !trophy_.ready()) return;
  gfx::setFloat(lib_.metal, lib_.metalU.envSpin, envSpin);
  trophy_.draw(lib_, {0, 0, 0}, yawDeg);
  gfx::setFloat(lib_.metal, lib_.metalU.envSpin, 0.0f);
}

bool PreviewStage::setModel(const std::string& absPath, std::string* err) {
  if (!init()) {
    if (err) *err = failure_;
    return false;
  }
  if (modelOk_ && modelPath_ == absPath) return true;
  clearModel();
  modelPath_ = absPath;
  modelOk_ = loadModelFile(pathFromUtf8(absPath), model_, err);
  if (modelOk_) modelInfo_ = modelStats(model_);
  return modelOk_;
}

void PreviewStage::clearModel() {
  if (modelOk_) unloadModelFile(model_);
  model_ = Model{};
  modelOk_ = false;
  modelPath_.clear();
  modelInfo_ = ModelStats{};
}

void PreviewStage::drawModel(float yawDeg, float fitSize) const {
  if (!inPass_ || !modelOk_) return;
  const BoundingBox& bb = modelInfo_.box;
  float maxDim = std::max({modelInfo_.size.x, modelInfo_.size.y, modelInfo_.size.z, 1e-5f});
  float s = fitSize / maxDim;
  Matrix xf = MatrixMultiply(MatrixMultiply(MatrixTranslate(-(bb.min.x + bb.max.x) * 0.5f, -bb.min.y, -(bb.min.z + bb.max.z) * 0.5f),
                                            MatrixScale(s, s, s)),
                             MatrixRotateY(yawDeg * DEG2RAD));
  xf = MatrixMultiply(model_.transform, xf);
  gfx::setFloat(lib_.lit, lib_.litU.twoSided, 1.0f);
  for (int i = 0; i < model_.meshCount; ++i) {
    Material mm = model_.materials[model_.meshMaterial ? model_.meshMaterial[i] : 0];
    mm.shader = lib_.lit;
    DrawMesh(model_.meshes[i], mm, xf);
  }
  gfx::setFloat(lib_.lit, lib_.litU.twoSided, 0.0f);
}

void PreviewStage::setFigure(const Kit& kit, const Appearance& look, int number, int heightCm, FigureRole role,
                             const std::string& seedKey, const std::string& savesRoot, const BootSpec& boots,
                             std::string* warning, const PersonFacts& facts) {
  figureOk_ = false;
  if (!init()) return;
  if (!playerInit_) {
    playerInit_ = player_.init(fontFile_);
    if (!playerInit_) {
      failure_ = "Não foi possível carregar o modelo 3D dos jogadores (assets/models).";
      return;
    }
  }
  releaseFigureStyle(style_);
  style_ = figureStyle(kit, look, number, heightCm, role, seedKey, facts);
  dressFigure(style_, look, headTexture_, savesRoot, true);
  // the kit texture and boot files are kept while they do not change (editors
  // rebuild the figure on every color or slider change)
  if (kit.texture != kitTexPath_) {
    if (kitTex_.id) UnloadTexture(kitTex_);
    kitTex_ = Texture2D{};
    kitTexPath_ = kit.texture;
    if (!kit.texture.empty()) kitTex_ = loadTextureFile(pathFromUtf8(savesRoot) / pathFromUtf8(kit.texture), 1024, true, true);
  }
  style_.kitTexture = kitTex_;
  bootFit_ = boots_.acquire(boots, warning);
  if (bootFit_ >= 0) style_.slots[kSlotBoots].w = 0.0f;
  anim_ = AnimState{};
  figureOk_ = true;
}

FigureStyle PreviewStage::figureStyle(const Kit& kit, const Appearance& look, int number, int heightCm, FigureRole role,
                                      const std::string& seedKey, const PersonFacts& facts) {
  FigureStyle st = makeFigureStyle(kit, look, number, heightCm, role, seedKey, facts);
  // No match here: a keeper stands relaxed like anybody else instead of in
  // his crouched ready stance (it lowered and tilted his head out of the
  // portrait framing that every miniface shares).
  st.readyStance = false;
  return st;
}

void PreviewStage::poseFigure(const FigureStyle& st, float yawDeg, float time, float dt, AnimState& anim, Pose& pose) {
  match::Body body;
  body.pos = {0.0f, 0.0f};
  // facing: atan2(z, x); +Z (towards the camera at yaw 0) is PI/2
  body.facing = PI * 0.5f + yawDeg * DEG2RAD;
  body.height = 1.8f * st.heightScale;
  PlayerModel::computePose(body, st, time, dt, anim, pose);
}

PreviewStage::HeadSpan PreviewStage::headOf(const FigureStyle& st) {
  HeadSpan out;
  Vector3 chin{0.0f, out.chin, 0.12f}, crown{0.0f, out.crown, 0.0f};
  if (st.mesh) chin = st.mesh->mold.chin, crown = st.mesh->mold.crown;
  AnimState anim{};
  Pose pose{};
  poseFigure(st, 0.0f, 0.4f, 0.0f, anim, pose);
  auto height = [&](Vector3 p) { return Vector3Transform(Vector3Transform(p, pose.mesh[kHead]), pose.model).y; };
  out.chin = height(chin), out.crown = height(crown);
  return out;
}

void PreviewStage::drawFigure(float yawDeg, float time, float dt) {
  if (!inPass_ || !figureOk_) return;
  poseFigure(style_, yawDeg, time, dt, anim_, pose_);
  player_.draw(lib_, style_, pose_);
  boots_.draw(lib_, bootFit_, pose_);
}

void PreviewStage::drawPose(const Pose& pose) {
  if (!inPass_ || !figureOk_) return;
  player_.draw(lib_, style_, pose);
  boots_.draw(lib_, bootFit_, pose);
}

void drawStageTexture(const Texture2D& t, Rectangle dst, Color tint) {
  if (t.id == 0) return;
  float s = std::min(dst.width / t.width, dst.height / t.height);
  float w = t.width * s, h = t.height * s;
  Rectangle out{dst.x + (dst.width - w) * 0.5f, dst.y + (dst.height - h) * 0.5f, w, h};
  DrawTexturePro(t, {0, 0, static_cast<float>(t.width), -static_cast<float>(t.height)}, out, {0, 0}, 0.0f, tint);
}

}  // namespace rsf::render
