#include "render/GoalNet.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "render/Gfx.hpp"
#include "rlgl.h"

namespace rsf::render {

using namespace match;

namespace {

constexpr float kFrameZ = kGoalHalfWidth + kPostRadius;  // centre of the posts
constexpr float kBarY = kGoalHeight + kPostRadius;      // centre of the crossbar
constexpr float kNetSide = kGoalHalfWidth + 0.02f;       // side panels (NetCloth)
constexpr float kStanchionGap = 0.32f;                   // behind and outside the back corners of the net
constexpr float kStanchionHeight = 3.05f;
constexpr float kStanchionRadius = 0.035f;
constexpr int kMeshPx = kNetTexSize / 4;                 // pixels per mesh of the texture

// Coverage of the cords and knots at one texel, and how lit the cord is
// there (round cords: darker at their edges, a braid along them).
void netTexel(float x, float y, float& alpha, float& shade) {
  const float cell = static_cast<float>(kMeshPx);
  const float halfCord = 2.3f, knot = 3.5f;
  float fx = std::fmod(x, cell), fy = std::fmod(y, cell);
  float dx = std::min(fx, cell - fx), dy = std::min(fy, cell - fy);  // distance to the vertical / horizontal cord
  float cv = std::clamp(halfCord + 0.5f - dx, 0.0f, 1.0f);
  float ch = std::clamp(halfCord + 0.5f - dy, 0.0f, 1.0f);
  float ck = std::clamp(knot + 0.5f - std::hypot(dx, dy), 0.0f, 1.0f);
  alpha = std::max({cv, ch, ck});
  if (alpha <= 0.0f) {
    shade = 1.0f;
    return;
  }
  // the nearer cord decides the look of the texel
  bool vertical = dx < dy;
  float across = std::min(1.0f, (vertical ? dx : dy) / halfCord);
  float along = vertical ? y : x;
  float braid = 0.5f + 0.5f * std::sin(along * (2.0f * PI / 5.0f) + (vertical ? 0.0f : 1.7f));
  shade = (0.86f + 0.14f * (1.0f - across * across)) * (0.93f + 0.07f * braid);
  if (ck > 0.0f) shade = std::max(shade, 0.9f + 0.1f * ck);
}

void addRing(gfx::MeshBuilder& b, Vector3 c, float r, float thick, Color col) {
  b.cylinder({c.x, c.y, c.z}, {c.x, c.y + thick, c.z}, r, r, 12, col, true);
}

}  // namespace

Image netMeshImage() {
  const int S = kNetTexSize;
  Image img = GenImageColor(S, S, BLANK);
  auto* px = static_cast<Color*>(img.data);
  for (int y = 0; y < S; ++y)
    for (int x = 0; x < S; ++x) {
      float a = 0.0f, shade = 1.0f;
      // 4 x 4 samples per texel: smooth cords at every size
      float acc = 0.0f, lit = 0.0f;
      for (int sy = 0; sy < 4; ++sy)
        for (int sx = 0; sx < 4; ++sx) {
          netTexel(static_cast<float>(x) + (static_cast<float>(sx) + 0.5f) / 4.0f,
                   static_cast<float>(y) + (static_cast<float>(sy) + 0.5f) / 4.0f, a, shade);
          acc += a;
          lit += a * shade;
        }
      float cov = acc / 16.0f;
      float tone = acc > 0.0f ? lit / acc : 1.0f;
      auto v = static_cast<unsigned char>(std::lround(255.0f * std::clamp(tone, 0.0f, 1.0f)));
      px[y * S + x] = Color{v, v, v, static_cast<unsigned char>(std::lround(255.0f * cov))};
    }
  return img;
}

Image netMeshMipmapped() {
  Image base = netMeshImage();
  const int S = base.width;
  int levels = 1;
  size_t total = 0;
  for (int s = S; s >= 1; s /= 2, ++levels) total += static_cast<size_t>(s) * static_cast<size_t>(s) * 4;
  --levels;
  auto* data = static_cast<unsigned char*>(MemAlloc(static_cast<unsigned int>(total)));
  std::memcpy(data, base.data, static_cast<size_t>(S) * S * 4);
  // plain averages (coverage and colour weighted by coverage) level by level
  std::vector<float> cov(static_cast<size_t>(S) * S), tone(static_cast<size_t>(S) * S);
  const auto* p0 = static_cast<const unsigned char*>(base.data);
  for (size_t i = 0; i < cov.size(); ++i) {
    cov[i] = p0[i * 4 + 3] / 255.0f;
    tone[i] = p0[i * 4] / 255.0f;
  }
  size_t offset = static_cast<size_t>(S) * S * 4;
  int size = S;
  for (int level = 1; level < levels; ++level) {
    int half = size / 2;
    std::vector<float> c2(static_cast<size_t>(half) * half), t2(static_cast<size_t>(half) * half);
    for (int y = 0; y < half; ++y)
      for (int x = 0; x < half; ++x) {
        float c = 0.0f, t = 0.0f;
        for (int k = 0; k < 4; ++k) {
          size_t src = static_cast<size_t>(2 * y + k / 2) * size + static_cast<size_t>(2 * x + k % 2);
          c += cov[src];
          t += cov[src] * tone[src];
        }
        size_t dst = static_cast<size_t>(y) * half + x;
        c2[dst] = c / 4.0f;
        t2[dst] = c > 0.0f ? t / c : 1.0f;
        // a distant net keeps its cords: at most twice the averaged coverage
        float boost = std::min(2.0f, 1.0f + 0.3f * static_cast<float>(level));
        auto* out = data + offset + dst * 4;
        auto v = static_cast<unsigned char>(std::lround(255.0f * std::clamp(t2[dst], 0.0f, 1.0f)));
        out[0] = out[1] = out[2] = v;
        out[3] = static_cast<unsigned char>(std::lround(255.0f * std::clamp(c2[dst] * boost, 0.0f, 1.0f)));
      }
    offset += static_cast<size_t>(half) * half * 4;
    cov.swap(c2);
    tone.swap(t2);
    size = half;
  }
  UnloadImage(base);
  Image img{};
  img.data = data;
  img.width = S;
  img.height = S;
  img.mipmaps = levels;
  img.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
  return img;
}

Vector3 GoalNet::stanchionBase(int end, int side) {
  float s = end >= 0 ? 1.0f : -1.0f;
  return {s * (kHalfLength + kGoalDepthGround + kStanchionGap), 0.0f, (side >= 0 ? 1.0f : -1.0f) * (kNetSide + kStanchionGap)};
}

float GoalNet::stanchionHeight() { return kStanchionHeight; }

void GoalNet::init(int end, float spacing, bool simulate, Color netColor, NetTension tension) {
  shutdown();
  end_ = end >= 0 ? 1 : -1;
  simulate_ = simulate;
  netColor_ = netColor;
  cloth_.build(end_, spacing, tension);
  const float s = static_cast<float>(end_);
  auto X = [s](float depth) { return s * (kHalfLength + depth); };

  // ---- Net meshes (one per cloth panel; positions follow the cloth) ----
  for (size_t p = 0; p < meshes_.size(); ++p) {
    const NetCloth::Panel& pan = cloth_.panels()[p];
    gfx::MeshBuilder b;
    for (int j = 0; j <= pan.rows; ++j)
      for (int i = 0; i <= pan.cols; ++i) {
        size_t v = static_cast<size_t>(j * (pan.cols + 1) + i);
        Vector2 sp = pan.span[v];
        b.vertex(cloth_.hung()[static_cast<size_t>(pan.knot[v])], pan.outward, {sp.x / kNetTile, sp.y / kNetTile}, netColor_);
      }
    for (int j = 0; j < pan.rows; ++j)
      for (int i = 0; i < pan.cols; ++i) {
        auto a = static_cast<uint16_t>(j * (pan.cols + 1) + i);
        auto c = static_cast<uint16_t>((j + 1) * (pan.cols + 1) + i + 1);
        b.quadIdx(a, static_cast<uint16_t>(a + 1), c, static_cast<uint16_t>(c - 1));
      }
    meshes_[p] = b.build(true);
  }

  // ---- Frame: posts and crossbar, ground frame, stanchions and cables ----
  gfx::MeshBuilder f;
  const Color white{246, 246, 246, 255}, frameGrey{222, 224, 228, 255};
  const Color stanchion{48, 52, 58, 255}, cable{205, 208, 214, 255};
  const int seg = 14;
  for (float zs : {-1.0f, 1.0f}) {
    f.cylinder({X(0.0f), 0.0f, zs * kFrameZ}, {X(0.0f), kBarY + kPostRadius, zs * kFrameZ}, kPostRadius, kPostRadius, seg, white,
               true);
    // ground frame along the side of the net
    f.cylinder({X(kPostRadius), 0.02f, zs * kNetSide}, {X(kGoalDepthGround), 0.02f, zs * kNetSide}, 0.02f, 0.02f, 6, frameGrey,
               false);
    // stanchion behind the back corner, with its base plate, and the cable
    // that holds the corner of the net
    Vector3 base = stanchionBase(end_, zs > 0.0f ? 1 : -1);
    f.cylinder(base, {base.x, kStanchionHeight, base.z}, kStanchionRadius, kStanchionRadius * 0.85f, 10, stanchion, true);
    addRing(f, base, 0.11f, 0.02f, stanchion);
    Vector3 top{base.x, kStanchionHeight - 0.04f, base.z};
    Vector3 corner{X(kGoalDepthGround), kNetBackTopHeight, zs * kNetSide};
    f.cylinder(top, corner, 0.006f, 0.006f, 5, cable, false);
  }
  f.cylinder({X(0.0f), kBarY, -kFrameZ - kPostRadius}, {X(0.0f), kBarY, kFrameZ + kPostRadius}, kPostRadius, kPostRadius, seg, white,
             true);
  f.cylinder({X(kGoalDepthGround), 0.02f, -kNetSide}, {X(kGoalDepthGround), 0.02f, kNetSide}, 0.02f, 0.02f, 6, frameGrey, false);
  frame_ = f.build(false);

  // ---- Material / texture ----
  Image img = netMeshMipmapped();
  netTex_ = LoadTextureFromImage(img);
  UnloadImage(img);
  if (netTex_.id) {
    SetTextureFilter(netTex_, TEXTURE_FILTER_TRILINEAR);
    SetTextureWrap(netTex_, TEXTURE_WRAP_REPEAT);
  }
  material_ = LoadMaterialDefault();
  uploaded_ = cloth_.revision() - 1;
  upload();
}

void GoalNet::shutdown() {
  for (Mesh& m : meshes_) gfx::unloadMesh(m);
  gfx::unloadMesh(frame_);
  if (netTex_.id) UnloadTexture(netTex_);
  netTex_ = Texture2D{};
  if (material_.maps) MemFree(material_.maps);
  material_ = Material{};
  cloth_ = NetCloth{};
}

void GoalNet::upload() {
  if (uploaded_ == cloth_.revision()) return;
  uploaded_ = cloth_.revision();
  const std::vector<Vector3>& pos = cloth_.positions();
  for (size_t p = 0; p < meshes_.size(); ++p) {
    Mesh& m = meshes_[p];
    if (!m.vaoId) continue;
    const NetCloth::Panel& pan = cloth_.panels()[p];
    const size_t n = pan.knot.size();
    scratchPos_.resize(n);
    scratchNrm_.resize(n);
    for (size_t v = 0; v < n; ++v) scratchPos_[v] = pos[static_cast<size_t>(pan.knot[v])];
    for (int j = 0; j <= pan.rows; ++j)
      for (int i = 0; i <= pan.cols; ++i) {
        auto id = [&](int a, int b) { return static_cast<size_t>(b * (pan.cols + 1) + a); };
        Vector3 du = Vector3Subtract(scratchPos_[id(std::min(i + 1, pan.cols), j)], scratchPos_[id(std::max(i - 1, 0), j)]);
        Vector3 dv = Vector3Subtract(scratchPos_[id(i, std::min(j + 1, pan.rows))], scratchPos_[id(i, std::max(j - 1, 0))]);
        Vector3 nn = Vector3CrossProduct(du, dv);
        if (Vector3DotProduct(nn, pan.outward) < 0.0f) nn = Vector3Negate(nn);
        float l = Vector3Length(nn);
        scratchNrm_[id(i, j)] = l > 1e-6f ? Vector3Scale(nn, 1.0f / l) : pan.outward;
      }
    UpdateMeshBuffer(m, 0, scratchPos_.data(), static_cast<int>(n * sizeof(Vector3)), 0);
    UpdateMeshBuffer(m, 2, scratchNrm_.data(), static_cast<int>(n * sizeof(Vector3)), 0);
  }
}

void GoalNet::update(float dt, const BallState& ball, float time, float wind) {
  if (!frame_.vaoId) return;
  if (simulate_) cloth_.step(dt, ball, time, wind);
  upload();
}

void GoalNet::drawFrame(const ShaderLib& lib) const {
  if (!frame_.vaoId) return;
  Material m = material_;
  m.shader = lib.lit;
  m.maps[MATERIAL_MAP_DIFFUSE].texture = Texture2D{rlGetTextureIdDefault(), 1, 1, 1, 7};
  m.maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
  gfx::setFloat(lib.lit, lib.litU.spec, 0.5f);
  DrawMesh(frame_, m, MatrixIdentity());
  gfx::setFloat(lib.lit, lib.litU.spec, 0.0f);
}

void GoalNet::drawNet(const ShaderLib& lib) const {
  if (!frame_.vaoId) return;
  Material m = material_;
  m.shader = lib.lit;
  m.maps[MATERIAL_MAP_DIFFUSE].texture = netTex_;
  m.maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
  gfx::setFloat(lib.lit, lib.litU.alphaCut, 0.02f);
  gfx::setFloat(lib.lit, lib.litU.twoSided, 1.0f);
  gfx::setFloat(lib.lit, lib.litU.cords, 1.0f);
  rlDisableBackfaceCulling();
  rlDisableDepthMask();
  for (const Mesh& mesh : meshes_)
    if (mesh.vaoId) DrawMesh(mesh, m, MatrixIdentity());
  rlEnableDepthMask();
  rlEnableBackfaceCulling();
  gfx::setFloat(lib.lit, lib.litU.cords, 0.0f);
  gfx::setFloat(lib.lit, lib.litU.alphaCut, 0.5f);
  gfx::setFloat(lib.lit, lib.litU.twoSided, 0.0f);
}

void GoalNet::drawShadow(const ShaderLib& lib, const Matrix& shadowMatrix) const {
  if (!frame_.vaoId) return;
  Material m = material_;
  m.shader = lib.flat;
  m.maps[MATERIAL_MAP_DIFFUSE].texture = Texture2D{rlGetTextureIdDefault(), 1, 1, 1, 7};
  m.maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
  DrawMesh(frame_, m, shadowMatrix);
}

size_t GoalNet::triangles() const {
  size_t t = static_cast<size_t>(frame_.triangleCount);
  for (const Mesh& m : meshes_) t += static_cast<size_t>(m.triangleCount);
  return t;
}

}  // namespace rsf::render
