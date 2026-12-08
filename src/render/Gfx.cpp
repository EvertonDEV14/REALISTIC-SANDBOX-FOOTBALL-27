#include "render/Gfx.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/Log.hpp"
#include "rlgl.h"

namespace rsf::gfx {

bool glslEs() {
#if defined(GRAPHICS_API_OPENGL_ES2) || defined(GRAPHICS_API_OPENGL_ES3) || defined(PLATFORM_WEB)
  return true;
#else
  return false;
#endif
}

namespace {

std::string vsHeader() {
  if (glslEs()) return "#version 100\n#define ATTR attribute\n#define VARY varying\n";
  return "#version 330\n#define ATTR in\n#define VARY out\n";
}

std::string fsHeader() {
  if (glslEs())
    return "#version 100\n#extension GL_OES_standard_derivatives : enable\n"
           "#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n"
           "#define VARY varying\n#define TEX texture2D\n#define FRAG gl_FragColor\n";
  return "#version 330\n#define VARY in\n#define TEX texture\nout vec4 rsfFragColor;\n#define FRAG rsfFragColor\n";
}

}  // namespace

bool loadShader(const char* name, const std::string& vsBody, const std::string& fsBody, Shader& out, std::string* err) {
  std::string vs = vsHeader() + vsBody;
  std::string fs = fsHeader() + fsBody;
  Shader s = LoadShaderFromMemory(vs.c_str(), fs.c_str());
  // raylib falls back to its default shader id when compilation fails.
  if (s.id == 0 || s.id == rlGetShaderIdDefault()) {
    if (err) *err = std::string("shader '") + name + "' não compilou (veja o log)";
    log::warn("Shader %s não compilou; usando alternativa simples.", name);
    out = Shader{};
    return false;
  }
  out = s;
  return true;
}

void unloadShader(Shader& s) {
  if (s.id != 0 && s.id != rlGetShaderIdDefault()) UnloadShader(s);
  s = Shader{};
}

int uniform(const Shader& s, const char* name) { return s.id ? GetShaderLocation(s, name) : -1; }
void setInt(const Shader& s, int loc, int v) {
  if (loc >= 0) SetShaderValue(s, loc, &v, SHADER_UNIFORM_INT);
}
void setFloat(const Shader& s, int loc, float v) {
  if (loc >= 0) SetShaderValue(s, loc, &v, SHADER_UNIFORM_FLOAT);
}
void setVec2(const Shader& s, int loc, Vector2 v) {
  if (loc >= 0) SetShaderValue(s, loc, &v, SHADER_UNIFORM_VEC2);
}
void setVec3(const Shader& s, int loc, Vector3 v) {
  if (loc >= 0) SetShaderValue(s, loc, &v, SHADER_UNIFORM_VEC3);
}
void setVec4(const Shader& s, int loc, Vector4 v) {
  if (loc >= 0) SetShaderValue(s, loc, &v, SHADER_UNIFORM_VEC4);
}
Vector3 toVec3(Color c) { return {c.r / 255.0f, c.g / 255.0f, c.b / 255.0f}; }
void setColor(const Shader& s, int loc, Color c) { setVec3(s, loc, toVec3(c)); }
void setColor4(const Shader& s, int loc, Color c) { setVec4(s, loc, {c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, c.a / 255.0f}); }
void setMatrix(const Shader& s, int loc, const Matrix& m) {
  if (loc >= 0) SetShaderValueMatrix(s, loc, m);
}

namespace {
double gPrevNear = 0.01, gPrevFar = 1000.0;
}

void begin3D(const Camera3D& cam, float nearZ, float farZ) {
  gPrevNear = rlGetCullDistanceNear();
  gPrevFar = rlGetCullDistanceFar();
  rlSetClipPlanes(nearZ, farZ);
  BeginMode3D(cam);
  // 3D passes cull back faces; the 2D interface draws shapes of either
  // winding with culling off (see App::initWindow)
  rlEnableBackfaceCulling();
}

void end3D() {
  EndMode3D();  // flushes the batch before the state changes
  rlDisableBackfaceCulling();
  rlSetClipPlanes(gPrevNear, gPrevFar);
}

Matrix viewMatrix() { return rlGetMatrixModelview(); }
Matrix projectionMatrix() { return rlGetMatrixProjection(); }

// ---------------------------------------------------------------------------
// MeshBuilder
// ---------------------------------------------------------------------------
void MeshBuilder::clear() {
  pos_.clear();
  nrm_.clear();
  uv_.clear();
  uv2_.clear();
  col_.clear();
  idx_.clear();
}

uint16_t MeshBuilder::vertex(Vector3 p, Vector3 n, Vector2 t, Color c, Vector2 t2) {
  uint16_t i = static_cast<uint16_t>(vertexCount());
  pos_.insert(pos_.end(), {p.x, p.y, p.z});
  nrm_.insert(nrm_.end(), {n.x, n.y, n.z});
  uv_.insert(uv_.end(), {t.x, t.y});
  uv2_.insert(uv2_.end(), {t2.x, t2.y});
  col_.insert(col_.end(), {c.r, c.g, c.b, c.a});
  return i;
}

void MeshBuilder::triangle(uint16_t a, uint16_t b, uint16_t c) { idx_.insert(idx_.end(), {a, b, c}); }

void MeshBuilder::quadIdx(uint16_t a, uint16_t b, uint16_t c, uint16_t d) {
  triangle(a, b, c);
  triangle(a, c, d);
}

void MeshBuilder::quad(Vector3 a, Vector3 b, Vector3 c, Vector3 d, Color col, Vector2 uv0, Vector2 uv1, Vector2 t2) {
  Vector3 n = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(b, a), Vector3Subtract(d, a)));
  uint16_t i0 = vertex(a, n, {uv0.x, uv0.y}, col, t2);
  uint16_t i1 = vertex(b, n, {uv1.x, uv0.y}, col, t2);
  uint16_t i2 = vertex(c, n, {uv1.x, uv1.y}, col, t2);
  uint16_t i3 = vertex(d, n, {uv0.x, uv1.y}, col, t2);
  quadIdx(i0, i1, i2, i3);
}

void MeshBuilder::box(const Matrix& xf, Vector3 h, Color col, Vector2 t2) {
  size_t first = vertexCount();
  box(Vector3{0, 0, 0}, h, col, t2);
  transform(first, xf);
}

void MeshBuilder::box(Vector3 c, Vector3 h, Color col, Vector2 t2) {
  Vector3 p[8];
  for (int i = 0; i < 8; ++i)
    p[i] = {c.x + ((i & 1) ? h.x : -h.x), c.y + ((i & 2) ? h.y : -h.y), c.z + ((i & 4) ? h.z : -h.z)};
  // faces (outward normals, counter-clockwise seen from outside)
  quad(p[4], p[5], p[7], p[6], col, {0, 0}, {1, 1}, t2);  // +z
  quad(p[1], p[0], p[2], p[3], col, {0, 0}, {1, 1}, t2);  // -z
  quad(p[5], p[1], p[3], p[7], col, {0, 0}, {1, 1}, t2);  // +x
  quad(p[0], p[4], p[6], p[2], col, {0, 0}, {1, 1}, t2);  // -x
  quad(p[6], p[7], p[3], p[2], col, {0, 0}, {1, 1}, t2);  // +y
  quad(p[0], p[1], p[5], p[4], col, {0, 0}, {1, 1}, t2);  // -y
}

void MeshBuilder::cylinder(Vector3 a, Vector3 b, float ra, float rb, int seg, Color col, bool caps, Vector2 t2) {
  Vector3 axis = Vector3Subtract(b, a);
  float len = Vector3Length(axis);
  if (len < 1e-5f) return;
  Vector3 dir = Vector3Scale(axis, 1.0f / len);
  Vector3 ref = std::fabs(dir.y) < 0.95f ? Vector3{0, 1, 0} : Vector3{1, 0, 0};
  Vector3 u = Vector3Normalize(Vector3CrossProduct(ref, dir));
  Vector3 v = Vector3CrossProduct(dir, u);
  float slope = (ra - rb) / len;  // normal tilt for tapered sides
  uint16_t base = static_cast<uint16_t>(vertexCount());
  for (int i = 0; i <= seg; ++i) {
    float t = static_cast<float>(i) / seg;
    float ang = t * 2.0f * PI;
    Vector3 radial = Vector3Add(Vector3Scale(u, std::cos(ang)), Vector3Scale(v, std::sin(ang)));
    Vector3 n = Vector3Normalize(Vector3Add(radial, Vector3Scale(dir, slope)));
    vertex(Vector3Add(a, Vector3Scale(radial, ra)), n, {t, 0}, col, t2);
    vertex(Vector3Add(b, Vector3Scale(radial, rb)), n, {t, 1}, col, t2);
  }
  for (int i = 0; i < seg; ++i) {
    uint16_t i0 = static_cast<uint16_t>(base + i * 2);
    quadIdx(i0, static_cast<uint16_t>(i0 + 2), static_cast<uint16_t>(i0 + 3), static_cast<uint16_t>(i0 + 1));
  }
  if (caps) {
    for (int end = 0; end < 2; ++end) {
      Vector3 c = end ? b : a;
      float r = end ? rb : ra;
      if (r <= 1e-4f) continue;
      Vector3 n = end ? dir : Vector3Negate(dir);
      uint16_t center = vertex(c, n, {0.5f, 0.5f}, col, t2);
      uint16_t first = static_cast<uint16_t>(vertexCount());
      for (int i = 0; i <= seg; ++i) {
        float ang = static_cast<float>(i) / seg * 2.0f * PI;
        Vector3 radial = Vector3Add(Vector3Scale(u, std::cos(ang)), Vector3Scale(v, std::sin(ang)));
        vertex(Vector3Add(c, Vector3Scale(radial, r)), n, {0.5f + 0.5f * std::cos(ang), 0.5f + 0.5f * std::sin(ang)}, col, t2);
      }
      for (int i = 0; i < seg; ++i) {
        if (end) triangle(center, static_cast<uint16_t>(first + i), static_cast<uint16_t>(first + i + 1));
        else triangle(center, static_cast<uint16_t>(first + i + 1), static_cast<uint16_t>(first + i));
      }
    }
  }
}

void MeshBuilder::ellipsoid(Vector3 c, Vector3 r, int rings, int seg, Color col, Vector2 t2, float yMin, float yMax) {
  uint16_t base = static_cast<uint16_t>(vertexCount());
  float a0 = std::asin(std::clamp(yMin, -1.0f, 1.0f)), a1 = std::asin(std::clamp(yMax, -1.0f, 1.0f));
  for (int j = 0; j <= rings; ++j) {
    float t = static_cast<float>(j) / rings;
    float lat = a0 + (a1 - a0) * t;
    float cy = std::sin(lat), cr = std::cos(lat);
    for (int i = 0; i <= seg; ++i) {
      float s = static_cast<float>(i) / seg;
      float lon = s * 2.0f * PI;
      Vector3 unit{std::sin(lon) * cr, cy, std::cos(lon) * cr};
      Vector3 p{c.x + unit.x * r.x, c.y + unit.y * r.y, c.z + unit.z * r.z};
      Vector3 n = Vector3Normalize({unit.x / r.x, unit.y / r.y, unit.z / r.z});
      vertex(p, n, {s, t}, col, t2);
    }
  }
  int stride = seg + 1;
  for (int j = 0; j < rings; ++j)
    for (int i = 0; i < seg; ++i) {
      uint16_t a = static_cast<uint16_t>(base + j * stride + i);
      uint16_t b = static_cast<uint16_t>(a + 1);
      uint16_t d = static_cast<uint16_t>(a + stride);
      uint16_t e = static_cast<uint16_t>(d + 1);
      triangle(a, b, e);
      triangle(a, e, d);
    }
}

void MeshBuilder::append(const MeshBuilder& o, const Matrix& xf) {
  size_t first = vertexCount();
  uint16_t base = static_cast<uint16_t>(first);
  pos_.insert(pos_.end(), o.pos_.begin(), o.pos_.end());
  nrm_.insert(nrm_.end(), o.nrm_.begin(), o.nrm_.end());
  uv_.insert(uv_.end(), o.uv_.begin(), o.uv_.end());
  uv2_.insert(uv2_.end(), o.uv2_.begin(), o.uv2_.end());
  col_.insert(col_.end(), o.col_.begin(), o.col_.end());
  for (uint16_t i : o.idx_) idx_.push_back(static_cast<uint16_t>(base + i));
  transform(first, xf);
}

void MeshBuilder::appendTriangles(const MeshBuilder& src, const std::function<bool(Color)>& keep) {
  std::vector<int> remap(src.vertexCount(), -1);
  for (size_t t = 0; t + 2 < src.idx_.size(); t += 3) {
    if (!keep(src.vertexColor(src.idx_[t]))) continue;
    uint16_t out[3];
    for (size_t k = 0; k < 3; ++k) {
      size_t v = src.idx_[t + k];
      if (remap[v] < 0) {
        Vector3 p{src.pos_[v * 3], src.pos_[v * 3 + 1], src.pos_[v * 3 + 2]};
        Vector3 n{src.nrm_[v * 3], src.nrm_[v * 3 + 1], src.nrm_[v * 3 + 2]};
        Vector2 uv{src.uv_[v * 2], src.uv_[v * 2 + 1]};
        remap[v] = vertex(p, n, uv, src.vertexColor(v), src.vertexUv2(v));
      }
      out[k] = static_cast<uint16_t>(remap[v]);
    }
    triangle(out[0], out[1], out[2]);
  }
}

void MeshBuilder::transform(size_t first, const Matrix& xf) {
  Matrix nm = MatrixTranspose(MatrixInvert(xf));
  for (size_t v = first; v < vertexCount(); ++v) {
    Vector3 p{pos_[v * 3], pos_[v * 3 + 1], pos_[v * 3 + 2]};
    p = Vector3Transform(p, xf);
    pos_[v * 3] = p.x;
    pos_[v * 3 + 1] = p.y;
    pos_[v * 3 + 2] = p.z;
    Vector3 n{nrm_[v * 3], nrm_[v * 3 + 1], nrm_[v * 3 + 2]};
    Vector3 nn{nm.m0 * n.x + nm.m4 * n.y + nm.m8 * n.z, nm.m1 * n.x + nm.m5 * n.y + nm.m9 * n.z,
               nm.m2 * n.x + nm.m6 * n.y + nm.m10 * n.z};
    nn = Vector3Normalize(nn);
    nrm_[v * 3] = nn.x;
    nrm_[v * 3 + 1] = nn.y;
    nrm_[v * 3 + 2] = nn.z;
  }
}

void MeshBuilder::setUv2(size_t first, Vector2 t2) {
  for (size_t v = first; v < vertexCount(); ++v) {
    uv2_[v * 2] = t2.x;
    uv2_[v * 2 + 1] = t2.y;
  }
}

void MeshBuilder::setUv(size_t first, Vector2 t) {
  for (size_t v = first; v < vertexCount(); ++v) {
    uv_[v * 2] = t.x;
    uv_[v * 2 + 1] = t.y;
  }
}

Mesh MeshBuilder::build(bool dynamic) const {
  Mesh m{};
  if (idx_.empty()) return m;
  m.vertexCount = static_cast<int>(vertexCount());
  m.triangleCount = static_cast<int>(idx_.size() / 3);
  auto copy = [](const auto& v) {
    using T = typename std::decay_t<decltype(v)>::value_type;
    T* p = static_cast<T*>(MemAlloc(static_cast<unsigned int>(v.size() * sizeof(T))));
    std::memcpy(p, v.data(), v.size() * sizeof(T));
    return p;
  };
  m.vertices = copy(pos_);
  m.normals = copy(nrm_);
  m.texcoords = copy(uv_);
  m.texcoords2 = copy(uv2_);
  m.colors = copy(col_);
  m.indices = copy(idx_);
  UploadMesh(&m, dynamic);
  return m;
}

MeshBuilder& MeshBatch::reserve(size_t vertices) {
  if (!cur_.fits(vertices)) finish();
  return cur_;
}

void MeshBatch::finish(bool dynamic) {
  if (cur_.empty()) return;
  triangles_ += cur_.indexCount() / 3;
  meshes_.push_back(cur_.build(dynamic));
  cur_.clear();
}

void MeshBatch::unload() {
  for (Mesh& m : meshes_) unloadMesh(m);
  meshes_.clear();
  cur_.clear();
  triangles_ = 0;
}

void unloadMesh(Mesh& m) {
  if (m.vaoId != 0 || m.vertices) UnloadMesh(m);
  m = Mesh{};
}

// ---------------------------------------------------------------------------
// Textures
// ---------------------------------------------------------------------------
Texture2D textureFromImage(Image& img, bool mipmaps, bool repeat, bool anisotropic) {
  if (mipmaps) ImageMipmaps(&img);
  Texture2D t = LoadTextureFromImage(img);
  if (t.id == 0) return t;
  if (mipmaps) SetTextureFilter(t, anisotropic ? TEXTURE_FILTER_ANISOTROPIC_8X : TEXTURE_FILTER_TRILINEAR);
  else SetTextureFilter(t, TEXTURE_FILTER_BILINEAR);
  SetTextureWrap(t, repeat ? TEXTURE_WRAP_REPEAT : TEXTURE_WRAP_CLAMP);
  return t;
}

uint32_t hash32(uint32_t x) {
  x ^= x >> 16;
  x *= 0x7feb352dU;
  x ^= x >> 15;
  x *= 0x846ca68bU;
  x ^= x >> 16;
  return x;
}

float hash01(uint32_t x) { return static_cast<float>(hash32(x) & 0xFFFFFF) / static_cast<float>(0xFFFFFF); }

Image noiseImage(int size, uint32_t seed, int baseCells, int octaves) {
  Image img = GenImageColor(size, size, BLACK);
  auto* px = static_cast<Color*>(img.data);
  std::vector<float> acc(static_cast<size_t>(size) * size, 0.0f);
  float amp = 1.0f, total = 0.0f;
  int cells = std::max(1, baseCells);
  for (int o = 0; o < octaves; ++o) {
    auto lattice = [&](int ix, int iy) {
      ix = ((ix % cells) + cells) % cells;
      iy = ((iy % cells) + cells) % cells;
      return hash01(seed * 7919u + static_cast<uint32_t>(o) * 104729u + static_cast<uint32_t>(iy * cells + ix));
    };
    for (int y = 0; y < size; ++y)
      for (int x = 0; x < size; ++x) {
        float fx = static_cast<float>(x) * cells / size, fy = static_cast<float>(y) * cells / size;
        int ix = static_cast<int>(std::floor(fx)), iy = static_cast<int>(std::floor(fy));
        float tx = fx - ix, ty = fy - iy;
        tx = tx * tx * (3 - 2 * tx);
        ty = ty * ty * (3 - 2 * ty);
        float a = lattice(ix, iy), b = lattice(ix + 1, iy), c = lattice(ix, iy + 1), d = lattice(ix + 1, iy + 1);
        float v = (a + (b - a) * tx) + ((c + (d - c) * tx) - (a + (b - a) * tx)) * ty;
        acc[static_cast<size_t>(y) * size + x] += v * amp;
      }
    total += amp;
    amp *= 0.5f;
    cells *= 2;
  }
  for (size_t i = 0; i < acc.size(); ++i) {
    unsigned char g = static_cast<unsigned char>(std::clamp(acc[i] / total, 0.0f, 1.0f) * 255.0f);
    px[i] = Color{g, g, g, 255};
  }
  return img;
}

}  // namespace rsf::gfx
