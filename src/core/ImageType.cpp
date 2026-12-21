#include "core/ImageType.hpp"

#include <cstring>

namespace rsf {

const char* imageFileType(const unsigned char* d, size_t n, std::string_view ext) {
  if (d == nullptr) return nullptr;
  auto has = [&](const char* sig) {
    size_t k = std::strlen(sig);
    return n >= k && std::memcmp(d, sig, k) == 0;
  };
  if (has("\x89PNG\r\n\x1a\n")) return ".png";
  if (n > 3 && d[0] == 0xFF && d[1] == 0xD8 && d[2] == 0xFF) return ".jpg";
  if (has("GIF87a") || has("GIF89a")) return ".gif";
  if (has("qoif") && n >= 14) return ".qoi";
  if (has("8BPS") && n >= 26) return ".psd";
  if (has("BM") && n >= 26) return ".bmp";
  if (ext == ".tga" && n >= 18) {
    // TGA header: colour map type 0/1, image type 1-3 (raw) or 9-11 (RLE),
    // a size and a usual pixel depth.
    int type = d[2], depth = d[16];
    int w = d[12] | (d[13] << 8), h = d[14] | (d[15] << 8);
    bool typeOk = (type >= 1 && type <= 3) || (type >= 9 && type <= 11);
    bool depthOk = depth == 8 || depth == 15 || depth == 16 || depth == 24 || depth == 32;
    if (d[1] <= 1 && typeOk && depthOk && w > 0 && h > 0) return ".tga";
  }
  return nullptr;
}

}  // namespace rsf
