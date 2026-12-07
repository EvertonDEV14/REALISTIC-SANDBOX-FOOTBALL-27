#pragma once
#include <map>
#include <string>

#include "core/Paths.hpp"
#include "raylib.h"

namespace rsf {

// Loads imported images (paths relative to saves/) on demand. Files are read
// through std::filesystem (Unicode-safe) and decoded from memory; very large
// images are downscaled. Failures are remembered until invalidated so a
// broken file never stalls every frame.
class TextureCache {
 public:
  void setRoot(const AppPaths& paths) { paths_ = paths; }
  const Texture2D* get(const std::string& savesRelative, int maxSide = 512);
  void invalidate(const std::string& savesRelative);
  void clear();
  ~TextureCache() { clear(); }

 private:
  struct Entry {
    Texture2D tex{};
    bool ok = false;
  };
  AppPaths paths_;
  std::map<std::string, Entry> entries_;
};

TextureCache& textures();

}  // namespace rsf
