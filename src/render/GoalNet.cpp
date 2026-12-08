#include "render/GoalNet.hpp"

#include <algorithm>
#include <cmath>

#include "render/Gfx.hpp"
#include "rlgl.h"

namespace rsf::render {

using namespace match;

namespace {

constexpr float kNetSide = kGoalHalfWidth + 0.02f;  // side panels just outside the inner pocket
constexpr float kFrameZ = kGoalHalfWidth + kPostRadius;
constexpr float kBarY = kGoalHeight + kPostRadius;
constexpr float kTile = 0.48f;  // metres per net texture repeat

// Diamond mesh texture (white cords on transparent background).
Image netImage() {
  const int S = 128;
  Image img = GenImageColor(S, S, BLANK);
  Color* px = static_cast<Color*>(img.data);
  for (int y = 0; y < S; ++y)
    for (int x = 0; x < S; ++x) {
      float u = x + 0.5f, v = y + 0.5f;
      float a = std::fmod(u + v, 32.0f), b = std::fmod(u - v + 256.0f, 32.0f);
      float da = std::min(a, 32.0f - a), db = std::min(b, 32.0f - b);
      float d = std::min(da, db) * 0.7071f;
      float cov = std::clamp(1.6f - d, 0.0f, 1.0f);
      // knots slightly thicker
      float k = std::max(0.0f, 1.0f - std::hypot(da, db) * 0.35f);
      cov = std::max(cov, k);
      px[y * S + x] = Color{255, 255, 255, static_cast<unsigned char>(cov * 255)};
    }
  return img;
}

float kernel(float x) {
  if (x >= 1.0f) return 0.0f;
  float q = 1.0f - x * x;
  return q * q;
}

}  // namespace

void GoalNet::buildMembrane(Membrane& m, int cols, int rows, const std::vector<Vector3>& pts, Vector3 outward) {
  m.cols = cols;
  m.rows = rows;
  m.rest = pts;
  size_t n = pts.size();
  m.normal.assign(n, outward);
  m.disp.assign(n, 0.0f);
  m.vel.assign(n, 0.0f);
  m.pinned.assign(n, 0);
  for (int j = 0; j <= rows; ++j)
    for (int i = 0; i <= cols; ++i)
      if (i == 0 || j == 0 || i == cols || j == rows) m.pinned[m.index(i, j)] = 1;
  float total = 0.0f;
  int count = 0;
  for (int j = 0; j <= rows; ++j)
    for (int i = 0; i < cols; ++i) {
      total += Vector3Distance(pts[m.index(i, j)], pts[m.index(i + 1, j)]);
      ++count;
    }
  m.spacing = count ? total / count : 0.3f;
  // Mesh with uv in metres along the panel
  gfx::MeshBuilder b;
  for (int j = 0; j <= rows; ++j)
    for (int i = 0; i <= cols; ++i) {
      float su = 0.0f, sv = 0.0f;
      if (i > 0) su = Vector3Distance(pts[m.index(0, j)], pts[m.index(i, j)]);
      if (j > 0) sv = Vector3Distance(pts[m.index(i, 0)], pts[m.index(i, j)]);
      b.vertex(pts[m.index(i, j)], outward, {su / kTile, sv / kTile}, netColor_);
    }
  for (int j = 0; j < rows; ++j)
    for (int i = 0; i < cols; ++i) {
      auto a = static_cast<uint16_t>(m.index(i, j));
      b.quadIdx(a, static_cast<uint16_t>(a + 1), static_cast<uint16_t>(m.index(i + 1, j + 1)),
                static_cast<uint16_t>(m.index(i, j + 1)));
    }
  m.mesh = b.build(true);
}

void GoalNet::init(int end, int cols, int rows, bool simulate, Color netColor) {
  shutdown();
  end_ = end >= 0 ? 1 : -1;
  simulate_ = simulate;
  netColor_ = netColor;
  const float s = static_cast<float>(end_);
  auto X = [s](float depth) { return s * (kHalfLength + depth); };
  cols = std::clamp(cols, 6, 60);
  rows = std::clamp(rows, 3, 24);

  // ---- Membranes ----
  {  // back: bottom (2.2, 0) -> top (1.4, 2.3)
    std::vector<Vector3> p;
    for (int j = 0; j <= rows; ++j)
      for (int i = 0; i <= cols; ++i) {
        float t = static_cast<float>(j) / rows;
        float z = -kNetSide + 2.0f * kNetSide * i / cols;
        p.push_back({X(lerpf(kGoalDepthGround, kGoalDepthTop, t)), lerpf(0.0f, kNetBackTopHeight, t), z});
      }
    buildMembrane(nets_[0], cols, rows, p, Vector3Normalize({s * 0.944f, 0.328f, 0.0f}));
  }
  {  // roof: crossbar -> back top bar
    int r = std::max(3, rows / 2);
    std::vector<Vector3> p;
    for (int j = 0; j <= r; ++j)
      for (int i = 0; i <= cols; ++i) {
        float t = static_cast<float>(j) / r;
        float z = -kNetSide + 2.0f * kNetSide * i / cols;
        p.push_back({X(lerpf(0.07f, kGoalDepthTop, t)), lerpf(kGoalHeight + 0.03f, kNetBackTopHeight, t), z});
      }
    buildMembrane(nets_[1], cols, r, p, {0.0f, 1.0f, 0.0f});
  }
  for (int side = 0; side < 2; ++side) {  // sides: post -> back edge
    int c = std::max(4, static_cast<int>(cols * 0.32f));
    std::vector<Vector3> p;
    float z = side == 0 ? -kNetSide : kNetSide;
    for (int j = 0; j <= rows; ++j)
      for (int i = 0; i <= c; ++i) {
        float h = static_cast<float>(j) / rows, u = static_cast<float>(i) / c;
        float yFront = h * (kGoalHeight + 0.03f), yBack = h * kNetBackTopHeight;
        float dBack = netDepthAt(yBack);
        p.push_back({X(0.07f + u * (dBack - 0.07f)), lerpf(yFront, yBack, u), z});
      }
    buildMembrane(nets_[2 + side], c, rows, p, {0.0f, 0.0f, side == 0 ? -1.0f : 1.0f});
  }

  nets_[0].sag = 0.09f;   // back net hangs outwards
  nets_[1].sag = -0.07f;  // roof sags
  nets_[2].sag = nets_[3].sag = 0.05f;

  // ---- Frame ----
  gfx::MeshBuilder f;
  Color white{246, 246, 246, 255}, grey{150, 152, 158, 255};
  int seg = 12;
  for (float zs : {-1.0f, 1.0f}) {
    f.cylinder({X(0.0f), 0.0f, zs * kFrameZ}, {X(0.0f), kBarY + kPostRadius, zs * kFrameZ}, kPostRadius, kPostRadius, seg, white,
               true);
    // supports (box-type goal)
    f.cylinder({X(0.05f), kGoalHeight, zs * kFrameZ}, {X(kGoalDepthTop), kNetBackTopHeight, zs * kFrameZ}, 0.022f, 0.022f, 6, grey,
               false);
    f.cylinder({X(kGoalDepthTop), kNetBackTopHeight, zs * kFrameZ}, {X(kGoalDepthGround), 0.0f, zs * kFrameZ}, 0.024f, 0.024f, 6,
               grey, false);
    f.cylinder({X(0.05f), 0.02f, zs * kFrameZ}, {X(kGoalDepthGround), 0.02f, zs * kFrameZ}, 0.02f, 0.02f, 6, grey, false);
  }
  f.cylinder({X(0.0f), kBarY, -kFrameZ - kPostRadius}, {X(0.0f), kBarY, kFrameZ + kPostRadius}, kPostRadius, kPostRadius, seg, white,
             true);
  f.cylinder({X(kGoalDepthTop), kNetBackTopHeight, -kFrameZ}, {X(kGoalDepthTop), kNetBackTopHeight, kFrameZ}, 0.022f, 0.022f, 6,
             grey, false);
  f.cylinder({X(kGoalDepthGround), 0.02f, -kFrameZ}, {X(kGoalDepthGround), 0.02f, kFrameZ}, 0.02f, 0.02f, 6, grey, false);
  frame_ = f.build(false);

  // ---- Material / texture ----
  Image img = netImage();
  netTex_ = gfx::textureFromImage(img, true, true, true);
  UnloadImage(img);
  material_ = LoadMaterialDefault();
}

void GoalNet::shutdown() {
  for (auto& m : nets_) {
    gfx::unloadMesh(m.mesh);
    m = Membrane{};
  }
  gfx::unloadMesh(frame_);
  if (netTex_.id) UnloadTexture(netTex_);
  netTex_ = Texture2D{};
  if (material_.maps) MemFree(material_.maps);
  material_ = Material{};
}

void GoalNet::stepMembrane(Membrane& m, float dt, const BallState& ball, float time, float wind) {
  const float c2 = 30.0f;     // wave speed squared (m^2/s^2): a fairly loose net
  const float k = 26.0f;      // pull back to the rest shape
  const float damp = 4.2f;    // damping (1/s)
  float h2 = std::max(0.01f, m.spacing * m.spacing);
  int W = m.cols + 1;
  std::vector<float> acc(m.disp.size(), 0.0f);
  for (int j = 1; j < m.rows; ++j)
    for (int i = 1; i < m.cols; ++i) {
      size_t id = m.index(i, j);
      float lap = (m.disp[id - 1] + m.disp[id + 1] + m.disp[id - W] + m.disp[id + W] - 4.0f * m.disp[id]) / h2;
      float w = 0.0f;
      if (wind > 0.0f) {
        const Vector3& p = m.rest[id];
        w = wind * (std::sin(time * 1.7f + p.x * 0.9f + p.z * 1.3f) + 0.6f * std::sin(time * 3.1f + p.y * 2.0f + p.z * 0.7f));
      }
      acc[id] = c2 * lap - k * m.disp[id] - damp * m.vel[id] + w;
    }
  for (size_t id = 0; id < m.disp.size(); ++id) {
    if (m.pinned[id]) continue;
    m.vel[id] += acc[id] * dt;
    m.disp[id] += m.vel[id] * dt;
  }
  // Ball contact: the net cannot pass through the ball.
  Vector3 n0 = m.normal[0];
  Vector3 p0 = m.rest[m.index(m.cols / 2, m.rows / 2)];
  float delta = Vector3DotProduct(Vector3Subtract(ball.pos, p0), n0);  // signed distance (outside > 0)
  const float r = kBallRadius + 0.015f;
  if (std::fabs(delta) < r + 0.8f) {
    Vector3 proj = Vector3Subtract(ball.pos, Vector3Scale(n0, delta));
    float vn = Vector3DotProduct(ball.vel, n0);
    float push = delta < 0.0f ? delta + r : delta - r;  // >0 pushed out, <0 pushed in
    bool inside = delta < 0.0f;
    if ((inside && push > -0.02f) || (!inside && push < 0.02f)) {
      float reach = std::clamp(0.35f + 1.5f * std::fabs(push), 0.35f, 1.7f);
      for (int j = 1; j < m.rows; ++j)
        for (int i = 1; i < m.cols; ++i) {
          size_t id = m.index(i, j);
          float rho = Vector3Distance(m.rest[id], proj);
          float kk = kernel(rho / reach);
          if (kk <= 0.0f) continue;
          float base = m.sag * std::sin(PI * i / m.cols) * std::sin(PI * j / m.rows);
          float need = push * kk - base;
          if (inside && m.disp[id] < need) {
            m.disp[id] = need;
            m.vel[id] = std::max(m.vel[id], vn * kk);
          } else if (!inside && m.disp[id] > need) {
            m.disp[id] = need;
            m.vel[id] = std::min(m.vel[id], vn * kk);
          }
        }
    }
  }
}

void GoalNet::uploadMembrane(Membrane& m) const {
  if (!m.mesh.vaoId) return;
  std::vector<Vector3> pos(m.rest.size());
  for (int j = 0; j <= m.rows; ++j)
    for (int i = 0; i <= m.cols; ++i) {
      size_t id = m.index(i, j);
      float base = m.sag * std::sin(PI * i / m.cols) * std::sin(PI * j / m.rows);
      pos[id] = Vector3Add(m.rest[id], Vector3Scale(m.normal[id], base + m.disp[id]));
    }
  std::vector<Vector3> nrm(m.rest.size());
  for (int j = 0; j <= m.rows; ++j)
    for (int i = 0; i <= m.cols; ++i) {
      size_t id = m.index(i, j);
      Vector3 du = Vector3Subtract(pos[m.index(std::min(i + 1, m.cols), j)], pos[m.index(std::max(i - 1, 0), j)]);
      Vector3 dv = Vector3Subtract(pos[m.index(i, std::min(j + 1, m.rows))], pos[m.index(i, std::max(j - 1, 0))]);
      Vector3 n = Vector3CrossProduct(du, dv);
      if (Vector3DotProduct(n, m.normal[id]) < 0.0f) n = Vector3Negate(n);
      float l = Vector3Length(n);
      nrm[id] = l > 1e-6f ? Vector3Scale(n, 1.0f / l) : m.normal[id];
    }
  UpdateMeshBuffer(m.mesh, 0, pos.data(), static_cast<int>(pos.size() * sizeof(Vector3)), 0);
  UpdateMeshBuffer(m.mesh, 2, nrm.data(), static_cast<int>(nrm.size() * sizeof(Vector3)), 0);
}

void GoalNet::update(float dt, const BallState& ball, float time, float wind) {
  if (!frame_.vaoId) return;
  if (!simulate_) {
    if (accum_ == 0.0f) {
      for (auto& m : nets_) uploadMembrane(m);
      accum_ = 1.0f;
    }
    return;
  }
  dt = std::min(dt, 0.05f);
  bool near = std::fabs(ball.pos.x - end_ * kHalfLength) < 6.0f && std::fabs(ball.pos.z) < kGoalHalfWidth + 3.0f;
  int steps = std::max(1, static_cast<int>(std::ceil(dt / (1.0f / 120.0f))));
  float h = dt / steps;
  BallState far = ball;
  if (!near) far.pos = {0.0f, -50.0f, 0.0f};  // out of reach: skip contact tests
  for (int s = 0; s < steps; ++s)
    for (auto& m : nets_) stepMembrane(m, h, far, time, wind);
  for (auto& m : nets_) uploadMembrane(m);
}

void GoalNet::impulse(Vector3 point, float speed) {
  if (!simulate_) return;
  for (auto& m : nets_)
    for (size_t id = 0; id < m.disp.size(); ++id) {
      if (m.pinned[id]) continue;
      float kk = kernel(Vector3Distance(m.rest[id], point) / 1.2f);
      m.vel[id] += speed * 0.12f * kk * (Vector3DotProduct(Vector3Subtract(m.rest[id], point), m.normal[id]) >= -0.3f ? 1.0f : -1.0f);
    }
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
  Material m = material_;
  m.shader = lib.lit;
  m.maps[MATERIAL_MAP_DIFFUSE].texture = netTex_;
  m.maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
  gfx::setFloat(lib.lit, lib.litU.alphaCut, 0.02f);
  gfx::setFloat(lib.lit, lib.litU.twoSided, 1.0f);
  rlDisableBackfaceCulling();
  rlDisableDepthMask();
  for (const auto& n : nets_)
    if (n.mesh.vaoId) DrawMesh(n.mesh, m, MatrixIdentity());
  rlEnableDepthMask();
  rlEnableBackfaceCulling();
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
  for (const auto& n : nets_) t += static_cast<size_t>(n.mesh.triangleCount);
  return t;
}

}  // namespace rsf::render
