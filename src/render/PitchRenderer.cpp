#include "render/PitchRenderer.hpp"

#include <algorithm>
#include <string>
#include <vector>

#include "core/Paths.hpp"
#include "render/Gfx.hpp"
#include "rlgl.h"

namespace rsf::render {

int pitchPatternFromKey(const std::string& key) {
  if (key == "checker") return 1;
  if (key == "circles") return 2;
  if (key == "diagonal") return 3;
  if (key == "plain") return 4;
  return 0;
}

Image grassDetailImage(const std::string& file, int size, bool* fromFile) {
  if (fromFile) *fromFile = false;
  size = std::clamp(size, 16, 2048);
  std::vector<unsigned char> bytes;
  if (!file.empty() && readFileBytes(pathFromUtf8(file), bytes) && bytes.size() > 8) {
    bool png = bytes[0] == 0x89 && bytes[1] == 'P';
    Image img = LoadImageFromMemory(png ? ".png" : ".jpg", bytes.data(), static_cast<int>(bytes.size()));
    if (img.data && img.width >= 16 && img.height >= 16) {
      ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
      if (img.width != size || img.height != size) ImageResize(&img, size, size);
      if (fromFile) *fromFile = true;
      return img;
    }
    if (img.data) UnloadImage(img);
  }
  // Procedural grain with the same encoding (three independent value noises
  // of a few centimetres in the 1.4 m tile, mean 128).
  int s = std::min(size, 256);
  Image r = gfx::noiseImage(s, 4021u, 48, 2);
  Image g = gfx::noiseImage(s, 977u, 32, 2);
  Image b = gfx::noiseImage(s, 3313u, 64, 2);
  Image out = GenImageColor(s, s, Color{128, 128, 128, 255});
  auto* po = static_cast<Color*>(out.data);
  const auto* pr = static_cast<const Color*>(r.data);
  const auto* pg = static_cast<const Color*>(g.data);
  const auto* pb = static_cast<const Color*>(b.data);
  for (int i = 0; i < s * s; ++i) po[i] = Color{pr[i].r, pg[i].r, pb[i].r, 255};
  UnloadImage(r);
  UnloadImage(g);
  UnloadImage(b);
  return out;
}

bool PitchRenderer::init(const PitchLook& look, int grassTexture, bool anisotropic, const std::string& textureFile,
                         std::string* warning) {
  shutdown();
  look_ = look;
  // A grid (not one big quad) keeps per-vertex fog and interpolation precise.
  gfx::MeshBuilder b;
  const float hx = 66.0f, hz = 47.0f;
  const int nx = 12, nz = 8;
  for (int j = 0; j <= nz; ++j)
    for (int i = 0; i <= nx; ++i) {
      float x = -hx + 2 * hx * i / nx, z = -hz + 2 * hz * j / nz;
      b.vertex({x, 0.0f, z}, {0, 1, 0}, {x, z}, WHITE);
    }
  for (int j = 0; j < nz; ++j)
    for (int i = 0; i < nx; ++i) {
      auto a = static_cast<uint16_t>(j * (nx + 1) + i);
      // counter-clockwise seen from above
      b.quadIdx(a, static_cast<uint16_t>(a + nx + 1), static_cast<uint16_t>(a + nx + 2), static_cast<uint16_t>(a + 1));
    }
  mesh_ = b.build(false);
  Image n = gfx::noiseImage(256, 1234u, 8, 4);
  noise_ = gfx::textureFromImage(n, true, true, anisotropic);
  UnloadImage(n);
  if (grassTexture > 0) {
    bool fromFile = false;
    Image d = grassDetailImage(textureFile, grassTexture, &fromFile);
    detail_ = gfx::textureFromImage(d, true, true, anisotropic);
    UnloadImage(d);
    detailFromFile_ = fromFile && detail_.id != 0;
    macro_ = grassTexture >= 512 && detail_.id != 0;
    if (!fromFile && warning) *warning = "Textura do gramado não encontrada; usando um detalhe procedural.";
  }
  material_ = LoadMaterialDefault();
  return mesh_.vaoId != 0;
}

void PitchRenderer::shutdown() {
  gfx::unloadMesh(mesh_);
  if (noise_.id) UnloadTexture(noise_);
  noise_ = Texture2D{};
  if (detail_.id) UnloadTexture(detail_);
  detail_ = Texture2D{};
  detailFromFile_ = false;
  macro_ = false;
  if (material_.maps) MemFree(material_.maps);
  material_ = Material{};
}

void PitchRenderer::draw(const ShaderLib& lib, const GroundShadows* shadows, float wear) const {
  if (!mesh_.vaoId) return;
  const Shader& sh = lib.pitch;
  gfx::setVec3(sh, lib.pitchU.grassA, look_.grassA);
  gfx::setVec3(sh, lib.pitchU.grassB, look_.grassB);
  gfx::setFloat(sh, lib.pitchU.pattern, static_cast<float>(look_.pattern));
  gfx::setVec3(sh, lib.pitchU.lineColor, look_.lines);
  gfx::setFloat(sh, lib.pitchU.wear, wear);
  gfx::setFloat(sh, lib.pitchU.detailOn, detail_.id ? 1.0f : 0.0f);
  gfx::setFloat(sh, lib.pitchU.macroOn, macro_ ? 1.0f : 0.0f);
  gfx::setFloat(sh, lib.pitchU.techArea, look_.technicalAreas ? 1.0f : 0.0f);
  bool sh_on = shadows && shadows->enabled() && shadows->lightCount() > 0;
  gfx::setFloat(sh, lib.pitchU.shadowOn, sh_on ? 1.0f : 0.0f);
  Material m = material_;
  m.shader = sh;
  m.maps[MATERIAL_MAP_DIFFUSE].texture = noise_;
  m.maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
  // the detail sampler always gets a valid texture (it is not read when off)
  m.maps[MATERIAL_MAP_NORMAL].texture = detail_.id ? detail_ : noise_;
  if (sh_on) {
    gfx::setMatrix(sh, lib.pitchU.shadowVP, shadows->viewProj());
    gfx::setVec4(sh, lib.pitchU.shadowWeights, shadows->weights());
    m.maps[MATERIAL_MAP_SPECULAR].texture = shadows->texture();
  } else {
    m.maps[MATERIAL_MAP_SPECULAR].texture = noise_;
  }
  DrawMesh(mesh_, m, MatrixIdentity());
  m.maps[MATERIAL_MAP_SPECULAR].texture = Texture2D{};
  m.maps[MATERIAL_MAP_NORMAL].texture = Texture2D{};
}

}  // namespace rsf::render
