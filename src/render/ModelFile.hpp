#pragma once
#include <filesystem>
#include <string>

#include "raylib.h"

namespace rsf::render {

// raylib reads model files (and the materials, buffers and textures they
// refer to) by name. These callbacks route every such read through
// std::filesystem, so folders with accents work on Windows too. Installed
// once; idempotent.
void installFileCallbacks();

// Loads a GLB, GLTF or OBJ model with its materials. The working directory
// is moved to the model's folder (wide API) while loading, so relative
// material, buffer and texture names resolve even under Unicode paths.
// Returns false, with `out` empty and a readable message, when nothing
// usable was loaded. Needs the graphics context (main thread).
bool loadModelFile(const std::filesystem::path& file, Model& out, std::string* err);
// Gives borrowed shaders back to raylib and unloads the model.
void unloadModelFile(Model& m);

// PNG/JPG file as a texture (Unicode-safe): downscaled so no side exceeds
// `maxSize`, with mipmaps. Returns an empty texture (id 0) on failure.
Texture2D loadTextureFile(const std::filesystem::path& file, int maxSize, bool mipmaps = true, bool repeat = false);

struct ModelStats {
  int meshes = 0;
  int materials = 0;
  long long vertices = 0;
  long long triangles = 0;
  BoundingBox box{};
  Vector3 size{};
};
ModelStats modelStats(const Model& m);

}  // namespace rsf::render
