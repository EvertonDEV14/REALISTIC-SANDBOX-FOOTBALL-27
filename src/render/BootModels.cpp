#include "render/BootModels.hpp"

#include <algorithm>
#include <cmath>

#include "core/Paths.hpp"
#include "core/Strings.hpp"
#include "raymath.h"
#include "render/ModelFile.hpp"
#include "rlgl.h"

namespace rsf::render {

namespace {

// Where the built-in boot sits in the bind pose (see PlayerModel): centred
// 0.08 m in front of the ankle, 0.285 m long.
constexpr float kBootLength = 0.285f;
constexpr float kBootCenterZ = 0.08f;
constexpr float kAnkleX = 0.10f;  // +X left foot, -X right foot

BoundingBox transformedBox(const Model& m, const Matrix& xf) {
  BoundingBox out{{1e9f, 1e9f, 1e9f}, {-1e9f, -1e9f, -1e9f}};
  for (int i = 0; i < m.meshCount; ++i) {
    BoundingBox b = GetMeshBoundingBox(m.meshes[i]);
    for (int k = 0; k < 8; ++k) {
      Vector3 p{(k & 1) ? b.max.x : b.min.x, (k & 2) ? b.max.y : b.min.y, (k & 4) ? b.max.z : b.min.z};
      p = Vector3Transform(p, xf);
      out.min = Vector3Min(out.min, p);
      out.max = Vector3Max(out.max, p);
    }
  }
  return out;
}

}  // namespace

int BootModels::acquire(const BootSpec& spec, std::string* warning) {
  if (spec.model.empty()) return -1;
  std::string key = str::fmt("%s|%d|%d|%d|%.3f|%.3f|%d|%s", spec.model.c_str(), spec.yaw, spec.zUp ? 1 : 0, spec.leftFoot ? 1 : 0,
                             spec.scale, spec.lift, spec.tint ? 1 : 0, spec.color.toHex().c_str());
  for (size_t i = 0; i < fits_.size(); ++i)
    if (fits_[i].key == key) return static_cast<int>(i);
  int file = -1;
  for (size_t i = 0; i < files_.size(); ++i)
    if (files_[i].path == spec.model) file = static_cast<int>(i);
  if (file < 0) {
    File f;
    f.path = spec.model;
    std::string err;
    f.ok = loadModelFile(pathFromUtf8(spec.model), f.model, &err);
    if (!f.ok && warning) *warning = "Modelo de chuteira não pôde ser carregado (" + err + "); usando a chuteira padrão.";
    files_.push_back(std::move(f));
    file = static_cast<int>(files_.size()) - 1;
  }
  const File& f = files_[static_cast<size_t>(file)];
  if (!f.ok) return -1;

  Matrix rot = MatrixMultiply(spec.zUp ? MatrixRotateX(-PI * 0.5f) : MatrixIdentity(),
                              MatrixRotateY(static_cast<float>(spec.yaw) * DEG2RAD));
  Matrix base = MatrixMultiply(f.model.transform, rot);
  BoundingBox bb = transformedBox(f.model, base);
  Vector3 size = Vector3Subtract(bb.max, bb.min);
  float s = kBootLength * std::clamp(spec.scale, 0.7f, 1.3f) / std::max(size.z, 1e-4f);
  // a model turned the wrong way must not become a giant: keep it foot-sized
  s = std::min({s, 0.16f / std::max(size.x, 1e-4f), 0.24f / std::max(size.y, 1e-4f)});
  Matrix fit = MatrixMultiply(MatrixMultiply(base, MatrixTranslate(-(bb.min.x + bb.max.x) * 0.5f, -bb.min.y, -(bb.min.z + bb.max.z) * 0.5f)),
                              MatrixScale(s, s, s));
  float lift = std::clamp(spec.lift, -0.03f, 0.03f);
  Fit out;
  out.file = file;
  out.key = key;
  out.mirrorRight = spec.leftFoot;
  out.mirrorLeft = !spec.leftFoot;
  Matrix mirror = MatrixScale(-1.0f, 1.0f, 1.0f);
  out.right = MatrixMultiply(MatrixMultiply(fit, out.mirrorRight ? mirror : MatrixIdentity()), MatrixTranslate(-kAnkleX, lift, kBootCenterZ));
  out.left = MatrixMultiply(MatrixMultiply(fit, out.mirrorLeft ? mirror : MatrixIdentity()), MatrixTranslate(kAnkleX, lift, kBootCenterZ));
  out.tint = spec.tint ? Color{spec.color.r, spec.color.g, spec.color.b, 255} : WHITE;
  fits_.push_back(out);
  return static_cast<int>(fits_.size()) - 1;
}

void BootModels::shutdown() {
  for (File& f : files_)
    if (f.ok) unloadModelFile(f.model);
  files_.clear();
  fits_.clear();
}

void BootModels::draw(const ShaderLib& lib, int fit, const Pose& pose) const {
  if (fit < 0 || fit >= static_cast<int>(fits_.size())) return;
  const Fit& ft = fits_[static_cast<size_t>(fit)];
  const Model& m = files_[static_cast<size_t>(ft.file)].model;
  auto foot = [&](const Matrix& local, int bone, bool mirrored) {
    Matrix world = MatrixMultiply(MatrixMultiply(local, pose.skin[static_cast<size_t>(bone)]), pose.model);
    if (mirrored) rlDisableBackfaceCulling();
    for (int i = 0; i < m.meshCount; ++i) {
      Material mm = m.materials[m.meshMaterial ? m.meshMaterial[i] : 0];
      mm.shader = lib.lit;
      Color c = mm.maps[MATERIAL_MAP_DIFFUSE].color;
      mm.maps[MATERIAL_MAP_DIFFUSE].color = Color{static_cast<unsigned char>(c.r * ft.tint.r / 255),
                                                  static_cast<unsigned char>(c.g * ft.tint.g / 255),
                                                  static_cast<unsigned char>(c.b * ft.tint.b / 255), c.a};
      DrawMesh(m.meshes[i], mm, world);
    }
    if (mirrored) rlEnableBackfaceCulling();
  };
  foot(ft.right, kFootR, ft.mirrorRight);
  foot(ft.left, kFootL, ft.mirrorLeft);
}

size_t BootModels::triangles(int fit) const {
  if (fit < 0 || fit >= static_cast<int>(fits_.size())) return 0;
  const Model& m = files_[static_cast<size_t>(fits_[static_cast<size_t>(fit)].file)].model;
  size_t t = 0;
  for (int i = 0; i < m.meshCount; ++i) t += static_cast<size_t>(m.meshes[i].triangleCount);
  return 2 * t;
}

}  // namespace rsf::render
