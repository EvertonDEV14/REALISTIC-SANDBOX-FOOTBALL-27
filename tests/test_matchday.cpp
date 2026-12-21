#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "TestFramework.hpp"
#include "audio/MatchSynth.hpp"
#include "core/Paths.hpp"
#include "leagues/Database.hpp"
#include "match/Match.hpp"
#include "match/TeamSheetBuilder.hpp"
#include "raylib.h"
#include "raymath.h"
#include "render/MatchCamera.hpp"
#include "controls/Bindings.hpp"
#include "core/Json.hpp"
#include "matchday/MatchBuilder.hpp"
#include "matchday/ViewOptions.hpp"
#include "render/Quality.hpp"
#include "storage/Settings.hpp"

using namespace rsf;

namespace {

double rms(const std::vector<int16_t>& s, size_t from, size_t count, size_t stride = 1) {
  double acc = 0.0;
  size_t n = 0;
  for (size_t i = from; i < std::min(s.size(), from + count); i += stride) {
    double v = s[i] / 32768.0;
    acc += v * v;
    ++n;
  }
  return n ? std::sqrt(acc / static_cast<double>(n)) : 0.0;
}

uint32_t le32(const std::vector<unsigned char>& b, size_t at) {
  return static_cast<uint32_t>(b[at]) | (static_cast<uint32_t>(b[at + 1]) << 8) | (static_cast<uint32_t>(b[at + 2]) << 16) |
         (static_cast<uint32_t>(b[at + 3]) << 24);
}
uint16_t le16(const std::vector<unsigned char>& b, size_t at) {
  return static_cast<uint16_t>(b[at] | (b[at + 1] << 8));
}

Database& cameraDb() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("camera-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  return db;
}

}  // namespace

TEST_CASE("áudio da partida: efeitos sintetizados são válidos e sem estalos") {
  auto t0 = std::chrono::steady_clock::now();
  for (int i = 0; i < sfx::kMatchShotCount; ++i) {
    auto which = static_cast<sfx::MatchShot>(i);
    sfx::Pcm pcm = sfx::synthesizeShot(which, 7u);
    std::string name = sfx::matchShotName(which);
    REQUIRE(!pcm.samples.empty());
    CHECK(pcm.channels >= 1);
    CHECK(pcm.sampleRate >= 22050);
    CHECK(pcm.seconds() > 0.05f);
    CHECK(pcm.seconds() < 6.0f);
    int peak = 0;
    size_t clipped = 0;
    for (int16_t v : pcm.samples) {
      peak = std::max(peak, std::abs(static_cast<int>(v)));
      if (v >= 32767 || v <= -32767) ++clipped;
    }
    if (peak < 1600) std::printf("  silencioso: %s (pico %d)\n", name.c_str(), peak);
    CHECK(peak >= 1600);                        // audible
    CHECK(clipped * 1000 <= pcm.samples.size());  // practically no clipping
    // the tail fades out (no click when the sound ends)
    size_t tail = static_cast<size_t>(pcm.sampleRate * pcm.channels / 200);  // 5 ms
    double end = rms(pcm.samples, pcm.samples.size() - tail, tail);
    if (end > 0.02) std::printf("  final abrupto: %s (rms %.3f)\n", name.c_str(), end);
    CHECK(end <= 0.02);
  }
  // deterministic for a seed, different for another one
  sfx::Pcm a = sfx::synthesizeShot(sfx::MatchShot::KickShot, 11u);
  sfx::Pcm b = sfx::synthesizeShot(sfx::MatchShot::KickShot, 11u);
  sfx::Pcm c = sfx::synthesizeShot(sfx::MatchShot::KickShot, 12u);
  CHECK(a.samples == b.samples);
  CHECK(a.samples != c.samples);
  double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  std::printf("  %d efeitos sintetizados em %.0f ms\n", sfx::kMatchShotCount, ms);
}

TEST_CASE("áudio da partida: ambientes em loop sem salto no ponto de emenda") {
  auto t0 = std::chrono::steady_clock::now();
  for (int i = 0; i < sfx::kMatchLoopCount; ++i) {
    auto which = static_cast<sfx::MatchLoop>(i);
    std::string name = sfx::matchLoopName(which);
    sfx::Pcm pcm = sfx::synthesizeLoop(which, 3u);
    REQUIRE(!pcm.samples.empty());
    // a chant is one song of the drum section (call, grooves, break, silence)
    bool song = which == sfx::MatchLoop::ChantHome || which == sfx::MatchLoop::ChantAway;
    CHECK_EQ(pcm.channels, 2);
    CHECK(pcm.seconds() >= 6.0f);
    CHECK(pcm.seconds() <= (song ? 50.0f : 20.0f));
    CHECK_EQ(pcm.samples.size() % 2, static_cast<size_t>(0));
    double whole = rms(pcm.samples, 0, pcm.samples.size());
    CHECK(whole > 0.01);  // not silent
    size_t quarter = static_cast<size_t>(pcm.sampleRate / 4) * 2;
    double head = rms(pcm.samples, 0, quarter), tail = rms(pcm.samples, pcm.samples.size() - quarter, quarter);
    if (song) {
      // the song ends in the silence after the break: the stream wraps (or
      // stops) there, where nothing is playing
      if (tail > 0.35 * whole) std::printf("  final do canto não está em silêncio: %s (%.3f de %.3f)\n", name.c_str(), tail, whole);
      CHECK(tail < 0.35 * whole);
    } else {
      // the noise beds keep the same level on both sides of the seam
      double ratio = head / std::max(1e-6, tail);
      if (ratio < 0.5 || ratio > 2.0) std::printf("  nível diferente na emenda: %s (%.2f)\n", name.c_str(), ratio);
      CHECK(ratio > 0.5);
      CHECK(ratio < 2.0);
    }
    // the jump from the last frame to the first is like any other step of the signal
    double meanStep = 0.0;
    for (size_t k = 2; k < pcm.samples.size(); k += 2) meanStep += std::abs(pcm.samples[k] - pcm.samples[k - 2]);
    meanStep /= static_cast<double>(pcm.samples.size() / 2);
    for (size_t ch = 0; ch < 2; ++ch) {
      double seam = std::abs(pcm.samples[ch] - pcm.samples[pcm.samples.size() - 2 + ch]);
      if (seam > 8.0 * meanStep + 300.0) std::printf("  emenda: %s canal %zu (%.0f x passo %.0f)\n", name.c_str(), ch, seam, meanStep);
      CHECK(seam <= 8.0 * meanStep + 300.0);
    }
  }
  double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  std::printf("  %d ambientes sintetizados em %.0f ms\n", sfx::kMatchLoopCount, ms);
}

TEST_CASE("áudio da partida: WAV gerado tem cabeçalho PCM correto") {
  sfx::Pcm pcm;
  pcm.sampleRate = 22050;
  pcm.channels = 2;
  pcm.samples = {0, 1000, -1000, 32767, -32768, 5};
  std::vector<unsigned char> wav = sfx::encodeWav(pcm);
  REQUIRE(wav.size() == 44 + pcm.samples.size() * 2);
  CHECK(std::memcmp(wav.data(), "RIFF", 4) == 0);
  CHECK(std::memcmp(wav.data() + 8, "WAVE", 4) == 0);
  CHECK(std::memcmp(wav.data() + 12, "fmt ", 4) == 0);
  CHECK_EQ(le16(wav, 20), 1);  // PCM
  CHECK_EQ(le16(wav, 22), 2);
  CHECK_EQ(le32(wav, 24), 22050u);
  CHECK_EQ(le32(wav, 28), 22050u * 4u);
  CHECK_EQ(le16(wav, 34), 16);
  CHECK(std::memcmp(wav.data() + 36, "data", 4) == 0);
  CHECK_EQ(le32(wav, 40), static_cast<uint32_t>(pcm.samples.size() * 2));
  CHECK_EQ(le32(wav, 4), static_cast<uint32_t>(wav.size() - 8));
  CHECK_EQ(static_cast<int16_t>(le16(wav, 44 + 3 * 2)), 32767);
}

TEST_CASE("configurações: arquivo da versão 1 é migrado sem perder valores") {
  AppPaths paths;
  paths.root = rsftest::root();
  paths.saves = rsftest::tempDir("settings-v1");
  // settings.json as written by version 0.1 (Etapa 1)
  const char* v1 = R"({
    "schemaVersion": 1, "gameVersion": "0.1.0",
    "display": {"windowMode": "borderless", "windowWidth": 1280, "windowHeight": 720, "vsync": false, "fpsLimit": 75,
                "showFps": true, "reduceMotion": true},
    "audio": {"master": 0.4, "music": 0.3, "effects": 0.9, "muteWhenUnfocused": false},
    "controls": {"hints": "keyboard"},
    "match": {"halfLengthMinutes": 7, "difficulty": 3, "weather": "rain", "timeOfDay": "night"}
  })";
  REQUIRE(writeFileBytes(paths.saves / "settings.json", v1, std::strlen(v1)));
  std::string warn;
  Settings s = loadSettings(paths, &warn);
  CHECK(warn.empty());
  // version 1 values are kept
  CHECK(s.windowMode == WindowMode::Borderless);
  CHECK_EQ(s.windowWidth, 1280);
  CHECK_EQ(s.fpsLimit, 75);
  CHECK(!s.vsync);
  CHECK(s.reduceMotion);
  CHECK_EQ(s.masterVolume, 0.4f);
  CHECK_EQ(s.musicVolume, 0.3f);
  CHECK_EQ(s.effectsVolume, 0.9f);
  CHECK(s.hints == HintStyle::Keyboard);
  CHECK_EQ(s.halfLengthMinutes, 7);
  CHECK_EQ(s.difficulty, 3);
  CHECK_EQ(s.weather, std::string("rain"));
  CHECK_EQ(s.timeOfDay, std::string("night"));
  // new sections start from the defaults
  Settings d;
  CHECK_EQ(s.quality, std::string("auto"));
  CHECK_EQ(s.cameraStyle, d.cameraStyle);
  CHECK_EQ(s.crowdVolume, d.crowdVolume);
  CHECK_EQ(s.hud.radar, d.hud.radar);
  CHECK(controls::findConflicts(s.bindings).empty());
  // the old file is kept and the new one is version 2
  CHECK(std::filesystem::exists(paths.saves / "settings.json.v1.bak"));
  Json j;
  std::string err;
  REQUIRE(loadJsonFile(paths.saves / "settings.json", j, &err));
  CHECK_EQ(jint(j, "schemaVersion", 0), 2);
  // a second load does not migrate again
  std::filesystem::remove(paths.saves / "settings.json.v1.bak");
  Settings again = loadSettings(paths, &warn);
  CHECK_EQ(again.windowWidth, 1280);
  CHECK(!std::filesystem::exists(paths.saves / "settings.json.v1.bak"));
  std::filesystem::remove_all(paths.saves);
}

TEST_CASE("câmera: enquadramento constante em todo o campo e pênalti atrás da bola") {
  Database& db = cameraDb();
  const Club* h = db.club("bra-flamengo");
  const Club* a = db.club("bra-palmeiras");
  REQUIRE(h != nullptr);
  REQUIRE(a != nullptr);
  match::MatchConfig cfg;
  cfg.teams[0] = match::makeTeamSheet(db, *h, "home", autoLineup(db.squad(h->id), formationById("4-3-3"), 9));
  cfg.teams[1] = match::makeTeamSheet(db, *a, "away", autoLineup(db.squad(a->id), formationById("4-4-2"), 9));
  cfg.humanTeam = -1;
  match::Match m(cfg);
  for (int style = 0; style < render::kCameraStyleCount; ++style) {
    render::MatchCamera cam;
    render::CameraPrefs prefs;
    prefs.style = style;
    cam.setPrefs(prefs);
    float visible[3], pitchDeg[3];
    const float zs[3] = {-24.0f, 0.0f, 22.0f};
    for (int k = 0; k < 3; ++k) {
      Vector3 ball{10.0f, 0.11f, zs[k]};
      for (int f = 0; f < 600; ++f) cam.follow(m, ball, {0, 0, 0}, {ball.x, ball.z}, false, 1.0f / 60.0f);
      const Camera3D& c = cam.camera();
      float d = Vector3Distance(c.position, c.target);
      visible[k] = 2.0f * d * std::tan(c.fovy * 0.5f * DEG2RAD);
      Vector3 dir = Vector3Normalize(Vector3Subtract(c.target, c.position));
      pitchDeg[k] = std::asin(-dir.y) * RAD2DEG;
      CHECK(c.position.y > 5.0f);
      CHECK(c.position.z > c.target.z);  // on the main stand side, looking across the pitch
    }
    // players keep the same size on screen wherever the ball is
    CHECK(std::fabs(visible[0] - visible[1]) < 0.04f * visible[1]);
    CHECK(std::fabs(visible[2] - visible[1]) < 0.04f * visible[1]);
    // steeper near the main stand, flatter towards the far touchline
    CHECK(pitchDeg[2] > pitchDeg[1]);
    CHECK(pitchDeg[1] > pitchDeg[0]);
    CHECK(pitchDeg[0] > 12.0f);
    CHECK(pitchDeg[2] < 60.0f);
  }
  // the stand the main camera sits in is hidden
  render::MatchCamera cam;
  for (int f = 0; f < 600; ++f) cam.follow(m, {0, 0.11f, 20.0f}, {0, 0, 0}, {0, 20.0f}, false, 1.0f / 60.0f);
  render::StadiumSpec spec;
  spec.distance = 10.0f;
  auto vis = cam.visibleSections(16.0f / 9.0f, render::standVolumes(spec));
  CHECK(!vis[render::kNear]);
  // the far stand is drawn when it is in the image (its first row, over the
  // far touchline, at the top of it or below)
  Vector3 farRow = render::screenPoint(cam.camera(), {cam.camera().target.x, 1.2f, -44.0f}, 16.0f / 9.0f);
  std::printf("    fila da frente da arquibancada do fundo na tela: y = %.2f (%s)\n", farRow.y,
              vis[render::kFar] ? "desenhada" : "não desenhada");
  if (farRow.y >= 0.0f) CHECK(vis[render::kFar]);
  // penalty at +X: behind the spot, looking at the goal
  cam.penalty({41.5f, 0.0f}, 1, 1.0f / 60.0f);
  cam.snap();
  const Camera3D& c = cam.camera();
  CHECK(c.position.x < 41.5f);
  CHECK(c.target.x > 41.5f);
  CHECK(c.position.y > 2.0f);
  CHECK(cam.mode() == render::CamMode::Penalty);
}

TEST_CASE("controles: padrão sem conflitos, troca de teclas e JSON") {
  using namespace controls;
  ControlMap m = defaultControls();
  CHECK(findConflicts(m).empty());
  CHECK(unboundCommands(m).empty());
  // Space is shared by "Proteger a bola" (attack) and "Desarme" (defense): allowed
  CHECK(m.get(Cmd::Shield, 0) == m.get(Cmd::Tackle, 0));
  // X ("Carrinho", defense) on "Cavadinha" (attack): never active together
  AssignCheck shared = checkAssign(m, Cmd::ChipMod, 0, key(KEY_X));
  CHECK(shared.clashes.empty());
  REQUIRE(shared.shared.size() == 1);
  CHECK(shared.shared[0] == Cmd::Slide);
  // Space on "Carrinho" clashes with "Desarme" (both defense)
  AssignCheck defense = checkAssign(m, Cmd::Slide, 0, key(KEY_SPACE));
  REQUIRE(defense.clashes.size() == 1);
  CHECK(defense.clashes[0].first == Cmd::Tackle);

  // W on "Chutar" clashes with movement (always active)
  AssignCheck chk = checkAssign(m, Cmd::Shoot, 0, key(KEY_W));
  REQUIRE(chk.clashes.size() == 1);
  CHECK(chk.clashes[0].first == Cmd::MoveUp);
  ControlMap swapped = m;
  applyAssign(swapped, Cmd::Shoot, 0, key(KEY_W), true);
  CHECK(swapped.get(Cmd::Shoot, 0) == key(KEY_W));
  CHECK(swapped.get(Cmd::MoveUp, 0) == mouse(MOUSE_BUTTON_LEFT));  // got the old key
  for (const Conflict& c : findConflicts(swapped)) CHECK(!(c.binding == key(KEY_W)));
  ControlMap kept = m;
  applyAssign(kept, Cmd::Shoot, 0, key(KEY_W), false);
  CHECK(!findConflicts(kept).empty());

  // the command's own alternative key: the two slots swap
  ControlMap own = m;
  AssignCheck self = checkAssign(own, Cmd::Pause, 0, key(KEY_P));
  CHECK(self.otherSlot);
  applyAssign(own, Cmd::Pause, 0, key(KEY_P), false);
  CHECK(own.get(Cmd::Pause, 0) == key(KEY_P));
  CHECK(own.get(Cmd::Pause, 1) == key(KEY_ESCAPE));

  // clearing a key leaves the command unbound and it is reported
  ControlMap cleared = m;
  applyAssign(cleared, Cmd::ThroughPass, 0, Binding{}, false);
  auto unbound = unboundCommands(cleared);
  REQUIRE(unbound.size() == 1);
  CHECK(unbound[0] == Cmd::ThroughPass);

  // JSON round trip keeps the custom keys
  ControlMap back = controlsFromJson(controlsToJson(swapped), defaultControls());
  CHECK(back == swapped);
  CHECK_EQ(bindingLabel(mouse(MOUSE_BUTTON_RIGHT)), std::string("Botão direito"));
}

TEST_CASE("qualidade: recomendação automática, limite por desempenho e escolha manual") {
  using render::Quality;
  render::GpuInfo soft;
  soft.renderer = "llvmpipe (LLVM 20.1.2, 256 bits)";
  soft.vendor = "Mesa";
  soft.software = true;
  soft.cpuThreads = 4;
  soft.ramMB = 16000;
  CHECK(render::recommendQuality(soft).quality == Quality::Minimal);
  CHECK(!render::recommendQuality(soft).ultraAllowed);

  render::GpuInfo rtx;
  rtx.renderer = "NVIDIA GeForce RTX 3070/PCIe/SSE2";
  rtx.vendor = "NVIDIA Corporation";
  rtx.discrete = true;
  rtx.cpuThreads = 12;
  rtx.ramMB = 32000;
  rtx.vramMB = 8192;
  render::Recommendation r = render::recommendQuality(rtx);
  CHECK(r.quality == Quality::High);  // never Ultra automatically
  CHECK(r.ultraAllowed);

  Settings s;
  s.quality = "auto";
  std::string note;
  CHECK(matchday::resolveQuality(s, rtx, &note) == Quality::High);
  CHECK(note.find("Automática") != std::string::npos);
  // a slow match on this card limits the next ones
  s.autoQualityCap = "medium";
  s.autoQualityFps = 41.0f;
  s.autoQualityGpu = rtx.renderer;
  CHECK(matchday::resolveQuality(s, rtx, &note) == Quality::Medium);
  CHECK(note.find("41 FPS") != std::string::npos);
  // ...but not on another card
  render::GpuInfo other = rtx;
  other.renderer = "NVIDIA GeForce RTX 4080/PCIe/SSE2";
  CHECK(!matchday::autoCapApplies(s, other));
  CHECK(matchday::resolveQuality(s, other, nullptr) == Quality::High);
  // a cap above the recommendation changes nothing
  s.autoQualityCap = "high";
  render::GpuInfo intel;
  intel.renderer = "Mesa Intel(R) UHD Graphics 620 (KBL GT2)";
  intel.integrated = true;
  intel.cpuThreads = 8;
  s.autoQualityGpu = intel.renderer;
  CHECK(matchday::resolveQuality(s, intel, nullptr) == Quality::Low);
  // the manual choice always wins, Ultra included
  s.quality = "ultra";
  CHECK(matchday::resolveQuality(s, soft, nullptr) == Quality::Ultra);
  s.quality = "minimal";
  CHECK(matchday::resolveQuality(s, rtx, nullptr) == Quality::Minimal);

  // frame time refinement only ever lowers one level
  CHECK(render::refineWithFrameTime(Quality::High, 1000.0f / 40.0f, 60.0f) == Quality::Medium);
  CHECK(render::refineWithFrameTime(Quality::High, 1000.0f / 58.0f, 60.0f) == Quality::High);
  CHECK(render::refineWithFrameTime(Quality::Minimal, 100.0f, 60.0f) == Quality::Minimal);

  // the limit is saved, and invalid values are dropped
  Settings w;
  w.autoQualityCap = "low";
  w.autoQualityFps = 37.5f;
  w.autoQualityGpu = "GPU X";
  Settings back = settingsFromJson(settingsToJson(w), Settings{});
  CHECK_EQ(back.autoQualityCap, std::string("low"));
  CHECK_EQ(back.autoQualityFps, 37.5f);
  CHECK_EQ(back.autoQualityGpu, std::string("GPU X"));
  Json j = settingsToJson(w);
  j["graphics"]["autoCap"] = "ultra";
  back = settingsFromJson(j, Settings{});
  CHECK(back.autoQualityCap.empty());
  CHECK(back.autoQualityGpu.empty());
}

TEST_CASE("HUD: posições sem sobreposição no padrão e aviso quando dois elementos se cobrem") {
  HudPrefs h;
  CHECK(matchday::hudOverlaps(matchday::hudLayout(h)).empty());
  // every size and position combination of the defaults' corners
  for (float scale : {0.75f, 1.0f, 1.3f})
    for (int score = 0; score < 3; ++score)
      for (int radar = 0; radar < 3; ++radar) {  // bottom positions never cover the panels
        h.scale = scale;
        h.scorePos = score;
        h.radarPos = radar;
        CHECK(matchday::hudOverlaps(matchday::hudLayout(h)).empty());
      }
  // radar in the top right corner, over the scoreboard placed there
  h.scale = 1.0f;
  h.scorePos = 2;
  h.radarPos = 3;
  std::string clash = matchday::hudOverlaps(matchday::hudLayout(h));
  CHECK(clash.find("placar") != std::string::npos);
  CHECK(clash.find("radar") != std::string::npos);
  // hidden elements never clash
  h.radar = false;
  CHECK(matchday::hudOverlaps(matchday::hudLayout(h)).empty());
  // layout follows the canvas edges
  HudPrefs d;
  matchday::HudLayout l = matchday::hudLayout(d);
  CHECK(l.score.x >= 0.0f);
  CHECK(l.opponentCrest.x + l.opponentCrest.width <= 1920.0f);
  CHECK(l.player.y + l.player.height <= 1080.0f);
}

TEST_CASE("estádio da partida: torcida, faixas, cadeiras e placas vêm do clube e do estádio") {
  Database& db = cameraDb();
  const Club* fla = db.club("bra-flamengo");
  const Stadium* mara = db.stadium("bra-maracana");
  REQUIRE(fla != nullptr);
  REQUIRE(mara != nullptr);
  AppPaths paths = db.paths();

  Club home = *fla;
  home.matchday.crowd.customColors = true;
  home.matchday.crowd.colorA = Rgb{1, 2, 3};
  home.matchday.crowd.colorB = Rgb{200, 201, 202};
  home.matchday.crowd.clubShare = 0.6f;
  home.matchday.crowd.flags = 0.5f;  // above the limit
  home.matchday.flagPattern = 2;
  home.matchday.banners = {{"RAÇA", Rgb{9, 9, 9}, Rgb{250, 250, 0}}, {"   ", Rgb{}, Rgb{}}};
  Stadium st = *mara;
  st.layout.clubSeats = false;
  st.layout.seatColor = Rgb{40, 90, 50};
  st.layout.roof = "open";
  st.layout.size = "large";
  st.layout.pitchPattern = "checker";

  render::SceneSetup sc = matchday::venuePreviewScene(&st, home, true, render::Quality::Ultra, paths);
  CHECK(sc.quality == render::Quality::High);  // the preview never asks for more than High
  CHECK(sc.weather.time == render::TimeOfDay::Night);
  CHECK(!sc.weather.rain);
  CHECK(sc.crowd.home.colorA == (Rgb{1, 2, 3}));
  CHECK(sc.crowd.home.colorB == (Rgb{200, 201, 202}));
  CHECK(std::fabs(sc.crowd.home.clubShare - 0.6f) < 1e-6f);
  CHECK(std::fabs(sc.crowd.home.flags - 0.2f) < 1e-6f);  // clamped
  CHECK_EQ(sc.crowd.home.flagPattern, 2);
  REQUIRE(sc.crowd.home.banners.size() == 1);  // the blank banner is dropped
  CHECK_EQ(sc.crowd.home.banners[0].text, std::string("RAÇA"));
  CHECK(sc.crowd.home.banners[0].background == (Rgb{9, 9, 9}));
  CHECK(sc.crowd.home.banners[0].color == (Rgb{250, 250, 0}));
  CHECK(sc.stadium.seatA == (Rgb{40, 90, 50}));
  CHECK_EQ(sc.stadium.roof, 0);
  CHECK_EQ(sc.stadium.size, 2);
  CHECK(sc.stadium.accent == home.primary);
  // boards: the built-in default list (no ads saved), without the visitor's
  // name or a competition the preview does not have
  REQUIRE(sc.boards.ads.size() == static_cast<size_t>(kAdSlots));
  CHECK_EQ(sc.boards.ads[0].text, std::string("FLAMENGO"));
  CHECK_EQ(sc.boards.ads[2].text, std::string("MARACANÃ"));
  CHECK(sc.boards.ads[0].background == home.primary);
  for (const render::BoardAd& a : sc.boards.ads) CHECK(a.text != std::string("VISITANTES"));
  CHECK(sc.boards.homeA == home.primary);

  // the same club gives the same crowd on every rebuild; another club another one
  render::SceneSetup again = matchday::venuePreviewScene(&st, home, false, render::Quality::Low, paths);
  CHECK_EQ(again.crowd.seed, sc.crowd.seed);
  CHECK(again.weather.time == render::TimeOfDay::Afternoon);
  CHECK(again.quality == render::Quality::Low);
  const Club* flu = db.club("bra-fluminense");
  if (flu) CHECK(matchday::venuePreviewScene(&st, *flu, false, render::Quality::Low, paths).crowd.seed != sc.crowd.seed);

  // without its own colours the crowd wears the club colours; seats too when asked
  Club plain = *fla;
  plain.matchday = ClubMatchday{};
  Stadium seats = *mara;
  seats.layout.clubSeats = true;
  render::SceneSetup sp = matchday::venuePreviewScene(&seats, plain, false, render::Quality::Medium, paths);
  CHECK(sp.crowd.home.colorA == plain.primary);
  CHECK(sp.crowd.home.banners.empty());  // generated from the name when the scene is built
  CHECK(sp.stadium.seatA == plain.primary);

  // no stadium: a default 30.000-seat venue
  render::SceneSetup none = matchday::venuePreviewScene(nullptr, plain, false, render::Quality::Medium, paths);
  CHECK_EQ(none.stadium.size, 1);
  CHECK_EQ(none.boards.ads[2].text, std::string("ESTÁDIO"));
}
