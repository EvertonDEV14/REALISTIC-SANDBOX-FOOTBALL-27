#pragma once
#include <string>
#include <vector>

#include "raylib.h"
#include "render/Shaders.hpp"

namespace rsf::render {

enum class TimeOfDay : int { Day = 0, Afternoon, Sunset, Night };
inline constexpr int kTimeOfDayCount = 4;
const char* timeOfDayKey(TimeOfDay t);    // "day", "afternoon", "sunset", "night"
const char* timeOfDayLabel(TimeOfDay t);  // "Dia", "Tarde"...
TimeOfDay timeOfDayFromKey(const std::string& key, TimeOfDay fallback);

struct WeatherSetup {
  TimeOfDay time = TimeOfDay::Afternoon;
  bool rain = false;
  float clouds = 0.35f;  // 0..1
  float wind = 0.3f;     // 0..1 (nets, flags, rain slant)
};

// Sky, light, fog and rain of a match. The floodlights are switched on at
// sunset and at night (the stadium supplies their positions).
class Atmosphere {
 public:
  bool init(const WeatherSetup& w, bool clouds, int rainDrops);
  void shutdown();

  const WeatherSetup& weather() const { return weather_; }
  bool floodlightsOn() const { return weather_.time == TimeOfDay::Sunset || weather_.time == TimeOfDay::Night; }
  Environment environment(Vector3 viewPos, float time) const;
  // Grass colours for this light (stripes A/B).
  void grassColors(Vector3& a, Vector3& b) const;

  void drawSky(const ShaderLib& lib, const Camera3D& cam, float time) const;
  void updateRain(float dt, Vector3 camPos, float time);
  void drawRain(const Camera3D& cam) const;
  // Halos around floodlight lamps (additive billboards).
  void drawGlows(const Camera3D& cam, const std::vector<Vector3>& lamps, float size) const;

 private:
  WeatherSetup weather_;
  bool clouds_ = true;
  Mesh dome_{};
  Texture2D cloudTex_{};
  Texture2D glowTex_{};
  Material material_{};
  struct Drop {
    Vector3 p;
    float speed;
  };
  std::vector<Drop> drops_;
  Mesh rain_{};
  std::vector<float> rainVerts_;
};

}  // namespace rsf::render
