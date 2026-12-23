#pragma once
#include <string>
#include <string_view>

namespace rsf::render {

// The five graphics levels. They change only what is drawn (never the match
// simulation), and are independent from the resolution and render scale.
enum class Quality : int { Minimal = 0, Low, Medium, High, Ultra };
inline constexpr int kQualityCount = 5;

const char* qualityKey(Quality q);    // "minimal", "low", "medium", "high", "ultra"
const char* qualityLabel(Quality q);  // "Mínima", "Baixa", "Média", "Alta", "Ultra"
Quality qualityFromKey(std::string_view key, Quality fallback);

struct QualityProfile {
  int shadowLights = 1;        // ground shadows per player (0 = soft blob only)
  int shadowMapSize = 1024;    // width of the ground shadow texture
  int shadowEvery = 1;         // frames between shadow texture updates
  float crowdDensity = 1.0f;   // share of the occupied seats that get a spectator
  bool crowdDetailed = true;   // full spectator figure (arms, head) vs simple figure
  float crowdNearPx = 80.0f;   // spectators at least this tall on screen get a face and hands (detailed crowd)
  float crowdMiddlePx = 24.0f; // ... at least this tall, rounded limbs; smaller ones are boxes
  bool clothSim = true;        // animated nets (static nets otherwise)
  float netSpacing = 0.24f;    // distance between the knots of the net cloth (m)
  int rainDrops = 1200;
  bool clouds = true;
  bool anisotropic = true;
  float figureFullAbovePx = 420.0f;  // people taller than this on screen use the closest mesh (the face moves)
  float figureLightBelowPx = 72.0f;  // people shorter than this on screen use the light mesh
  int headTexture = 256;             // side of the picture of a face in pixels
  bool flags = true;           // waving flags in the crowd
  bool glow = true;            // floodlight halos
  int grassTexture = 512;      // side of the turf detail texture in pixels (0: flat colours only); from 512
                               // on a second, larger layer keeps the grain visible from the broadcast camera
  int stadiumDetail = 1;       // 0 basic, 1 normal, 2 extra structure (trusses, seat backs)
  // Depth of field of the cinematic shots (cards, celebrations, replays: the
  // subject sharp, what is behind and in front of him out of focus): 0 off,
  // 1 reduced (few samples, a short blur), 2 optimised, 3 full.
  int dof = 0;
};
// "Desligada", "Reduzida", "Otimizada", "Completa".
const char* dofLabel(int level);

QualityProfile profileFor(Quality q);

// Hardware facts used by the automatic recommendation.
struct GpuInfo {
  std::string vendor, renderer, version;
  int vramMB = 0;          // 0 = unknown
  bool software = false;   // llvmpipe, SwiftShader, Microsoft Basic Render...
  bool integrated = false;
  bool discrete = false;
  int cpuThreads = 1;
  long long ramMB = 0;
};

// Reads the OpenGL strings and memory extensions (needs a current context).
GpuInfo detectGpu();

struct Recommendation {
  Quality quality = Quality::Medium;
  bool ultraAllowed = false;  // Ultra is never chosen automatically otherwise
  std::string reason;         // short explanation in Portuguese
};
Recommendation recommendQuality(const GpuInfo& g);

// Refines a level with the frame time measured in a real match scene.
// Only ever lowers the level (or keeps it): the hardware recommendation
// stays the upper bound.
Quality refineWithFrameTime(Quality current, float avgFrameMs, float targetFps);

}  // namespace rsf::render
