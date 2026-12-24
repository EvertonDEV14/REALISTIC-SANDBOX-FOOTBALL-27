// The finals in every competition, wherever the match ended and in every
// stadium: what reaches the stage comes from the competition (its name, its
// colours, its trophy; nothing in the other matches), the ceremony starts
// from the positions of a real match with nobody in front of the lens, and
// its cameras go into nothing in small and large stadiums.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "TestFramework.hpp"
#include "TestWindow.hpp"
#include "competitions/Competition.hpp"
#include "core/Paths.hpp"
#include "leagues/Database.hpp"
#include "match/Hug.hpp"
#include "match/Match.hpp"
#include "match/TeamSheetBuilder.hpp"
#include "matchday/ClearShot.hpp"
#include "matchday/MatchBuilder.hpp"
#include "matchday/TitleCeremony.hpp"
#include "quickmatch/MatchSetup.hpp"
#include "render/Ceremony.hpp"
#include "render/CrowdMood.hpp"
#include "render/MatchCamera.hpp"
#include "render/MatchScene.hpp"
#include "render/SceneText.hpp"
#include "render/StadiumModel.hpp"
#include "render/TrophyModel.hpp"
#include "storage/Settings.hpp"
#include "teams/Formation.hpp"
#include "tournament/Tournament.hpp"
#include "raylib.h"
#include "raymath.h"

using namespace rsf;
using matchday::CeremonyStep;
using matchday::TitleCeremony;
namespace pd = render::podium;

namespace {

struct World {
  AppPaths paths;
  Database db;
  bool loaded = false;
};
const World& world() {
  static World w;
  if (!w.loaded) {
    w.paths.root = rsftest::root();
    w.paths.saves = rsftest::tempDir("finals-everywhere-db");
    std::string err;
    w.loaded = w.db.loadAll(w.paths, &err);
  }
  return w;
}

// A tournament simulated until the match that may decide its title is due.
int toTheDecider(const Database& db, TournamentSave& t) {
  for (int guard = 0; guard < 400 && !t.comp.finished; ++guard) {
    const std::vector<int> round = tournament::roundFixtures(t);
    for (int id : round)
      if (const comp::Fixture* f = t.comp.fixture(id); f && comp::mayDecideTitle(t.comp, *f)) return id;
    if (round.empty()) break;
    tournament::simulateRound(db, t, true);
  }
  return -1;
}

match::Match playMatch(uint64_t seed) {
  const Database& db = world().db;
  const Club* h = db.club("bra-flamengo");
  const Club* a = db.club("bra-palmeiras");
  match::MatchConfig cfg;
  if (h && a) {
    cfg.teams[0] = match::makeTeamSheet(db, *h, "home", autoLineup(db.squad(h->id), formationById("4-3-3"), 9));
    cfg.teams[1] = match::makeTeamSheet(db, *a, "away", autoLineup(db.squad(a->id), formationById("4-4-2"), 9));
  }
  cfg.humanTeam = -1;
  cfg.halfMinutes = 5.0f;
  cfg.seed = seed;
  cfg.ceremonies = false;
  return match::Match(cfg);
}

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

matchday::CeremonyCast castOf(const match::Match& m, int champion, int trophy, uint32_t seed) {
  matchday::CeremonyCast c;
  c.champion = champion;
  for (int i = 0; i < render::kScenePlayers && i < static_cast<int>(m.players.size()); ++i) {
    const auto k = static_cast<size_t>(i);
    c.onPitch[k] = m.players[k].active;
    c.team[k] = m.teamOf(i);
    c.captainRank[k] = m.players[k].info.captainRank;
    c.rating[k] = m.players[k].info.overall();
    c.keeper[k] = m.players[k].keeper;
  }
  c.homeName = "Flamengo";
  c.awayName = "Palmeiras";
  c.competition = "Copa de Teste";
  c.trophy = render::TrophyModel::handling(trophy);
  c.seed = seed;
  return c;
}

// Finals ended by the referee every 12 seconds of play of one match, won by
// one side and the other in turn: where everybody really was.
struct Ending {
  render::SceneFrame frame;
  matchday::CeremonyCast cast;
  int second = 0;
};
const std::vector<Ending>& endings() {
  static std::vector<Ending> all;
  if (!all.empty()) return all;
  for (const uint64_t seed : {7, 102}) {
    match::Match m = playMatch(seed);
    if (m.players.size() < static_cast<size_t>(render::kScenePlayers)) return all;
    for (int s = 0; s < 60 * 60 * 9 && m.phase() != match::Phase::FullTime; ++s) {
      m.step();
      if (m.phase() != match::Phase::Play || s < 600 || s % (60 * 12) != 0) continue;
      const int champion = static_cast<int>(all.size() & 1), show = static_cast<int>(all.size()) + 1;
      Ending e{frameOf(m), castOf(m, champion, show % 3, 31u * static_cast<uint32_t>(show)), s / 60};
      // (now and then the referee following the play backwards)
      match::Body& ref = e.frame.officials[0];
      if (show % 3 == 0) ref.vel = Vector2Scale(Vector2{std::cos(ref.facing), std::sin(ref.facing)}, -1.4f);
      all.push_back(std::move(e));
    }
  }
  return all;
}

bool inPicture(const Camera3D& c, Vector3 p, float margin = 0.0f) {
  const Vector3 s = render::screenPoint(c, p, 16.0f / 9.0f);
  return s.z > 0.0f && s.x > margin && s.x < 1.0f - margin && s.y > margin && s.y < 1.0f - margin;
}

}  // namespace

TEST_CASE("finais: cada competição leva ao palco o seu nome, a fase, as suas cores e o seu troféu; as outras partidas dela, nada") {
  if (!rsftest::glWindow()) return;
  const World& w = world();
  REQUIRE(w.loaded);
  Settings prefs;
  std::set<std::string> names, colours;
  std::set<int> trophies;
  int finals = 0, titles = 0, legs = 0;
  std::vector<tournament::Preset> comps = tournament::presets(w.db);
  // and one the player made, with a name, colours and a trophy of his own
  for (const tournament::Preset& p : tournament::presets(w.db))
    if (p.key == "copa-nacional:ENG") {
      tournament::Preset mine = p;
      mine.key = "minha";
      mine.comp.name = "Ta\xC3\xA7" "a da Serra 2031";
      mine.comp.primary = Rgb{120, 20, 90};
      mine.comp.secondary = Rgb{250, 240, 200};
      mine.comp.trophy = 2;
      comps.push_back(mine);
    }
  for (const tournament::Preset& p : comps) {
    TournamentSave t;
    t.preset = p.key;
    t.comp = p.comp;
    std::string err;
    REQUIRE(tournament::create(w.db, t, &err));
    // its first match: an ordinary one
    const std::vector<int> first = tournament::roundFixtures(t);
    REQUIRE(!first.empty());
    auto plain = tournament::matchSetup(w.db, t, first.front(), prefs, true, &err);
    REQUIRE(plain != nullptr);
    CHECK(!plain->context.finalShow.on);
    CHECK(!plain->context.finalShow.titleAtStake);
    const matchday::MatchBundle ordinary = matchday::buildMatch(w.db, *plain, prefs, w.paths);
    CHECK(!ordinary.scene.ceremony.on);
    CHECK(ordinary.scene.ceremony.title.empty());
    // the one that decides it (or may: a league's last matchday)
    const int id = toTheDecider(w.db, t);
    REQUIRE(id >= 0);
    const comp::Fixture* f = t.comp.fixture(id);
    REQUIRE(f != nullptr);
    legs += f->leg == 2 ? 1 : 0;
    auto setup = tournament::matchSetup(w.db, t, id, prefs, true, &err);
    REQUIRE(setup != nullptr);
    const matchday::MatchBundle b = matchday::buildMatch(w.db, *setup, prefs, w.paths);
    const render::CeremonySetup& s = b.scene.ceremony;
    CHECK(s.on);
    const bool final = comp::isFinal(t.comp, *f);
    ++(final ? finals : titles);
    CHECK_EQ(setup->context.finalShow.on, final);
    CHECK_EQ(b.competition, t.comp.name);
    // (a league's name may end with its season: that goes to the plate)
    CHECK(t.comp.name.rfind(s.title, 0) == 0);
    CHECK(!s.title.empty());
    if (final) CHECK_EQ(s.title, t.comp.name);
    if (final) CHECK_EQ(s.stage, std::string("Final"));
    CHECK_EQ(s.trophy, t.comp.trophy);
    CHECK(s.primary.r == t.comp.primary.r && s.primary.g == t.comp.primary.g && s.primary.b == t.comp.primary.b);
    CHECK(s.secondary.r == t.comp.secondary.r && s.secondary.g == t.comp.secondary.g && s.secondary.b == t.comp.secondary.b);
    names.insert(s.title);
    colours.insert(std::to_string(s.primary.r) + "," + std::to_string(s.primary.g) + "," + std::to_string(s.primary.b));
    trophies.insert(s.trophy);
    // both finalists in it, the two clubs of the match
    CHECK(b.clubIds[0] == f->home);
    CHECK(b.clubIds[1] == f->away);
  }
  std::printf("    %zu competições: %d finais (%d em jogo de volta), %d ligas na última rodada; %zu nomes, %zu cores, %zu troféus\n", comps.size(),
              finals, legs, titles, names.size(), colours.size(), trophies.size());
  CHECK_EQ(names.size(), comps.size());
  CHECK(finals >= 4);
  CHECK(titles >= 3);
  CHECK(legs >= 1);
  CHECK(colours.size() >= 5);
  CHECK_EQ(trophies.size(), static_cast<size_t>(3));
}

TEST_CASE("finais: do apito à tristeza dos vencidos, de posições reais de uma partida, ninguém fica na frente da câmera") {
  if (!rsftest::glWindow()) return;
  REQUIRE(world().loaded);
  render::SceneFont font;
  render::StadiumModel st;
  render::StadiumSpec spec;
  REQUIRE(st.init(spec, render::BoardContent{}, 0, font, nullptr));
  const float dt = 1.0f / 30.0f;
  int shows = 0, crowded = 0, hidden = 0, faceless = 0, outside = 0, aside = 0;
  float nearest = 1e9f;
  for (const Ending& e : endings()) {
    ++shows;
    TitleCeremony c;
    c.start(e.frame, e.cast, st);
    render::CrowdMoodTracker crowd;
    render::MatchCamera cam;
    std::map<CeremonyStep, std::array<int, 3>> count;  // frames, somebody at the lens, the subject hidden
    int seen = 0, whistle = 0;
    while (c.step() <= CeremonyStep::Sorrow && !c.done()) {
      c.update(dt, crowd);
      if (c.step() > CeremonyStep::Sorrow) break;
      c.driveCamera(cam, dt);
      const Camera3D& cc = cam.camera();
      const bool referee = c.step() == CeremonyStep::Whistle;
      const Vector2 lens{cc.position.x, cc.position.z};
      const Vector2 subject = referee ? c.body(render::kScenePlayers).pos : Vector2{cc.target.x, cc.target.z};
      const Vector3 fwd = Vector3Normalize(Vector3Subtract(cc.target, cc.position));
      const float half = std::atan(std::tan(0.5f * cc.fovy * DEG2RAD) * 16.0f / 9.0f);
      // how near him the others belong to the picture
      const float round = c.step() == CeremonyStep::Joy ? 3.0f : 1.0f;
      const Vector2 way = Vector2Subtract(subject, lens);
      const float L = std::max(0.1f, Vector2Length(way));
      bool close = false, covered = false;
      for (int i = 0; i < render::kSceneCast; ++i) {
        if (!c.visible(i)) continue;
        const match::Body& b = c.body(i);
        const float d = Vector2Distance(b.pos, lens);
        nearest = std::min(nearest, d);
        const Vector3 to = Vector3Subtract(Vector3{b.pos.x, b.floorY + 1.3f, b.pos.y}, cc.position);
        const float off = std::acos(std::clamp(Vector3DotProduct(to, fwd) / std::max(0.01f, Vector3Length(to)), -1.0f, 1.0f));
        close = close || (d < 1.3f && off < half + std::atan(0.35f / std::max(0.2f, d)));
        if (Vector2Distance(b.pos, subject) < round || (referee && i == render::kScenePlayers)) continue;
        const Vector2 q = Vector2Subtract(b.pos, lens);
        const float along = Vector2DotProduct(q, way) / L;
        covered = covered || (along > 0.2f && along < L && std::fabs(q.x * way.y - q.y * way.x) / L < 0.35f);
      }
      auto& n = count[c.step()];
      ++n[0], n[1] += close, n[2] += covered;
      // the lens inside the boards, out of the goals, over the grass
      const bool goal = std::fabs(lens.x) > 52.3f && std::fabs(lens.y) < 4.0f;
      if (std::fabs(lens.x) > 56.3f || std::fabs(lens.y) > 37.8f || goal || cc.position.y < 0.9f) ++outside;
      if (referee) {
        // the referee from in front, or nearly: his face, not his back; and
        // in the middle third of the picture, running to a stop too
        const match::Body& r = c.body(render::kScenePlayers);
        const Vector2 toLens = Vector2Normalize(Vector2Subtract(lens, r.pos));
        const Vector3 s = render::screenPoint(cc, {r.pos.x, 1.4f, r.pos.y}, 16.0f / 9.0f);
        ++whistle;
        seen += Vector2DotProduct(toLens, Vector2{std::cos(r.facing), std::sin(r.facing)}) > -0.15f;
        if (s.z <= 0.0f || std::fabs(s.x - 0.5f) > 1.0f / 6.0f) ++aside;
      }
    }
    for (const auto& [step, n] : count) {
      if (n[1] > 6 || n[2] > n[0] / 5)
        std::printf("    partida aos %d s, %s: alguém na lente em %d e assunto tapado em %d de %d quadros\n", e.second, matchday::ceremonyStepKey(step),
                    n[1], n[2], n[0]);
      crowded += n[1] > 6;           // (a fifth of a second)
      hidden += n[2] > n[0] / 5;
    }
    faceless += seen < whistle * 9 / 10;
  }
  std::printf("    %d finais; com alguém na lente: %d, com o assunto tapado: %d, árbitro de costas: %d; mais perto %.2f m\n", shows, crowded, hidden,
              faceless, nearest);
  CHECK_EQ(aside, 0);
  CHECK(shows >= 15);
  CHECK_EQ(crowded, 0);
  CHECK_EQ(hidden, 0);
  CHECK_EQ(outside, 0);
  CHECK(faceless * 8 <= shows);  // (all round him somebody stands in the way of his face now and then)
  st.shutdown();
}

TEST_CASE("finais: os campeões correm para os braços uns dos outros — um abraço no meio do quadro, ninguém na frente nem através de ninguém") {
  if (!rsftest::glWindow()) return;
  REQUIRE(world().loaded);
  render::SceneFont font;
  render::StadiumModel st;
  render::StadiumSpec spec;
  REQUIRE(st.init(spec, render::BoardContent{}, 0, font, nullptr));
  const float dt = 1.0f / 30.0f;
  int shows = 0, embraces = 0, alone = 0, loose = 0, out = 0, covered = 0, framesTogether = 0, endOn = 0;
  float shortest = 1e9f, sum = 0.0f, late = 0.0f, nearest = 1e9f, off = 0.0f, turned = 0.0f;
  for (const Ending& e : endings()) {
    ++shows;
    TitleCeremony c;
    c.start(e.frame, e.cast, st);
    render::CrowdMoodTracker crowd;
    render::MatchCamera cam;
    std::array<float, render::kSceneCast> together{};
    int first = -1;
    float seen = 0.0f, began = -1.0f, t = 0.0f;
    while (c.step() <= CeremonyStep::Joy && !c.done()) {
      c.update(dt, crowd);
      if (c.step() != CeremonyStep::Joy) continue;
      c.driveCamera(cam, dt);
      const Camera3D& cc = cam.camera();
      t += dt;
      for (int i = 0; i < render::kSceneCast; ++i) {
        if (!c.visible(i)) continue;
        const match::Body& b = c.body(i);
        const bool hugging = b.act == match::Act::Celebrate && match::gestureOf(b.actParam) == match::Gesture::Hug;
        // nobody's arms open to nobody
        if (hugging && (b.mate < 0 || c.body(b.mate).mate != i)) ++alone;
        for (int j = i + 1; j < render::kSceneCast; ++j) {
          if (!c.visible(j) || b.mate == j) continue;
          // (the way out of the arms of one: they are still near each other)
          const float d = Vector2Distance(b.pos, c.body(j).pos);
          if (together[static_cast<size_t>(i)] > 0.0f && together[static_cast<size_t>(j)] > 0.0f && d < 1.3f) continue;
          if (std::min(Vector2Length(b.vel), 9.0f) + Vector2Length(c.body(j).vel) > 0.0f) nearest = std::min(nearest, d);
        }
        if (!hugging || b.mate < i || c.body(b.mate).mate != i) continue;
        const match::Body& m = c.body(b.mate);
        const float gap = match::hug::gap(b, m), L = Vector2Distance(b.pos, m.pos);
        float& so = together[static_cast<size_t>(i)];
        if (so <= 0.0f && L > gap + 0.10f) continue;
        so += dt, together[static_cast<size_t>(b.mate)] = so;
        if (first < 0) first = i, began = t;
        if (so > 0.6f) {
          off = std::max(off, std::fabs(L - gap));
          turned = std::max({turned, std::fabs(match::wrapAngle(match::hug::facing(b, m) - b.facing)), std::fabs(match::wrapAngle(match::hug::facing(m, b) - m.facing))});
          loose += std::fabs(L - gap) > 0.04f;
        }
        if (i != first) continue;
        // the first two: whole in the picture, seen from the side
        seen += dt;
        ++framesTogether;
        for (const match::Body* q : {&b, &m})
          for (const float y : {0.0f, q->height + 0.05f})
            if (!inPicture(cc, {q->pos.x, y, q->pos.y}, 0.02f)) ++out;
        const Vector2 lens{cc.position.x, cc.position.z}, centre = Vector2Scale(Vector2Add(b.pos, m.pos), 0.5f);
        endOn += std::fabs(Vector2DotProduct(Vector2Normalize(Vector2Subtract(m.pos, b.pos)), Vector2Normalize(Vector2Subtract(lens, centre)))) > 0.85f;
        std::vector<Vector2> others;
        for (int j = 0; j < render::kSceneCast; ++j)
          if (c.visible(j) && j != i && j != b.mate) others.push_back(c.body(j).pos);
        covered += matchday::blockers(lens, centre, others, 0.45f, 0.5f) > 0;
      }
    }
    int pairs = 0;
    for (int i = 0; i < render::kSceneCast; ++i) pairs += together[static_cast<size_t>(i)] > 0.0f;
    embraces += pairs / 2;
    shortest = std::min(shortest, seen), sum += seen, late = std::max(late, began);
  }
  std::printf("    %d finais, %d abraços na cena; o primeiro dura no quadro %.1f s em média, no mínimo %.1f s, e começa no máximo aos %.1f s\n", shows, embraces,
              sum / std::max(1, shows), shortest, late);
  std::printf("    distância errada em até %.1f cm e %.1f graus; os outros a %.2f m no mínimo; alguém na frente dos dois em %d e de ponta em %d de %d quadros\n",
              off * 100, turned * RAD2DEG, nearest, covered, endOn, framesTogether);
  CHECK(shows >= 15);
  CHECK(embraces * 2 >= 3 * shows);
  CHECK(shortest > 1.5f);
  CHECK_EQ(alone, 0);
  CHECK_EQ(loose, 0);
  CHECK_EQ(out, 0);
  CHECK(turned < 0.12f);
  CHECK(nearest > 0.40f);  // (their shoulders brush at most)
  CHECK(covered * 40 <= framesTogether);
  CHECK(endOn * 10 <= framesTogether);
  st.shutdown();
}

TEST_CASE("finais: em estádios pequenos e grandes a cerimônia tem o palco, a torcida e a taça no quadro, e a câmera não entra em nada") {
  if (!rsftest::glWindow()) return;
  REQUIRE(world().loaded);
  const match::Match m = playMatch(3);
  render::SceneFont font;
  const float dt = 1.0f / 30.0f;
  int stadiums = 0;
  for (int size = 0; size <= 3; ++size)
    for (float distance : {4.0f, 10.0f, 18.0f}) {
      render::StadiumSpec spec;
      spec.size = size;
      spec.distance = distance;
      spec.roof = (size + static_cast<int>(distance)) % 3;
      spec.closedCorners = size >= 2;
      spec.track = distance > 15.0f;
      render::StadiumModel st;
      REQUIRE(st.init(spec, render::BoardContent{}, 0, font, nullptr));
      ++stadiums;
      const int champion = stadiums & 1;
      TitleCeremony c;
      c.start(frameOf(m), castOf(m, champion, stadiums % 3, 7u * static_cast<uint32_t>(stadiums)), st);
      // the champions' ultras: where the fans' shots must look
      Vector3 ultras{0, 0, 0};
      int n = 0;
      for (const render::Seat& s : st.seats())
        if (s.zone == champion && s.tier == 0 && s.standing) ultras = Vector3Add(ultras, s.pos), ++n;
      if (n > 0) ultras = Vector3Scale(ultras, 1.0f / static_cast<float>(n));
      render::CrowdMoodTracker crowd;
      render::MatchCamera cam;
      const float h = render::TrophyModel::handling(stadiums % 3).height;
      int inside = 0, stage = 0, stageOf = 0, fans = 0, fansOf = 0, cup = 0, cupOf = 0;
      while (!c.done()) {
        c.update(dt, crowd);
        if (c.done()) break;
        c.driveCamera(cam, dt);
        const Camera3D& cc = cam.camera();
        const Vector3 p = cc.position;
        const float t = c.stepTime();
        if (c.step() == CeremonyStep::Aerial) {
          // from outside: over every stand, or beyond it
          for (size_t k = 0; k < st.standVolumes().box.size(); ++k)
            if (st.standVolumes().present[k])
              inside += CheckCollisionBoxSphere(st.standVolumes().box[k], p, 1.0f) ? 1 : 0;
        } else {
          // over the pitch: inside the boards and in no goal, in front of the
          // stage and clear of the pedestal
          const bool goal = std::fabs(p.x) > 52.3f && std::fabs(p.z) < 4.0f && p.y < 2.7f;
          const bool onStage = c.step() >= CeremonyStep::Preparation && std::fabs(p.x) < pd::kTowerX + 0.8f && p.z < pd::kFront + 0.4f;
          const bool pedestal = c.step() >= CeremonyStep::Preparation && Vector2Distance({p.x, p.z}, pd::kPlinth) < 1.0f;
          inside += std::fabs(p.x) > 56.3f || std::fabs(p.z) > 37.8f || p.y < 0.9f || goal || onStage || pedestal;
          for (size_t k = 0; k < st.standVolumes().box.size(); ++k)
            if (st.standVolumes().present[k]) inside += CheckCollisionBoxSphere(st.standVolumes().box[k], p, 0.3f) ? 1 : 0;
        }
        // the whole stage: as it is shown, at the lift, for the photo
        if ((c.step() == CeremonyStep::Preparation && t > 3.0f) || (c.step() == CeremonyStep::Lift && (t < 2.6f || t > 7.5f)) ||
            (c.step() == CeremonyStep::Photo && t > 0.5f)) {
          ++stageOf;
          // (the name's band, from end to end)
          const float r = 0.5f * (pd::kArchOuter + pd::kArchInner), a = 40.0f * DEG2RAD;
          const Vector3 left{-r * std::sin(a), pd::kArchCentre + r * std::cos(a), pd::kArchZ}, right{r * std::sin(a), left.y, pd::kArchZ};
          stage += inPicture(cc, left) && inPicture(cc, right) && inPicture(cc, {0.0f, pd::kArchCentre + pd::kArchOuter, pd::kArchZ});
        }
        if (c.step() == CeremonyStep::Fans && n > 0) ++fansOf, fans += inPicture(cc, ultras, 0.1f);
        if (c.step() == CeremonyStep::Lap && t > 0.5f && t < 4.5f && n > 0) ++fansOf, fans += inPicture(cc, ultras);
        // the trophy: on its pedestal or in his hands
        if (c.step() == CeremonyStep::Trophy || c.step() == CeremonyStep::Suspense || c.step() == CeremonyStep::Lift ||
            c.step() == CeremonyStep::Photo) {
          render::SceneFrame out;
          c.fillFrame(out);
          Vector3 at{pd::kPlinth.x, pd::kHeight + pd::kPlinthHeight + 0.5f * h, pd::kPlinth.y};
          if (c.trophyHeld() && c.captain() >= 0) {
            const match::Body& b = c.body(c.captain());
            const float up = c.trophyLift();
            at = {b.pos.x, b.floorY + 1.35f + up * (b.height + 0.35f - 1.35f) + 0.25f * h, b.pos.y + 0.35f * (1.0f - up)};
          }
          ++cupOf;
          cup += inPicture(cc, at, 0.02f);
        }
      }
      if (inside > 0 || stage < stageOf || fans * 20 < fansOf * 19 || cup * 50 < cupOf * 49)
        std::printf("    tamanho %d, %.0f m, cobertura %d: dentro de algo em %d; palco inteiro %d/%d, torcida %d/%d, taça %d/%d\n", size, distance,
                    spec.roof, inside, stage, stageOf, fans, fansOf, cup, cupOf);
      CHECK_EQ(inside, 0);
      CHECK_EQ(stage, stageOf);
      CHECK(stageOf > 200);
      CHECK(fans * 20 >= fansOf * 19);
      CHECK(cup * 50 >= cupOf * 49);
      CHECK(cupOf > 500);
      st.shutdown();
    }
  std::printf("    %d estádios\n", stadiums);
}
