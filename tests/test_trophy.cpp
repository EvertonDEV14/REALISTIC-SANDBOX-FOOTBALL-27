// The trophies (official Etapa 3, items 3.2 and 5.2): the three metal
// models are built, drawn by the metal shader and look like metal (bright
// reflections and highlights, not a flat colour), with the competition's
// colours on them. RSF_TROPHY_OUT=<folder> saves the pictures.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <string>

#include "TestFramework.hpp"
#include "TestWindow.hpp"
#include "core/Paths.hpp"
#include "core/Strings.hpp"
#include "raylib.h"
#include "render/PreviewStage.hpp"
#include "render/TrophyModel.hpp"

using namespace rsf;

namespace {

struct Shot {
  int covered = 0;     // pixels of the trophy
  int bright = 0;      // near-white reflections
  int dark = 0;        // dark reflections (the studio's floor)
  int primaryish = 0;  // pixels close to the competition's primary colour
};

Shot measure(const Image& img, Color primary) {
  Shot s;
  const Color* px = static_cast<const Color*>(img.data);
  for (int i = 0; i < img.width * img.height; ++i) {
    const Color c = px[i];
    if (c.a < 200) continue;
    ++s.covered;
    const int lum = (c.r * 3 + c.g * 6 + c.b) / 10;
    if (lum > 225) ++s.bright;
    if (lum < 60) ++s.dark;
    const int dr = c.r - primary.r, dg = c.g - primary.g, db = c.b - primary.b;
    if (dr * dr + dg * dg + db * db < 70 * 70) ++s.primaryish;
  }
  return s;
}

}  // namespace

TEST_CASE("troféus: os três modelos de metal com reflexos e as cores da competição") {
  if (!rsftest::glWindow()) return;
  const char* out = std::getenv("RSF_TROPHY_OUT");
  if (out) std::filesystem::create_directories(out);
  const Color primary{210, 30, 45, 255}, secondary{250, 250, 250, 255};
  for (int m = 0; m < render::kTrophyModels; ++m) {
    render::PreviewStage stage;
    stage.setTrophy(m, primary, secondary);
    REQUIRE(stage.hasTrophy());
    const float h = stage.trophyHeight();
    CHECK(h > 0.4f);
    CHECK(h < 0.8f);
    CHECK(std::string(render::trophyModelName(m)).size() > 3);
    // transparent background: only the trophy is drawn
    const float size = std::max(h, stage.trophyRadius() * 2.0f * 640.0f / 480.0f);
    CHECK(stage.trophyRadius() > 0.1f);
    REQUIRE(stage.begin(480, 640, {0, h * 0.5f, 0}, size * 2.3f, 25.0f, 10.0f, Color{0, 0, 0, 0}, Color{0, 0, 0, 0}));
    stage.drawTrophy(0.0f, 0.4f);
    stage.end();
    Image img = LoadImageFromTexture(stage.texture());
    ImageFlipVertical(&img);
    ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    if (out) ExportImage(img, (std::string(out) + str::fmt("/trofeu-%d.png", m)).c_str());
    const Shot s = measure(img, primary);
    const int total = img.width * img.height;
    std::printf("    %s: %d%% da imagem, reflexos claros %d, escuros %d, cor da competição %d\n", render::trophyModelName(m),
                s.covered * 100 / total, s.bright, s.dark, s.primaryish);
    // a trophy fills a good part of the frame
    CHECK(s.covered > total / 12);
    CHECK(s.covered < total * 3 / 4);
    // metal: bright reflections and highlights, and dark ones (the floor of the studio)
    CHECK(s.bright > s.covered / 200);
    CHECK(s.dark > s.covered / 100);
    // the competition's colour (the band, the ribbons)
    CHECK(s.primaryish > s.covered / 200);
    UnloadImage(img);
    // the same model with other colours is rebuilt; the same is kept
    stage.setTrophy(m, primary, secondary);
    CHECK(stage.hasTrophy());
    stage.shutdown();
    CHECK(!stage.hasTrophy());
  }
}
