// The title ceremony after the match that decides a title (official Etapa 3,
// item 5): which matches may decide one (a final, a league's last matchday)
// and get the scene ready for it, the stage and its floor, the confetti, and
// the ceremony itself, step by step: the whistle, the joy and the sorrow,
// the podium, the medals (everybody of the champions, the captain last), the
// trophy taken and lifted, the lap, the photo, then the end; and the keys
// that move it on or skip it.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "TestFramework.hpp"
#include "TestWindow.hpp"
#include "competitions/Competition.hpp"
#include "core/Paths.hpp"
#include "core/Random.hpp"
#include "leagues/Database.hpp"
#include "match/Match.hpp"
#include "match/TeamSheetBuilder.hpp"
#include "matchday/MatchBuilder.hpp"
#include "matchday/MatchIntro.hpp"
#include "matchday/TitleCeremony.hpp"
#include "quickmatch/MatchSetup.hpp"
#include "render/Ceremony.hpp"
#include "render/CeremonyRenderer.hpp"
#include "render/CrowdMood.hpp"
#include "render/Gfx.hpp"
#include "render/MatchCamera.hpp"
#include "render/MatchScene.hpp"
#include "render/SceneText.hpp"
#include "render/StadiumModel.hpp"
#include "teams/Formation.hpp"
#include "raylib.h"
#include "raymath.h"

using namespace rsf;
using matchday::CeremonyStep;

namespace {

const Database& testDb() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("title-ceremony-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  return db;
}

match::Match playMatch(const Database& db) {
  const Club* h = db.club("bra-flamengo");
  const Club* a = db.club("bra-palmeiras");
  match::MatchConfig cfg;
  if (h && a) {
    cfg.teams[0] = match::makeTeamSheet(db, *h, "home", autoLineup(db.squad(h->id), formationById("4-3-3"), 9));
    cfg.teams[1] = match::makeTeamSheet(db, *a, "away", autoLineup(db.squad(a->id), formationById("4-4-2"), 9));
  }
  cfg.humanTeam = -1;
  return match::Match(cfg);
}

std::vector<std::string> clubsN(int n) {
  std::vector<std::string> out;
  for (int i = 1; i <= n; ++i) {
    char id[8];
    std::snprintf(id, sizeof(id), "c%02d", i);
    out.push_back(id);
  }
  return out;
}

comp::SideStrength strengthOf(const std::string& club) {
  const int i = std::atoi(club.c_str() + 1);
  comp::SideStrength s;
  s.att = s.mid = s.def = s.ovr = 84 - i;
  s.scorers = {{club + "-9", 5.0f}};
  return s;
}

// The fixtures of a competition played in date order until one of the last
// stage is due.
bool playUntilLastStage(comp::Competition& c, uint64_t seed) {
  Rng rng(seed);
  for (int guard = 0; guard < 500 && !c.finished; ++guard) {
    const comp::Fixture* next = nullptr;
    for (const comp::Fixture& f : c.fixtures)
      if (!f.played && (!next || f.date < next->date || (f.date == next->date && f.id < next->id))) next = &f;
    if (!next) return false;
    if (next->stage == static_cast<int>(c.stages.size()) - 1) return true;
    if (!comp::record(c, next->id, comp::simulate(c, *next, strengthOf(next->home), strengthOf(next->away), rng))) return false;
  }
  return false;
}

// The match at its final whistle as the session gives it to the scene.
render::SceneFrame frameOf(const match::Match& m) {
  render::SceneFrame f;
  for (int i = 0; i < render::kScenePlayers && i < static_cast<int>(m.players.size()); ++i) {
    f.players[static_cast<size_t>(i)] = m.players[static_cast<size_t>(i)].body;
    f.active[static_cast<size_t>(i)] = m.players[static_cast<size_t>(i)].active;
  }
  for (int k = 0; k < render::kSceneOfficials; ++k) f.officials[static_cast<size_t>(k)] = m.officials[static_cast<size_t>(k)].body;
  f.officialsVisible = true;
  f.ball = m.ball;
  return f;
}

matchday::CeremonyCast castOf(const match::Match& m, int champion) {
  matchday::CeremonyCast c;
  c.champion = champion;
  for (int i = 0; i < render::kScenePlayers && i < static_cast<int>(m.players.size()); ++i) {
    const match::MatchPlayer& p = m.players[static_cast<size_t>(i)];
    c.onPitch[static_cast<size_t>(i)] = p.active;
    c.team[static_cast<size_t>(i)] = m.teamOf(i);
    c.captainRank[static_cast<size_t>(i)] = 0;
    c.rating[static_cast<size_t>(i)] = p.info.overall();
    c.keeper[static_cast<size_t>(i)] = p.keeper;
  }
  c.homeName = "Flamengo";
  c.awayName = "Palmeiras";
  c.competition = "Copa de Teste";
  c.homeGoals = champion == 0 ? 2 : 0;
  c.awayGoals = champion == 0 ? 0 : 1;
  c.primary = Color{200, 20, 30, 255};
  c.secondary = Color{20, 20, 20, 255};
  c.seed = 1234;
  return c;
}

render::StadiumSpec testStadium() {
  render::StadiumSpec s;
  s.size = 1;
  s.roof = 1;
  s.distance = 10.0f;
  return s;
}

bool finite(Vector2 p) { return std::isfinite(p.x) && std::isfinite(p.y); }

}  // namespace

TEST_CASE("título: a partida que pode decidir o título — a final e a última rodada de uma liga, não as outras") {
  // a league in two legs: only its last matchday
  comp::Competition lg;
  lg.id = "liga";
  lg.name = "Liga de teste";
  lg.rules.format = comp::Format::League;
  lg.clubs = clubsN(6);
  lg.seed = 3;
  REQUIRE(comp::start(lg, comp::spreadDates(Date{2026, 8, 1}, Date{2027, 5, 1}, comp::roundCount(lg.rules, 6), {6}, 5)));
  int last = 0;
  for (const comp::Fixture& f : lg.fixtures) last = std::max(last, f.round);
  CHECK_EQ(last, 10);
  int atStake = 0, notAtStake = 0;
  for (const comp::Fixture& f : lg.fixtures) {
    const bool may = comp::mayDecideTitle(lg, f);
    CHECK(may == (f.round == last));
    (may ? atStake : notAtStake) += 1;
  }
  CHECK_EQ(atStake, 3);
  CHECK_EQ(notAtStake, 27);

  // a knockout in one leg: the final, not the rounds before it
  comp::Competition ko;
  ko.id = "copa";
  ko.name = "Copa de teste";
  ko.rules.format = comp::Format::Knockout;
  ko.clubs = clubsN(8);
  ko.seed = 5;
  REQUIRE(comp::start(ko, comp::spreadDates(Date{2026, 9, 2}, Date{2026, 12, 9}, comp::roundCount(ko.rules, 8), {2}, 14)));
  for (const comp::Fixture& f : ko.fixtures) CHECK(!comp::mayDecideTitle(ko, f));
  REQUIRE(playUntilLastStage(ko, 11));
  int finals = 0;
  for (const comp::Fixture& f : ko.fixtures)
    if (!f.played && f.stage == static_cast<int>(ko.stages.size()) - 1) {
      ++finals;
      CHECK(comp::mayDecideTitle(ko, f));
    }
  CHECK_EQ(finals, 1);

  // a final in two legs: the second leg only
  comp::Competition two = ko;
  two.rules.finalLegs = 2;
  two.fixtures.clear();
  two.stages.clear();
  two.finished = false;
  REQUIRE(comp::start(two, comp::spreadDates(Date{2026, 9, 2}, Date{2026, 12, 9}, comp::roundCount(two.rules, 8), {2}, 10)));
  REQUIRE(playUntilLastStage(two, 13));
  int firstLegs = 0, secondLegs = 0;
  for (const comp::Fixture& f : two.fixtures)
    if (!f.played && f.stage == static_cast<int>(two.stages.size()) - 1) {
      if (f.leg == 1) {
        ++firstLegs;
        CHECK(!comp::mayDecideTitle(two, f));
      } else {
        ++secondLegs;
        CHECK(comp::mayDecideTitle(two, f));
      }
    }
  CHECK_EQ(firstLegs, 1);
  CHECK_EQ(secondLegs, 1);
}

TEST_CASE("cerimônia: o cenário da final recebe o palco, as autoridades e as comissões técnicas; um amistoso não") {
  const Database& db = testDb();
  const Club* h = db.club("bra-flamengo");
  const Club* a = db.club("bra-palmeiras");
  REQUIRE(h != nullptr);
  REQUIRE(a != nullptr);
  MatchContext friendly;
  render::SceneSetup sc;
  matchday::fillCeremony(sc, friendly, *h, *a, 77);
  CHECK(!sc.ceremony.on);

  // a league's last matchday: the title may be decided, the scene is ready
  MatchContext lastDay;
  lastDay.competitionName = "Liga de Teste 2026";
  lastDay.finalShow.titleAtStake = true;
  lastDay.finalShow.trophy = 2;
  lastDay.finalShow.primary = Rgb{10, 120, 60};
  lastDay.finalShow.secondary = Rgb{250, 210, 0};
  render::SceneSetup sl;
  matchday::fillCeremony(sl, lastDay, *h, *a, 77);
  CHECK(sl.ceremony.on);
  CHECK_EQ(sl.ceremony.trophy, 2);
  CHECK_EQ(sl.ceremony.title, std::string("Liga de Teste"));  // (its season goes to the plate of the arch)
  CHECK_EQ(sl.ceremony.stage, std::string("2026"));
  CHECK(sl.ceremony.primary.g == 120);
  // the two authorities in suits, the coach and the assistant of each club
  for (int k = 0; k < 2; ++k)
    CHECK(sl.extras[static_cast<size_t>(render::kExtraAuthority + k)].role == render::FigureRole::Dignitary);
  for (int k = 0; k < 4; ++k) CHECK(sl.extras[static_cast<size_t>(render::kExtraStaff + k)].role == render::FigureRole::Staff);
  // each club's staff in its own colours, not the other club's
  CHECK(!(sl.extras[static_cast<size_t>(render::kExtraStaff)].kit.primary == sl.extras[static_cast<size_t>(render::kExtraStaff + 2)].kit.primary));
  // the same match, the same people (the seed)
  render::SceneSetup again;
  matchday::fillCeremony(again, lastDay, *h, *a, 77);
  CHECK(again.extras[0].seedKey == sl.extras[0].seedKey);

  // a final without a name: "Final" on the backdrop
  MatchContext final;
  final.finalShow.on = true;
  render::SceneSetup sf;
  matchday::fillCeremony(sf, final, *h, *a, 5);
  CHECK(sf.ceremony.on);
  CHECK_EQ(sf.ceremony.title, std::string("Final"));
  // what is written on the stage comes from the match: any competition, any of its finals
  const struct {
    const char *name, *label;
    bool final;
    const char *title, *stage;
  } words[] = {
      {"Copa Nacional (Brasil)", "Final", true, "Copa Nacional (Brasil)", "Final"},
      {"Copa do Bairro 2030", "Final \xE2\x80\x94 jogo de volta", true, "Copa do Bairro 2030", "Final"},
      {"Premier League 2026/27", "Rodada 38", false, "Premier League", "2026/27"},
      {"Liga dos Amigos", "Rodada 10", false, "Liga dos Amigos", ""},
      {"Copa Internacional de Clubes RSF27", "Rodada 6", false, "Copa Internacional de Clubes RSF27", ""},
      {"", "", true, "Final", "Final"},
      {"2026", "Rodada 3", false, "2026", ""},
  };
  for (const auto& w : words) {
    MatchContext c;
    c.competitionName = w.name;
    c.stageLabel = w.label;
    c.finalShow.on = w.final;
    c.finalShow.titleAtStake = true;
    const matchday::StageWords got = matchday::stageWords(c);
    CHECK_EQ(got.title, std::string(w.title));
    CHECK_EQ(got.stage, std::string(w.stage));
  }
}

TEST_CASE("cerimônia: o chão do palco — a plataforma, os níveis da frente e de trás, a rampa dos degraus e a grama em volta") {
  namespace pd = render::podium;
  CHECK(std::fabs(pd::floorAt(Vector2{0.0f, pd::kZ}) - pd::kHeight) < 1e-4f);
  CHECK(std::fabs(pd::floorAt(Vector2{pd::kHalfLength - 0.1f, pd::kBack + 0.1f}) - pd::kHeight) < 1e-4f);
  // the step along its front, the riser at its back (as high as a step one can take), the grass beyond
  CHECK(std::fabs(pd::floorAt(Vector2{1.0f, pd::kFront + 0.5f * pd::kApron}) - pd::kApronHeight) < 1e-4f);
  CHECK(std::fabs(pd::floorAt(Vector2{-2.0f, pd::kBack + 0.5f * pd::kRiserDepth}) - (pd::kHeight + pd::kRiser)) < 1e-4f);
  CHECK(pd::kApronHeight <= 0.25f);
  CHECK(pd::kHeight - pd::kApronHeight <= 0.25f);
  CHECK(pd::kRiser <= 0.25f);
  CHECK(pd::floorAt(Vector2{0.0f, 0.0f}) == 0.0f);
  CHECK(pd::floorAt(Vector2{0.0f, pd::kFront + pd::kApron + 0.1f}) == 0.0f);
  CHECK(pd::floorAt(Vector2{0.0f, pd::kArchZ}) == 0.0f);
  CHECK(pd::floorAt(Vector2{20.0f, pd::kZ}) == 0.0f);
  // the steps: from the grass up to the platform, never higher, never lower
  float prev = -1.0f;
  for (int k = 0; k <= 12; ++k) {
    const float x = pd::kHalfLength + pd::kSteps - pd::kSteps * static_cast<float>(k) / 12.0f;
    const float y = pd::floorAt(Vector2{x, pd::kFront - 1.0f});
    CHECK(y >= -1e-4f);
    CHECK(y <= pd::kHeight + 1e-4f);
    CHECK(y >= prev - 1e-4f);
    prev = y;
    CHECK(std::fabs(pd::floorAt(Vector2{-x, pd::kFront - 1.0f}) - y) < 1e-4f);
  }
  CHECK(prev > pd::kHeight - 0.05f);
}

TEST_CASE("cerimônia: o confete sai dos canhões, cai devagar sem atravessar o palco e para na grama ou nele") {
  if (!rsftest::glWindow()) return;
  namespace pd = render::podium;
  render::SceneFont font;
  render::StadiumModel st;
  REQUIRE(st.init(testStadium(), render::BoardContent{}, 1, font, nullptr));
  render::CeremonySetup cs;
  cs.on = true;
  cs.title = "Copa de Teste";
  int counts[2] = {0, 0};
  for (int q = 0; q < 2; ++q) {
    render::CeremonyRenderer r;
    r.init(cs, font, st, q == 0 ? render::Quality::Low : render::Quality::High, 9);
    REQUIRE(r.ready());
    counts[q] = r.confettiCount();
    if (q == 0) continue;
    int onPodium = 0, onGrass = 0, under = 0, notResting = 0, highUp = 0;
    float minX = 1e9f, maxX = -1e9f, minZ = 1e9f, maxZ = -1e9f;
    for (int i = 0; i < r.confettiCount(); ++i) {
      bool landed = false;
      float landedAt = -1.0f;
      for (float age = 0.0f; age < 45.0f; age += 0.1f) {
        const Vector3 p = r.flakeAt(i, age, &landed);
        if (age > 1.2f && age < 1.6f && p.y > 6.0f) ++highUp;
        if (landed) {
          landedAt = age;
          break;
        }
        if (p.y < pd::floorAt(Vector2{p.x, p.z}) - 0.01f) {
          ++under;
          break;
        }
      }
      if (landedAt < 0.0f) {
        ++notResting;
        continue;
      }
      const Vector3 rest = r.flakeAt(i, 60.0f, &landed);
      CHECK(landed);
      CHECK(std::fabs(rest.y - (pd::floorAt(Vector2{rest.x, rest.z}) + 0.004f)) < 1e-3f);
      (rest.y > 0.2f ? onPodium : onGrass) += 1;  // (the step along the front is part of it)
      minX = std::min(minX, rest.x), maxX = std::max(maxX, rest.x);
      minZ = std::min(minZ, rest.z), maxZ = std::max(maxZ, rest.z);
    }
    std::printf("    %d papéis (Baixa %d): %d no palco, %d na grama, área %.1f x %.1f m; %d altos no 1,4 s\n", counts[q], counts[0],
                onPodium, onGrass, maxX - minX, maxZ - minZ, highUp);
    CHECK_EQ(under, 0);
    CHECK_EQ(notResting, 0);
    // fired high into the air, then on the stage and round it
    CHECK(highUp > counts[q] / 3);
    CHECK(onPodium > counts[q] / 10);
    CHECK(onGrass > counts[q] / 10);
    CHECK(maxX - minX > 2.0f * pd::kHalfLength);
    CHECK(maxZ - minZ > 4.0f);
  }
  // more of it the higher the graphics level
  CHECK(counts[1] > counts[0]);
  st.shutdown();
}

TEST_CASE("cerimônia: os sinalizadores e a fumaça ardem na arquibancada da torcida campeã, nas cores dela") {
  if (!rsftest::glWindow()) return;
  render::SceneFont font;
  render::StadiumModel st;
  REQUIRE(st.init(testStadium(), render::BoardContent{}, 1, font, nullptr));
  render::CeremonySetup cs;
  cs.on = true;
  render::CeremonyRenderer r;
  r.init(cs, font, st, render::Quality::Medium, 3);
  REQUIRE(r.ready());
  // the home ultras: the stand behind the left goal
  Vector3 c{0, 0, 0};
  int n = 0;
  for (const render::Seat& s : st.seats())
    if (s.zone == 0 && s.tier == 0 && s.standing) c = Vector3{c.x + s.pos.x, c.y + s.pos.y, c.z + s.pos.z}, ++n;
  REQUIRE(n > 0);
  c = Vector3{c.x / n, c.y / n, c.z / n};
  const Camera3D cam{{c.x + 24.0f, 3.0f, c.z}, {c.x, c.y + 2.5f, c.z}, {0, 1, 0}, 46.0f, CAMERA_PERSPECTIVE};
  RenderTexture2D rt = LoadRenderTexture(640, 360);
  auto shot = [&](int side, float age) {
    render::CeremonyFrame f;
    f.flaresAge = age;
    f.fansSide = side;
    f.colors = {Color{20, 200, 40, 255}, Color{250, 250, 250, 255}, Color{255, 255, 255, 255}};
    BeginTextureMode(rt);
    ClearBackground(Color{10, 12, 20, 255});
    gfx::begin3D(cam, render::kSceneNear, render::kSceneFar);
    r.drawEffects(cam, f, 1.0f, 1.0f);
    gfx::end3D();
    EndTextureMode();
    Image img = LoadImageFromTexture(rt.texture);
    ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    const Color* px = static_cast<const Color*>(img.data);
    int red = 0, green = 0;
    for (int i = 0; i < img.width * img.height; ++i) {
      // the red light of a flare (its glow, not its white-hot tip)
      if (px[i].r > 110 && px[i].r > px[i].g + 60 && px[i].r > px[i].b + 60) ++red;
      if (px[i].g > 60 && px[i].g > px[i].r + 25 && px[i].g > px[i].b + 25) ++green;
    }
    UnloadImage(img);
    return std::array<int, 3>{r.particlesDrawn(), red, green};
  };
  const auto home = shot(0, 2.8f);
  const auto away = shot(1, 2.8f);
  const auto none = shot(0, -1.0f);
  std::printf("    torcida da casa: %d partículas, %d px de sinalizador, %d px de fumaça verde; visitante %d partículas, %d px\n", home[0],
              home[1], home[2], away[0], away[1]);
  CHECK(home[0] > 20);
  CHECK(home[1] > 300);  // the red glow of the flares
  CHECK(home[2] > 300);  // the smoke in the champions' colour
  // the other end burns nothing here, and before it starts nothing either
  CHECK(away[1] < home[1] / 10);
  CHECK_EQ(none[0], 0);
  UnloadRenderTexture(rt);
  r.shutdown();
  st.shutdown();
}

TEST_CASE("cerimônia: do apito à foto — os momentos em ordem, as medalhas com o capitão por último, a taça erguida") {
  if (!rsftest::glWindow()) return;
  const Database& db = testDb();
  match::Match m = playMatch(db);
  REQUIRE(m.players.size() >= static_cast<size_t>(render::kScenePlayers));
  render::SceneFont font;
  render::StadiumModel st;
  REQUIRE(st.init(testStadium(), render::BoardContent{}, 1, font, nullptr));

  for (int champion = 0; champion < 2; ++champion) {
    render::SceneFrame f = frameOf(m);
    matchday::CeremonyCast cast = castOf(m, champion);
    // a champion sent off (no medal, not on show) and the captain's armband
    const int first = champion * match::kPlayersPerTeam;
    const int sentOff = first + 5, captainSlot = first + 7, vice = first + 3;
    f.active[static_cast<size_t>(sentOff)] = false;
    cast.onPitch[static_cast<size_t>(sentOff)] = false;
    cast.captainRank[static_cast<size_t>(vice)] = 2;
    cast.captainRank[static_cast<size_t>(captainSlot)] = 1;

    matchday::TitleCeremony c;
    c.setGrip(0.18f);
    c.start(f, cast, st);
    REQUIRE(c.started());
    CHECK(!c.done());
    CHECK(c.step() == CeremonyStep::Whistle);
    CHECK_EQ(c.captain(), captainSlot);
    CHECK_EQ(c.champion(), champion);
    // 10 players of the champions (one sent off) and their coach and assistant
    CHECK_EQ(c.medalsDue(), 12);
    CHECK(!c.visible(sentOff));
    const matchday::CeremonyCaption cap0 = c.caption();
    CHECK(cap0.title == "FIM DE JOGO");
    CHECK(cap0.subtitle.find("Flamengo") != std::string::npos);

    render::CrowdMoodTracker crowd;
    render::MatchCamera cam;
    const float dt = 1.0f / 30.0f;
    std::vector<CeremonyStep> seen{c.step()};
    std::vector<float> stepAt{0.0f};
    std::vector<int> medalFrame(render::kSceneCast, -1);
    int frame = 0, maxBesideStage = 0;
    bool podiumUp = false, heldAtSuspense = false, confetti = false, fireworks = false, oddPos = false, cameraOk = true;
    bool loserInBox = false, captionsOk = true, kneeling = false, photoFlash = false;
    float maxLift = 0.0f, champJoy = 0.0f, beatenSad = 0.0f;
    int losersAtPrep = -1, losersAtPhoto = -1;
    // the framing: where a point of the world shows in a 1600 x 900 picture
    // (false: behind the camera or out of the picture)
    auto onScreen = [](const Camera3D& cc, Vector3 p, Vector2* at) {
      const Vector3 fwd = Vector3Normalize(Vector3Subtract(cc.target, cc.position));
      if (Vector3DotProduct(Vector3Subtract(p, cc.position), fwd) < 0.5f) return false;
      const Vector2 s = GetWorldToScreenEx(p, cc, 1600, 900);
      if (at) *at = s;
      return s.x >= 0.0f && s.x <= 1600.0f && s.y >= 0.0f && s.y <= 900.0f;
    };
    // the bowl of the test stadium: over its far roof, the fireworks
    Vector3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
    for (size_t k = 0; k < st.standVolumes().box.size(); ++k)
      if (st.standVolumes().present[k]) {
        lo = Vector3Min(lo, st.standVolumes().box[k].min);
        hi = Vector3Max(hi, st.standVolumes().box[k].max);
      }
    const Vector3 overFarRoof{0.0f, hi.y + 36.0f, 0.92f * lo.z};  // (the highest of the fireworks behind the stage)
    int aerialFrames = 0, aerialStage = 0, aerialSky = 0, trophyFrames = 0, faceBeside = 0;
    auto losersOnShow = [&] {
      int n = 0;
      for (int i = 0; i < render::kScenePlayers; ++i)
        if (cast.team[static_cast<size_t>(i)] != champion && c.visible(i)) ++n;
      return n;
    };
    while (!c.done() && frame < 30 * 240) {
      c.update(dt, crowd);
      crowd.update(dt, m);
      ++frame;
      const float t = static_cast<float>(frame) * dt;
      if (c.done()) break;
      if (c.step() != seen.back()) {
        seen.push_back(c.step());
        stepAt.push_back(t);
        if (c.step() == CeremonyStep::Preparation) losersAtPrep = losersOnShow();
        if (c.step() == CeremonyStep::Photo) losersAtPhoto = losersOnShow();
      }
      for (int i = 0; i < render::kSceneCast; ++i)
        if (c.hasMedal(i) && medalFrame[static_cast<size_t>(i)] < 0) medalFrame[static_cast<size_t>(i)] = frame;
      render::SceneFrame out = f;
      c.fillFrame(out);
      podiumUp = podiumUp || out.ceremony.podium;
      if (c.step() == CeremonyStep::Suspense && c.stepTime() > 1.0f) heldAtSuspense = c.trophyHeld() && out.ceremony.holder == c.captain();
      if (c.step() >= CeremonyStep::Lift) {
        maxLift = std::max(maxLift, c.trophyLift());
        confetti = confetti || out.ceremony.confettiAge > 0.0f;
      }
      fireworks = fireworks || out.ceremony.fireworksAge > 0.0f;
      for (int i = 0; i < render::kSceneCast; ++i)
        if (c.visible(i)) {
          const Vector2 p = c.position(i);
          if (!finite(p) || std::fabs(p.x) > 80.0f || std::fabs(p.y) > 65.0f) oddPos = true;
          // the beaten side and the officials never walk across the stage
          const bool beaten = (i < render::kScenePlayers && cast.team[static_cast<size_t>(i)] != champion) ||
                              (i >= render::kScenePlayers && i < render::kSceneFigures);
          if (beaten && out.ceremony.podium && std::fabs(p.x) < render::podium::kHalfLength + 0.3f && p.y < render::podium::kFront &&
              p.y > render::podium::kBack)
            loserInBox = true;
        }
      // the figures drawn: the medal on a figure the scene shows
      for (int i = 0; i < render::kScenePlayers; ++i)
        if (out.ceremony.medal[static_cast<size_t>(i)] && !out.active[static_cast<size_t>(i)]) captionsOk = false;
      if (c.step() == CeremonyStep::Photo) {
        for (int i = 0; i < render::kScenePlayers; ++i)
          if (c.visible(i) && c.body(i).act == match::Act::React &&
              match::gestureOf(c.body(i).actParam) == match::Gesture::PhotoKneel)
            kneeling = true;
        photoFlash = photoFlash || c.flash() > 0.2f;
      }
      if (c.step() > CeremonyStep::Whistle && c.step() < CeremonyStep::Done) {
        champJoy = std::max(champJoy, crowd.joy(champion));
        beatenSad = std::max(beatenSad, crowd.sadness(1 - champion));
      }
      int besideStage = 0;
      for (int i = 0; i < render::kSceneCast; ++i)
        if (c.visible(i) && c.body(i).floorY > 0.3f) ++besideStage;
      maxBesideStage = std::max(maxBesideStage, besideStage);
      c.driveCamera(cam, dt);
      const Camera3D& cc = cam.camera();
      if (!std::isfinite(cc.position.x) || !std::isfinite(cc.position.y) || cc.position.y < 0.3f || cc.fovy < 5.0f || cc.fovy > 80.0f)
        cameraOk = false;
      // the blimp's shot, once the camera has settled: the stage in the
      // bowl, and the fireworks over the far roof in the picture as well
      if (c.step() == CeremonyStep::Aerial && c.stepTime() > 2.5f && c.stepTime() < 6.0f) {
        ++aerialFrames;
        if (onScreen(cc, Vector3{0.0f, 1.0f, render::podium::kZ}, nullptr)) ++aerialStage;
        if (onScreen(cc, overFarRoof, nullptr)) ++aerialSky;
      }
      // the captain holding the trophy on the plinth: his face beside it,
      // not hidden behind it
      if (c.step() == CeremonyStep::Trophy && c.trophyHeldFor() > 1.0f) {
        ++trophyFrames;
        const Vector2 cp = c.position(c.captain());
        const float floorY = c.body(c.captain()).floorY;
        Vector2 head{}, cup{};
        if (onScreen(cc, Vector3{cp.x, floorY + 1.66f, cp.y}, &head) &&
            onScreen(cc, Vector3{render::podium::kPlinth.x, render::podium::kHeight + render::podium::kPlinthHeight + 0.45f, render::podium::kPlinth.y}, &cup) &&
            std::fabs(head.x - cup.x) > 90.0f)
          ++faceBeside;
      }
    }
    const float total = static_cast<float>(frame) * dt;
    std::printf("    campeão %d: %.1f s, %zu momentos, %d medalhas, taça a %.2f, %d no palco ao mesmo tempo, vencidos %d → %d\n",
                champion, total, seen.size(), c.medalsGiven(), maxLift, maxBesideStage, losersAtPrep, losersAtPhoto);
    REQUIRE(c.done());
    // every moment, in order, none left out
    REQUIRE(seen.size() == static_cast<size_t>(matchday::kCeremonySteps));
    for (size_t k = 0; k < seen.size(); ++k) CHECK(static_cast<int>(seen[k]) == static_cast<int>(k));
    // long enough to be seen, not so long it drags
    CHECK(total > 60.0f);
    CHECK(total < 150.0f);
    // the medals: everybody of the champions, nobody else, the captain last
    CHECK_EQ(c.medalsGiven(), 12);
    int captainMedal = medalFrame[static_cast<size_t>(captainSlot)];
    CHECK(captainMedal > 0);
    for (int i = 0; i < render::kSceneCast; ++i) {
      if (i == captainSlot) continue;
      if (medalFrame[static_cast<size_t>(i)] >= 0) CHECK(medalFrame[static_cast<size_t>(i)] < captainMedal);
      if (i < render::kScenePlayers && cast.team[static_cast<size_t>(i)] != champion) CHECK(!c.hasMedal(i));
    }
    CHECK(!c.hasMedal(sentOff));
    CHECK(c.hasMedal(render::kSceneFigures + render::kExtraStaff + 2 * champion));
    CHECK(!c.hasMedal(render::kSceneFigures + render::kExtraStaff + 2 * (1 - champion)));
    // the stage, the trophy in the captain's hands, lifted, the confetti and the fireworks
    CHECK(podiumUp);
    CHECK(heldAtSuspense);
    CHECK(maxLift > 0.95f);
    CHECK(confetti);
    CHECK(fireworks);
    // the beaten side leaves for the tunnel without crossing the stage
    CHECK(!loserInBox);
    CHECK(losersAtPrep >= 10);
    CHECK(losersAtPhoto < losersAtPrep);
    // the photo: the champions on the stage, the front row kneeling, the flashes
    CHECK(maxBesideStage >= 12);
    CHECK(kneeling);
    CHECK(photoFlash);
    CHECK(!oddPos);
    CHECK(cameraOk);
    CHECK(captionsOk);
    std::printf("    enquadramento: aéreo %d/%d com o palco, %d/%d com os fogos; taça %d/%d com o rosto ao lado\n", aerialStage, aerialFrames,
                aerialSky, aerialFrames, faceBeside, trophyFrames);
    CHECK(aerialFrames > 60);
    CHECK_EQ(aerialStage, aerialFrames);
    CHECK_EQ(aerialSky, aerialFrames);
    CHECK(trophyFrames > 30);
    CHECK_EQ(faceBeside, trophyFrames);
    // the stands: the champions' fans in joy, the others downcast
    CHECK(champJoy > 0.8f);
    CHECK(beatenSad > 0.4f);
  }
  st.shutdown();
}

TEST_CASE("cerimônia: o plano aéreo enquadra o palco e os fogos sobre a cobertura do fundo, em estádios pequenos e grandes") {
  if (!rsftest::glWindow()) return;
  const Database& db = testDb();
  match::Match m = playMatch(db);
  render::SceneFont font;
  for (int size = 0; size <= 2; ++size)
    for (int roof = 0; roof <= 2; ++roof) {  // (open, the side stands, all covered)
      render::StadiumSpec spec = testStadium();
      spec.size = size;
      spec.roof = roof;
      render::StadiumModel st;
      REQUIRE(st.init(spec, render::BoardContent{}, 1, font, nullptr));
      // the bowl, as the fireworks see it (CeremonyRenderer::makeBursts):
      // the rockets go up from the far roof and burst 16 to 36 m over it
      Vector3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
      for (size_t k = 0; k < st.standVolumes().box.size(); ++k)
        if (st.standVolumes().present[k]) {
          lo = Vector3Min(lo, st.standVolumes().box[k].min);
          hi = Vector3Max(hi, st.standVolumes().box[k].max);
        }
      const float roofTop = std::max(18.0f, hi.y), rz = std::max(45.0f, 0.5f * (hi.z - lo.z));
      const Vector3 low{0.0f, roofTop + 16.0f, -0.92f * rz * 0.8f}, high{0.0f, roofTop + 36.0f, -0.92f * rz};
      matchday::TitleCeremony c;
      c.setGrip(0.18f);
      c.start(frameOf(m), castOf(m, 0), st);
      c.jumpTo(CeremonyStep::Aerial);
      render::CrowdMoodTracker crowd;
      render::MatchCamera cam;
      int frames = 0, stage = 0, sky = 0;
      for (int k = 0; k < 7 * 30 && c.step() == CeremonyStep::Aerial; ++k) {
        c.update(1.0f / 30.0f, crowd);
        c.driveCamera(cam, 1.0f / 30.0f);
        if (c.stepTime() < 2.5f || c.stepTime() > 6.0f) continue;
        const Camera3D& cc = cam.camera();
        const Vector3 fwd = Vector3Normalize(Vector3Subtract(cc.target, cc.position));
        auto seen = [&](Vector3 p) {
          if (Vector3DotProduct(Vector3Subtract(p, cc.position), fwd) < 0.5f) return false;
          const Vector2 q = GetWorldToScreenEx(p, cc, 1600, 900);
          return q.x >= 0.0f && q.x <= 1600.0f && q.y >= 0.0f && q.y <= 900.0f;
        };
        ++frames;
        if (seen(Vector3{0.0f, 1.0f, render::podium::kZ}) && seen(Vector3{0.0f, 1.0f, render::podium::kFront})) ++stage;
        if (seen(low) && seen(high)) ++sky;
      }
      std::printf("    estádio tamanho %d, cobertura %d: telhado a %.0f m; %d quadros, palco em %d, fogos em %d\n", size, roof, roofTop, frames,
                  stage, sky);
      CHECK(frames > 90);
      CHECK_EQ(stage, frames);
      CHECK_EQ(sky, frames);
      st.shutdown();
    }
}

TEST_CASE("cerimônia: Espaço passa ao próximo momento, Enter pula tudo; ao saltar, o estado de cada momento é o certo") {
  if (!rsftest::glWindow()) return;
  const Database& db = testDb();
  match::Match m = playMatch(db);
  render::SceneFont font;
  render::StadiumModel st;
  REQUIRE(st.init(testStadium(), render::BoardContent{}, 1, font, nullptr));
  render::CrowdMoodTracker crowd;
  render::SceneFrame f = frameOf(m);
  matchday::CeremonyCast cast = castOf(m, 1);

  // next(): one moment at a time
  {
    matchday::TitleCeremony c;
    c.start(f, cast, st);
    for (int k = 1; k < matchday::kCeremonySteps; ++k) {
      c.update(0.2f, crowd);
      c.next();
      CHECK(static_cast<int>(c.step()) == k);
      CHECK(c.stepTime() < 0.01f);
    }
    c.next();
    CHECK(c.done());
  }
  // straight to the trophy: all the medals given, the captain at the plinth
  {
    matchday::TitleCeremony c;
    c.start(f, cast, st);
    c.jumpTo(CeremonyStep::Trophy);
    CHECK(c.step() == CeremonyStep::Trophy);
    CHECK_EQ(c.medalsGiven(), c.medalsDue());
    for (int k = 0; k < 30 * 6 && !c.trophyHeld(); ++k) c.update(1.0f / 30.0f, crowd);
    CHECK(c.trophyHeld());
    // the photo straight away: on the stage, the trophy held
    c.jumpTo(CeremonyStep::Photo);
    CHECK(c.step() == CeremonyStep::Photo);
    CHECK(c.trophyHeld());
    render::SceneFrame out = f;
    c.fillFrame(out);
    CHECK(out.ceremony.podium);
    CHECK(out.ceremony.confettiAge >= 0.0f);
    int onStage = 0;
    for (int i = 0; i < render::kSceneCast; ++i)
      if (c.visible(i) && std::fabs(c.position(i).x) < render::podium::kHalfLength && c.position(i).y < render::podium::kFront + 1.6f &&
          c.position(i).y > render::podium::kBack)
        ++onStage;
    CHECK(onStage >= c.medalsDue());
  }
  // skip(): over at once
  {
    matchday::TitleCeremony c;
    c.start(f, cast, st);
    c.update(0.5f, crowd);
    c.skip();
    CHECK(c.done());
    const float before = c.position(0).x;
    c.update(1.0f, crowd);  // (nothing moves once it is over)
    CHECK(c.position(0).x == before);
    CHECK(!c.caption().on);
  }
  st.shutdown();
}

TEST_CASE("cerimônia: a torcida durante a cerimônia — a alegria e a tristeza seguram e depois baixam") {
  render::CrowdMoodTracker crowd;
  crowd.hold(0, 1.0f, 0.0f, 0.8f);
  crowd.hold(1, 0.0f, 0.85f, 0.0f);
  CHECK(crowd.joy(0) > 0.99f);
  CHECK(crowd.sadness(1) > 0.84f);
  CHECK(crowd.pulse(0) > 0.79f);
  CHECK(crowd.mood().excite.x > 0.5f);
  CHECK(crowd.mood().cheer.x > 0.99f);
  CHECK(crowd.mood().dejected.y > 0.84f);
  // without it, it goes back down
  const match::Match m = playMatch(testDb());
  for (int k = 0; k < 30 * 20; ++k) crowd.update(1.0f / 30.0f, m);
  CHECK(crowd.joy(0) < 0.5f);
  CHECK(crowd.sadness(1) < 0.5f);
}

TEST_CASE("final: na entrada, as duas torcidas jogam papel picado nas suas cores, e a fumaça de cada lado tem as cores dele") {
  if (!rsftest::glWindow()) return;
  render::SceneFont font;
  render::StadiumModel st;
  REQUIRE(st.init(testStadium(), render::BoardContent{}, 1, font, nullptr));
  render::CeremonySetup cs;
  cs.on = true;
  render::CeremonyRenderer r;
  r.init(cs, font, st, render::Quality::Medium, 3);
  REQUIRE(r.ready());
  RenderTexture2D rt = LoadRenderTexture(640, 360);
  const Color homeA{20, 200, 40, 255}, homeB{250, 250, 250, 255}, awayA{30, 60, 230, 255}, awayB{250, 250, 250, 255};
  // what a camera sees: the particles drawn, the pixels in the home colour
  // (green) and in the away colour (blue)
  auto shot = [&](const Camera3D& cam, float paperAge, float flaresAge) {
    render::CeremonyFrame f;
    f.bothEnds = true;
    f.fans = {homeA, homeB, awayA, awayB};
    f.paperAge = paperAge;
    f.flaresAge = flaresAge;
    BeginTextureMode(rt);
    ClearBackground(Color{10, 12, 20, 255});
    gfx::begin3D(cam, render::kSceneNear, render::kSceneFar);
    r.drawEffects(cam, f, 1.0f, 1.0f);
    gfx::end3D();
    EndTextureMode();
    Image img = LoadImageFromTexture(rt.texture);
    ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    const Color* px = static_cast<const Color*>(img.data);
    int lit = 0, green = 0, blue = 0;
    for (int i = 0; i < img.width * img.height; ++i) {
      if (px[i].r + px[i].g + px[i].b > 120) ++lit;
      if (px[i].g > 60 && px[i].g > px[i].r + 25 && px[i].g > px[i].b + 25) ++green;
      if (px[i].b > 60 && px[i].b > px[i].r + 25 && px[i].b > px[i].g + 25) ++blue;
    }
    UnloadImage(img);
    return std::array<int, 4>{r.particlesDrawn(), lit, green, blue};
  };
  // the far stand behind the tunnel, as the walk-out sees it
  const Camera3D far{{6.0f, 1.6f, -30.0f}, {0.0f, 4.0f, -48.0f}, {0, 1, 0}, 50.0f, CAMERA_PERSPECTIVE};
  const auto paper = shot(far, 3.8f, -1.0f);
  const auto before = shot(far, -1.0f, -1.0f);
  std::printf("    papel na arquibancada do túnel: %d pedaços, %d px acesos (%d verdes, %d azuis)\n", paper[0], paper[1], paper[2], paper[3]);
  CHECK(paper[0] > 40);
  CHECK(paper[1] > 150);  // (at 640x360: the pieces are a few pixels each)
  CHECK_EQ(before[0], 0);
  // the two ends: the smoke and the paper of each in its own colours
  Vector3 ends[2] = {{0, 0, 0}, {0, 0, 0}};
  int n[2] = {0, 0};
  for (const render::Seat& s : st.seats())
    if (s.zone == 0 || s.zone == 1)
      if (s.tier == 0) ends[s.zone] = Vector3{ends[s.zone].x + s.pos.x, ends[s.zone].y + s.pos.y, ends[s.zone].z + s.pos.z}, ++n[s.zone];
  REQUIRE(n[0] > 0);
  REQUIRE(n[1] > 0);
  std::array<std::array<int, 4>, 2> sides{};
  for (int k = 0; k < 2; ++k) {
    const Vector3 c{ends[k].x / n[k], ends[k].y / n[k], ends[k].z / n[k]};
    const float out = c.x < 0.0f ? 24.0f : -24.0f;
    const Camera3D cam{{c.x + out, 3.0f, c.z}, {c.x, c.y + 2.5f, c.z}, {0, 1, 0}, 46.0f, CAMERA_PERSPECTIVE};
    sides[static_cast<size_t>(k)] = shot(cam, 3.8f, 6.0f);
  }
  std::printf("    ponta da casa: %d verdes, %d azuis; ponta visitante: %d verdes, %d azuis\n", sides[0][2], sides[0][3], sides[1][2],
              sides[1][3]);
  CHECK(sides[0][2] > 300);
  CHECK(sides[0][3] < sides[0][2] / 8);
  CHECK(sides[1][3] > 300);
  CHECK(sides[1][2] < sides[1][3] / 8);
  UnloadRenderTexture(rt);
  r.shutdown();
  st.shutdown();
}

TEST_CASE("final: a entrada em campo mostra a taça no pedestal no centro do campo, com fumaça e papel das duas torcidas; num jogo comum, nada disso") {
  if (!rsftest::glWindow()) return;
  render::SceneFont font;
  render::StadiumModel st;
  REQUIRE(st.init(testStadium(), render::BoardContent{}, 1, font, nullptr));
  int shotFrames = 0, framed = 0, finals = 0;
  for (uint32_t seed : {1u, 2u, 5u, 9u}) {
    for (int fin = 0; fin < 2; ++fin) {
      matchday::MatchIntro intro;
      intro.start(30.0f, st.tunnelMouth(), st.standFront(), seed);
      if (fin) {
        matchday::IntroFinal f;
        f.on = true;
        f.trophy = true;
        f.fans = {Color{200, 20, 30, 255}, Color{250, 250, 250, 255}, Color{30, 60, 230, 255}, Color{250, 250, 250, 255}};
        intro.setFinal(f);
      }
      render::MatchCamera cam;
      bool trophyShot = false, paperBefore = false, paperDuring = false;
      for (int k = 0; k < 60 * 40 && !intro.done(); ++k) {
        intro.update(1.0f / 60.0f);
        intro.driveCamera(cam, 1.0f / 60.0f);
        render::SceneFrame f;
        intro.fillFrame(f);
        const render::CeremonyFrame& c = f.ceremony;
        if (!fin) {  // an ordinary match: none of it
          CHECK(!c.plinth);
          CHECK(c.flaresAge < 0.0f);
          CHECK(c.paperAge < 0.0f);
          CHECK(!intro.trophyShot());
          continue;
        }
        CHECK(c.bothEnds);
        CHECK(c.flaresAge > 0.0f);
        CHECK(c.plinth);
        CHECK_EQ(c.fans[2].b, 230);
        // the paper flies as the teams come out
        if (intro.stage() == matchday::IntroStage::Stadium) paperBefore |= c.paperAge >= 0.0f;
        if (intro.stage() == matchday::IntroStage::WalkOut) paperDuring |= c.paperAge >= 0.0f;
        // the pedestal: on its dais, on the centre spot
        CHECK(c.dais);
        CHECK(std::fabs(c.plinthAt.x) < 1e-3f);
        CHECK(std::fabs(c.plinthAt.z) < 1e-3f);
        if (!intro.trophyShot()) continue;
        trophyShot = true;
        // the trophy on top of the plinth, in the picture
        ++shotFrames;
        const Camera3D cc = cam.camera();
        const Vector3 cup{c.plinthAt.x, c.plinthAt.y + render::podium::kPlinthHeight + 0.3f, c.plinthAt.z};
        const Vector3 fwd = Vector3Normalize(Vector3Subtract(cc.target, cc.position));
        const Vector2 s = GetWorldToScreenEx(cup, cc, 1600, 900);
        if (Vector3DotProduct(Vector3Subtract(cup, cc.position), fwd) > 0.0f && s.x > 80 && s.x < 1520 && s.y > 60 && s.y < 840) ++framed;
      }
      if (!fin) continue;
      ++finals;
      CHECK(trophyShot);
      CHECK(!paperBefore);
      CHECK(paperDuring);
    }
  }
  std::printf("    %d entradas de final: a taça enquadrada em %d de %d quadros do plano dela\n", finals, framed, shotFrames);
  CHECK(shotFrames > 100);
  CHECK_EQ(framed, shotFrames);
  st.shutdown();
}
