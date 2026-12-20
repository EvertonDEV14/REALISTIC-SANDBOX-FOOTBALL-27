#include "render/VenuePreview.hpp"

#include <algorithm>
#include <cmath>

#include "raymath.h"
#include "render/MatchCamera.hpp"

namespace rsf::render {

namespace {
constexpr double kRebuildPause = 0.45;  // seconds without changes before rebuilding
}

const char* venueViewLabel(VenueView v) {
  switch (v) {
    case VenueView::Aerial: return "Aérea";
    case VenueView::Broadcast: return "Câmera de TV";
    case VenueView::HomeStand: return "Torcida da casa";
  }
  return "";
}

void VenuePreview::shutdown() {
  scene_.shutdown();
  if (rt_.id) UnloadRenderTexture(rt_);
  rt_ = RenderTexture2D{};
  drawn_ = false;
  builtKey_.clear();
  pendingKey_.clear();
}

void VenuePreview::request(const SceneSetup& setup, const std::string& key) {
  if (key == pendingKey_) return;
  pending_ = setup;
  pendingKey_ = key;
  changedAt_ = GetTime();
}

Camera3D VenuePreview::cameraFor(VenueView view, float time) const {
  const StadiumSpec& sp = scene_.stadium().spec();
  float front = scene_.stadium().standFront();
  Camera3D c{};
  c.up = {0.0f, 1.0f, 0.0f};
  c.projection = CAMERA_PERSPECTIVE;
  switch (view) {
    case VenueView::Aerial: {
      // slow orbit high above the stadium
      float dist = 250.0f + 45.0f * static_cast<float>(sp.size) + front * 2.0f;
      float yaw = time * 0.08f + 0.6f, pitch = 34.0f * DEG2RAD;
      c.target = {0.0f, 2.0f, 0.0f};
      c.position = {dist * std::cos(pitch) * std::sin(yaw), dist * std::sin(pitch), dist * std::cos(pitch) * std::cos(yaw)};
      c.fovy = 30.0f;
      break;
    }
    case VenueView::Broadcast: {
      // the main match camera: elevated side view over the near stand
      float sway = std::sin(time * 0.12f) * 14.0f;
      c.position = {sway, 22.0f + 4.0f * static_cast<float>(sp.size), 34.0f + front + 26.0f};
      c.target = {sway * 0.6f, 0.0f, 0.0f};
      c.fovy = 40.0f;
      break;
    }
    case VenueView::HomeStand: {
      // from the pitch towards the home end (ultras, flags and banners),
      // close enough to read the banners hanging on that stand
      Vector3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
      bool banners = false;
      for (const BannerSlot& s : scene_.stadium().bannerSlots()) {
        if (s.section != kLeft) continue;
        lo = Vector3Min(lo, s.center);
        hi = Vector3Max(hi, s.center);
        banners = true;
      }
      if (banners) {
        Vector3 mid = Vector3Scale(Vector3Add(lo, hi), 0.5f);
        float pan = std::sin(time * 0.15f) * (hi.z - lo.z) * 0.3f;
        c.position = {mid.x + 36.0f, 4.0f, 9.0f};
        c.target = {mid.x, mid.y - 1.0f, pan};
        c.fovy = 50.0f;
      } else {  // no generated stands (imported model only)
        float x0 = 52.5f + front;
        float pan = std::sin(time * 0.15f) * 16.0f;
        c.position = {-x0 + 46.0f, 4.0f, 8.0f};
        c.target = {-x0 - 10.0f, 8.0f + 1.5f * static_cast<float>(sp.size), pan};
        c.fovy = 52.0f;
      }
      break;
    }
  }
  return c;
}

void VenuePreview::render(int w, int h, VenueView view, float time, float dt) {
  bool due = updating() && (builtKey_.empty() || GetTime() - changedAt_ >= kRebuildPause);
  if (due) {
    builtKey_ = pendingKey_;
    double t0 = GetTime();
    std::string note;
    failure_.clear();
    if (scene_.init(pending_, &note)) {
      warning_ = note;
    } else {
      failure_ = note.empty() ? "Não foi possível montar a prévia 3D do estádio." : note;
      warning_.clear();
    }
    buildSeconds_ = GetTime() - t0;
  }
  if (!scene_.ready() || w < 16 || h < 16) return;
  if (rt_.id == 0 || rt_.texture.width != w || rt_.texture.height != h) {
    if (rt_.id) UnloadRenderTexture(rt_);
    rt_ = LoadRenderTexture(w, h);
    if (rt_.id == 0) return;
    SetTextureFilter(rt_.texture, TEXTURE_FILTER_BILINEAR);
  }
  SceneFrame f;  // no players: only the venue
  f.officialsVisible = false;
  f.ball.pos = {0.0f, match::kBallRadius, 0.0f};
  f.time = time;
  // supporters alive but calm, with an occasional wave of celebration
  CrowdMood mood;
  float wave = std::pow(std::max(0.0f, std::sin(time * 0.33f)), 6.0f);
  mood.excite = {0.3f + 0.15f * std::sin(time * 0.9f), 0.2f, 0.12f};
  mood.cheer = {0.85f * wave, 0.0f, 0.2f * wave};
  scene_.update(f, mood, std::clamp(dt, 0.0f, 0.1f));
  Camera3D cam = cameraFor(view, time);
  // the TV camera sees the pitch through the stand it is over, as in a match
  std::array<bool, kSectionCount> visible =
      visibleSectionsFor(cam, static_cast<float>(w) / static_cast<float>(h), scene_.stadium().standVolumes(), view == VenueView::Broadcast);
  scene_.renderInto(rt_, cam, f, mood, visible);
  drawn_ = true;
}

}  // namespace rsf::render
