#include "render/Quality.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>

#include "core/SystemInfo.hpp"

// OpenGL 1.1 entry points exported by every GL library (opengl32.dll,
// libGL, WebGL). Declared here to avoid pulling GL headers next to raylib.
#if defined(_WIN32) && !defined(_WIN64)
#define RSF_GLAPI __stdcall
#else
#define RSF_GLAPI
#endif
extern "C" {
const unsigned char* RSF_GLAPI glGetString(unsigned int name);
void RSF_GLAPI glGetIntegerv(unsigned int pname, int* data);
unsigned int RSF_GLAPI glGetError(void);
}

namespace rsf::render {

namespace {
constexpr unsigned kGlVendor = 0x1F00, kGlRenderer = 0x1F01, kGlVersion = 0x1F02;
constexpr unsigned kNvxTotalMemory = 0x9048;  // GL_GPU_MEMORY_INFO_TOTAL_AVAILABLE_MEMORY_NVX (KB)
constexpr unsigned kAtiTextureFree = 0x87FC;  // GL_TEXTURE_FREE_MEMORY_ATI (KB, 4 values)

std::string lower(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}
bool has(const std::string& s, const char* what) { return s.find(what) != std::string::npos; }

// First number after `key` (e.g. "gtx " -> 1060).
int numberAfter(const std::string& s, const char* key) {
  size_t at = s.find(key);
  if (at == std::string::npos) return 0;
  at += std::strlen(key);
  while (at < s.size() && !std::isdigit(static_cast<unsigned char>(s[at]))) {
    if (s[at] != ' ' && s[at] != '-') return 0;
    ++at;
  }
  int v = 0;
  while (at < s.size() && std::isdigit(static_cast<unsigned char>(s[at]))) v = v * 10 + (s[at++] - '0');
  return v;
}
}  // namespace

const char* qualityKey(Quality q) {
  switch (q) {
    case Quality::Minimal: return "minimal";
    case Quality::Low: return "low";
    case Quality::Medium: return "medium";
    case Quality::High: return "high";
    case Quality::Ultra: return "ultra";
  }
  return "medium";
}

const char* qualityLabel(Quality q) {
  switch (q) {
    case Quality::Minimal: return "Mínima";
    case Quality::Low: return "Baixa";
    case Quality::Medium: return "Média";
    case Quality::High: return "Alta";
    case Quality::Ultra: return "Ultra";
  }
  return "Média";
}

Quality qualityFromKey(std::string_view k, Quality fallback) {
  for (int i = 0; i < kQualityCount; ++i)
    if (k == qualityKey(static_cast<Quality>(i))) return static_cast<Quality>(i);
  return fallback;
}

QualityProfile profileFor(Quality q) {
  QualityProfile p;
  switch (q) {
    case Quality::Minimal:
      p.shadowLights = 0;
      p.shadowMapSize = 512;
      p.shadowEvery = 3;
      p.crowdDensity = 0.22f;
      p.crowdDetailed = false;
      p.clothSim = false;
      p.netSpacing = 0.30f;
      p.rainDrops = 250;
      p.clouds = false;
      p.anisotropic = false;
      p.figureFullAbovePx = 900.0f;
      p.figureLightBelowPx = 160.0f;
      p.headTexture = 128;
      p.flags = false;
      p.glow = false;
      p.grassTexture = 0;
      p.stadiumDetail = 0;
      break;
    case Quality::Low:
      p.shadowLights = 1;
      p.shadowMapSize = 1024;
      p.shadowEvery = 2;
      p.crowdDensity = 0.42f;
      p.crowdDetailed = false;
      p.clothSim = true;
      p.netSpacing = 0.30f;
      p.rainDrops = 600;
      p.clouds = false;
      p.anisotropic = false;
      p.figureFullAbovePx = 640.0f;
      p.figureLightBelowPx = 110.0f;
      p.flags = false;
      p.glow = true;
      p.grassTexture = 256;
      p.stadiumDetail = 0;
      break;
    case Quality::Medium:
      p.shadowLights = 2;
      p.shadowMapSize = 1536;
      p.shadowEvery = 1;
      p.crowdDensity = 0.68f;
      p.crowdDetailed = true;
      p.crowdNearPx = 110.0f;
      p.crowdMiddlePx = 30.0f;
      p.netSpacing = 0.24f;
      p.grassTexture = 512;
      p.rainDrops = 1200;
      p.stadiumDetail = 1;
      p.dof = 1;
      break;
    case Quality::High:
      p.shadowLights = 4;
      p.shadowMapSize = 2048;
      p.crowdDensity = 0.9f;
      p.netSpacing = 0.19f;
      p.grassTexture = 1024;
      p.rainDrops = 2200;
      p.figureFullAbovePx = 300.0f;
      p.figureLightBelowPx = 52.0f;
      p.headTexture = 512;
      p.stadiumDetail = 2;
      p.dof = 2;
      break;
    case Quality::Ultra:
      p.shadowLights = 4;
      p.shadowMapSize = 3072;
      p.crowdDensity = 1.0f;
      p.crowdNearPx = 64.0f;
      p.crowdMiddlePx = 18.0f;
      p.netSpacing = 0.15f;
      p.grassTexture = 1024;
      p.rainDrops = 3500;
      p.figureFullAbovePx = 200.0f;
      p.figureLightBelowPx = 38.0f;
      p.headTexture = 512;
      p.stadiumDetail = 2;
      p.dof = 3;
      break;
  }
  return p;
}

const char* dofLabel(int level) {
  switch (level) {
    case 1: return "Reduzida";
    case 2: return "Otimizada";
    case 3: return "Completa";
    default: return "Desligada";
  }
}

GpuInfo detectGpu() {
  GpuInfo g;
  auto str = [](unsigned name) {
    const unsigned char* s = glGetString(name);
    return s ? std::string(reinterpret_cast<const char*>(s)) : std::string();
  };
  g.vendor = str(kGlVendor);
  g.renderer = str(kGlRenderer);
  g.version = str(kGlVersion);
  // Video memory (only NVIDIA and AMD expose it through extensions).
  int kb[4] = {0, 0, 0, 0};
  glGetIntegerv(kNvxTotalMemory, kb);
  if (glGetError() == 0 && kb[0] > 0) g.vramMB = kb[0] / 1024;
  else {
    int ati[4] = {0, 0, 0, 0};
    glGetIntegerv(kAtiTextureFree, ati);
    if (glGetError() == 0 && ati[0] > 0) g.vramMB = ati[0] / 1024;  // free memory: a lower bound
  }
  while (glGetError() != 0) {
  }
  std::string r = lower(g.renderer + " " + g.vendor);
  g.software = has(r, "llvmpipe") || has(r, "softpipe") || has(r, "swiftshader") || has(r, "software") ||
               has(r, "basic render") || has(r, "gdi generic");
  bool nvidia = has(r, "nvidia") || has(r, "geforce") || has(r, "quadro") || has(r, "rtx");
  bool amd = has(r, "amd") || has(r, "radeon") || has(r, "ati ");
  bool intel = has(r, "intel");
  if (intel) g.integrated = !has(r, "arc");
  if (amd) g.integrated = !has(r, " rx ") && !has(r, "rx ") && !has(r, "pro w") && !has(r, "r9 ") && !has(r, "r7 ");
  if (has(r, "apple")) g.integrated = true;
  g.discrete = !g.software && !g.integrated && (nvidia || amd || (intel && has(r, "arc")));
  g.cpuThreads = sysinfo::cpuThreads();
  g.ramMB = sysinfo::totalRamMB();
  return g;
}

Recommendation recommendQuality(const GpuInfo& g) {
  Recommendation rec;
  std::string r = lower(g.renderer);
  Quality q = Quality::Medium;
  std::string why;
  if (g.software) {
    q = Quality::Minimal;
    why = "renderização por software detectada";
  } else if (has(r, "intel")) {
    if (has(r, "arc")) {
      q = Quality::High;
      why = "GPU Intel Arc";
    } else if (has(r, "iris xe") || has(r, "iris(r) xe")) {
      q = Quality::Medium;
      why = "GPU integrada Intel Iris Xe";
    } else {
      q = Quality::Low;
      why = "GPU integrada Intel";
    }
  } else if (has(r, "apple")) {
    q = Quality::High;
    why = "GPU Apple";
  } else if (has(r, "geforce") || has(r, "nvidia") || has(r, "quadro") || has(r, "rtx")) {
    int rtx = numberAfter(r, "rtx");
    int gtx = numberAfter(r, "gtx");
    if (has(r, " mx") || has(r, "mx1") || has(r, "mx2") || has(r, "mx3") || has(r, "mx4") || has(r, "mx5")) {
      q = Quality::Medium;
      why = "GPU NVIDIA MX";
    } else if (rtx > 0) {
      q = Quality::High;
      why = "GPU NVIDIA RTX";
      rec.ultraAllowed = rtx % 100 >= 60 || g.vramMB >= 6000;
    } else if (gtx > 0) {
      q = (gtx >= 1000 && gtx < 2000 && gtx % 100 >= 50) || gtx >= 1600 ? Quality::High : Quality::Medium;
      why = "GPU NVIDIA GTX";
    } else if (has(r, " gt ") || has(r, "gt 7") || has(r, "gt 6")) {
      q = Quality::Low;
      why = "GPU NVIDIA de entrada";
    } else {
      q = Quality::Medium;
      why = "GPU NVIDIA";
    }
  } else if (has(r, "radeon") || has(r, "amd")) {
    int rx = numberAfter(r, "rx");
    if (rx > 0) {
      q = rx >= 470 ? Quality::High : Quality::Medium;
      why = "GPU AMD Radeon RX";
      rec.ultraAllowed = (rx >= 5700 && rx < 10000) || g.vramMB >= 6000;
    } else if (g.integrated) {
      q = Quality::Medium;
      why = "GPU integrada AMD";
    } else {
      q = Quality::Medium;
      why = "GPU AMD";
    }
  } else {
    q = Quality::Medium;
    why = "GPU não identificada";
  }
  // Memory and processor limits
  if (g.ramMB > 0 && g.ramMB < 4096) {
    q = std::min(q, Quality::Low);
    why += ", pouca memória RAM";
  }
  if (g.cpuThreads <= 2) {
    q = std::min(q, Quality::Low);
    why += ", processador com poucos núcleos";
  } else if (g.cpuThreads <= 4) {
    q = std::min(q, Quality::High);
  }
  if (g.vramMB > 0 && g.vramMB < 2048) q = std::min(q, Quality::Medium);
  // Ultra only on clearly capable hardware, and never chosen automatically.
  rec.ultraAllowed = rec.ultraAllowed && g.discrete && g.cpuThreads >= 6 && (g.ramMB == 0 || g.ramMB >= 8000);
  rec.quality = std::min(q, Quality::High);
  rec.reason = why;
  return rec;
}

Quality refineWithFrameTime(Quality current, float avgFrameMs, float targetFps) {
  if (avgFrameMs <= 0.0f || targetFps <= 0.0f) return current;
  float fps = 1000.0f / avgFrameMs;
  if (fps < targetFps * 0.88f && current != Quality::Minimal) return static_cast<Quality>(static_cast<int>(current) - 1);
  return current;
}

}  // namespace rsf::render
