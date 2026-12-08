#pragma once
#include <filesystem>
#include <string>

#include "imports/MediaLibrary.hpp"

namespace rsf {

struct MediaValidation {
  bool ok = false;
  std::string error;  // readable message in Portuguese when !ok
  MediaProbe probe;
};

// Checks size, signature and decodes the file to make sure the game can use
// it. Never throws; never modifies the file.
MediaValidation validateImageFile(const std::filesystem::path& file);
MediaValidation validateAudioFile(const std::filesystem::path& file);
// Any kind: images, audio and 3D models (see ModelValidator.hpp).
MediaValidation validateMediaFile(const std::filesystem::path& file, MediaKind kind);

inline constexpr long long kMaxImageBytes = 32ll * 1024 * 1024;
inline constexpr long long kMaxAudioBytes = 200ll * 1024 * 1024;
inline constexpr int kMaxImageSide = 8192;

}  // namespace rsf
