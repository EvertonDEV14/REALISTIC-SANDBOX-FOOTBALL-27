// Pitch turf (Etapa 2.5, item 3): a photo-based CC0 detail texture whose
// resolution follows the graphics level, mowing stripes with natural
// transitions instead of hard-edged rectangles, and markings that stay legible
// at every resolution.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "TestFramework.hpp"
#include "TestWindow.hpp"
#include "core/Paths.hpp"
#include "teams/Club.hpp"
#include "matchday/MatchBuilder.hpp"
#include "raylib.h"
#include "raymath.h"
#include "render/Atmosphere.hpp"
#include "render/PitchRenderer.hpp"
#include "render/Quality.hpp"
#include "render/Shaders.hpp"

using namespace rsf;
using render::Quality;
namespace fs = std::filesystem;

namespace {

std::string grassFile() { return pathToUtf8(rsftest::root() / "assets" / "textures" / "grass_detail.jpg"); }

double luma(const Color& c) { return 0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b; }

struct Channels {
  double mean[3] = {0, 0, 0};
  double sd[3] = {0, 0, 0};
};

Channels channelStats(const Image& img) {
  Channels s;
  const auto* px = static_cast<const Color*>(img.data);
  size_t n = static_cast<size_t>(img.width) * img.height;
  for (size_t i = 0; i < n; ++i) {
    s.mean[0] += px[i].r;
    s.mean[1] += px[i].g;
    s.mean[2] += px[i].b;
  }
  for (double& m : s.mean) m /= static_cast<double>(n);
  for (size_t i = 0; i < n; ++i) {
    s.sd[0] += (px[i].r - s.mean[0]) * (px[i].r - s.mean[0]);
    s.sd[1] += (px[i].g - s.mean[1]) * (px[i].g - s.mean[1]);
    s.sd[2] += (px[i].b - s.mean[2]) * (px[i].b - s.mean[2]);
  }
  for (double& v : s.sd) v = std::sqrt(v / static_cast<double>(n));
  return s;
}

// The pitch alone rendered into an image of w x h (top row first).
class Shot {
 public:
  Shot(render::PitchRenderer& pitch, render::ShaderLib& lib, const render::Environment& env, const Camera3D& cam, int w, int h)
      : cam_(cam), w_(w), h_(h) {
    RenderTexture2D rt = LoadRenderTexture(w, h);
    render::Environment e = env;
    e.viewPos = cam.position;
    lib.applyEnvironment(e);
    BeginTextureMode(rt);
    ClearBackground(BLACK);
    BeginMode3D(cam);
    pitch.draw(lib, nullptr, 0.0f);
    EndMode3D();
    EndTextureMode();
    img_ = LoadImageFromTexture(rt.texture);
    ImageFlipVertical(&img_);
    ImageFormat(&img_, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    UnloadRenderTexture(rt);
  }
  ~Shot() {
    if (img_.data) UnloadImage(img_);
  }
  Shot(const Shot&) = delete;
  Shot& operator=(const Shot&) = delete;

  bool ok() const { return img_.data != nullptr && img_.width == w_ && img_.height == h_; }
  Vector2 screen(Vector3 world) const { return GetWorldToScreenEx(world, cam_, w_, h_); }
  Color at(int x, int y) const {
    x = std::clamp(x, 0, w_ - 1);
    y = std::clamp(y, 0, h_ - 1);
    return static_cast<const Color*>(img_.data)[static_cast<size_t>(y) * w_ + x];
  }
  // Mean (or brightest) luminance in a square of (2r+1)^2 pixels around a point of the pitch.
  double lum(Vector3 world, int r = 1) const {
    Vector2 s = screen(world);
    double sum = 0.0;
    int n = 0;
    for (int dy = -r; dy <= r; ++dy)
      for (int dx = -r; dx <= r; ++dx, ++n) sum += luma(at(static_cast<int>(s.x) + dx, static_cast<int>(s.y) + dy));
    return sum / n;
  }
  double lumMax(Vector3 world, int r) const {
    Vector2 s = screen(world);
    double best = 0.0;
    for (int dy = -r; dy <= r; ++dy)
      for (int dx = -r; dx <= r; ++dx) best = std::max(best, luma(at(static_cast<int>(s.x) + dx, static_cast<int>(s.y) + dy)));
    return best;
  }
  // Mean luminance of a patch of the pitch (x0..x1, z0..z1), sampled on a grid.
  double area(float x0, float x1, float z0, float z1) const {
    double sum = 0.0;
    int n = 0;
    for (int i = 0; i <= 6; ++i)
      for (int j = 0; j <= 6; ++j, ++n) sum += lum({x0 + (x1 - x0) * i / 6.0f, 0.0f, z0 + (z1 - z0) * j / 6.0f}, 1);
    return sum / n;
  }
  // Fine grain of the turf: deviation of each pixel from the mean of its 7x7
  // neighbourhood, relative to the brightness, inside a screen rectangle.
  double grain(int x0, int y0, int x1, int y1) const {
    double sum2 = 0.0, sumL = 0.0;
    int n = 0;
    for (int y = y0 + 3; y < y1 - 3; ++y)
      for (int x = x0 + 3; x < x1 - 3; ++x) {
        double c = luma(at(x, y)), m = 0.0;
        for (int dy = -3; dy <= 3; ++dy)
          for (int dx = -3; dx <= 3; ++dx) m += luma(at(x + dx, y + dy));
        m /= 49.0;
        sum2 += (c - m) * (c - m);
        sumL += c;
        ++n;
      }
    return n ? std::sqrt(sum2 / n) / (sumL / n) : 0.0;
  }

 private:
  Camera3D cam_;
  int w_, h_;
  Image img_{};
};

// Broadcast camera of the match (style "transmissão", default height and zoom)
// with the ball at the centre spot.
Camera3D tvCamera() { return Camera3D{{0.0f, 20.4f, 36.7f}, {0.0f, 0.6f, 0.0f}, {0, 1, 0}, 30.0f, CAMERA_PERSPECTIVE}; }

// Stripe k covers x = -52.5 + 5.25 k .. -52.5 + 5.25 (k + 1); even stripes are the light ones.
float stripeCentre(int k) { return -52.5f + 5.25f * (static_cast<float>(k) + 0.5f); }

// Light / dark ratio of six stripes around the centre, measured away from the lines.
double stripeContrast(const Shot& s, float z0, float z1) {
  double light = 0.0, dark = 0.0;
  for (int k = 7; k <= 12; ++k) {
    float c = stripeCentre(k);
    double v = s.area(c - 1.2f, c + 1.2f, z0, z1);
    (k % 2 == 0 ? light : dark) += v / 3.0;
  }
  return light / dark;
}

struct LineCheck {
  double minRatio = 1e9, medianRatio = 0.0;
};

// A point on a marking and the offset to the turf on both sides of it.
struct MarkPoint {
  Vector3 p, side;
};

// Brightest pixel on each marking point against the turf on both sides of it.
LineCheck lineRatios(const Shot& s, const std::vector<MarkPoint>& points) {
  std::vector<double> r;
  for (const MarkPoint& m : points) {
    double line = s.lumMax(m.p, 2);
    double grass = 0.5 * (s.lum(Vector3Add(m.p, m.side), 1) + s.lum(Vector3Subtract(m.p, m.side), 1));
    r.push_back(line / std::max(grass, 1.0));
  }
  std::sort(r.begin(), r.end());
  LineCheck c;
  c.minRatio = r.front();
  c.medianRatio = r[r.size() / 2];
  return c;
}

std::vector<MarkPoint> halfwayLine() {
  std::vector<MarkPoint> v;
  for (float z = -28.0f; z <= 12.0f; z += 4.0f)
    if (std::fabs(z) > 1.0f) v.push_back({{0.0f, 0.0f, z}, {1.0f, 0.0f, 0.0f}});  // the centre spot is a disc, not a line
  return v;
}

std::vector<MarkPoint> centreCircle() {
  std::vector<MarkPoint> v;
  for (int i = 0; i < 12; ++i) {
    float a = 0.26f + static_cast<float>(i) * (2.0f * PI / 12.0f);
    Vector3 dir{std::cos(a), 0.0f, std::sin(a)};
    v.push_back({Vector3Scale(dir, 9.15f), Vector3Scale(dir, 0.8f)});
  }
  return v;
}

// Light and grass colours of a match at this time of day (the real
// atmosphere of the match scene, without clouds or rain).
struct MatchLight {
  render::Environment env;
  render::PitchLook look;
};

MatchLight matchLight(render::TimeOfDay t, int pattern = 0) {
  render::WeatherSetup w;
  w.time = t;
  render::Atmosphere atmo;
  atmo.init(w, false, 0);
  MatchLight m;
  m.env = atmo.environment(tvCamera().position, 0.0f);
  atmo.grassColors(m.look.grassA, m.look.grassB);
  m.look.pattern = pattern;
  atmo.shutdown();
  return m;
}

bool openRenderer(render::ShaderLib& lib) {
  if (!rsftest::glWindow()) return false;
  std::string w;
  bool ok = lib.init(&w);
  CHECK(ok);
  CHECK(!lib.degraded());
  if (!w.empty()) std::printf("    shaders: %s\n", w.c_str());
  return ok && !lib.degraded();
}

}  // namespace

TEST_CASE("Gramado: textura de detalhe por nível gráfico, neutra e sem emenda") {
  // resolution per level: none on Minimal, then 256 / 512 / 1024 pixels
  CHECK_EQ(render::profileFor(Quality::Minimal).grassTexture, 0);
  CHECK_EQ(render::profileFor(Quality::Low).grassTexture, 256);
  CHECK_EQ(render::profileFor(Quality::Medium).grassTexture, 512);
  CHECK_EQ(render::profileFor(Quality::High).grassTexture, 1024);
  CHECK_EQ(render::profileFor(Quality::Ultra).grassTexture, 1024);
  for (int i = 0; i + 1 < render::kQualityCount; ++i)
    CHECK(render::profileFor(static_cast<Quality>(i)).grassTexture <= render::profileFor(static_cast<Quality>(i + 1)).grassTexture);

  CHECK(fs::is_regular_file(rsftest::root() / "assets" / "textures" / "grass_detail.jpg"));
  for (int size : {256, 512, 1024}) {
    bool fromFile = false;
    Image img = render::grassDetailImage(grassFile(), size, &fromFile);
    CHECK(fromFile);
    CHECK(img.data != nullptr);
    if (!img.data) continue;
    CHECK_EQ(img.width, size);
    CHECK_EQ(img.height, size);
    Channels st = channelStats(img);
    // 128 = no change: the texture adds blade detail, it does not tint the pitch
    for (double m : st.mean) CHECK(std::fabs(m - 128.0) < 6.0);
    // blades are there (brightness, tint and height), weaker when shrunk
    CHECK(st.sd[0] > (size >= 512 ? 22.0 : 12.0));
    CHECK(st.sd[1] > (size >= 512 ? 14.0 : 7.0));
    CHECK(st.sd[2] > (size >= 512 ? 22.0 : 12.0));
    // no patch larger than a few centimetres that would repeat across the pitch
    const auto* px = static_cast<const Color*>(img.data);
    int b = size / 8;
    double worst = 0.0;
    for (int by = 0; by < 8; ++by)
      for (int bx = 0; bx < 8; ++bx) {
        double m = 0.0;
        for (int y = by * b; y < (by + 1) * b; ++y)
          for (int x = bx * b; x < (bx + 1) * b; ++x) m += px[static_cast<size_t>(y) * size + x].r;
        worst = std::max(worst, std::fabs(m / (b * b) - 128.0));
      }
    CHECK(worst < 6.0);
    // it tiles: across the wrap the brightness jumps no more than between neighbours
    double seamX = 0.0, seamY = 0.0, inner = 0.0;
    for (int i = 0; i < size; ++i) {
      seamX += std::abs(px[static_cast<size_t>(i) * size].r - px[static_cast<size_t>(i) * size + size - 1].r);
      seamY += std::abs(px[i].r - px[static_cast<size_t>(size - 1) * size + i].r);
      inner += std::abs(px[static_cast<size_t>(i) * size + size / 2].r - px[static_cast<size_t>(i) * size + size / 2 + 1].r);
    }
    CHECK(seamX < inner * 1.6);
    CHECK(seamY < inner * 1.6);
    UnloadImage(img);
  }

  // a missing file still gives a usable (procedural) grain with the same encoding
  bool fromFile = true;
  Image proc = render::grassDetailImage(pathToUtf8(rsftest::tempDir("grass") / "nao-existe.jpg"), 512, &fromFile);
  CHECK(!fromFile);
  CHECK(proc.data != nullptr);
  if (proc.data) {
    CHECK(proc.width == 256 && proc.height == 256);
    Channels st = channelStats(proc);
    for (double m : st.mean) CHECK(std::fabs(m - 128.0) < 12.0);
    CHECK(st.sd[0] > 8.0);
    UnloadImage(proc);
  }

  // the external resource and its licence are recorded with the game
  std::string notices;
  CHECK(readFileText(rsftest::root() / "THIRD_PARTY_NOTICES.md", notices));
  CHECK(notices.find("Grass 005") != std::string::npos);
  CHECK(notices.find("CC0 1.0 Universal") != std::string::npos);
  CHECK(fs::is_regular_file(rsftest::root() / "assets" / "textures" / "grass_detail-CC0.txt"));

  // the match and the stadium preview point the pitch at the shipped texture
  AppPaths paths;
  paths.root = rsftest::root();
  paths.saves = rsftest::tempDir("grass-saves");
  Club club;
  club.id = "rsf-teste-gramado";
  club.name = "Teste";
  render::SceneSetup sc = matchday::venuePreviewScene(nullptr, club, false, Quality::Medium, paths);
  CHECK(fs::is_regular_file(pathFromUtf8(sc.grassTexture)));
}

TEST_CASE("Gramado: faixas de corte com transição natural e contraste moderado") {
  render::ShaderLib lib;
  if (!openRenderer(lib)) return;
  MatchLight day = matchLight(render::TimeOfDay::Afternoon);
  render::PitchRenderer pitch;
  std::string warn;
  CHECK(pitch.init(day.look, 1024, true, grassFile(), &warn));
  CHECK(warn.empty());
  CHECK(pitch.detailFromFile());
  CHECK_EQ(pitch.detailSize(), 1024);
  CHECK(pitch.macroLayer());

  // broadcast view: light and dark stripes alternate, clearly but not harshly
  {
    Shot s(pitch, lib, day.env, tvCamera(), 1280, 720);
    CHECK(s.ok());
    double near = stripeContrast(s, 10.0f, 14.0f), far = stripeContrast(s, -24.0f, -16.0f);
    std::printf("    contraste das faixas (TV): perto %.3f, longe %.3f\n", near, far);
    CHECK(near > 1.08 && near < 1.35);
    CHECK(far > 1.08 && far < 1.40);
    for (int k = 7; k < 12; ++k) {
      double a = s.area(stripeCentre(k) - 1.2f, stripeCentre(k) + 1.2f, 10.0f, 14.0f);
      double b = s.area(stripeCentre(k + 1) - 1.2f, stripeCentre(k + 1) + 1.2f, 10.0f, 14.0f);
      double hi = std::max(a, b), lo = std::min(a, b);
      CHECK(hi > lo * 1.05);            // every pair of neighbours differs
      CHECK((k % 2 == 0) == (a > b));  // even stripes are the light ones
    }
  }

  // close above the edge between stripes 10 (light) and 11 (dark): a gradual
  // change over a couple of decimetres, not a step between two rectangles.
  // Profiles across the edge (3 cm apart) are taken over twelve stretches of
  // half a metre along it: short enough for the slight wander of the mower's
  // line not to pass a hard edge off as a soft one.
  {
    const float edge = -52.5f + 5.25f * 11.0f;
    Camera3D top{{edge, 5.0f, 0.0f}, {edge, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 40.0f, CAMERA_PERSPECTIVE};
    Shot s(pitch, lib, day.env, top, 1280, 720);
    CHECK(s.ok());
    const int samples = 81, stretches = 12, rows = 20;
    auto across = [](int i) { return -1.2f + 0.03f * static_cast<float>(i); };
    std::vector<std::vector<double>> profiles;
    for (int k = 0; k < stretches; ++k) {
      std::vector<double> prof(samples, 0.0);
      for (int i = 0; i < samples; ++i) {
        for (int j = 0; j < rows; ++j) prof[i] += s.lum({edge + across(i), 0.0f, -3.0f + 0.5f * k + 0.025f * j}, 2);
        prof[i] /= rows;
      }
      profiles.push_back(prof);
    }
    // mean of a profile between two offsets from the edge
    auto mean = [&](const std::vector<double>& prof, float a, float b) {
      double sum = 0.0;
      int n = 0;
      for (int i = 0; i < samples; ++i)
        if (across(i) >= a - 1e-4f && across(i) <= b + 1e-4f) sum += prof[i], ++n;
      return n ? sum / n : 0.0;
    };
    double light = 0.0, dark = 0.0, nearStep = 0.0;
    for (const auto& prof : profiles) {
      light += mean(prof, -1.2f, -0.8f) / stretches;
      dark += mean(prof, 0.8f, 1.2f) / stretches;
      nearStep += (mean(prof, -0.45f, -0.3f) - mean(prof, 0.3f, 0.45f)) / stretches;
    }
    double step = light - dark;
    CHECK(light > dark * 1.04);
    // distinct stripes: most of the change happens within half a metre of the edge
    CHECK(nearStep > 0.6 * step);
    // no hard edge: in a typical stretch, the light changes by less than 45 % of
    // the step between two samples 3 cm apart (the soft edge spreads the change
    // over about 15 cm: under 30 %; with a hard edge it measures about 60 %)
    std::vector<double> steepest;
    for (const auto& prof : profiles) {
      double m = 0.0;
      for (int i = 0; i + 1 < samples; ++i) m = std::max(m, std::fabs(prof[i] - prof[i + 1]));
      steepest.push_back(m / step);
    }
    std::sort(steepest.begin(), steepest.end());
    double typical = steepest[steepest.size() / 2];
    std::printf("    faixas vistas de perto: degrau %.1f, maior variação em 3 cm %.0f%% do degrau (mediana de %d trechos)\n", step,
                100.0 * typical, stretches);
    CHECK(typical < 0.45);
  }

  // a plain pitch has no stripes
  {
    render::PitchLook plain = day.look;
    plain.pattern = 4;
    pitch.setLook(plain);
    Shot s(pitch, lib, day.env, tvCamera(), 1280, 720);
    double c = stripeContrast(s, 10.0f, 14.0f);
    CHECK(c > 0.97 && c < 1.03);
    pitch.setLook(day.look);
  }
  pitch.shutdown();
  lib.shutdown();
}

TEST_CASE("Gramado: textura e linhas legíveis em diferentes resoluções") {
  render::ShaderLib lib;
  if (!openRenderer(lib)) return;
  MatchLight day = matchLight(render::TimeOfDay::Afternoon);
  MatchLight night = matchLight(render::TimeOfDay::Night);
  MatchLight sunset = matchLight(render::TimeOfDay::Sunset);

  struct Res {
    int w, h;
  };
  const Res sizes[] = {{640, 360}, {1280, 720}, {1920, 1080}};
  render::PitchRenderer ultra, minimal;
  std::string warn;
  CHECK(ultra.init(day.look, render::profileFor(Quality::Ultra).grassTexture, true, grassFile(), &warn));
  CHECK(minimal.init(day.look, render::profileFor(Quality::Minimal).grassTexture, false, grassFile(), &warn));
  CHECK_EQ(minimal.detailSize(), 0);

  double contrast[3], meanLight[3];
  int i = 0;
  for (const Res& r : sizes) {
    Shot s(ultra, lib, day.env, tvCamera(), r.w, r.h);
    CHECK(s.ok());
    contrast[i] = stripeContrast(s, 10.0f, 14.0f);
    meanLight[i] = s.area(stripeCentre(10) - 1.2f, stripeCentre(10) + 1.2f, 10.0f, 14.0f);
    // the markings stand out of the turf at every resolution
    LineCheck half = lineRatios(s, halfwayLine());
    LineCheck circle = lineRatios(s, centreCircle());
    std::printf("    %dx%d: faixas %.3f | linha do meio %.2f (mín %.2f) | círculo %.2f (mín %.2f)\n", r.w, r.h, contrast[i],
                half.medianRatio, half.minRatio, circle.medianRatio, circle.minRatio);
    // a 12 cm line is one or two pixels wide at 640x360 and gets lighter at the edges
    double need = r.w < 1000 ? 1.6 : 1.8;
    CHECK(half.medianRatio > need);
    CHECK(half.minRatio > 1.45);
    CHECK(circle.medianRatio > need);
    CHECK(circle.minRatio > 1.45);
    // visible turf grain from the broadcast camera (a patch with no markings)
    Vector2 a = s.screen({-15.2f, 0.0f, 2.0f}), b = s.screen({-11.0f, 0.0f, 8.0f});
    double g = s.grain(static_cast<int>(std::min(a.x, b.x)), static_cast<int>(std::min(a.y, b.y)), static_cast<int>(std::max(a.x, b.x)),
                       static_cast<int>(std::max(a.y, b.y)));
    std::printf("    %dx%d: granulação %.2f%%\n", r.w, r.h, g * 100.0);
    CHECK(g > 0.012);
    CHECK(g < 0.12);
    ++i;
  }
  // the same look whatever the resolution
  for (int k = 1; k < 3; ++k) {
    CHECK(std::fabs(contrast[k] - contrast[0]) < 0.03);
    CHECK(std::fabs(meanLight[k] / meanLight[0] - 1.0) < 0.03);
  }

  // at sunset and at night (floodlights) the lines keep their contrast
  for (const MatchLight* m : {&sunset, &night}) {
    ultra.setLook(m->look);
    Shot s(ultra, lib, m->env, tvCamera(), 1280, 720);
    LineCheck half = lineRatios(s, halfwayLine());
    std::printf("    %s: linha do meio %.2f (mín %.2f)\n", m == &night ? "noite" : "pôr do sol", half.medianRatio, half.minRatio);
    CHECK(half.medianRatio > 1.7);
    CHECK(half.minRatio > 1.35);
  }
  ultra.setLook(day.look);

  // Minimal level: no texture to sample, but the same stripes and markings
  {
    Shot s(minimal, lib, day.env, tvCamera(), 1280, 720);
    double c = stripeContrast(s, 10.0f, 14.0f);
    LineCheck half = lineRatios(s, halfwayLine());
    CHECK(c > 1.08 && c < 1.35);
    CHECK(half.medianRatio > 1.7);
    Vector2 a = s.screen({-15.2f, 0.0f, 2.0f}), b = s.screen({-11.0f, 0.0f, 8.0f});
    double g = s.grain(static_cast<int>(std::min(a.x, b.x)), static_cast<int>(std::min(a.y, b.y)), static_cast<int>(std::max(a.x, b.x)),
                       static_cast<int>(std::max(a.y, b.y)));
    Shot su(ultra, lib, day.env, tvCamera(), 1280, 720);
    double gu = su.grain(static_cast<int>(std::min(a.x, b.x)), static_cast<int>(std::min(a.y, b.y)), static_cast<int>(std::max(a.x, b.x)),
                         static_cast<int>(std::max(a.y, b.y)));
    CHECK(g < gu * 0.5);  // the texture is what makes the grain
  }

  // a missing texture file: reported, and replaced by a procedural grain
  {
    render::PitchRenderer missing;
    std::string w;
    CHECK(missing.init(day.look, 512, true, pathToUtf8(rsftest::tempDir("grass-missing") / "x.jpg"), &w));
    CHECK(!w.empty());
    CHECK(!missing.detailFromFile());
    CHECK(missing.detailSize() > 0);
    Shot s(missing, lib, day.env, tvCamera(), 640, 360);
    CHECK(s.ok());
    CHECK(lineRatios(s, halfwayLine()).medianRatio > 1.6);
    missing.shutdown();
  }
  ultra.shutdown();
  minimal.shutdown();
  lib.shutdown();
}
