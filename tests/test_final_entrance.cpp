// The presentation before the kick-off. Of an ordinary match: exactly the one
// it always had (the entrance of a final is another choreography, which must
// not touch it). Of the match that decides a final: the trophy in the middle
// of the pitch, the two files and the referee, the scene of the trophy.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "TestFramework.hpp"
#include "matchday/MatchIntro.hpp"
#include "render/Ceremony.hpp"
#include "render/MatchCamera.hpp"
#include "render/MatchScene.hpp"
#include "raylib.h"
#include "raymath.h"

using namespace rsf;
using matchday::IntroStage;

namespace {

constexpr float kDt = 1.0f / 60.0f;

// Every frame of a presentation in one number: each position, facing, stride
// and camera value times its own weight in [-1, 1). A change of a few
// centimetres in any of them for a second moves it; the last digits of the
// arithmetic do not.
struct Signature {
  double sum = 0.0;
  uint32_t k = 0;
  void add(float v) {
    uint32_t h = (++k) * 2654435761u;
    h ^= h >> 15;
    h *= 0x85ebca6bu;
    h ^= h >> 13;
    sum += (static_cast<double>(h & 0xFFFFFFu) / 8388608.0 - 1.0) * static_cast<double>(v);
  }
  void add(const match::Body& b) {
    add(b.pos.x);
    add(b.pos.y);
    add(b.vel.x);
    add(b.vel.y);
    add(b.facing);
    add(b.stride);
  }
};

// leg: the first leg of a final (no trophy: only the fans' smoke and paper
// are different, not where anybody or the camera is)
double ordinarySignature(float seconds, uint32_t seed, float distance, bool leg, int* frames) {
  matchday::MatchIntro intro;
  intro.start(seconds, Vector3{0.0f, 0.0f, -(34.0f + distance) + 0.6f}, distance, seed);
  if (leg) {
    matchday::IntroFinal fin;
    fin.on = true;
    intro.setFinal(fin);
  }
  render::MatchCamera cam;
  render::SceneFrame f;
  Signature s;
  int n = 0;
  for (; n < 60 * 60 && !intro.done(); ++n) {
    intro.update(kDt);
    if (intro.done()) break;
    intro.fillFrame(f);
    intro.driveCamera(cam, kDt);
    for (const match::Body& b : f.players) s.add(b);
    for (const match::Body& b : f.officials) s.add(b);
    for (bool a : f.active) s.add(a ? 1.0f : 0.0f);
    s.add(f.ballVisible ? 1.0f : 0.0f);
    s.add(f.ball.pos.x);
    s.add(f.ball.pos.z);
    s.add(f.tunnelGateOpen ? 1.0f : 0.0f);
    s.add(static_cast<float>(intro.stage()));
    const Camera3D& c = cam.camera();
    for (float v : {c.position.x, c.position.y, c.position.z, c.target.x, c.target.y, c.target.z, c.fovy}) s.add(v);
  }
  if (frames) *frames = n;
  return s.sum;
}

}  // namespace

TEST_CASE("entrada: a apresentação de uma partida comum continua exatamente a mesma — posições e câmeras") {
  struct Ref {
    float seconds;
    uint32_t seed;
    float distance;
    int frames;
    double sum;
  };
  // (recorded before the finals had an entrance of their own)
  const Ref refs[] = {
      {10.0f, 1u, 8.0f, 621, 1244.0438},
      {10.0f, 1u, 14.0f, 621, 1493.5923},
      {10.0f, 6u, 8.0f, 621, 646.4941},
      {10.0f, 6u, 14.0f, 621, 837.8741},
      {10.0f, 12u, 8.0f, 621, 123.4338},
      {10.0f, 12u, 14.0f, 621, 278.4257},
      {10.0f, 77u, 8.0f, 621, 1810.5389},
      {10.0f, 77u, 14.0f, 621, 2119.4179},
      {18.0f, 1u, 8.0f, 1082, 1082.5643},
      {18.0f, 1u, 14.0f, 1082, 1386.7952},
      {18.0f, 6u, 8.0f, 1082, 1174.6219},
      {18.0f, 6u, 14.0f, 1082, 1487.8142},
      {18.0f, 12u, 8.0f, 1082, 565.7635},
      {18.0f, 12u, 14.0f, 1082, 841.9105},
      {18.0f, 77u, 8.0f, 1082, 1378.7919},
      {18.0f, 77u, 14.0f, 1082, 1715.3093},
      {30.0f, 1u, 8.0f, 1800, -1597.9099},
      {30.0f, 1u, 14.0f, 1800, -899.4442},
      {30.0f, 6u, 8.0f, 1800, -2033.3101},
      {30.0f, 6u, 14.0f, 1800, -1377.2284},
      {30.0f, 12u, 8.0f, 1800, -2829.8025},
      {30.0f, 12u, 14.0f, 1800, -2201.7485},
      {30.0f, 77u, 8.0f, 1800, -1308.1555},
      {30.0f, 77u, 14.0f, 1800, -576.4027},
  };
  for (const Ref& r : refs)
    for (bool leg : {false, true}) {
      int n = 0;
      const double v = ordinarySignature(r.seconds, r.seed, r.distance, leg, &n);
      CHECK_EQ(n, r.frames);
      CHECK(std::fabs(v - r.sum) < 0.05);
    }
}

// ---------------------------------------------------------------------------
// The match that decides a final: the trophy in the middle
// ---------------------------------------------------------------------------
namespace {

struct Entrance {
  float seconds;
  uint32_t seed;
  float distance;  // from the pitch to the stands
  std::array<int, 2> captain;
  float trophyHeight;
};

// every configured length, small and large stadiums, different captains, the
// heights of the three trophies
constexpr std::array<Entrance, 9> kEntrances{{{10.0f, 1, 8.0f, {0, 10}, 0.42f},
                                             {10.0f, 7, 14.0f, {5, 3}, 0.49f},
                                             {10.0f, 12, 6.0f, {10, 0}, 0.62f},
                                             {18.0f, 1, 14.0f, {3, 5}, 0.42f},
                                             {18.0f, 6, 8.0f, {10, 10}, 0.49f},
                                             {18.0f, 77, 6.0f, {0, 0}, 0.62f},
                                             {30.0f, 1, 8.0f, {5, 6}, 0.42f},
                                             {30.0f, 9, 14.0f, {8, 1}, 0.49f},
                                             {30.0f, 12, 20.0f, {2, 9}, 0.62f}}};

matchday::MatchIntro entranceOf(const Entrance& e) {
  matchday::MatchIntro intro;
  intro.start(e.seconds, Vector3{0.0f, 0.0f, -(34.0f + e.distance) + 0.6f}, e.distance, e.seed);
  matchday::IntroFinal fin;
  fin.on = fin.trophy = true;
  fin.captain = e.captain;
  fin.trophyHeight = e.trophyHeight;
  intro.setFinal(fin);
  return intro;
}

float distance2(Vector2 a, Vector2 b) { return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y)); }

// Everybody of a frame, the referee first, his assistants, then the players.
std::vector<const match::Body*> everybody(const render::SceneFrame& f) {
  std::vector<const match::Body*> all;
  for (const match::Body& b : f.officials) all.push_back(&b);
  for (const match::Body& b : f.players) all.push_back(&b);
  return all;
}

}  // namespace

TEST_CASE("entrada da final: a taça no pedestal no centro do campo, entre as duas filas, do começo ao fim; ninguém encosta em ninguém nem no pedestal") {
  float closest = 1e9f, toPlinth = 1e9f;
  for (const Entrance& e : kEntrances) {
    matchday::MatchIntro intro = entranceOf(e);
    render::SceneFrame f;
    int frames = 0;
    for (; frames < 60 * 60 && !intro.done(); ++frames) {
      intro.update(kDt);
      if (intro.done()) break;
      intro.fillFrame(f);
      const render::CeremonyFrame& c = f.ceremony;
      REQUIRE(c.plinth);
      CHECK(c.dais);
      CHECK_EQ(c.holder, -1);
      CHECK(std::fabs(c.plinthAt.x) < 1e-3f);
      CHECK(std::fabs(c.plinthAt.z) < 1e-3f);
      CHECK(std::fabs(c.plinthAt.y - render::podium::kDaisHeight) < 1e-3f);
      CHECK(!f.ballVisible);  // (its spot is the pedestal's)
      const auto all = everybody(f);
      for (size_t i = 0; i < all.size(); ++i) {
        const float r = distance2(all[i]->pos, {0.0f, 0.0f});
        toPlinth = std::min(toPlinth, r);
        CHECK(r > render::podium::kDaisRadius + 0.45f);  // clear of its steps
        CHECK(all[i]->pos.y < 0.0f);                     // nobody goes past the trophy
        for (size_t j = i + 1; j < all.size(); ++j) closest = std::min(closest, distance2(all[i]->pos, all[j]->pos));
      }
      // the home side on the left of the trophy (the main stand's view), the
      // away side on its right, all along
      for (int i = 0; i < render::kScenePlayers; ++i) {
        const float x = f.players[static_cast<size_t>(i)].pos.x;
        CHECK((i < 11 ? -x : x) > 1.0f);
      }
    }
    // everybody in his place, facing the main stand, still
    for (const match::Body* b : everybody(f)) {
      CHECK(std::fabs(b->vel.x) + std::fabs(b->vel.y) < 0.02f);
      CHECK(std::fabs(b->facing - 0.5f * PI) < 0.02f);
    }
    // one row: the captain next to the officials, no gap wider than another
    for (int t = 0; t < 2; ++t) {
      std::array<float, 11> x{};
      for (int j = 0; j < 11; ++j) x[static_cast<size_t>(j)] = std::fabs(f.players[static_cast<size_t>(t * 11 + j)].pos.x);
      CHECK(std::fabs(x[static_cast<size_t>(e.captain[static_cast<size_t>(t)])] - *std::min_element(x.begin(), x.end())) < 1e-3f);
      std::sort(x.begin(), x.end());
      for (size_t j = 1; j < x.size(); ++j) CHECK(std::fabs(x[j] - x[j - 1] - 1.05f) < 0.02f);
    }
    std::printf("    configurado %.0f s: %.1f s de apresentação\n", e.seconds, frames * kDt);
    CHECK(std::fabs(frames * kDt - matchday::MatchIntro::finalLength(e.seconds)) < 0.1f);
  }
  std::printf("    menor distância entre duas pessoas: %.2f m; ao eixo do pedestal: %.2f m\n", closest, toPlinth);
  CHECK(closest > 0.68f);
}

TEST_CASE("entrada da final: o árbitro no eixo, um passo à frente dos jogadores, no ritmo deles; ninguém para, salta ou recomeça por causa da câmera") {
  for (const Entrance& e : kEntrances) {
    matchday::MatchIntro intro = entranceOf(e);
    render::SceneFrame f;
    std::vector<match::Body> before;
    float worstStep = 0.0f, worstTurn = 0.0f, ahead = 1e9f;
    int fewest = 11;  // of a team, walking at full pace during the scene of the trophy
    for (int n = 0; n < 60 * 60 && !intro.done(); ++n) {
      intro.update(kDt);
      if (intro.done()) break;
      intro.fillFrame(f);
      const auto all = everybody(f);
      const match::Body& ref = f.officials[0];
      CHECK(std::fabs(ref.pos.x) < 0.02f);
      for (const match::Body& p : f.players) ahead = std::min(ahead, ref.pos.y - p.pos.y);
      for (size_t i = 0; i < all.size(); ++i) {
        if (!before.empty()) {
          // where the speed says he goes is where he is: no slide, no jump
          const Vector2 was = before[i].pos;
          const Vector2 step{all[i]->pos.x - was.x, all[i]->pos.y - was.y};
          const Vector2 mean{0.5f * (all[i]->vel.x + before[i].vel.x) * kDt, 0.5f * (all[i]->vel.y + before[i].vel.y) * kDt};
          worstStep = std::max(worstStep, distance2(step, mean));
          worstTurn = std::max(worstTurn, std::fabs(all[i]->facing - before[i].facing) / kDt);
          CHECK(all[i]->pos.y >= was.y - 1e-4f);  // nobody walks back
        }
        CHECK(std::sqrt(all[i]->vel.x * all[i]->vel.x + all[i]->vel.y * all[i]->vel.y) < 1.9f);  // a walk
      }
      if (intro.trophyShot()) {
        // the scene of the trophy: the players walk on behind it
        for (int t = 0; t < 2; ++t) {
          int walking = 0;
          for (int j = 0; j < 11; ++j) {
            const match::Body& p = f.players[static_cast<size_t>(t * 11 + j)];
            walking += std::sqrt(p.vel.x * p.vel.x + p.vel.y * p.vel.y) > 1.5f;
          }
          fewest = std::min(fewest, walking);
        }
      }
      before.clear();
      for (const match::Body* b : all) before.push_back(*b);
    }
    std::printf("    %.0f s: árbitro à frente por %.2f m ou mais; erro do passo %.4f m, giro máx. %.1f rad/s; na cena da taça, %d ou mais de cada time andando\n",
                e.seconds, ahead, worstStep, worstTurn, fewest);
    CHECK(ahead > 0.6f);
    CHECK(worstStep < 0.002f);
    CHECK(worstTurn < 2.6f);
    // (in the shortest presentations the captains may be stopping by its end)
    CHECK(fewest >= (e.seconds > 20.0f ? 11 : e.seconds > 12.0f ? 9 : 8));
  }
}

TEST_CASE("entrada da final: a câmera — a taça sempre no quadro e nunca tapada, cinco segundos de cena com ela, um só movimento sem cortes") {
  const float aspect = 16.0f / 9.0f;
  for (const Entrance& e : kEntrances) {
    matchday::MatchIntro intro = entranceOf(e);
    render::MatchCamera cam;
    render::SceneFrame f;
    float scene = 0.0f, worstSpeed = 0.0f, worstTurn = 0.0f, worstZoom = 0.0f, nearest = 1e9f, shareIn = 0.0f;
    int walk = 0, seen = 0, covered = 0, both = 0, sceneFrames = 0, cuts = 0, blurred = 0;
    Camera3D last{};
    bool had = false;
    for (int n = 0; n < 60 * 60 && !intro.done(); ++n) {
      intro.update(kDt);
      if (intro.done()) break;
      intro.fillFrame(f);
      intro.driveCamera(cam, kDt);
      const Camera3D c = cam.camera();
      const bool pitch = intro.stage() != IntroStage::Stadium;
      const Vector3 foot{0.0f, render::podium::kDaisHeight + render::podium::kPlinthHeight, 0.0f};
      const Vector3 cup{0.0f, foot.y + 0.5f * e.trophyHeight, 0.0f};
      if (pitch) {
        // one move from the first step on the grass to the last man of the row
        if (had) {
          const float v = Vector3Distance(c.position, last.position) / kDt;
          const Vector3 a = Vector3Normalize(Vector3Subtract(c.target, c.position)), b = Vector3Normalize(Vector3Subtract(last.target, last.position));
          const float w = std::acos(std::clamp(Vector3DotProduct(a, b), -1.0f, 1.0f)) / kDt * RAD2DEG;
          worstSpeed = std::max(worstSpeed, v);
          worstTurn = std::max(worstTurn, w);
          worstZoom = std::max(worstZoom, std::fabs(c.fovy - last.fovy) / kDt);
          if (v > 14.0f || w > 80.0f) ++cuts;
        }
        nearest = std::min(nearest, Vector3Distance(c.position, cup));
        // over the grass, inside the lines, away from everybody
        CHECK(c.position.y > 0.6f);
        CHECK(c.position.z > 0.5f);
        CHECK(c.position.z < 30.0f);
        for (const match::Body* b : everybody(f)) CHECK(distance2(b->pos, {c.position.x, c.position.z}) > 1.6f);
        last = c;
        had = true;
      }
      if (intro.stage() == IntroStage::WalkOut) {
        ++walk;
        const Vector3 p = render::screenPoint(c, cup, aspect);
        if (p.z > 0.0f && p.x > 0.04f && p.x < 0.96f && p.y > 0.04f && p.y < 0.96f) ++seen;
        // nobody between the lens and the trophy
        const Vector2 from{c.position.x, c.position.z}, to{0.0f, 0.0f};
        for (const match::Body* b : everybody(f)) {
          const Vector2 d{to.x - from.x, to.y - from.y}, r{b->pos.x - from.x, b->pos.y - from.y};
          const float t = std::clamp((r.x * d.x + r.y * d.y) / (d.x * d.x + d.y * d.y), 0.0f, 1.0f);
          if (distance2(b->pos, {from.x + d.x * t, from.y + d.y * t}) < 0.45f) ++covered;
        }
      }
      if (intro.trophyShot()) {
        scene += kDt;
        ++sceneFrames;
        const render::DofParams lens = intro.dof();
        if (lens.on) {
          ++blurred;
          CHECK(std::fabs(lens.focus - Vector3Distance(c.position, cup)) < 0.05f);  // sharp on the trophy
        }
        // the first of each file in the picture, on either side of the trophy
        int sides = 0;
        for (int t = 0; t < 2; ++t) {
          bool in = false;
          for (int j = 0; j < 11; ++j) {
            const Vector2 g = f.players[static_cast<size_t>(t * 11 + j)].pos;
            const Vector3 q = render::screenPoint(c, {g.x, 1.1f, g.y}, aspect);
            in = in || (q.z > 0.0f && q.x > 0.02f && q.x < 0.98f);
          }
          sides += in;
        }
        both += sides == 2;
        // its share of the picture at the end of the move
        const Vector3 top = render::screenPoint(c, {0.0f, foot.y + e.trophyHeight, 0.0f}, aspect), low = render::screenPoint(c, foot, aspect);
        shareIn = low.y - top.y;
        CHECK(top.y > 0.085f);  // (under the upper bar)
        CHECK(low.y < 0.915f);
      }
    }
    std::printf("    %.0f s, taça de %.2f m: %.2f s de cena, taça com %.0f%% da altura; câmera até %.1f m/s, %.0f°/s, zoom %.0f°/s, a %.2f m ou mais\n",
                e.seconds, e.trophyHeight, scene, shareIn * 100.0f, worstSpeed, worstTurn, worstZoom, nearest);
    CHECK(std::fabs(scene - 5.0f) < 0.05f);
    CHECK_EQ(seen, walk);
    CHECK_EQ(covered, 0);
    CHECK_EQ(cuts, 0);
    CHECK(both > sceneFrames * 9 / 10);
    CHECK(blurred > sceneFrames * 3 / 4);
    CHECK(shareIn > 0.48f);
    CHECK(shareIn < 0.68f);
    CHECK(nearest > 1.4f);
  }
}

TEST_CASE("entrada da final: pular funciona em qualquer momento, também durante a cena da taça") {
  for (const Entrance& e : kEntrances) {
    for (float at : {0.5f, 6.0f, 12.0f, 15.0f, 20.0f}) {
      matchday::MatchIntro intro = entranceOf(e);
      for (float t = 0.0f; t < at; t += kDt) intro.update(kDt);
      REQUIRE(!intro.done());
      intro.skip();
      CHECK(intro.done());
      CHECK(!intro.trophyShot());
      CHECK(!intro.dof().on);
      CHECK_EQ(intro.veil(), 0.0f);
      intro.update(kDt);
      CHECK(intro.done());
    }
  }
}
