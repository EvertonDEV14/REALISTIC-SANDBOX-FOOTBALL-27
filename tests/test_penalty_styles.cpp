// The penalty style of each player (item 3.3): six ways of taking it, each
// with the name the save files keep, the names the game shows and a run-up
// of its own; the style chosen in the editor is saved with the player, and a
// player who was never given one gets one drawn from his id (always the
// same); the aim on the goal can be moved without the mouse; the option that
// shows or hides it is saved. The run-ups in the match are in test_penalty.cpp.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <set>
#include <string>

#include "TestFramework.hpp"
#include "controls/HumanController.hpp"
#include "leagues/Database.hpp"
#include "match/PenaltyRun.hpp"
#include "players/PenaltyStyle.hpp"
#include "players/Player.hpp"
#include "storage/Settings.hpp"

using namespace rsf;
using namespace rsf::match;
using controls::HumanController;

namespace {

Database& styleDb() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("penalty-styles-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  return db;
}

}  // namespace

TEST_CASE("estilos de pênalti: seis estilos com chave salva, nome e descrição; a tecla passa por todos e volta") {
  std::set<std::string> keys, labels, names;
  PenaltyStyle s = PenaltyStyle::Normal;
  for (int k = 0; k < kPenaltyStyleCount; ++k) {
    PenaltyStyle st = static_cast<PenaltyStyle>(k);
    std::string key = penaltyStyleKey(st);
    CHECK(!key.empty());
    keys.insert(key);
    labels.insert(penaltyStyleLabel(st));
    names.insert(penaltyStyleName(st));
    CHECK(std::string(penaltyStyleLabel(st)).size() >= 5);
    CHECK(std::string(penaltyStyleAbout(st)).size() > 30);
    std::optional<PenaltyStyle> back = penaltyStyleFromKey(key);
    REQUIRE(back.has_value());
    CHECK(*back == st);
    // the key goes through all of them, one after the other
    CHECK_EQ(static_cast<int>(s), k);
    s = nextPenaltyStyle(s);
  }
  CHECK(s == PenaltyStyle::Normal);  // and round again
  CHECK_EQ(static_cast<int>(keys.size()), kPenaltyStyleCount);
  CHECK_EQ(static_cast<int>(labels.size()), kPenaltyStyleCount);
  CHECK_EQ(static_cast<int>(names.size()), kPenaltyStyleCount);
  CHECK(!penaltyStyleFromKey("").has_value());
  CHECK(!penaltyStyleFromKey("cavadinha").has_value());
  // the names in the save files stay the same (the number of a style may not)
  CHECK(std::string(penaltyStyleKey(PenaltyStyle::Normal)) == "traditional");
  CHECK(std::string(penaltyStyleKey(PenaltyStyle::Stutter)) == "stutter");
  CHECK(std::string(penaltyStyleKey(PenaltyStyle::Quick)) == "short-run");
  CHECK(std::string(penaltyStyleKey(PenaltyStyle::Pause)) == "pause");
  CHECK(std::string(penaltyStyleKey(PenaltyStyle::LongRun)) == "long-run");
  CHECK(std::string(penaltyStyleKey(PenaltyStyle::ShortSteps)) == "short-steps");
  CHECK(std::string(penaltyStyleLabel(PenaltyStyle::Normal)) == "TRADICIONAL");
  CHECK(std::string(penaltyStyleLabel(PenaltyStyle::Stutter)) == "PARADINHA");
}

TEST_CASE("estilos de pênalti: cada um tem a sua corrida — de onde sai, o ritmo, a parada antes da bola, o que muda no chute") {
  using match::penaltyRun;
  const match::PenaltyRun& normal = penaltyRun(PenaltyStyle::Normal);
  const match::PenaltyRun& stutter = penaltyRun(PenaltyStyle::Stutter);
  const match::PenaltyRun& quick = penaltyRun(PenaltyStyle::Quick);
  const match::PenaltyRun& pause = penaltyRun(PenaltyStyle::Pause);
  const match::PenaltyRun& longRun = penaltyRun(PenaltyStyle::LongRun);
  const match::PenaltyRun& steps = penaltyRun(PenaltyStyle::ShortSteps);
  // the traditional one: the surest strike, no check, the usual steps
  CHECK(normal.sigma == 1.0f);
  CHECK(normal.holdTo < 0.0f);
  CHECK(normal.stepScale == 1.0f);
  for (int k = 0; k < kPenaltyStyleCount; ++k) {
    const match::PenaltyRun& r = penaltyRun(static_cast<PenaltyStyle>(k));
    // none is better than the traditional one at everything: each pays a little in accuracy
    CHECK(r.sigma >= 1.0f);
    CHECK(r.sigma < 1.3f);
    CHECK(r.back > 1.0f);
    CHECK(r.pace > 0.3f && r.pace <= 1.0f);
    CHECK(r.keeperRead > 0.0f);
    CHECK(r.stepScale > 0.4f && r.stepScale <= 1.0f);
    if (r.holdTo > 0.0f) {
      // a check: shorter than a stride and a half out, then on to the ball
      CHECK(r.holdTo < 2.0f);
      CHECK(r.holdTime > 0.1f);
      CHECK(r.holdPace < r.pace);
      CHECK(r.afterPace > r.holdPace);
    }
  }
  // the short run: from close; the long one: from far back and wide, struck harder
  CHECK(quick.back < normal.back - 0.8f);
  CHECK(longRun.back > normal.back + 1.5f);
  CHECK(longRun.side > normal.side);
  CHECK(longRun.power > 1.0f);
  // the stutter all but stops and the aim can still change; the pause is a
  // shorter check, the aim fixed, and the keeper bites less on it
  CHECK(stutter.holdTo > 0.0f && stutter.reAim);
  CHECK(pause.holdTo > 0.0f && !pause.reAim);
  CHECK(pause.holdTime < stutter.holdTime);
  CHECK(pause.holdPace > stutter.holdPace);
  CHECK(pause.keeperEarly < stutter.keeperEarly);
  CHECK(stutter.holdTime == match::kPenaltyStutter);
  CHECK(std::fabs(match::keeperEarlyAt(stutter.holdTime) - match::kKeeperEarlyAt) < 1e-6f);
  CHECK(match::keeperEarlyAt(pause.holdTime) < pause.holdTime);
  // the short steps: shorter, quicker steps; only the stutter re-aims
  CHECK(steps.stepScale < 0.7f);
  int reAim = 0;
  for (int k = 0; k < kPenaltyStyleCount; ++k) reAim += penaltyRun(static_cast<PenaltyStyle>(k)).reAim ? 1 : 0;
  CHECK_EQ(reAim, 1);
}

TEST_CASE("jogador: estilo de pênalti salvo só quando escolhido; arquivos sem ele geram sempre o mesmo estilo") {
  Player p;
  p.id = "teste-penalti";
  p.name = "Teste";
  p.positions = {Pos::ST};
  p.attributes.set(Attr::Composure, 70);
  p.attributes.set(Attr::ShotPower, 60);
  Json j = playerToJson(p);
  CHECK(!j.contains("penaltyStyle"));  // nothing chosen: nothing written (the files stay as they were)
  Player back;
  REQUIRE(playerFromJson(j, back, nullptr));
  CHECK(!back.penStyle.has_value());
  CHECK(back.penaltyStyle() == generatedPenaltyStyle("teste-penalti", 70, 60));
  CHECK(back.penaltyStyle() == p.penaltyStyle());  // the same each time it is read
  // each style chosen goes to the file under its name and comes back
  for (int k = 0; k < kPenaltyStyleCount; ++k) {
    PenaltyStyle st = static_cast<PenaltyStyle>(k);
    p.penStyle = st;
    j = playerToJson(p);
    REQUIRE(j.contains("penaltyStyle"));
    CHECK(j["penaltyStyle"].get<std::string>() == penaltyStyleKey(st));
    REQUIRE(playerFromJson(j, back, nullptr));
    REQUIRE(back.penStyle.has_value());
    CHECK(*back.penStyle == st);
    CHECK(back.penaltyStyle() == st);
    CHECK(back.extra.find("penaltyStyle") == back.extra.end());  // a known key, not kept aside
  }
  // a name the game does not know (a newer version's style): the generated one
  j["penaltyStyle"] = "cavadinha";
  REQUIRE(playerFromJson(j, back, nullptr));
  CHECK(!back.penStyle.has_value());
  CHECK(back.penaltyStyle() == generatedPenaltyStyle("teste-penalti", 70, 60));
}

TEST_CASE("estilos de pênalti gerados: no banco todos aparecem e o tradicional é o mais comum; frieza puxa paradinha e pausa, força a corrida longa") {
  std::array<int, kPenaltyStyleCount> count{};
  int total = 0;
  for (const Club* club : styleDb().allClubs()) {
    for (const Player& q : styleDb().squad(club->id)) {
      CHECK(!q.penStyle.has_value());  // (not in the data: the game draws it)
      ++count[static_cast<size_t>(q.penaltyStyle())];
      ++total;
    }
  }
  std::printf("    %d jogadores:", total);
  for (int k = 0; k < kPenaltyStyleCount; ++k)
    std::printf(" %s %d%s", penaltyStyleLabel(static_cast<PenaltyStyle>(k)), count[static_cast<size_t>(k)],
                k + 1 < kPenaltyStyleCount ? "," : "\n");
  REQUIRE(total > 500);
  const int normal = count[static_cast<size_t>(PenaltyStyle::Normal)];
  for (int k = 0; k < kPenaltyStyleCount; ++k) {
    CHECK(count[static_cast<size_t>(k)] * 50 > total);  // every style taken by at least 2%
    if (k != static_cast<int>(PenaltyStyle::Normal)) CHECK(normal > count[static_cast<size_t>(k)]);
  }
  CHECK(normal * 2 < total);  // the most common, not the only one
  // the same ids with other attributes: the cool head leans to the stutter
  // and the pause, the powerful striker to the long run
  int cool = 0, nervous = 0, strong = 0, weak = 0;
  for (int k = 0; k < 3000; ++k) {
    std::string id = "gerado-" + std::to_string(k);
    PenaltyStyle c = generatedPenaltyStyle(id, 95, 50), n = generatedPenaltyStyle(id, 20, 50);
    cool += (c == PenaltyStyle::Stutter || c == PenaltyStyle::Pause) ? 1 : 0;
    nervous += (n == PenaltyStyle::Stutter || n == PenaltyStyle::Pause) ? 1 : 0;
    strong += generatedPenaltyStyle(id, 50, 95) == PenaltyStyle::LongRun ? 1 : 0;
    weak += generatedPenaltyStyle(id, 50, 20) == PenaltyStyle::LongRun ? 1 : 0;
    CHECK(generatedPenaltyStyle(id, 95, 50) == c);  // always the same for the same player
  }
  std::printf("    de 3000: paradinha ou pausa %d (frio) x %d (nervoso); corrida longa %d (chute forte) x %d (fraco)\n", cool,
              nervous, strong, weak);
  CHECK(cool * 10 > nervous * 13);
  CHECK(strong * 10 > weak * 15);
}

TEST_CASE("mira do pênalti sem mouse: as teclas (ou um analógico) movem a mira pelo gol, do lado certo para a câmera, sem sair de perto do gol") {
  const float dt = 1.0f / 60.0f;
  // the camera looking along +X (attacking that goal): the screen's right is +Z
  Vector3 t{kHalfLength, 1.0f, 0.0f};
  Vector3 r = HumanController::penaltyAimStep(t, 1.0f, 0.0f, 0.0f, dt);
  CHECK(r.z > t.z);
  CHECK(std::fabs(r.z - t.z - HumanController::kPenaltyAimAcross * dt) < 1e-5f);
  CHECK(r.y == t.y);
  CHECK(r.x == t.x);  // (on the plane of the goal)
  // looking along -X (the other goal): the screen's right is -Z
  Vector3 l = HumanController::penaltyAimStep(Vector3{-kHalfLength, 1.0f, 0.0f}, 1.0f, 0.0f, 3.14159265f, dt);
  CHECK(l.z < 0.0f);
  // up and down
  Vector3 u = HumanController::penaltyAimStep(t, 0.0f, 1.0f, 0.0f, dt);
  CHECK(u.y > t.y);
  CHECK(std::fabs(u.y - t.y - HumanController::kPenaltyAimUp * dt) < 1e-5f);
  CHECK(HumanController::penaltyAimStep(t, 0.0f, -1.0f, 0.0f, dt).y < t.y);
  // half the stick, half the speed; more than full: full
  Vector3 half = HumanController::penaltyAimStep(t, 0.5f, 0.0f, 0.0f, dt);
  CHECK(std::fabs((half.z - t.z) * 2.0f - (r.z - t.z)) < 1e-5f);
  CHECK(std::fabs(HumanController::penaltyAimStep(t, 3.0f, 0.0f, 0.0f, dt).z - r.z) < 1e-6f);
  // held for long: it stops by the post and over the bar, never far off
  Vector3 far = t;
  for (int k = 0; k < 600; ++k) far = HumanController::penaltyAimStep(far, 1.0f, 1.0f, 0.0f, dt);
  CHECK(far.z <= kGoalHalfWidth + 1.5f + 1e-4f);
  CHECK(far.z > kGoalHalfWidth);
  CHECK(far.y <= kGoalHeight + 0.6f + 1e-4f);
  for (int k = 0; k < 1200; ++k) far = HumanController::penaltyAimStep(far, -1.0f, -1.0f, 0.0f, dt);
  CHECK(far.z >= -(kGoalHalfWidth + 1.5f) - 1e-4f);
  CHECK(far.y >= 0.1f - 1e-4f);
  // across the whole goal in a little over two seconds
  CHECK(2.0f * kGoalHalfWidth / HumanController::kPenaltyAimAcross < 2.6f);
}

TEST_CASE("opções: mira do pênalti salva — ligada por padrão, arquivos antigos sem a chave continuam com a mira") {
  Settings s;
  CHECK(s.hud.penaltyAim);
  s.hud.penaltyAim = false;
  Json j = settingsToJson(s);
  REQUIRE(j.contains("hud"));
  CHECK(j["hud"]["penaltyAim"].get<bool>() == false);
  Settings back = settingsFromJson(j, Settings{});
  CHECK(!back.hud.penaltyAim);
  // a file from before the option
  j["hud"].erase("penaltyAim");
  back = settingsFromJson(j, Settings{});
  CHECK(back.hud.penaltyAim);
  // the other options of the HUD untouched by it
  CHECK(back.hud.scoreboard == s.hud.scoreboard);
  CHECK(back.hud.radar == s.hud.radar);
}
