#pragma once
#include <string>

#include "raylib.h"
#include "render/MatchScene.hpp"

namespace rsf::render {

enum class VenueView : int { Aerial = 0, Broadcast, HomeStand };
inline constexpr int kVenueViewCount = 3;
const char* venueViewLabel(VenueView v);  // "Aérea", "Câmera de TV", "Torcida da casa"

// Live 3D preview of a venue (stadium, pitch, LED boards, crowd, flags and
// banners) for the club and stadium editors. It is a MatchScene without
// players, so it shows exactly what a match draws. The scene is rebuilt
// when its setup changes, after a short pause, so dragging a slider does
// not rebuild it on every frame.
class VenuePreview {
 public:
  VenuePreview() = default;
  VenuePreview(const VenuePreview&) = delete;
  VenuePreview& operator=(const VenuePreview&) = delete;
  ~VenuePreview() { shutdown(); }
  void shutdown();

  // Asks for the scene of `setup`; `key` identifies its contents (the scene
  // is rebuilt only when the key changes).
  void request(const SceneSetup& setup, const std::string& key);
  // Rebuilds when due, then draws a frame into a w x h texture. Must run
  // outside the 2D canvas (Screen::drawWorld).
  void render(int w, int h, VenueView view, float time, float dt);

  bool hasImage() const { return rt_.id != 0 && drawn_; }
  const Texture2D& texture() const { return rt_.texture; }
  // A newer setup is waiting to be built (shown as "atualizando").
  bool updating() const { return !pendingKey_.empty() && pendingKey_ != builtKey_; }
  const std::string& warning() const { return warning_; }
  const std::string& failure() const { return failure_; }
  const SceneStats& stats() const { return scene_.stats(); }
  bool ready() const { return scene_.ready(); }
  bool importedModelLoaded() const { return scene_.ready() && scene_.stadium().hasImportedModel(); }
  double lastBuildSeconds() const { return buildSeconds_; }

 private:
  Camera3D cameraFor(VenueView view, float time) const;

  MatchScene scene_;
  RenderTexture2D rt_{};
  SceneSetup pending_;
  std::string pendingKey_, builtKey_;
  double changedAt_ = 0.0;
  double buildSeconds_ = 0.0;
  bool drawn_ = false;
  std::string warning_, failure_;
};

}  // namespace rsf::render
