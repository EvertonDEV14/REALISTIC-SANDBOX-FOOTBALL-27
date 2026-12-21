#include "render/DepthOfField.hpp"

#include <algorithm>
#include <cmath>

#include "core/Log.hpp"
#include "render/Gfx.hpp"
#include "rlgl.h"

namespace rsf::render {

namespace {

const char* kDofVs = R"(
ATTR vec3 vertexPosition;
ATTR vec2 vertexTexCoord;
ATTR vec4 vertexColor;
uniform mat4 mvp;
VARY vec2 fragTexCoord;
VARY vec4 fragColor;
void main() {
  fragTexCoord = vertexTexCoord;
  fragColor = vertexColor;
  gl_Position = mvp * vec4(vertexPosition, 1.0);
}
)";

// TAPS is defined in front of it (a loop needs a constant bound in GLSL ES 1.00).
const char* kDofFs = R"(
VARY vec2 fragTexCoord;
VARY vec4 fragColor;
uniform sampler2D texture0;  // the scene
uniform sampler2D uDepth;    // its depth (0..1, not linear)
uniform vec2 uTexel;         // one pixel of the texture
uniform vec2 uPlanes;        // near, far
uniform vec4 uFocus;         // focus distance, half sharp depth, ramp, strength
uniform float uMaxBlur;      // radius of the full blur in pixels
float linearDepth(float d) {
  float z = d * 2.0 - 1.0;
  return (2.0 * uPlanes.x * uPlanes.y) / (uPlanes.y + uPlanes.x - z * (uPlanes.y - uPlanes.x));
}
float blurOf(float dist) {
  float off = abs(dist - uFocus.x) - uFocus.y;
  return clamp(off / uFocus.z, 0.0, 1.0) * uFocus.w;
}
void main() {
  vec2 uv = fragTexCoord;
  float d = linearDepth(TEX(uDepth, uv).r);
  float c = blurOf(d);
  vec3 sum = TEX(texture0, uv).rgb;
  float wsum = 1.0;
  if (c > 0.02) {
    for (int i = 0; i < TAPS; i++) {
      // a disc of samples on a golden-angle spiral, as wide as the blur here
      float fi = float(i) + 0.5;
      float r = sqrt(fi / float(TAPS));
      float a = fi * 2.39996323;
      vec2 suv = uv + vec2(cos(a), sin(a)) * (r * c * uMaxBlur) * uTexel;
      float sd = linearDepth(TEX(uDepth, suv).r);
      // something sharp in front of this point does not spread over it
      float w = sd < d - 0.6 ? blurOf(sd) : 1.0;
      sum += TEX(texture0, suv).rgb * w;
      wsum += w;
    }
  }
  FRAG = vec4(sum / wsum, 1.0) * fragColor;
}
)";

// Textures that keep depth: OpenGL 3.3 / 4.3 and OpenGL ES 3 (WebGL 2).
bool depthTexturesSupported() {
  int v = rlGetVersion();
  return v == RL_OPENGL_33 || v == RL_OPENGL_43 || v == RL_OPENGL_ES_30;
}

}  // namespace

DofLevel dofLevel(int level) {
  switch (level) {
    case 1: return DofLevel{8, 5.0f};
    case 2: return DofLevel{14, 8.0f};
    case 3: return DofLevel{24, 11.0f};
    default: return DofLevel{};
  }
}

std::string dofFragmentBody(int taps) { return "#define TAPS " + std::to_string(std::max(1, taps)) + "\n" + kDofFs; }

bool DepthOfField::init(int level) {
  shutdown();
  DofLevel L = dofLevel(level);
  if (L.taps <= 0) return false;
  if (!depthTexturesSupported()) {
    log::info("Profundidade de campo desligada: o OpenGL deste computador não guarda profundidade em texturas.");
    return false;
  }
  std::string err;
  if (!gfx::loadShader("dof", kDofVs, dofFragmentBody(L.taps), shader_, &err)) {
    log::warn("Profundidade de campo desligada: %s", err.c_str());
    shader_ = Shader{};
    return false;
  }
  locDepth_ = gfx::uniform(shader_, "uDepth");
  locTexel_ = gfx::uniform(shader_, "uTexel");
  locPlanes_ = gfx::uniform(shader_, "uPlanes");
  locFocus_ = gfx::uniform(shader_, "uFocus");
  locMaxBlur_ = gfx::uniform(shader_, "uMaxBlur");
  level_ = level;
  return true;
}

void DepthOfField::shutdown() {
  if (target_.id) UnloadRenderTexture(target_);  // (the depth texture attached goes with it)
  target_ = RenderTexture2D{};
  depth_ = Texture2D{};
  gfx::unloadShader(shader_);
  level_ = 0;
  drawing_ = false;
}

bool DepthOfField::makeTarget(int w, int h) {
  if (target_.id && target_.texture.width == w && target_.texture.height == h) return true;
  if (target_.id) UnloadRenderTexture(target_);
  target_ = RenderTexture2D{};
  depth_ = Texture2D{};
  unsigned int fbo = rlLoadFramebuffer();
  if (fbo == 0) return false;
  rlEnableFramebuffer(fbo);
  unsigned int color = rlLoadTexture(nullptr, w, h, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8, 1);
  unsigned int depth = rlLoadTextureDepth(w, h, false);
  rlFramebufferAttach(fbo, color, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
  rlFramebufferAttach(fbo, depth, RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_TEXTURE2D, 0);
  bool ok = color != 0 && depth != 0 && rlFramebufferComplete(fbo);
  rlDisableFramebuffer();
  target_.id = fbo;
  target_.texture = Texture2D{color, w, h, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
  target_.depth = Texture2D{depth, w, h, 1, 19};
  depth_ = target_.depth;
  if (!ok) {
    log::warn("Profundidade de campo desligada: a textura de %dx%d não pôde ser criada.", w, h);
    UnloadRenderTexture(target_);
    target_ = RenderTexture2D{};
    depth_ = Texture2D{};
    gfx::unloadShader(shader_);
    level_ = 0;
    return false;
  }
  SetTextureFilter(target_.texture, TEXTURE_FILTER_BILINEAR);
  return true;
}

bool DepthOfField::begin(int w, int h) {
  if (!available() || w <= 0 || h <= 0) return false;
  if (!makeTarget(w, h)) return false;
  BeginTextureMode(target_);
  drawing_ = true;
  return true;
}

void DepthOfField::end() {
  if (!drawing_) return;
  EndTextureMode();
  drawing_ = false;
}

void DepthOfField::present(const DofParams& p, float nearPlane, float farPlane, Rectangle dst) {
  if (!target_.id) return;
  const float w = static_cast<float>(target_.texture.width), h = static_cast<float>(target_.texture.height);
  DofLevel L = dofLevel(level_);
  BeginShaderMode(shader_);
  gfx::setVec2(shader_, locTexel_, Vector2{1.0f / w, 1.0f / h});
  gfx::setVec2(shader_, locPlanes_, Vector2{nearPlane, farPlane});
  gfx::setVec4(shader_, locFocus_,
               Vector4{std::max(0.5f, p.focus), std::max(0.0f, p.range), std::max(0.5f, p.ramp), std::clamp(p.strength, 0.0f, 1.0f)});
  gfx::setFloat(shader_, locMaxBlur_, L.maxBlurPx * h / 1080.0f);
  if (locDepth_ >= 0) SetShaderValueTexture(shader_, locDepth_, depth_);
  DrawTexturePro(target_.texture, Rectangle{0.0f, 0.0f, w, -h}, dst, Vector2{0.0f, 0.0f}, 0.0f, WHITE);
  EndShaderMode();
}

}  // namespace rsf::render
