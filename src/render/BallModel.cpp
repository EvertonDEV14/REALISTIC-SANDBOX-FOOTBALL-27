#include "render/BallModel.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include "core/Log.hpp"
#include "core/Paths.hpp"
#include "render/Gfx.hpp"
#include "render/ModelFile.hpp"
#include "rlgl.h"

namespace rsf::render {

using namespace match;

namespace {

// Classic 32-panel ball: 12 pentagons (icosahedron vertices) and 20
// hexagons (icosahedron face centres) as directions from the centre.
struct PanelCenters {
  std::array<Vector3, 32> dir{};
  std::array<bool, 32> pentagon{};
};
const PanelCenters& panelCenters() {
  static const PanelCenters pc = [] {
    PanelCenters p;
    const float phi = (1.0f + std::sqrt(5.0f)) * 0.5f, iphi = 1.0f / phi;
    int n = 0;
    auto add = [&](Vector3 v, bool pent) {
      p.dir[static_cast<size_t>(n)] = Vector3Normalize(v);
      p.pentagon[static_cast<size_t>(n)] = pent;
      ++n;
    };
    for (float a : {-1.0f, 1.0f})
      for (float b : {-phi, phi}) {
        add({0, a, b}, true);
        add({a, b, 0}, true);
        add({b, 0, a}, true);
      }
    for (float a : {-1.0f, 1.0f})
      for (float b : {-1.0f, 1.0f})
        for (float c : {-1.0f, 1.0f}) add({a, b, c}, false);
    for (float a : {-iphi, iphi})
      for (float b : {-phi, phi}) {
        add({0, a, b}, false);
        add({a, b, 0}, false);
        add({b, 0, a}, false);
      }
    return p;
  }();
  return pc;
}

// Built-in ball designs. The texture is equirectangular: row 0 = bottom of
// the sphere, u = 0 at +Z growing towards +X (the uv layout of
// MeshBuilder::ellipsoid).
Image ballImage(const BallLook& look) {
  const int W = 512, H = 256;
  Image img = GenImageColor(W, H, WHITE);
  Color* px = static_cast<Color*>(img.data);
  auto col = [](Rgb c) { return Vector3{c.r / 255.0f, c.g / 255.0f, c.b / 255.0f}; };
  Vector3 base = col(look.primary), sec = col(look.secondary), acc = col(look.accent);
  const PanelCenters& pc = panelCenters();
  auto store = [&](int x, int y, Vector3 c) {
    px[y * W + x] = Color{static_cast<unsigned char>(std::clamp(c.x, 0.0f, 1.0f) * 255),
                          static_cast<unsigned char>(std::clamp(c.y, 0.0f, 1.0f) * 255),
                          static_cast<unsigned char>(std::clamp(c.z, 0.0f, 1.0f) * 255), 255};
  };
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x) {
      float lon = (x + 0.5f) / W * 2.0f * PI;
      float lat = ((y + 0.5f) / H - 0.5f) * PI;
      Vector3 d{std::sin(lon) * std::cos(lat), std::sin(lat), std::cos(lon) * std::cos(lat)};
      if (look.pattern == BallPattern::Classic) {
        float best = -2.0f, second = -2.0f;
        size_t bi = 0;
        for (size_t i = 0; i < pc.dir.size(); ++i) {
          float t = Vector3DotProduct(d, pc.dir[i]);
          if (t > best) {
            second = best;
            best = t;
            bi = i;
          } else if (t > second) {
            second = t;
          }
        }
        Vector3 c = pc.pentagon[bi] ? sec : base;
        // accent ring inside the pentagons
        if (pc.pentagon[bi] && best > 0.975f && best < 0.983f) c = acc;
        float seam = std::clamp((0.014f - (best - second)) / 0.01f, 0.0f, 1.0f);
        store(x, y, Vector3Scale(c, 1.0f - 0.55f * seam));
        continue;
      }
      if (look.pattern == BallPattern::Stripes) {
        Vector3 c = base;
        float band = std::fabs(std::sin(lat * 3.0f + std::sin(lon * 2.0f) * 0.25f));
        if (band > 0.82f) c = sec;
        if (std::fabs(lat) < 0.05f) c = acc;
        float seamLon = std::fabs(std::sin(lon * 3.0f));
        float seam = std::clamp((0.025f - seamLon) / 0.02f, 0.0f, 1.0f) * (std::fabs(lat) < 1.2f ? 1.0f : 0.0f);
        store(x, y, Vector3Scale(c, 1.0f - 0.5f * seam));
        continue;
      }
      Vector3 ad{std::fabs(d.x), std::fabs(d.y), std::fabs(d.z)};
      int face;
      float a, b, m;
      if (ad.x >= ad.y && ad.x >= ad.z) {
        face = d.x > 0 ? 0 : 1;
        m = ad.x;
        a = d.y / m;
        b = d.z / m;
      } else if (ad.y >= ad.z) {
        face = d.y > 0 ? 2 : 3;
        m = ad.y;
        a = d.z / m;
        b = d.x / m;
      } else {
        face = d.z > 0 ? 4 : 5;
        m = ad.z;
        a = d.x / m;
        b = d.y / m;
      }
      if (face % 2) std::swap(a, b);
      Vector3 c = base;
      if (look.pattern == BallPattern::Swoosh) {
        // swoosh: curved band across the panel
        float sw = std::fabs(a - 0.42f * b * b + 0.1f);
        if (sw < 0.16f) c = Vector3Lerp(c, (face / 2) % 2 ? acc : sec, std::clamp((0.16f - sw) / 0.03f, 0.0f, 1.0f));
        float thin = std::fabs(a - 0.42f * b * b - 0.16f);
        if (thin < 0.025f) c = Vector3Lerp(c, sec, 0.8f);
      } else if (std::fabs(a) < 0.08f && std::fabs(b) < 0.5f) {
        c = Vector3Lerp(c, sec, 0.85f);  // plain: a small logo bar on each panel
      }
      // seams along the panel borders
      float edge = std::max(std::fabs(a), std::fabs(b));
      float seam = std::clamp((edge - 0.955f) / 0.03f, 0.0f, 1.0f);
      store(x, y, Vector3Scale(c, 1.0f - 0.55f * seam));
    }
  return img;
}

}  // namespace

Image blobImage(int size) {
  Image img = GenImageColor(size, size, BLANK);
  Color* px = static_cast<Color*>(img.data);
  for (int y = 0; y < size; ++y)
    for (int x = 0; x < size; ++x) {
      float dx = (x + 0.5f) / size * 2 - 1, dy = (y + 0.5f) / size * 2 - 1;
      float d = std::sqrt(dx * dx + dy * dy);
      float a = std::clamp(1.0f - d, 0.0f, 1.0f);
      a = a * a * (3 - 2 * a);
      px[y * size + x] = Color{255, 255, 255, static_cast<unsigned char>(a * 255)};
    }
  return img;
}

bool BallModel::init(const BallLook& look, int segments, std::string* warning) {
  shutdown();
  gfx::MeshBuilder b;
  int seg = std::clamp(segments, 10, 40);
  b.ellipsoid({0, 0, 0}, {kBallRadius, kBallRadius, kBallRadius}, seg / 2 + 2, seg, WHITE);
  mesh_ = b.build(false);
  gfx::MeshBuilder q;
  q.quad({-0.5f, 0, -0.5f}, {-0.5f, 0, 0.5f}, {0.5f, 0, 0.5f}, {0.5f, 0, -0.5f}, WHITE);
  blob_ = q.build(false);
  Image bi = blobImage(64);
  blobTex_ = gfx::textureFromImage(bi, true, false, false);
  UnloadImage(bi);
  material_ = LoadMaterialDefault();

  bool textured = false;
  if (!look.texture.empty()) {
    std::vector<unsigned char> bytes;
    if (readFileBytes(pathFromUtf8(look.texture), bytes) && bytes.size() > 8) {
      bool png = bytes[0] == 0x89 && bytes[1] == 'P';
      Image img = LoadImageFromMemory(png ? ".png" : ".jpg", bytes.data(), static_cast<int>(bytes.size()));
      if (img.data) {
        ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
        if (img.width > 1024) ImageResize(&img, 1024, std::max(1, img.height * 1024 / img.width));
        tex_ = gfx::textureFromImage(img, true, true, true);
        UnloadImage(img);
        textured = tex_.id != 0;
      }
    }
    if (!textured && warning) *warning = "Não foi possível usar a textura da bola; usando o padrão.";
  }
  if (!textured) {
    Image img = ballImage(look);
    tex_ = gfx::textureFromImage(img, true, true, true);
    UnloadImage(img);
  }
  if (!look.model.empty()) {
    fs::path p = pathFromUtf8(look.model);
    std::error_code ec;
    if (fs::exists(p, ec)) {
      std::string loadErr;
      if (loadModelFile(p, model_, &loadErr)) {
        BoundingBox bb = GetModelBoundingBox(model_);
        Vector3 size = Vector3Subtract(bb.max, bb.min);
        float maxDim = std::max({size.x, size.y, size.z});
        if (maxDim > 1e-5f) {
          modelScale_ = 2.0f * kBallRadius / maxDim;
          modelCenter_ = Vector3Scale(Vector3Add(bb.min, bb.max), 0.5f);
          modelLoaded_ = true;
        }
      }
      if (!modelLoaded_) {
        unloadModelFile(model_);
        if (warning) *warning = "Modelo 3D da bola inválido; usando a bola padrão.";
      }
    } else if (warning) {
      *warning = "Arquivo do modelo da bola não encontrado; usando a bola padrão.";
    }
  }
  return mesh_.vaoId != 0;
}

void BallModel::shutdown() {
  gfx::unloadMesh(mesh_);
  gfx::unloadMesh(blob_);
  if (tex_.id) UnloadTexture(tex_);
  if (blobTex_.id) UnloadTexture(blobTex_);
  tex_ = blobTex_ = Texture2D{};
  if (material_.maps) MemFree(material_.maps);
  material_ = Material{};
  if (modelLoaded_) unloadModelFile(model_);  // our shaders are borrowed: raylib's default is given back first
  model_ = Model{};
  modelLoaded_ = false;
}

Matrix BallModel::transform(const BallState& ball) const {
  Matrix r = QuaternionToMatrix(ball.rot);
  Matrix t = MatrixTranslate(ball.pos.x, ball.pos.y, ball.pos.z);
  if (!modelLoaded_) return MatrixMultiply(r, t);
  Matrix c = MatrixTranslate(-modelCenter_.x, -modelCenter_.y, -modelCenter_.z);
  Matrix s = MatrixScale(modelScale_, modelScale_, modelScale_);
  return MatrixMultiply(MatrixMultiply(MatrixMultiply(c, s), r), t);
}

void BallModel::draw(const ShaderLib& lib, const BallState& ball) const {
  if (!mesh_.vaoId) return;
  Matrix xf = transform(ball);
  gfx::setFloat(lib.lit, lib.litU.spec, 0.35f);
  if (modelLoaded_) {
    for (int i = 0; i < model_.meshCount; ++i) {
      Material m = model_.materials[model_.meshMaterial[i]];
      m.shader = lib.lit;
      DrawMesh(model_.meshes[i], m, MatrixMultiply(model_.transform, xf));
    }
  } else {
    Material m = material_;
    m.shader = lib.lit;
    m.maps[MATERIAL_MAP_DIFFUSE].texture = tex_;
    m.maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
    DrawMesh(mesh_, m, xf);
  }
  gfx::setFloat(lib.lit, lib.litU.spec, 0.0f);
}

void BallModel::drawShadow(const ShaderLib& lib, const BallState& ball, const Matrix& shadowMatrix) const {
  if (!mesh_.vaoId) return;
  Material m = material_;
  m.shader = lib.flat;
  m.maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
  DrawMesh(mesh_, m, MatrixMultiply(MatrixTranslate(ball.pos.x, ball.pos.y, ball.pos.z), shadowMatrix));
}

void BallModel::drawBlob(const ShaderLib&, const BallState& ball) const {
  if (!blob_.vaoId) return;
  float h = std::max(0.0f, ball.pos.y - kBallRadius);
  float size = 0.32f + h * 0.08f;
  float alpha = std::clamp(0.55f - h * 0.05f, 0.08f, 0.55f);
  Material m = material_;
  m.shader = Shader{rlGetShaderIdDefault(), rlGetShaderLocsDefault()};
  m.maps[MATERIAL_MAP_DIFFUSE].texture = blobTex_;
  m.maps[MATERIAL_MAP_DIFFUSE].color = Color{0, 0, 0, static_cast<unsigned char>(alpha * 255)};
  rlDisableDepthMask();
  DrawMesh(blob_, m, MatrixMultiply(MatrixScale(size, 1.0f, size), MatrixTranslate(ball.pos.x, 0.012f, ball.pos.z)));
  rlEnableDepthMask();
}

}  // namespace rsf::render
