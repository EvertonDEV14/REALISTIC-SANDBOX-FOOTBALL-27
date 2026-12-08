#include "render/ObjLoader.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "core/Paths.hpp"
#include "core/Strings.hpp"
#include "raymath.h"
#include "render/Gfx.hpp"
#include "render/ModelFile.hpp"

namespace rsf::render {

namespace fs = std::filesystem;

namespace {

// ---- locale-independent number parsing ----
bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v'; }

void skipSpace(std::string_view& s) {
  size_t i = 0;
  while (i < s.size() && isSpace(s[i])) ++i;
  s.remove_prefix(i);
}

bool parseFloat(std::string_view& s, float& out) {
  skipSpace(s);
  size_t i = 0;
  bool neg = false;
  if (i < s.size() && (s[i] == '+' || s[i] == '-')) neg = s[i++] == '-';
  double v = 0;
  bool digits = false;
  while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
    v = v * 10 + (s[i++] - '0');
    digits = true;
  }
  if (i < s.size() && s[i] == '.') {
    ++i;
    double scale = 0.1;
    while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
      v += (s[i++] - '0') * scale;
      scale *= 0.1;
      digits = true;
    }
  }
  if (!digits) return false;
  if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
    size_t j = i + 1;
    bool eneg = false;
    if (j < s.size() && (s[j] == '+' || s[j] == '-')) eneg = s[j++] == '-';
    int e = 0;
    bool edigits = false;
    while (j < s.size() && s[j] >= '0' && s[j] <= '9') {
      if (e < 400) e = e * 10 + (s[j] - '0');
      ++j;
      edigits = true;
    }
    if (edigits) {
      v *= std::pow(10.0, eneg ? -e : e);
      i = j;
    }
  }
  s.remove_prefix(i);
  out = static_cast<float>(neg ? -v : v);
  return std::isfinite(out);
}

bool parseInt(std::string_view& s, long long& out) {
  size_t i = 0;
  bool neg = false;
  if (i < s.size() && (s[i] == '+' || s[i] == '-')) neg = s[i++] == '-';
  long long v = 0;
  bool digits = false;
  while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
    if (v < 1000000000000LL) v = v * 10 + (s[i] - '0');
    ++i;
    digits = true;
  }
  if (!digits) return false;
  s.remove_prefix(i);
  out = neg ? -v : v;
  return true;
}

std::string_view nextToken(std::string_view& s) {
  skipSpace(s);
  size_t i = 0;
  while (i < s.size() && !isSpace(s[i])) ++i;
  std::string_view t = s.substr(0, i);
  s.remove_prefix(i);
  return t;
}

// OBJ index (1-based, or negative = relative to the end) -> 0-based, -1 if invalid.
long long resolveIndex(long long idx, size_t count) {
  if (idx > 0) return idx <= static_cast<long long>(count) ? idx - 1 : -1;
  if (idx < 0) return -idx <= static_cast<long long>(count) ? static_cast<long long>(count) + idx : -1;
  return -1;
}

struct MaterialInfo {
  std::string name;
  Color color = WHITE;
  std::string texture;  // relative to the model folder
};

bool safeRelative(const std::string& rel) {
  if (rel.empty() || rel.find(':') != std::string::npos) return false;
  fs::path p = pathFromUtf8(rel);
  if (p.is_absolute() || p.has_root_name() || p.has_root_directory()) return false;
  for (const auto& part : p)
    if (part == "..") return false;
  return true;
}

unsigned char unit(float v) { return static_cast<unsigned char>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); }

void parseMtl(const fs::path& file, std::vector<MaterialInfo>& mats, std::map<std::string, int>& byName) {
  std::string text;
  if (!readFileText(file, text, nullptr)) return;
  int cur = -1;
  for (const std::string& raw : str::split(text, '\n')) {
    std::string_view line = raw;
    std::string_view key = nextToken(line);
    if (key == "newmtl") {
      std::string name = str::trim(std::string(line));
      auto it = byName.find(name);
      if (it == byName.end()) {
        mats.push_back({name, WHITE, {}});
        cur = static_cast<int>(mats.size()) - 1;
        byName[name] = cur;
      } else {
        cur = it->second;
      }
    } else if (cur < 0) {
      continue;
    } else if (key == "Kd") {
      float r = 1, g = 1, b = 1;
      if (parseFloat(line, r)) {
        if (!parseFloat(line, g)) g = r;
        if (!parseFloat(line, b)) b = g;
        Color& c = mats[static_cast<size_t>(cur)].color;
        c.r = unit(r);
        c.g = unit(g);
        c.b = unit(b);
      }
    } else if (key == "d" || key == "Tr") {
      float d = 1;
      if (parseFloat(line, d)) mats[static_cast<size_t>(cur)].color.a = unit(key == "d" ? d : 1.0f - d);
    } else if (key == "map_Kd") {
      // options such as "-s 1 1 1" come before the file name, which is last
      std::string rest = str::trim(std::string(line));
      std::vector<std::string> parts;
      for (const std::string& p : str::split(rest, ' '))
        if (!str::trim(p).empty()) parts.push_back(str::trim(p));
      std::string name = rest;
      if (!parts.empty() && parts.front().size() > 1 && parts.front()[0] == '-') name = parts.back();
      std::replace(name.begin(), name.end(), '\\', '/');
      if (safeRelative(name)) mats[static_cast<size_t>(cur)].texture = name;
    }
  }
}

struct Corner {
  int v, vt, vn;  // vn = -1: flat normal of the face
};

struct CornerKey {
  int v, vt, vn;
  bool operator==(const CornerKey& o) const { return v == o.v && vt == o.vt && vn == o.vn; }
};
struct CornerHash {
  size_t operator()(const CornerKey& k) const {
    uint64_t h = static_cast<uint32_t>(k.v);
    h = h * 1000003u ^ static_cast<uint32_t>(k.vt);
    h = h * 1000003u ^ static_cast<uint32_t>(k.vn);
    return static_cast<size_t>(h ^ (h >> 29));
  }
};

}  // namespace

bool parseObj(const fs::path& file, ObjGeometry& out, std::string* err, size_t maxTriangles) {
  out = ObjGeometry{};
  std::string text;
  if (!readFileText(file, text, nullptr)) {
    if (err) *err = "Não foi possível ler o arquivo do modelo.";
    return false;
  }
  fs::path dir = file.parent_path();

  std::vector<Vector3> pos, nrm;
  std::vector<Vector2> uv;
  std::vector<MaterialInfo> mats{{"", WHITE, {}}};  // 0: faces without a material
  std::map<std::string, int> byName;
  std::vector<std::vector<Corner>> tris(1);  // per material: 3 corners per triangle
  int material = 0;
  size_t triangles = 0;
  std::vector<Corner> poly;

  size_t lineNo = 0, start = 0;
  while (start < text.size()) {
    size_t end = text.find('\n', start);
    if (end == std::string::npos) end = text.size();
    std::string_view line(text.data() + start, end - start);
    start = end + 1;
    ++lineNo;
    std::string_view key = nextToken(line);
    if (key.empty() || key[0] == '#') continue;
    if (key == "v") {
      Vector3 p{};
      if (!parseFloat(line, p.x) || !parseFloat(line, p.y) || !parseFloat(line, p.z)) {
        if (err) *err = str::fmt("Vértice inválido na linha %zu do OBJ.", lineNo);
        return false;
      }
      pos.push_back(p);
    } else if (key == "vt") {
      Vector2 t{};
      if (!parseFloat(line, t.x)) {
        if (err) *err = str::fmt("Coordenada de textura inválida na linha %zu do OBJ.", lineNo);
        return false;
      }
      if (!parseFloat(line, t.y)) t.y = 0;
      uv.push_back(t);
    } else if (key == "vn") {
      Vector3 n{};
      if (!parseFloat(line, n.x) || !parseFloat(line, n.y) || !parseFloat(line, n.z)) {
        if (err) *err = str::fmt("Normal inválida na linha %zu do OBJ.", lineNo);
        return false;
      }
      float len = Vector3Length(n);
      nrm.push_back(len > 1e-12f ? Vector3Scale(n, 1.0f / len) : Vector3{0, 1, 0});
    } else if (key == "f") {
      poly.clear();
      for (std::string_view tok = nextToken(line); !tok.empty(); tok = nextToken(line)) {
        long long v = 0, vt = 0, vn = 0;
        std::string_view t = tok;
        bool ok = parseInt(t, v);
        if (ok && !t.empty() && t[0] == '/') {
          t.remove_prefix(1);
          if (!t.empty() && t[0] != '/') ok = parseInt(t, vt);
          if (ok && !t.empty() && t[0] == '/') {
            t.remove_prefix(1);
            ok = parseInt(t, vn);
          }
        }
        long long rv = ok ? resolveIndex(v, pos.size()) : -1;
        long long rt = vt ? resolveIndex(vt, uv.size()) : -2;
        long long rn = vn ? resolveIndex(vn, nrm.size()) : -2;
        if (!ok || !t.empty() || rv < 0 || rt == -1 || rn == -1) {
          if (err) *err = str::fmt("Face com índice inválido na linha %zu do OBJ.", lineNo);
          return false;
        }
        poly.push_back({static_cast<int>(rv), rt >= 0 ? static_cast<int>(rt) : -1, rn >= 0 ? static_cast<int>(rn) : -1});
      }
      if (poly.size() < 3) continue;  // points and lines are not drawn
      triangles += poly.size() - 2;
      if (triangles > maxTriangles) {
        if (err) *err = str::fmt("O modelo tem mais de %zu triângulos.", maxTriangles);
        return false;
      }
      auto& list = tris[static_cast<size_t>(material)];
      for (size_t i = 1; i + 1 < poly.size(); ++i) {  // fan
        list.push_back(poly[0]);
        list.push_back(poly[i]);
        list.push_back(poly[i + 1]);
      }
    } else if (key == "usemtl") {
      std::string name = str::trim(std::string(line));
      auto it = byName.find(name);
      if (it == byName.end()) {
        mats.push_back({name, WHITE, {}});
        material = static_cast<int>(mats.size()) - 1;
        byName[name] = material;
      } else {
        material = it->second;
      }
      if (tris.size() < mats.size()) tris.resize(mats.size());
    } else if (key == "mtllib") {
      std::string rest = str::trim(std::string(line));
      std::vector<std::string> names;
      std::error_code ec;
      if (fs::is_regular_file(dir / pathFromUtf8(rest), ec)) names.push_back(rest);  // name with spaces
      else
        for (const std::string& p : str::split(rest, ' '))
          if (!str::trim(p).empty()) names.push_back(str::trim(p));
      for (std::string n : names) {
        std::replace(n.begin(), n.end(), '\\', '/');
        if (!safeRelative(n)) continue;
        parseMtl(dir / pathFromUtf8(n), mats, byName);
        if (tris.size() < mats.size()) tris.resize(mats.size());
      }
    }
  }
  if (triangles == 0) {
    if (err) *err = "O arquivo OBJ não contém faces.";
    return false;
  }

  // one part per material with faces; corners with the same position,
  // texture coordinate and normal are shared
  for (size_t m = 0; m < tris.size(); ++m) {
    const auto& list = tris[m];
    if (list.empty()) continue;
    ObjGeometry::Part part;
    part.material = static_cast<int>(out.materials.size());
    const MaterialInfo& info = mats[m];
    out.materials.push_back({info.name, info.color, info.texture});
    std::unordered_map<CornerKey, uint32_t, CornerHash> shared;
    part.vertices.reserve(list.size() / 2);
    part.indices.reserve(list.size());
    for (size_t i = 0; i + 2 < list.size(); i += 3) {
      Vector3 p0 = pos[static_cast<size_t>(list[i].v)], p1 = pos[static_cast<size_t>(list[i + 1].v)],
              p2 = pos[static_cast<size_t>(list[i + 2].v)];
      Vector3 face = Vector3CrossProduct(Vector3Subtract(p1, p0), Vector3Subtract(p2, p0));
      float len = Vector3Length(face);
      face = len > 1e-20f ? Vector3Scale(face, 1.0f / len) : Vector3{0, 1, 0};
      for (int k = 0; k < 3; ++k) {
        const Corner& c = list[i + static_cast<size_t>(k)];
        if (c.vn >= 0) {
          CornerKey key{c.v, c.vt, c.vn};
          auto it = shared.find(key);
          if (it != shared.end()) {
            part.indices.push_back(it->second);
            continue;
          }
          shared.emplace(key, static_cast<uint32_t>(part.vertices.size()));
        }
        // without a normal in the file the corner takes the flat normal of its face
        Vector3 n = c.vn >= 0 ? nrm[static_cast<size_t>(c.vn)] : face;
        Vector2 t = c.vt >= 0 ? uv[static_cast<size_t>(c.vt)] : Vector2{0, 0};
        part.indices.push_back(static_cast<uint32_t>(part.vertices.size()));
        part.vertices.push_back({pos[static_cast<size_t>(c.v)], n, {t.x, 1.0f - t.y}});
      }
    }
    out.parts.push_back(std::move(part));
  }
  out.triangles = triangles;
  return true;
}

bool loadObjModel(const fs::path& file, Model& out, std::string* err, size_t maxTriangles) {
  out = Model{};
  ObjGeometry geo;
  if (!parseObj(file, geo, err, maxTriangles)) return false;
  fs::path dir = file.parent_path();

  // 16-bit meshes: a part with more corners is split
  std::vector<Mesh> meshes;
  std::vector<int> meshMat;
  for (const ObjGeometry::Part& part : geo.parts) {
    gfx::MeshBatch batch;
    std::vector<int> local(part.vertices.size(), -1);
    std::vector<uint32_t> touched;
    for (size_t i = 0; i + 2 < part.indices.size(); i += 3) {
      gfx::MeshBuilder& b = batch.reserve(3);
      if (b.vertexCount() == 0) {  // a new mesh started: forget the old local indices
        for (uint32_t v : touched) local[v] = -1;
        touched.clear();
      }
      uint16_t idx[3];
      for (int k = 0; k < 3; ++k) {
        uint32_t g = part.indices[i + static_cast<size_t>(k)];
        if (local[g] < 0) {
          const ObjGeometry::Vertex& v = part.vertices[g];
          local[g] = b.vertex(v.pos, v.nrm, v.uv, WHITE);
          touched.push_back(g);
        }
        idx[k] = static_cast<uint16_t>(local[g]);
      }
      b.triangle(idx[0], idx[1], idx[2]);
    }
    batch.finish();
    for (const Mesh& mesh : batch.meshes()) {
      meshes.push_back(mesh);  // ownership moves to the model
      meshMat.push_back(part.material);
    }
  }

  out.meshCount = static_cast<int>(meshes.size());
  out.meshes = static_cast<Mesh*>(MemAlloc(static_cast<unsigned int>(sizeof(Mesh) * meshes.size())));
  std::memcpy(out.meshes, meshes.data(), sizeof(Mesh) * meshes.size());
  out.meshMaterial = static_cast<int*>(MemAlloc(static_cast<unsigned int>(sizeof(int) * meshMat.size())));
  std::memcpy(out.meshMaterial, meshMat.data(), sizeof(int) * meshMat.size());
  out.materialCount = static_cast<int>(geo.materials.size());
  out.materials = static_cast<Material*>(MemAlloc(static_cast<unsigned int>(sizeof(Material) * geo.materials.size())));
  std::map<std::string, Texture2D> textures;  // a picture used by several materials is loaded once
  for (size_t i = 0; i < geo.materials.size(); ++i) {
    const ObjGeometry::Material& info = geo.materials[i];
    Material mat = LoadMaterialDefault();
    mat.maps[MATERIAL_MAP_DIFFUSE].color = info.color;
    if (!info.texture.empty()) {
      auto it = textures.find(info.texture);
      if (it == textures.end()) it = textures.emplace(info.texture, loadTextureFile(dir / pathFromUtf8(info.texture), 2048, true, true)).first;
      if (it->second.id) mat.maps[MATERIAL_MAP_DIFFUSE].texture = it->second;
    }
    out.materials[i] = mat;
  }
  out.transform = MatrixIdentity();
  return true;
}

}  // namespace rsf::render
