#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "raylib.h"
#include "raymath.h"

// Low-level helpers of the 3D renderer: shader loading for both GLSL
// dialects (desktop GLSL 330 and GLSL ES 100 for a future WebAssembly
// build), mesh construction with 16-bit indices, 3D projection with sane
// clip planes and small procedural textures.
namespace rsf::gfx {

// True when the build targets OpenGL ES 2 / WebGL (GLSL 100 shaders).
bool glslEs();

// Compiles a shader from dialect-neutral sources. Sources use these macros:
//   ATTR (vertex input), VARY (vertex output / fragment input),
//   TEX (texture sampling function) and FRAG (fragment output).
// Returns false (and leaves `out` with id 0) when compilation fails; the
// caller then uses a fallback shader.
bool loadShader(const char* name, const std::string& vsBody, const std::string& fsBody, Shader& out, std::string* err);
void unloadShader(Shader& s);
int uniform(const Shader& s, const char* name);
void setInt(const Shader& s, int loc, int v);
void setFloat(const Shader& s, int loc, float v);
void setVec2(const Shader& s, int loc, Vector2 v);
void setVec3(const Shader& s, int loc, Vector3 v);
void setVec4(const Shader& s, int loc, Vector4 v);
void setColor(const Shader& s, int loc, Color c);  // as vec3 (0..1)
void setColor4(const Shader& s, int loc, Color c);
void setMatrix(const Shader& s, int loc, const Matrix& m);
Vector3 toVec3(Color c);

// 3D mode with explicit clip planes (raylib's default near plane of 0.01 m
// wastes most of the depth buffer precision on a football pitch).
void begin3D(const Camera3D& cam, float nearZ = 0.25f, float farZ = 1600.0f);
void end3D();
// Current view and projection matrices (valid between begin3D and end3D).
Matrix viewMatrix();
Matrix projectionMatrix();

// Mesh construction (positions, normals, uv, uv2, colors, 16-bit indices).
class MeshBuilder {
 public:
  static constexpr size_t kMaxVertices = 65000;

  size_t vertexCount() const { return pos_.size() / 3; }
  size_t indexCount() const { return idx_.size(); }
  size_t triangleCount() const { return idx_.size() / 3; }
  Color vertexColor(size_t v) const { return {col_[v * 4], col_[v * 4 + 1], col_[v * 4 + 2], col_[v * 4 + 3]}; }
  Vector2 vertexUv(size_t v) const { return {uv_[v * 2], uv_[v * 2 + 1]}; }
  Vector2 vertexUv2(size_t v) const { return {uv2_[v * 2], uv2_[v * 2 + 1]}; }
  bool empty() const { return idx_.empty(); }
  bool fits(size_t extraVertices) const { return vertexCount() + extraVertices <= kMaxVertices; }
  void clear();

  uint16_t vertex(Vector3 p, Vector3 n, Vector2 uv, Color c, Vector2 uv2 = {0, 0});
  void triangle(uint16_t a, uint16_t b, uint16_t c);
  void quadIdx(uint16_t a, uint16_t b, uint16_t c, uint16_t d);  // a b c d around the quad

  // Planar quad with a flat normal (computed from the corners). uv spans uv0..uv1.
  void quad(Vector3 a, Vector3 b, Vector3 c, Vector3 d, Color col, Vector2 uv0 = {0, 0}, Vector2 uv1 = {1, 1},
            Vector2 uv2 = {0, 0});
  // Axis-aligned box transformed by `xf` (centered at the origin before the transform).
  void box(const Matrix& xf, Vector3 half, Color col, Vector2 uv2 = {0, 0});
  void box(Vector3 center, Vector3 half, Color col, Vector2 uv2 = {0, 0});
  // Tapered cylinder from a to b (radii ra, rb). uv.x wraps around, uv.y goes a -> b.
  void cylinder(Vector3 a, Vector3 b, float ra, float rb, int segments, Color col, bool caps, Vector2 uv2 = {0, 0});
  // Ellipsoid (rings x segments). uv: x around (0 at +Z, increasing towards +X), y from bottom to top.
  void ellipsoid(Vector3 center, Vector3 radii, int rings, int segments, Color col, Vector2 uv2 = {0, 0},
                 float yMin = -1.0f, float yMax = 1.0f);
  // Appends another builder transformed by xf (normals rotated).
  void append(const MeshBuilder& o, const Matrix& xf);
  // Copies the triangles of `src` whose first vertex color passes `keep`
  // (only the vertices those triangles use are copied).
  void appendTriangles(const MeshBuilder& src, const std::function<bool(Color)>& keep);
  // Applies a transform to the vertices added since `firstVertex`.
  void transform(size_t firstVertex, const Matrix& xf);
  void setUv2(size_t firstVertex, Vector2 uv2);
  void setUv(size_t firstVertex, Vector2 uv);

  // Uploads to the GPU. `dynamic` keeps the CPU copy updatable with UpdateMeshBuffer.
  Mesh build(bool dynamic = false) const;

  const std::vector<float>& positions() const { return pos_; }
  const std::vector<float>& normals() const { return nrm_; }
  const std::vector<uint16_t>& indices() const { return idx_; }

 private:
  std::vector<float> pos_, nrm_, uv_, uv2_;
  std::vector<unsigned char> col_;
  std::vector<uint16_t> idx_;
};

// Geometry bigger than one 16-bit mesh: starts a new builder when full.
class MeshBatch {
 public:
  MeshBuilder& reserve(size_t vertices);  // builder with room for `vertices` more
  void finish(bool dynamic = false);      // uploads the pending builder
  const std::vector<Mesh>& meshes() const { return meshes_; }
  void unload();
  size_t triangles() const { return triangles_; }

 private:
  std::vector<Mesh> meshes_;
  MeshBuilder cur_;
  size_t triangles_ = 0;
};

void unloadMesh(Mesh& m);

// Texture helpers
Texture2D textureFromImage(Image& img, bool mipmaps, bool repeat, bool anisotropic);
// Tileable value noise (0..255 grey), `octaves` of fractal detail.
Image noiseImage(int size, uint32_t seed, int baseCells, int octaves);

// Small deterministic hash used for procedural variation.
inline uint32_t hash32(uint32_t x) {
  x ^= x >> 16;
  x *= 0x7feb352dU;
  x ^= x >> 15;
  x *= 0x846ca68bU;
  x ^= x >> 16;
  return x;
}
inline float hash01(uint32_t x) { return static_cast<float>(hash32(x) & 0xFFFFFF) / static_cast<float>(0xFFFFFF); }  // 0..1

}  // namespace rsf::gfx
