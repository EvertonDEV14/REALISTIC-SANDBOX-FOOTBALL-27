#pragma once
#include <cstdint>
#include <deque>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "players/Appearance.hpp"
#include "raylib.h"
#include "render/PreviewStage.hpp"
#include "teams/Kit.hpp"

namespace rsf::render {

// One portrait: a player's look wearing a kit, over a background gradient
// that is baked into the picture.
struct MinifaceRequest {
  std::string key;      // minifaceKey(): changes whenever the picture would change
  std::string seedKey;  // player id (stable small details)
  Appearance look;
  Kit kit;
  int heightCm = 0;
  PersonFacts facts;    // his age and build (factsOf)
  bool keeper = false;
  Color top{40, 46, 70, 255}, bottom{14, 18, 32, 255};
};

std::string minifaceKey(const std::string& playerId, const Appearance& look, const Kit& kit, int heightCm, const PersonFacts& facts,
                        bool keeper, Color top, Color bottom);

// Camera of the portrait of whoever has his head there (PreviewStage::begin):
// head and shoulders, slightly turned.
struct PortraitView {
  Vector3 target{};
  float distance = 1.0f, yawDeg = 0.0f, pitchDeg = 0.0f, fovy = 30.0f;
  float figureYawDeg = 0.0f, poseTime = 0.4f;  // PreviewStage::drawFigure
};
PortraitView portraitView(PreviewStage::HeadSpan head);

// Minifaces generated from each player's look: head and shoulders drawn by
// the same player model as the match, so a player looks the same in menus,
// line-ups, the HUD and on the pitch. Portraits are rendered into an atlas
// outside the 2D canvas (the app calls process() after the screen's 3D pass,
// a few per frame); until one is ready the caller draws its own placeholder.
// Portraits not used for a while make room for new ones.
class MinifaceCache {
 public:
  static constexpr int kCell = 160;  // pixels of one portrait in the atlas
  static constexpr int kCols = 12;   // 12 x 12 portraits
  static constexpr int kCells = kCols * kCols;
  static constexpr size_t kMaxQueue = 96;

  MinifaceCache() = default;
  MinifaceCache(const MinifaceCache&) = delete;
  MinifaceCache& operator=(const MinifaceCache&) = delete;
  ~MinifaceCache() { shutdown(); }

  // Source rectangle in atlas() of a ready portrait (flipped for
  // DrawTexturePro). False while it is not ready: then queue it with
  // request() unless queued() already says so.
  bool find(const std::string& key, Rectangle* source);
  bool queued(const std::string& key) const { return queued_.count(key) > 0; }
  void request(MinifaceRequest request);
  const Texture2D& atlas() const { return atlas_.texture; }

  // Renders queued portraits that are still wanted (at least one per call,
  // then while `budgetSeconds` lasts, up to `maxCount`). Must run outside the
  // 2D canvas.
  void process(const std::string& savesRoot, const std::string& fontFile, double budgetSeconds, int maxCount);
  void clear();     // forget every portrait
  void shutdown();  // free the GPU resources (before the window closes)

  size_t readyCount() const { return cells_.size(); }
  size_t pendingCount() const { return queue_.size(); }
  bool unavailable() const { return failed_; }

 private:
  bool ensureAtlas();
  int takeCell();

  PreviewStage stage_;
  RenderTexture2D atlas_{};
  bool failed_ = false;
  std::unordered_map<std::string, int> cells_;          // key -> cell
  std::vector<std::string> cellKey_ = std::vector<std::string>(kCells);
  std::vector<uint64_t> lastUse_ = std::vector<uint64_t>(kCells, 0);
  std::deque<MinifaceRequest> queue_;
  std::unordered_set<std::string> queued_;
  std::unordered_map<std::string, uint64_t> wanted_;    // key -> last frame it was asked for
  uint64_t frame_ = 1;
};

MinifaceCache& minifaces();

}  // namespace rsf::render
