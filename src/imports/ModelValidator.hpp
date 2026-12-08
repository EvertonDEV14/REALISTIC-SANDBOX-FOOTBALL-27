#pragma once
#include <filesystem>
#include <string>

#include "imports/MediaLibrary.hpp"
#include "imports/MediaValidator.hpp"

namespace rsf {

// Validation of imported 3D models (GLB, GLTF, OBJ) in two steps:
//
// 1) validateModelFile: file checks that need no graphics context and may
//    run on a worker thread: size, signature, glTF version and JSON, OBJ
//    geometry, and the files the model refers to (materials, buffers,
//    textures). Those must sit inside the model's folder (no absolute paths
//    and no ".."); they are listed in probe.extraFiles so the import copies
//    them along. A missing buffer is an error; a missing texture is not
//    (the model loads without it).
// 2) probeModelGpu (main thread): really loads the model with raylib from
//    where it was copied and measures meshes, vertices and size, checking
//    the limits of the model kind.
MediaValidation validateModelFile(const std::filesystem::path& file, MediaKind kind);
bool probeModelGpu(const std::filesystem::path& file, MediaKind kind, MediaProbe& probe, std::string* err);

inline constexpr long long kMaxModelBytes = 200ll * 1024 * 1024;
long long modelVertexLimit(MediaKind kind);
int modelMeshLimit(MediaKind kind);

// "%20" and friends in glTF URIs.
std::string percentDecode(std::string_view uri);

}  // namespace rsf
