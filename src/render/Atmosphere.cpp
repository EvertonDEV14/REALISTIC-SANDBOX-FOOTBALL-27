#include "render/Atmosphere.hpp"

#include <algorithm>
#include <cmath>

#include "render/BallModel.hpp"
#include "render/Gfx.hpp"
#include "rlgl.h"

namespace rsf::render {

const char* timeOfDayKey(TimeOfDay t) {
  switch (t) {
    case TimeOfDay::Day: return "day";
    case TimeOfDay::Afternoon: return "afternoon";
    case TimeOfDay::Sunset: return "sunset";
    case TimeOfDay::Night: return "night";
  }
  return "afternoon";
}

const char* timeOfDayLabel(TimeOfDay t) {
  switch (t) {
    case TimeOfDay::Day: return "Dia";
    case TimeOfDay::Afternoon: return "Tarde";
    case TimeOfDay::Sunset: return "Pôr do sol";
    case TimeOfDay::Night: return "Noite";
  }
  return "Tarde";
}

TimeOfDay timeOfDayFromKey(const std::string& key, TimeOfDay fallback) {
  for (int i = 0; i < kTimeOfDayCount; ++i)
    if (key == timeOfDayKey(static_cast<TimeOfDay>(i))) return static_cast<TimeOfDay>(i);
  return fallback;
}

namespace {

struct SkyColors {
  Vector3 zenith, horizon, ground, cloud;
  float stars;
};

SkyColors skyFor(const WeatherSetup& w) {
  SkyColors s{};
  switch (w.time) {
    case TimeOfDay::Day: s = {{0.20f, 0.43f, 0.80f}, {0.66f, 0.79f, 0.92f}, {0.30f, 0.32f, 0.30f}, {0.96f, 0.97f, 1.0f}, 0.0f}; break;
    case TimeOfDay::Afternoon:
      s = {{0.24f, 0.44f, 0.76f}, {0.80f, 0.80f, 0.82f}, {0.30f, 0.30f, 0.28f}, {1.0f, 0.95f, 0.9f}, 0.0f};
      break;
    case TimeOfDay::Sunset:
      s = {{0.16f, 0.22f, 0.45f}, {0.98f, 0.58f, 0.36f}, {0.18f, 0.16f, 0.17f}, {0.95f, 0.62f, 0.52f}, 0.15f};
      break;
    case TimeOfDay::Night: s = {{0.01f, 0.02f, 0.06f}, {0.07f, 0.09f, 0.15f}, {0.03f, 0.03f, 0.04f}, {0.16f, 0.17f, 0.22f}, 1.0f}; break;
  }
  if (w.rain) {
    float k = w.time == TimeOfDay::Night ? 1.0f : 0.55f;
    Vector3 grey = w.time == TimeOfDay::Night ? Vector3{0.05f, 0.06f, 0.08f} : Vector3{0.52f, 0.55f, 0.6f};
    s.zenith = Vector3Lerp(s.zenith, grey, 0.75f * k + 0.2f);
    s.horizon = Vector3Lerp(s.horizon, Vector3Scale(grey, 1.15f), 0.75f);
    s.cloud = Vector3Lerp(s.cloud, Vector3Scale(grey, 0.9f), 0.6f);
    s.stars = 0.0f;
  }
  return s;
}

}  // namespace

bool Atmosphere::init(const WeatherSetup& w, bool clouds, int rainDrops) {
  shutdown();
  weather_ = w;
  clouds_ = clouds;
  gfx::MeshBuilder b;
  b.ellipsoid({0, 0, 0}, {1, 1, 1}, 16, 32, WHITE);
  dome_ = b.build(false);
  Image n = gfx::noiseImage(256, 991u, 4, 5);
  cloudTex_ = gfx::textureFromImage(n, true, true, false);
  UnloadImage(n);
  Image g = blobImage(64);
  glowTex_ = gfx::textureFromImage(g, true, false, false);
  UnloadImage(g);
  material_ = LoadMaterialDefault();
  if (w.rain && rainDrops > 0) {
    int count = std::clamp(rainDrops, 50, 12000);
    drops_.resize(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
      auto& d = drops_[static_cast<size_t>(i)];
      d.p = {(gfx::hash01(static_cast<uint32_t>(i * 3 + 1)) - 0.5f) * 50.0f, gfx::hash01(static_cast<uint32_t>(i * 3 + 2)) * 22.0f,
             (gfx::hash01(static_cast<uint32_t>(i * 3 + 3)) - 0.5f) * 50.0f};
      d.speed = 8.5f + 3.0f * gfx::hash01(static_cast<uint32_t>(i * 7 + 5));
    }
    gfx::MeshBuilder r;
    for (int i = 0; i < count; ++i) {
      Color top{205, 215, 235, 0}, bottom{205, 215, 235, 120};
      uint16_t a = r.vertex({0, 0, 0}, {0, 1, 0}, {0, 0}, top);
      uint16_t c = r.vertex({0, 0, 0}, {0, 1, 0}, {1, 0}, top);
      uint16_t d = r.vertex({0, 0, 0}, {0, 1, 0}, {1, 1}, bottom);
      uint16_t e = r.vertex({0, 0, 0}, {0, 1, 0}, {0, 1}, bottom);
      r.quadIdx(a, c, d, e);
    }
    rain_ = r.build(true);
    rainVerts_.assign(static_cast<size_t>(count) * 12, 0.0f);
  }
  return dome_.vaoId != 0;
}

void Atmosphere::shutdown() {
  gfx::unloadMesh(dome_);
  gfx::unloadMesh(rain_);
  if (cloudTex_.id) UnloadTexture(cloudTex_);
  if (glowTex_.id) UnloadTexture(glowTex_);
  cloudTex_ = glowTex_ = Texture2D{};
  if (material_.maps) MemFree(material_.maps);
  material_ = Material{};
  drops_.clear();
  rainVerts_.clear();
}

Environment Atmosphere::environment(Vector3 viewPos, float time) const {
  Environment e;
  switch (weather_.time) {
    case TimeOfDay::Day:
      e.sunDir = Vector3Normalize({0.22f, -0.93f, -0.30f});
      e.sunColor = {1.02f, 0.99f, 0.93f};
      e.skyAmbient = {0.36f, 0.42f, 0.52f};
      e.groundAmbient = {0.20f, 0.23f, 0.17f};
      e.fogColor = {0.66f, 0.76f, 0.88f};
      e.fogDensity = 0.0010f;
      break;
    case TimeOfDay::Afternoon:
      e.sunDir = Vector3Normalize({0.50f, -0.58f, -0.64f});
      e.sunColor = {1.05f, 0.93f, 0.78f};
      e.skyAmbient = {0.36f, 0.40f, 0.50f};
      e.groundAmbient = {0.21f, 0.22f, 0.16f};
      e.fogColor = {0.78f, 0.79f, 0.82f};
      e.fogDensity = 0.0011f;
      break;
    case TimeOfDay::Sunset:
      e.sunDir = Vector3Normalize({0.78f, -0.24f, -0.58f});
      e.sunColor = {0.95f, 0.62f, 0.42f};
      e.skyAmbient = {0.42f, 0.42f, 0.52f};  // floodlights already on
      e.groundAmbient = {0.24f, 0.22f, 0.2f};
      e.fogColor = {0.75f, 0.55f, 0.45f};
      e.fogDensity = 0.0013f;
      break;
    case TimeOfDay::Night:
      // key light = the floodlights as a whole (high, slightly towards the far stand)
      e.sunDir = Vector3Normalize({0.12f, -0.92f, -0.36f});
      e.sunColor = {0.86f, 0.88f, 0.94f};
      e.skyAmbient = {0.34f, 0.36f, 0.44f};
      e.groundAmbient = {0.20f, 0.21f, 0.2f};
      e.fogColor = {0.05f, 0.06f, 0.09f};
      e.fogDensity = 0.0016f;
      break;
  }
  if (weather_.rain) {
    float k = weather_.time == TimeOfDay::Night ? 0.85f : 0.6f;
    e.sunColor = Vector3Scale(e.sunColor, k);
    e.skyAmbient = Vector3Scale(e.skyAmbient, 1.12f);
    e.fogColor = weather_.time == TimeOfDay::Night ? Vector3{0.07f, 0.08f, 0.1f} : Vector3{0.55f, 0.58f, 0.63f};
    e.fogDensity *= 2.4f;
    e.wet = 0.75f;
  }
  e.viewPos = viewPos;
  e.time = time;
  return e;
}

void Atmosphere::grassColors(Vector3& a, Vector3& b) const {
  a = {0.372f, 0.571f, 0.208f};
  b = {0.296f, 0.49f, 0.146f};
  if (weather_.time == TimeOfDay::Sunset) {
    a = {0.33f, 0.56f, 0.2f};
    b = {0.27f, 0.475f, 0.155f};
  } else if (weather_.time == TimeOfDay::Night) {
    a = {0.391f, 0.546f, 0.216f};
    b = {0.297f, 0.451f, 0.161f};
  }
}

void Atmosphere::drawSky(const ShaderLib& lib, const Camera3D& cam, float time) const {
  if (!dome_.vaoId) return;
  SkyColors s = skyFor(weather_);
  Environment e = environment(cam.position, time);
  const Shader& sh = lib.sky;
  gfx::setVec3(sh, lib.skyU.zenith, s.zenith);
  gfx::setVec3(sh, lib.skyU.horizon, s.horizon);
  gfx::setVec3(sh, lib.skyU.ground, s.ground);
  bool sun = weather_.time != TimeOfDay::Night && !weather_.rain;
  gfx::setVec3(sh, lib.skyU.sunDir, e.sunDir);
  gfx::setVec3(sh, lib.skyU.sunColor, sun ? e.sunColor : Vector3{0, 0, 0});
  gfx::setFloat(sh, lib.skyU.sunSize, weather_.time == TimeOfDay::Sunset ? 2.2f : 1.0f);
  gfx::setFloat(sh, lib.skyU.stars, s.stars);
  float clouds = clouds_ ? (weather_.rain ? 0.95f : weather_.clouds) : 0.0f;
  gfx::setFloat(sh, lib.skyU.clouds, clouds);
  gfx::setVec3(sh, lib.skyU.cloudColor, s.cloud);
  gfx::setFloat(sh, lib.skyU.time, time);
  Material m = material_;
  m.shader = sh;
  m.maps[MATERIAL_MAP_DIFFUSE].texture = cloudTex_;
  rlDisableDepthTest();
  rlDisableDepthMask();
  rlDisableBackfaceCulling();
  DrawMesh(dome_, m, MatrixMultiply(MatrixScale(900, 900, 900), MatrixTranslate(cam.position.x, cam.position.y, cam.position.z)));
  rlEnableBackfaceCulling();
  rlEnableDepthMask();
  rlEnableDepthTest();
}

void Atmosphere::updateRain(float dt, Vector3 camPos, float time) {
  if (drops_.empty() || !rain_.vaoId) return;
  (void)time;
  float wind = weather_.wind * 2.5f;
  for (auto& d : drops_) {
    d.p.y -= d.speed * dt;
    d.p.x += wind * dt;
    if (d.p.y < 0.0f) d.p.y += 22.0f;
    if (d.p.x > 25.0f) d.p.x -= 50.0f;
  }
  (void)camPos;
}

void Atmosphere::drawRain(const Camera3D& cam) const {
  if (drops_.empty() || !rain_.vaoId) return;
  Vector3 fwd = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
  Vector3 center = Vector3Add(cam.position, Vector3Scale(fwd, 16.0f));
  center.y = std::max(0.0f, cam.position.y - 14.0f);
  float wind = weather_.wind * 2.5f;
  Vector3 vel{wind, -9.5f, 0.0f};
  std::vector<float>& v = const_cast<std::vector<float>&>(rainVerts_);
  size_t k = 0;
  for (const auto& d : drops_) {
    Vector3 bottom = Vector3Add(center, {d.p.x, d.p.y, d.p.z});
    Vector3 top = Vector3Subtract(bottom, Vector3Scale(vel, 0.045f));
    Vector3 view = Vector3Normalize(Vector3Subtract(bottom, cam.position));
    Vector3 side = Vector3Normalize(Vector3CrossProduct(vel, view));
    side = Vector3Scale(side, 0.009f);
    Vector3 q[4] = {Vector3Subtract(top, side), Vector3Add(top, side), Vector3Add(bottom, side), Vector3Subtract(bottom, side)};
    for (auto& p : q) {
      v[k++] = p.x;
      v[k++] = p.y;
      v[k++] = p.z;
    }
  }
  UpdateMeshBuffer(rain_, 0, v.data(), static_cast<int>(v.size() * sizeof(float)), 0);
  Material m = material_;
  m.shader = Shader{rlGetShaderIdDefault(), rlGetShaderLocsDefault()};
  m.maps[MATERIAL_MAP_DIFFUSE].texture = Texture2D{rlGetTextureIdDefault(), 1, 1, 1, 7};
  m.maps[MATERIAL_MAP_DIFFUSE].color = weather_.time == TimeOfDay::Night ? Color{230, 235, 255, 200} : Color{255, 255, 255, 170};
  rlDisableDepthMask();
  rlDisableBackfaceCulling();
  DrawMesh(rain_, m, MatrixIdentity());
  rlEnableBackfaceCulling();
  rlEnableDepthMask();
}

void Atmosphere::drawGlows(const Camera3D& cam, const std::vector<Vector3>& lamps, float size) const {
  if (!floodlightsOn() || lamps.empty() || !glowTex_.id) return;
  rlDrawRenderBatchActive();
  rlDisableDepthMask();
  BeginBlendMode(BLEND_ADDITIVE);
  Color tint = weather_.time == TimeOfDay::Night ? Color{255, 250, 235, 150} : Color{255, 240, 220, 90};
  for (const Vector3& p : lamps) DrawBillboard(cam, glowTex_, p, size, tint);
  EndBlendMode();
  rlDrawRenderBatchActive();
  rlEnableDepthMask();
}

}  // namespace rsf::render
