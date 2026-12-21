#pragma once
#include <cstddef>
#include <string_view>

namespace rsf {

// Container of an image from its first bytes: ".png", ".jpg", ".bmp", ".gif",
// ".qoi" or ".psd". TGA has no signature: a file named .tga (ext, lowercase
// with the dot) with a valid TGA header is ".tga". nullptr when the bytes are
// no image the game can read. Pure byte checks (no decoding).
const char* imageFileType(const unsigned char* data, size_t size, std::string_view ext = {});

}  // namespace rsf
