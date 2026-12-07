#include "graphics/TextureCache.hpp"

#include <vector>

#include "core/Log.hpp"
#include "core/Strings.hpp"

namespace rsf {

TextureCache& textures() {
  static TextureCache cache;
  return cache;
}

const Texture2D* TextureCache::get(const std::string& rel, int maxSide) {
  if (rel.empty()) return nullptr;
  std::string key = rel + "#" + std::to_string(maxSide);
  auto it = entries_.find(key);
  if (it != entries_.end()) return it->second.ok ? &it->second.tex : nullptr;
  Entry e;
  std::vector<unsigned char> bytes;
  std::string err;
  if (readFileBytes(paths_.resolveSavesRelative(rel), bytes, &err) && !bytes.empty()) {
    bool png = bytes.size() > 4 && bytes[0] == 0x89 && bytes[1] == 'P';
    Image img = LoadImageFromMemory(png ? ".png" : ".jpg", bytes.data(), static_cast<int>(bytes.size()));
    if (img.data) {
      if (img.width > maxSide || img.height > maxSide) {
        float s = static_cast<float>(maxSide) / static_cast<float>(std::max(img.width, img.height));
        ImageResize(&img, std::max(1, static_cast<int>(img.width * s)), std::max(1, static_cast<int>(img.height * s)));
      }
      e.tex = LoadTextureFromImage(img);
      UnloadImage(img);
      if (e.tex.id != 0) {
        GenTextureMipmaps(&e.tex);
        SetTextureFilter(e.tex, TEXTURE_FILTER_TRILINEAR);
        e.ok = true;
      }
    }
  }
  if (!e.ok) log::warn("Imagem indisponível: %s", rel.c_str());
  auto ins = entries_.emplace(key, e).first;
  return ins->second.ok ? &ins->second.tex : nullptr;
}

void TextureCache::invalidate(const std::string& rel) {
  for (auto it = entries_.begin(); it != entries_.end();) {
    if (str::startsWith(it->first, rel + "#")) {
      if (it->second.ok) UnloadTexture(it->second.tex);
      it = entries_.erase(it);
    } else {
      ++it;
    }
  }
}

void TextureCache::clear() {
  if (!IsWindowReady()) {
    entries_.clear();
    return;
  }
  for (auto& [k, e] : entries_)
    if (e.ok) UnloadTexture(e.tex);
  entries_.clear();
}

}  // namespace rsf
