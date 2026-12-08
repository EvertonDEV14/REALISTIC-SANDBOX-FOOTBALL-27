#pragma once
#include <string>
#include <vector>

#include "core/Color.hpp"
#include "raylib.h"
#include "render/PlayerModel.hpp"
#include "render/Shaders.hpp"

namespace rsf::render {

// Imported boots of one figure. One boot is imported and mirrored for the
// other foot.
struct BootSpec {
  std::string model;  // absolute path, empty = built-in boots
  int yaw = 0;        // 0/90/180/270
  bool zUp = false;
  bool leftFoot = false;
  float scale = 1.0f;
  float lift = 0.0f;
  bool tint = false;
  Rgb color{25, 25, 30};
};

// Boot models of a scene: each file is loaded once and shared by every
// figure wearing it; each figure keeps the fit of its foot bones.
class BootModels {
 public:
  ~BootModels() { shutdown(); }
  // Returns the fit index for this spec (-1 = use the built-in boots).
  int acquire(const BootSpec& spec, std::string* warning);
  void shutdown();
  // Both boots on the foot bones of `pose`.
  void draw(const ShaderLib& lib, int fit, const Pose& pose) const;
  size_t triangles(int fit) const;
  bool empty() const { return fits_.empty(); }

 private:
  struct File {
    std::string path;
    Model model{};
    bool ok = false;
  };
  struct Fit {
    int file = -1;
    Matrix right{}, left{};  // bind space of the foot bones
    bool mirrorRight = false, mirrorLeft = true;
    Color tint = WHITE;
    std::string key;
  };
  std::vector<File> files_;
  std::vector<Fit> fits_;
};

}  // namespace rsf::render
