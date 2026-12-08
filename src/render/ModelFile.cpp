#include "render/ModelFile.hpp"

#include <algorithm>
#include <cstring>
#include <vector>

#include "core/Log.hpp"
#include "core/Paths.hpp"
#include "core/Strings.hpp"
#include "render/Gfx.hpp"
#include "render/ObjLoader.hpp"
#include "raymath.h"
#include "rlgl.h"

namespace rsf::render {

namespace {

unsigned char* loadData(const char* fileName, int* dataSize) {
  *dataSize = 0;
  if (!fileName) return nullptr;
  std::vector<unsigned char> bytes;
  if (!readFileBytes(pathFromUtf8(fileName), bytes, nullptr) || bytes.empty() || bytes.size() > 0x7fffffffu) return nullptr;
  auto* out = static_cast<unsigned char*>(MemAlloc(static_cast<unsigned int>(bytes.size())));
  if (!out) return nullptr;
  std::memcpy(out, bytes.data(), bytes.size());
  *dataSize = static_cast<int>(bytes.size());
  return out;
}

// Text mode: CR LF becomes LF, like fopen(..., "rt") on Windows.
char* loadText(const char* fileName) {
  if (!fileName) return nullptr;
  std::vector<unsigned char> bytes;
  if (!readFileBytes(pathFromUtf8(fileName), bytes, nullptr) || bytes.size() > 0x7ffffff0u) return nullptr;
  auto* out = static_cast<char*>(MemAlloc(static_cast<unsigned int>(bytes.size() + 1)));
  if (!out) return nullptr;
  size_t n = 0;
  for (size_t i = 0; i < bytes.size(); ++i) {
    if (bytes[i] == '\r' && i + 1 < bytes.size() && bytes[i + 1] == '\n') continue;
    out[n++] = static_cast<char>(bytes[i]);
  }
  out[n] = '\0';
  return out;
}

}  // namespace

void installFileCallbacks() {
  static bool installed = false;
  if (installed) return;
  installed = true;
  SetLoadFileDataCallback(loadData);
  SetLoadFileTextCallback(loadText);
}

bool loadModelFile(const std::filesystem::path& file, Model& out, std::string* err) {
  installFileCallbacks();
  out = Model{};
  std::error_code ec;
  if (!std::filesystem::is_regular_file(file, ec)) {
    if (err) *err = "Arquivo do modelo não encontrado.";
    return false;
  }
  std::string ext = str::lowerAscii(pathToUtf8(file.extension()));
  if (ext != ".glb" && ext != ".gltf" && ext != ".obj") {
    if (err) *err = "Formato de modelo não suportado (use GLB, GLTF ou OBJ).";
    return false;
  }
  if (ext == ".obj") return loadObjModel(file, out, err);
  // glTF: load by bare name from inside the model's folder (buffers and
  // images are relative to it); the folder is entered with the wide API and
  // the previous working directory is always restored.
  std::filesystem::path previous = std::filesystem::current_path(ec);
  bool moved = false;
  if (!ec && file.has_parent_path()) {
    std::filesystem::current_path(file.parent_path(), ec);
    moved = !ec;
  }
  std::string name = moved ? pathToUtf8(file.filename()) : pathToUtf8(file);
  Model m = LoadModel(name.c_str());
  if (moved || !previous.empty()) std::filesystem::current_path(previous, ec);
  if (m.meshCount <= 0 || m.meshes == nullptr) {
    if (m.meshes || m.materials) UnloadModel(m);
    if (err) *err = "O arquivo não contém malhas 3D que o jogo consiga ler.";
    return false;
  }
  long long vertices = 0;
  for (int i = 0; i < m.meshCount; ++i) vertices += m.meshes[i].vertexCount;
  if (vertices <= 0) {
    UnloadModel(m);
    if (err) *err = "As malhas do modelo estão vazias.";
    return false;
  }
  out = m;
  return true;
}

void unloadModelFile(Model& m) {
  if (m.meshCount <= 0 && m.materialCount <= 0) {
    m = Model{};
    return;
  }
  // raylib's UnloadModel frees the material maps but not their textures
  std::vector<unsigned int> unloaded;
  for (int i = 0; i < m.materialCount; ++i) {
    Material& mat = m.materials[i];
    mat.shader = Shader{rlGetShaderIdDefault(), rlGetShaderLocsDefault()};
    if (!mat.maps) continue;
    for (int k = 0; k <= MATERIAL_MAP_BRDF; ++k) {
      unsigned int id = mat.maps[k].texture.id;
      if (id == 0 || id == rlGetTextureIdDefault() || std::find(unloaded.begin(), unloaded.end(), id) != unloaded.end()) continue;
      unloaded.push_back(id);
      rlUnloadTexture(id);
    }
  }
  UnloadModel(m);
  m = Model{};
}

Texture2D loadTextureFile(const std::filesystem::path& file, int maxSize, bool mipmaps, bool repeat) {
  std::vector<unsigned char> bytes;
  if (!readFileBytes(file, bytes, nullptr) || bytes.size() < 8) return Texture2D{};
  bool png = bytes[0] == 0x89 && bytes[1] == 'P';
  Image img = LoadImageFromMemory(png ? ".png" : ".jpg", bytes.data(), static_cast<int>(bytes.size()));
  if (!img.data) return Texture2D{};
  ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
  int side = std::max(img.width, img.height);
  if (maxSize > 0 && side > maxSize)
    ImageResize(&img, std::max(1, img.width * maxSize / side), std::max(1, img.height * maxSize / side));
  Texture2D t = gfx::textureFromImage(img, mipmaps, repeat, false);
  UnloadImage(img);
  return t;
}

ModelStats modelStats(const Model& m) {
  ModelStats s;
  s.meshes = m.meshCount;
  s.materials = m.materialCount;
  for (int i = 0; i < m.meshCount; ++i) {
    s.vertices += m.meshes[i].vertexCount;
    s.triangles += m.meshes[i].triangleCount;
  }
  if (m.meshCount > 0) {
    s.box = GetModelBoundingBox(m);
    s.size = Vector3Subtract(s.box.max, s.box.min);
  }
  return s;
}

}  // namespace rsf::render
