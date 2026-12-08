#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "raylib.h"

namespace rsf::render {

// Geometry read from an OBJ file, ready to upload (no graphics context).
struct ObjGeometry {
  struct Material {
    std::string name;
    Color color = WHITE;   // MTL Kd and d
    std::string texture;   // MTL map_Kd, relative to the model folder (safe path)
  };
  struct Vertex {
    Vector3 pos, nrm;
    Vector2 uv;  // v already flipped for raylib textures
  };
  struct Part {  // all faces of one material, corners shared
    int material = 0;
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
  };
  std::vector<Material> materials;  // only materials with faces
  std::vector<Part> parts;
  size_t triangles = 0;
};

bool parseObj(const std::filesystem::path& file, ObjGeometry& out, std::string* err, size_t maxTriangles = 4000000);

// Wavefront OBJ + MTL loader used instead of raylib's, which reads out of
// bounds when faces have no normals or texture coordinates. Here every index
// is checked (negative, relative indices included), polygons are
// triangulated, missing normals become flat face normals, missing texture
// coordinates become zero, and the MTL diffuse colour, opacity and diffuse
// texture (PNG/JPG next to the model) become the materials. Corners are
// shared through 16-bit index buffers, one or more meshes per material.
// Needs a graphics context (uploads the meshes and textures).
bool loadObjModel(const std::filesystem::path& file, Model& out, std::string* err, size_t maxTriangles = 4000000);

}  // namespace rsf::render
