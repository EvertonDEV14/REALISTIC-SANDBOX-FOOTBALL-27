#pragma once
#include <string>

#include "raylib.h"

namespace rsf::render {

// Light and atmosphere shared by every lit shader of the match scene.
struct Environment {
  Vector3 sunDir{0.3f, -0.8f, 0.5f};  // direction the key light travels (normalized)
  Vector3 sunColor{1.0f, 0.96f, 0.9f};
  Vector3 skyAmbient{0.45f, 0.5f, 0.6f};
  Vector3 groundAmbient{0.22f, 0.26f, 0.2f};
  Vector3 fogColor{0.6f, 0.68f, 0.78f};
  float fogDensity = 0.0012f;
  Vector3 viewPos{0, 30, 50};
  float time = 0.0f;
  float wet = 0.0f;  // 0 dry .. 1 soaked
};

struct LightLocs {
  int sunDir = -1, sunColor = -1, skyAmb = -1, groundAmb = -1, viewPos = -1, fogColor = -1, fogDensity = -1;
};

// Every shader of the match renderer with its uniform locations. When a
// shader fails to compile the library keeps going with raylib's default
// shader (unlit) so the match is still playable on very old drivers.
class ShaderLib {
 public:
  bool init(std::string* warning);
  void shutdown();
  bool ready() const { return ready_; }
  bool degraded() const { return degraded_; }  // some shader fell back to the default one

  void applyEnvironment(const Environment& e);

  Shader lit{}, pitch{}, player{}, crowd{}, sky{}, flat{}, metal{}, stage{};

  struct {
    LightLocs l;
    int alphaCut = -1, spec = -1, uvOffset = -1, twoSided = -1, emitBoost = -1, cords = -1;
  } litU;
  struct {
    LightLocs l;
    int grassA = -1, grassB = -1, pattern = -1, shadowVP = -1, shadowWeights = -1, shadowOn = -1, wet = -1, lineColor = -1,
        wear = -1, detailOn = -1, macroOn = -1, techArea = -1;
  } pitchU;
  struct {
    LightLocs l;
    int bones = -1, slotColors = -1, pattern = -1, shirt2 = -1, shirt3 = -1, sleeve = -1, number = -1, numberColor = -1,
        kitTex = -1, headTex = -1, shadowPass = -1, rim = -1, tint = -1;
    int foldA = -1, foldB = -1;  // attributes of the figures' own (figure::Geometry::fold)
  } playerU;
  struct {
    LightLocs l;
    int mvp = -1, time = -1, excite = -1, cheer = -1, dejected = -1, ball = -1, colA = -1, colB = -1;
    int instA = -1, instB = -1, instC = -1, instD = -1;  // per-instance attributes
  } crowdU;
  struct {
    LightLocs l;
    int envTint = -1, envSpin = -1;
  } metalU;
  struct {
    LightLocs l;
    int shadowVP = -1, shadowWeights = -1, shadowOn = -1, lamps = -1;
    int light[4] = {-1, -1, -1, -1};
  } stageU;
  struct {
    int zenith = -1, horizon = -1, ground = -1, sunDir = -1, sunColor = -1, stars = -1, clouds = -1, time = -1, cloudColor = -1,
        sunSize = -1;
  } skyU;

 private:
  bool ready_ = false;
  bool degraded_ = false;
};

}  // namespace rsf::render
