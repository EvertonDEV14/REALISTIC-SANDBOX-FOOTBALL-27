#pragma once
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "core/ImageType.hpp"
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

// Keeps PNG and JPG bytes as they are and converts the other readable
// formats (BMP, TGA, GIF, QOI, PSD) to PNG; `ext` becomes the extension of
// what the bytes now hold (".png" or ".jpg"). False, with a readable message,
// when the bytes are not an image the game can decode.
bool normalizeImageBytes(std::vector<unsigned char>& bytes, std::string& ext, std::string* err);

inline constexpr long long kMaxImageBytes = 32ll * 1024 * 1024;
inline constexpr long long kMaxAudioBytes = 200ll * 1024 * 1024;
inline constexpr int kMaxImageSide = 8192;

}  // namespace rsf
