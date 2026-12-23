#include "render/Minifaces.hpp"

#include <algorithm>
#include <cstdio>

#include "rlgl.h"

namespace rsf::render {

namespace {
uint64_t fnv1a(std::string_view s, uint64_t h = 1469598103934665603ull) {
  for (unsigned char c : s) h = (h ^ c) * 1099511628211ull;
  return h;
}
}  // namespace

std::string minifaceKey(const std::string& playerId, const Appearance& look, const Kit& kit, int heightCm, const PersonFacts& facts,
                        bool keeper, Color top, Color bottom) {
  uint64_t h = fnv1a(appearanceToJson(look).dump());
  h = fnv1a(kitToJson(kit).dump(), h);
  // (his ratings only by tenths: a training session does not change a face)
  char rest[64];
  std::snprintf(rest, sizeof rest, "%02x%02x%02x%02x%02x%02x|%d|%d|%.0f|%.0f", top.r, top.g, top.b, bottom.r, bottom.g, bottom.b, heightCm,
                facts.age, 10.0f * facts.strength, 10.0f * facts.pace);
  h = fnv1a(rest, h);
  char tail[40];
  std::snprintf(tail, sizeof tail, "|%016llx|%c", static_cast<unsigned long long>(h), keeper ? 'k' : 'o');
  return playerId + tail;
}

PortraitView portraitView(PreviewStage::HeadSpan head) {
  // The camera goes by the head: it sits in the same place of the cell at the
  // same size, whoever it is and however tall (heads differ less than
  // heights do).
  PortraitView v;
  v.target = {0.0f, head.crown - 0.81f * head.size(), 0.0f};
  v.distance = 1.05f * head.size() / PreviewStage::HeadSpan{}.size();
  v.yawDeg = 14.0f;
  v.pitchDeg = 3.0f;
  v.fovy = 30.0f;
  v.figureYawDeg = 0.0f;
  v.poseTime = 0.4f;
  return v;
}

bool MinifaceCache::find(const std::string& key, Rectangle* source) {
  if (failed_) return false;
  auto it = cells_.find(key);
  if (it != cells_.end()) {
    int c = it->second;
    lastUse_[static_cast<size_t>(c)] = frame_;
    if (source) {
      float cx = static_cast<float>((c % kCols) * kCell), cy = static_cast<float>((c / kCols) * kCell);
      float h = static_cast<float>(atlas_.texture.height);
      // render textures are stored upside down: flip the cell
      *source = {cx, h - cy - kCell, static_cast<float>(kCell), -static_cast<float>(kCell)};
    }
    return true;
  }
  wanted_[key] = frame_;
  return false;
}

void MinifaceCache::request(MinifaceRequest r) {
  if (failed_ || queued_.count(r.key) || cells_.count(r.key) || queue_.size() >= kMaxQueue) return;
  wanted_[r.key] = frame_;
  queued_.insert(r.key);
  queue_.push_back(std::move(r));
}

bool MinifaceCache::ensureAtlas() {
  if (atlas_.id) return true;
  const int size = kCell * kCols;
  // colour only: the portraits are copied in 2D, no depth buffer needed
  unsigned int fbo = rlLoadFramebuffer();
  if (!fbo) return false;
  rlEnableFramebuffer(fbo);
  unsigned int tex = rlLoadTexture(nullptr, size, size, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8, 1);
  rlFramebufferAttach(fbo, tex, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
  bool ok = tex != 0 && rlFramebufferComplete(fbo);
  rlDisableFramebuffer();
  if (!ok) {
    if (tex) rlUnloadTexture(tex);
    rlUnloadFramebuffer(fbo);
    return false;
  }
  atlas_.id = fbo;
  atlas_.texture = Texture2D{tex, size, size, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
  atlas_.depth = Texture2D{};
  SetTextureFilter(atlas_.texture, TEXTURE_FILTER_BILINEAR);
  BeginTextureMode(atlas_);
  ClearBackground(BLANK);
  EndTextureMode();
  return true;
}

// A free cell, or the one unused for the longest time (never one shown in
// the last frame).
int MinifaceCache::takeCell() {
  int best = -1;
  for (int c = 0; c < kCells; ++c) {
    const std::string& k = cellKey_[static_cast<size_t>(c)];
    if (k.empty()) return c;
    uint64_t used = lastUse_[static_cast<size_t>(c)];
    if (used + 1 >= frame_) continue;
    if (best < 0 || used < lastUse_[static_cast<size_t>(best)]) best = c;
  }
  if (best >= 0) {
    cells_.erase(cellKey_[static_cast<size_t>(best)]);
    cellKey_[static_cast<size_t>(best)].clear();
  }
  return best;
}

void MinifaceCache::process(const std::string& savesRoot, const std::string& fontFile, double budgetSeconds, int maxCount) {
  ++frame_;
  if (queue_.empty() || failed_) return;
  if (!ensureAtlas()) {
    failed_ = true;
    queue_.clear();
    queued_.clear();
    wanted_.clear();
    return;
  }
  stage_.setFontFile(fontFile);
  double t0 = GetTime();
  int done = 0;
  while (!queue_.empty() && done < maxCount && (done == 0 || GetTime() - t0 < budgetSeconds)) {
    MinifaceRequest r = std::move(queue_.front());
    queue_.pop_front();
    queued_.erase(r.key);
    auto w = wanted_.find(r.key);
    bool stillWanted = w != wanted_.end() && w->second + 2 >= frame_;  // asked for in the last frames
    if (w != wanted_.end()) wanted_.erase(w);
    if (!stillWanted || cells_.count(r.key)) continue;
    int cell = takeCell();
    if (cell < 0) break;  // every portrait is on screen right now
    stage_.setHeadTexture(256);
    stage_.setFigure(r.kit, r.look, 0, r.heightCm, r.keeper ? FigureRole::Keeper : FigureRole::Outfield, r.seedKey, savesRoot,
                     BootSpec{}, nullptr, r.facts);
    if (!stage_.hasFigure()) {
      if (!stage_.failure().empty()) failed_ = true;
      break;
    }
    // head and shoulders, slightly turned, rendered at twice the size and
    // scaled down into the cell (smooth edges without multisampling)
    PortraitView v = portraitView(stage_.head());
    if (!stage_.begin(kCell * 2, kCell * 2, v.target, v.distance, v.yawDeg, v.pitchDeg, r.top, r.bottom, v.fovy)) {
      failed_ = true;
      break;
    }
    stage_.drawFigure(v.figureYawDeg, v.poseTime, 0.0f);
    stage_.end();
    float cx = static_cast<float>((cell % kCols) * kCell), cy = static_cast<float>((cell / kCols) * kCell);
    const Texture2D& t = stage_.texture();
    BeginTextureMode(atlas_);
    DrawTexturePro(t, {0, 0, static_cast<float>(t.width), -static_cast<float>(t.height)},
                   {cx, cy, static_cast<float>(kCell), static_cast<float>(kCell)}, {0, 0}, 0.0f, WHITE);
    EndTextureMode();
    cellKey_[static_cast<size_t>(cell)] = r.key;
    cells_[r.key] = cell;
    lastUse_[static_cast<size_t>(cell)] = frame_;
    ++done;
  }
  if (failed_) {
    queue_.clear();
    queued_.clear();
    wanted_.clear();
  }
  // forget requests nobody looks at any more
  if (wanted_.size() > kMaxQueue * 4) {
    for (auto it = wanted_.begin(); it != wanted_.end();) it = it->second + 2 < frame_ && !queued_.count(it->first) ? wanted_.erase(it) : ++it;
  }
}

void MinifaceCache::clear() {
  cells_.clear();
  std::fill(cellKey_.begin(), cellKey_.end(), std::string());
  std::fill(lastUse_.begin(), lastUse_.end(), 0);
  queue_.clear();
  queued_.clear();
  wanted_.clear();
}

void MinifaceCache::shutdown() {
  clear();
  stage_.shutdown();
  if (atlas_.id) UnloadRenderTexture(atlas_);
  atlas_ = RenderTexture2D{};
}

MinifaceCache& minifaces() {
  static MinifaceCache cache;
  return cache;
}

}  // namespace rsf::render
