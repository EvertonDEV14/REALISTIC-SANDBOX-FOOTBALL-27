#include <chrono>
#include <cmath>
#include <filesystem>
#include <string>
#include <thread>

#include "TestFramework.hpp"
#include "core/Json.hpp"
#include "core/Paths.hpp"
#include "customization/FaceAi.hpp"
#include "imports/MediaLibrary.hpp"
#include "players/Appearance.hpp"
#include "players/HairPaint.hpp"
#include "raylib.h"

using namespace rsf;
namespace fs = std::filesystem;

namespace {
uint8_t at(const std::vector<uint8_t>& m, int x, int y) { return m[static_cast<size_t>(y) * kHairMaskW + static_cast<size_t>(x)]; }

AppPaths facePaths(const char* name) {
  AppPaths p;
  p.root = rsftest::root();
  p.saves = rsftest::tempDir(name);
  return p;
}

void writeText(const fs::path& p, const std::string& s) { REQUIRE(writeFileBytes(p, s.data(), s.size())); }

// Waits for a running generation (the fake programs below finish quickly).
void waitFor(FaceAiService& ai, double seconds) {
  auto t0 = std::chrono::steady_clock::now();
  while (ai.status() == FaceAiStatus::Running &&
         std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() < seconds) {
    ai.update();
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
}
}  // namespace

TEST_CASE("cabelo: pincel, borracha, espelho, volta na cabeça e balde") {
  using namespace hairpaint;
  std::vector<uint8_t> m;
  Stroke s;
  s.radius = 2.0f;
  s.hardness = 1.0f;
  dab(m, 10.5f, 5.5f, s);
  REQUIRE(m.size() == static_cast<size_t>(kHairMaskW) * kHairMaskH);
  CHECK_EQ(static_cast<int>(at(m, 10, 5)), 255);
  CHECK_EQ(static_cast<int>(at(m, 11, 5)), 255);
  CHECK_EQ(static_cast<int>(at(m, 14, 5)), 0);  // outside the radius
  CHECK_EQ(static_cast<int>(at(m, 53, 5)), 0);  // no mirror asked

  // soft brush at half strength never goes beyond its strength
  std::vector<uint8_t> soft;
  Stroke half = s;
  half.strength = 0.5f;
  half.hardness = 0.0f;
  dab(soft, 20.5f, 10.5f, half);
  dab(soft, 20.5f, 10.5f, half);
  CHECK(at(soft, 20, 10) <= 128);
  CHECK(at(soft, 20, 10) >= 120);
  CHECK(at(soft, 21, 10) < at(soft, 20, 10));  // falls off from the centre

  // the mask goes around the head: painting at x = 0 reaches x = W - 1
  std::vector<uint8_t> wrap;
  dab(wrap, 0.2f, 3.5f, s);
  CHECK(at(wrap, kHairMaskW - 1, 3) > 0);

  // mirror about the forehead (x = W / 2)
  std::vector<uint8_t> mir;
  Stroke ms = s;
  ms.mirror = true;
  dab(mir, 20.5f, 8.5f, ms);
  CHECK_EQ(static_cast<int>(at(mir, 20, 8)), 255);
  CHECK_EQ(static_cast<int>(at(mir, kHairMaskW - 1 - 20, 8)), 255);

  // a long fast stroke leaves no gaps
  std::vector<uint8_t> ln;
  Stroke thin = s;
  thin.radius = 1.0f;
  line(ln, 2.5f, 20.5f, 40.5f, 20.5f, thin);
  bool continuous = true;
  for (int x = 3; x <= 40; ++x) continuous = continuous && at(ln, x, 20) > 0;
  CHECK(continuous);
  // a stroke past the right edge continues on the left one (around the nape)
  std::vector<uint8_t> around;
  line(around, 62.5f, 12.5f, 65.5f, 12.5f, thin);
  CHECK(at(around, 63, 12) > 0);
  CHECK(at(around, 0, 12) > 0);
  CHECK(at(around, 1, 12) > 0);
  CHECK_EQ(static_cast<int>(at(around, 32, 12)), 0);

  // the eraser only lowers values
  Stroke er = s;
  er.tool = Tool::Eraser;
  dab(m, 10.5f, 5.5f, er);
  CHECK_EQ(static_cast<int>(at(m, 10, 5)), 0);
  CHECK(isEmpty(m));

  // fill: an enclosed area is filled up to the painted border
  std::vector<uint8_t> f;
  ensureMask(f);
  for (int x = 0; x < kHairMaskW; ++x) f[static_cast<size_t>(10) * kHairMaskW + static_cast<size_t>(x)] = 255;  // ring around the head
  fill(f, 5, 3, 200, 0, false);
  CHECK_EQ(static_cast<int>(at(f, 40, 0)), 200);   // the whole crown above the ring
  CHECK_EQ(static_cast<int>(at(f, 40, 9)), 200);
  CHECK_EQ(static_cast<int>(at(f, 40, 10)), 255);  // the ring itself stays
  CHECK_EQ(static_cast<int>(at(f, 40, 11)), 0);    // below the ring untouched
  // 10 rows at 200 and one at 255 out of 32 rows
  CHECK(std::fabs(coverage(f) - (10.0f * 200 + 255) / (32.0f * 255)) < 1e-3f);
}

TEST_CASE("cabelo: camadas pintadas sobrevivem ao salvar a aparência") {
  Appearance a = generatedAppearance("teste-cabelo");
  a.custom = true;
  HairLayer l;
  l.name = "Luzes";
  l.color = Rgb{230, 200, 90};
  l.opacity = 0.7f;
  hairpaint::Stroke s;
  s.mirror = true;
  hairpaint::dab(l.mask, 30.0f, 4.0f, s);
  a.hairLayers.push_back(l);
  a.faceMode = FaceMode::Photo;
  a.face.file = "media/photos/rosto.png";
  a.face.scale = 1.3f;
  a.face.offsetX = -0.1f;
  a.face.aspect = 0.9f;
  a.face.opacity = 0.8f;
  Appearance b = appearanceFromJson(appearanceToJson(a), "teste-cabelo");
  REQUIRE(b.hairLayers.size() == 1);
  CHECK_EQ(b.hairLayers[0].name, std::string("Luzes"));
  CHECK(b.hairLayers[0].color == (Rgb{230, 200, 90}));
  CHECK(b.hairLayers[0].mask == l.mask);
  CHECK(b.faceMode == FaceMode::Photo);
  CHECK_EQ(b.face.file, std::string("media/photos/rosto.png"));
  CHECK(std::fabs(b.face.scale - 1.3f) < 1e-4f);
  CHECK(std::fabs(b.face.offsetX + 0.1f) < 1e-4f);
  CHECK(std::fabs(b.face.aspect - 0.9f) < 1e-4f);
  CHECK(std::fabs(b.face.opacity - 0.8f) < 1e-4f);
}

TEST_CASE("IA facial: sem provedor configurado nada é gerado") {
  AppPaths paths = facePaths("faceai-none");
  FaceAiService ai;
  ai.load(paths);
  CHECK(ai.status() == FaceAiStatus::NotConfigured);
  CHECK(!ai.canGenerate());
  CHECK(ai.statusText().find("Nenhum provedor") != std::string::npos);
  std::string err;
  FaceAiRequest r;
  r.prompt = "rosto sorridente";
  CHECK(!ai.start(r, &err));
  CHECK(ai.status() == FaceAiStatus::NotConfigured);

  // invalid configurations are reported, not ignored
  writeText(paths.saves / kFaceAiConfigFile, "{ isto não é json");
  ai.load(paths);
  CHECK(ai.status() == FaceAiStatus::Invalid);
  writeText(paths.saves / kFaceAiConfigFile, R"({"provider": "nuvem-x"})");
  ai.load(paths);
  CHECK(ai.status() == FaceAiStatus::Invalid);
  CHECK(ai.statusText().find("nuvem-x") != std::string::npos);
  writeText(paths.saves / kFaceAiConfigFile, R"({"provider": "command"})");
  ai.load(paths);
  CHECK(ai.status() == FaceAiStatus::Invalid);
  writeText(paths.saves / kFaceAiConfigFile, R"({"provider": "command", "command": "/caminho/que/nao/existe"})");
  ai.load(paths);
  CHECK(ai.status() == FaceAiStatus::Unavailable);
  CHECK(!ai.canGenerate());
  fs::remove_all(paths.saves);
}

#if !defined(_WIN32)
TEST_CASE("IA facial: provedor por programa externo (programa de teste)") {
  AppPaths paths = facePaths("faceai-command");
  // a test stand-in for a real provider: copies a fixed picture to the
  // output named in the request (or fails, or hangs, on demand)
  Image img = GenImageGradientLinear(64, 64, 0, RED, BLUE);
  fs::path fixture = paths.saves / "fixture.png";
  REQUIRE(ExportImage(img, pathToUtf8(fixture).c_str()));
  UnloadImage(img);
  fs::path script = paths.saves / "gerador.sh";
  writeText(script, "#!/bin/sh\n"
                    "out=$(sed -n 's/.*\"output\": *\"\\([^\"]*\\)\".*/\\1/p' \"$1\")\n"
                    "grep -q 'falhar' \"$1\" && exit 3\n"
                    "grep -q 'demorar' \"$1\" && sleep 5\n"
                    "cp \"" + pathToUtf8(fixture) + "\" \"$out\"\n");
  fs::permissions(script, fs::perms::owner_all, fs::perm_options::add);
  Json cfg = {{"provider", "command"}, {"name", "Gerador de teste"}, {"command", pathToUtf8(script)}, {"timeoutSeconds", 5}};
  REQUIRE(saveJsonFile(paths.saves / kFaceAiConfigFile, cfg, nullptr));

  FaceAiService ai;
  ai.load(paths);
  REQUIRE(ai.status() == FaceAiStatus::Ready);
  CHECK_EQ(ai.providerName(), std::string("Gerador de teste"));
  std::string err;
  FaceAiRequest r;
  r.prompt = "zagueiro de barba curta";
  REQUIRE(ai.start(r, &err));
  CHECK(ai.status() == FaceAiStatus::Running);
  waitFor(ai, 10.0);
  REQUIRE(ai.status() == FaceAiStatus::Finished);
  CHECK(fs::exists(ai.result()));
  // the request file carries what the player typed
  Json req;
  REQUIRE(loadJsonFile(paths.saves / "tmp" / "face_ai" / "request.json", req, nullptr));
  CHECK_EQ(jstr(req, "prompt"), std::string("zagueiro de barba curta"));
  CHECK_EQ(jint(req, "schemaVersion"), 1);
  // the picture goes into the media library as a player photo
  MediaLibrary lib;
  std::string warn;
  lib.load(paths, &warn);
  auto file = importFaceImage(lib, ai.result(), &err);
  REQUIRE(file.has_value());
  CHECK(file->rfind("media/", 0) == 0);
  CHECK(fs::exists(paths.saves / pathFromUtf8(*file)));
  ai.acknowledge();
  CHECK(ai.status() == FaceAiStatus::Ready);

  // a provider that fails is reported with its exit code
  r.prompt = "falhar de propósito";
  REQUIRE(ai.start(r, &err));
  waitFor(ai, 10.0);
  CHECK(ai.status() == FaceAiStatus::Failed);
  CHECK(ai.error().find("3") != std::string::npos);
  ai.acknowledge();

  // a generation can be cancelled while the provider is still working
  r.prompt = "demorar demais";
  REQUIRE(ai.start(r, &err));
  ai.cancel();
  CHECK(ai.status() == FaceAiStatus::Failed);
  fs::remove_all(paths.saves);
}
#endif
