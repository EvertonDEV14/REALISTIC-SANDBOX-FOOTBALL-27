// What a replay shows of everybody (Etapa 3, items 2.5 and 11; §8.4 of the
// official Etapa 3: transitions without jumps). A replay goes back in time
// at every one of its cameras, and then the match goes on from where it was
// left: the people drawn must be, in the first picture of each camera, as
// they were seen at that moment of the match (the same stride, the same foot
// at the ball, on their feet or falling), not coming out of the pose of the
// picture before it; and back at the match, in the pose in which it was left.
// The scene draws a real match here (its figures, in a hidden window), with
// the director's cards, goals and replays as the match screen runs them.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <deque>
#include <string>
#include <vector>

#include "TestFramework.hpp"
#include "TestWindow.hpp"
#include "controls/Bindings.hpp"
#include "controls/HumanController.hpp"
#include "core/Paths.hpp"
#include "leagues/Database.hpp"
#include "match/Match.hpp"
#include "match/MatchAccess.hpp"
#include "matchday/Cinematics.hpp"
#include "matchday/MatchBuilder.hpp"
#include "matchday/MatchSession.hpp"
#include "quickmatch/MatchSetup.hpp"
#include "raymath.h"
#include "render/CrowdMood.hpp"
#include "render/MatchCamera.hpp"
#include "render/MatchScene.hpp"
#include "render/PlayerModel.hpp"
#include "storage/Settings.hpp"

using namespace rsf;
using namespace rsf::match;
using matchday::CineShot;
using matchday::SceneKind;

namespace {

constexpr float kFrame = 1.0f / 60.0f;

// The joints that tell a pose: the neck, both elbows and wrists' forearms,
// both knees and ankles.
constexpr std::array<int, 8> kWatched{render::kHead,  render::kForearmL, render::kForearmR, render::kShinL,
                                      render::kShinR, render::kFootL,    render::kFootR,    render::kPelvis};
using Joints = std::array<Vector3, kWatched.size()>;

Joints jointsOf(const render::Pose& p) {
  Joints j{};
  for (size_t k = 0; k < kWatched.size(); ++k)
    j[k] = Vector3Transform(Vector3Transform(render::restJoint(kWatched[k]), p.skin[static_cast<size_t>(kWatched[k])]), p.model);
  return j;
}

float apart(const Joints& a, const Joints& b) {
  float d = 0.0f;
  for (size_t k = 0; k < a.size(); ++k) d = std::max(d, Vector3Distance(a[k], b[k]));
  return d;
}

// Everybody on the pitch in one picture of the match.
struct Seen {
  float moment = 0.0f;
  std::array<bool, render::kSceneFigures> there{};
  std::array<Joints, render::kSceneFigures> at{};
  std::array<Vector2, render::kSceneFigures> body{};  // where the match has him
};

const Body& bodyOf(const render::SceneFrame& f, int i) {
  return i < render::kScenePlayers ? f.players[static_cast<size_t>(i)] : f.officials[static_cast<size_t>(i - render::kScenePlayers)];
}

Seen seenIn(const render::MatchScene& scene, const render::SceneFrame& f) {
  Seen s;
  s.moment = f.moment;
  for (int i = 0; i < render::kSceneFigures; ++i) {
    const auto k = static_cast<size_t>(i);
    s.body[k] = bodyOf(f, i).pos;
    if (const render::Pose* p = scene.pose(i)) s.there[k] = true, s.at[k] = jointsOf(*p);
  }
  return s;
}

// The match, the director and the scene, as the match screen has them.
struct Screen {
  Screen(const MatchConfig& cfg, uint32_t seed, render::MatchScene& s) : session(cfg), map(controls::defaultControls()), scene(s) {
    matchday::CinematicPrefs p;
    p.scenes = matchday::CinematicLevel::Full;
    p.replays = matchday::ReplayLevel::GoalsAndFouls;
    cine.setPrefs(p);
    cine.setup(scene.stadium().standVolumes(), seed);
  }
  Match& m() { return session.match(); }

  void tick(float dt = kFrame) {
    session.frame(dt, !cine.view().freeze, map, controls::AimInfo{}, false);
    cine.onEvents(session.frameEvents(), m());
    t += dt;
    session.fillFrame(frame, t);
    cine.update(m(), session.replay(), frame, cam, dt, 16.0f / 9.0f);
    if (cine.view().replay) cine.fillReplay(frame);
    (void)cine.takeHandback();
    const float shown = dt * cine.view().pace;
    scene.showMoment(cine.replayCut(), shown, [this](float before, render::SceneFrame& f) { return cine.fillReplay(f, before); });
    scene.update(frame, render::CrowdMood{}, shown);
  }

  matchday::MatchSession session;
  controls::ControlMap map;
  matchday::CinematicDirector cine;
  render::MatchCamera cam;
  render::SceneFrame frame;
  render::MatchScene& scene;
  float t = 0.0f;
};

}  // namespace

TEST_CASE("replay: em cada câmera todos aparecem como foram vistos no lance, e a partida continua da pose em que parou") {
  REQUIRE(rsftest::glWindow());
  render::figure::setAssetFolder(pathToUtf8(rsftest::root() / "assets" / "models"));
  AppPaths paths;
  paths.root = rsftest::root();
  paths.saves = rsftest::tempDir("replay-figures");
  Database db;
  std::string err;
  db.loadAll(paths, &err);
  Settings prefs;
  prefs.quality = "minimal";
  MatchSetup setup;
  setup.home.clubId = "bra-flamengo";
  setup.away.clubId = "bra-palmeiras";
  prepareMatchDefaults(db, setup, prefs);
  matchday::MatchBundle bundle = matchday::buildMatch(db, setup, prefs, paths);
  bundle.config.humanTeam = -1;
  bundle.config.halfMinutes = 45.0f;
  static render::MatchScene scene;
  std::string warn;
  REQUIRE(scene.init(bundle.scene, &warn));

  int fouls = 0, goals = 0, cuts = 0, people = 0, wrong = 0, returns = 0, lying = 0;
  float worst = 0.0f, worstBack = 0.0f;
  std::vector<float> off;
  for (int seed = 1; seed <= 8; ++seed) {
    MatchConfig cfg = bundle.config;
    cfg.seed = static_cast<uint64_t>(seed);
    Screen s(cfg, static_cast<uint32_t>(seed) * 77U + 1U, scene);
    Match& m = s.m();
    for (int k = 0; k < 60 * 40 && m.phase() != Phase::Play; ++k) s.tick();
    REQUIRE(m.phase() == Phase::Play);
    // the last seconds of the match as they were seen
    std::deque<Seen> live;
    auto watch = [&] {
      s.tick();
      live.push_back(seenIn(scene, s.frame));
      if (live.size() > 60 * 16) live.pop_front();
    };
    for (int k = 0; k < 60 * (4 + seed % 3) || (m.phase() != Phase::Play && k < 60 * 40); ++k) watch();
    REQUIRE(m.phase() == Phase::Play);
    // a foul in the play as it is there (whoever is near the ball brought
    // down by the nearest opponent), or a goal
    const bool goal = seed % 4 == 0;
    auto near = [&](int team, Vector2 to) {
      int best = -1;
      float bd = 1e9f;
      for (int k = 0; k < kPlayersPerTeam; ++k) {
        const int i = m.first(team) + k;
        const MatchPlayer& p = m.players[static_cast<size_t>(i)];
        if (!p.active || p.keeper) continue;
        if (const float d = dist(p.body.pos, to); d < bd) bd = d, best = i;
      }
      return best;
    };
    if (goal) {
      const int striker = near(0, Vector2{static_cast<float>(m.attackDir(0)) * kHalfLength, 0.0f});
      REQUIRE(MatchAccess::strikeToScore(m, striker));
      for (int k = 0; k < 60 * 5 && m.stats.goals.empty(); ++k) watch();
      REQUIRE(m.stats.goals.size() == 1);
      ++goals;
    } else {
      const int v = near(seed % 2, m.ballGround()), o = near(1 - seed % 2, m.players[static_cast<size_t>(v)].body.pos);
      MatchAccess::foul(m, o, v, 0.9f, true);
      s.cine.onEvents(m.events, m);
      ++fouls;
    }
    // the scene of it: skipped as soon as it can be, up to the replay
    for (int k = 0; k < 60 * 30 && !s.cine.view().replay; ++k) {
      if (s.cine.scene() == SceneKind::Card || s.cine.scene() == SceneKind::Goal)
        if (s.cine.sceneTime() > 2.6f) s.cine.skip(m);
      watch();
    }
    REQUIRE(s.cine.view().replay);
    live.pop_back();  // (the first picture of the replay)
    const Seen left = live.back();
    int cut = 0;
    auto compare = [&] {
      // the two pictures of the match round this moment
      const float at = s.frame.moment;
      const Seen now = seenIn(scene, s.frame);
      size_t b = 1;
      while (b < live.size() && live[b].moment < at) ++b;
      if (b >= live.size() || live[b - 1].moment > at || live[b].moment - live[b - 1].moment > 0.05f) return;
      ++cuts;
      const float f = std::clamp((at - live[b - 1].moment) / std::max(1e-5f, live[b].moment - live[b - 1].moment), 0.0f, 1.0f);
      for (size_t i = 0; i < now.there.size(); ++i) {
        if (!now.there[i] || !live[b - 1].there[i] || !live[b].there[i]) continue;
        Joints was{};
        for (size_t j = 0; j < was.size(); ++j) was[j] = Vector3Lerp(live[b - 1].at[i][j], live[b].at[i][j], f);
        const float d = apart(now.at[i], was);
        ++people;
        off.push_back(d);
        worst = std::max(worst, d);
        const Act act = bodyOf(s.frame, static_cast<int>(i)).act;
        const bool upright = act == Act::None || act == Act::Kick || act == Act::Header || act == Act::Tackle;
        if (upright && was[0].y > 1.1f && now.at[i][0].y < 0.8f) ++lying;
        if (d > 0.20f) {
          if (++wrong <= 10)
            std::printf("    semente %d, câmera %d (%s), pessoa %d (ação %d): %.2f m da pose vista no lance; pescoço a %.2f m (era %.2f)\n", seed,
                        s.cine.replaySegment() + 1, std::string(matchday::cineShotLabel(s.cine.view().shot)).c_str(), static_cast<int>(i),
                        static_cast<int>(act), d, now.at[i][0].y, was[0].y);
        }
      }
    };
    for (int k = 0; k < 60 * 40 && s.cine.view().replay; ++k) {
      if (s.cine.replayCut() != cut) cut = s.cine.replayCut(), compare();
      s.tick();
    }
    CHECK(!s.cine.view().replay);
    // the first picture of the match again (whoever was put at his place for
    // the kick-off while the screen was covered is not where he was)
    ++returns;
    const Seen back = seenIn(scene, s.frame);
    for (size_t i = 0; i < back.there.size(); ++i) {
      if (!back.there[i] || !left.there[i] || dist(back.body[i], left.body[i]) > 0.12f) continue;
      const float d = apart(back.at[i], left.at[i]);
      worstBack = std::max(worstBack, d);
      if (d > 0.25f) std::printf("    semente %d, de volta à partida, pessoa %d: %.2f m da pose em que parou\n", seed, static_cast<int>(i), d);
      CHECK(d < 0.25f);
    }
  }
  std::sort(off.begin(), off.end());
  const float half = off.empty() ? 9.0f : off[off.size() / 2], most = off.empty() ? 9.0f : off[off.size() * 95 / 100];
  std::printf("  %d faltas e %d gols, %d cortes, %d pessoas: da pose vista no lance, metade a até %.3f m, 95%% a até %.3f m, a pior a %.3f m; "
              "de pé e desenhadas deitadas: %d; de volta à partida, no máximo a %.3f m da pose em que parou (%d voltas)\n",
              fouls, goals, cuts, people, half, most, worst, lying, worstBack, returns);
  CHECK(cuts >= 20);
  CHECK_EQ(lying, 0);
  CHECK(most < 0.10f);
  CHECK(wrong <= people / 50);
  CHECK_EQ(returns, 8);
  scene.shutdown();
  std::filesystem::remove_all(paths.saves);
}
