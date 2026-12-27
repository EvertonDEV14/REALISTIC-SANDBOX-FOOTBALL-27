// Walking and running of the 3D footballer: feet that stay where they are put
// on the grass, legs that reach them, a stride that goes with the speed of
// the body. Everything here runs on the CPU (PlayerModel::computePose), no
// window needed.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <deque>
#include <functional>
#include <string>
#include <vector>

#include "TestFramework.hpp"
#include "match/MatchPlayer.hpp"
#include "raymath.h"
#include "render/Gait.hpp"
#include "render/PlayerModel.hpp"

using namespace rsf;
using namespace rsf::render;

namespace {

constexpr float kDt = 1.0f / 60.0f;

// Sole of a boot in bind space: heel and tip of the toes, and the ankle.
Vector3 solePoint(const Pose& p, int foot, float z) {
  float x = foot == 0 ? 0.10f : -0.10f;
  return Vector3Transform(Vector3Transform({x, 0.004f, z}, p.skin[foot == 0 ? kFootL : kFootR]), p.model);
}
Vector3 heelOf(const Pose& p, int foot) { return solePoint(p, foot, -0.055f); }
Vector3 toeOf(const Pose& p, int foot) { return solePoint(p, foot, 0.205f); }
Vector3 ankleOf(const Pose& p, int foot) {
  float x = foot == 0 ? 0.10f : -0.10f;
  return Vector3Transform(Vector3Transform({x, 0.085f, 0.0f}, p.skin[foot == 0 ? kFootL : kFootR]), p.model);
}

struct Run {
  // feet on the ground (as the gait says): how far the point of the sole that
  // touches moved from one frame to the next (m/s)
  std::vector<float> plantedSlip;
  float worstContactHeight = 0;  // highest point of contact of a planted foot above the grass (IK not reaching)
  float lowestSole = 1;          // lowest any heel or toe went (below 0: into the grass)
  float worstIk = 0;             // ankle drawn against the ankle of the gait (any foot)
  float worstPlantedIk = 0;      // the same for feet flat on the ground (or nearly) ...
  float worstToesIk = 0;         // ... and for those up on their toes
  int touchdowns = 0;
  float footprintTravel = 0;     // how far the footprints advanced along the path
  float bodyTravel = 0;          // how far the body went meanwhile
  float minFootGap = 10;         // left ankle minus right ankle along the body's left (side steps)
  int steppingFrames = 0;
  float worstLean = 0;           // the trunk (pelvis to neck) from upright (rad)
  float leanAtEnd = 0;
};

using Path = std::function<void(float t, match::Body& b)>;

// Runs a body along `path` for `seconds` (the first second is not measured,
// the stride settles in).
Run simulate(const Path& path, float seconds, float heightScale = 1.0f, FigureRole role = FigureRole::Outfield, uint32_t seed = 7) {
  FigureStyle st;
  st.seed = seed;
  st.heightScale = heightScale;
  st.role = role;
  match::Body b;
  b.height = 1.8f * heightScale;
  AnimState s;
  Pose pose;
  Run r;
  bool wasPlanted[2] = {false, false};
  Vector2 at[2]{};
  Vector3 lastHeel[2]{}, lastToe[2]{};
  Vector2 firstPrint{}, lastPrint{}, firstBody{};
  bool printStarted = false;
  int n = static_cast<int>(seconds / kDt);
  for (int f = 0; f < n; ++f) {
    float t = f * kDt;
    path(t, b);
    PlayerModel::computePose(b, st, t, kDt, s, pose);
    bool measure = t >= 1.0f;
    if (measure && s.gait.stepping) ++r.steppingFrames;
    for (int k = 0; k < 2; ++k) {
      const gait::Foot& ft = s.gait.feet[static_cast<size_t>(k)];
      Vector3 he = heelOf(pose, k), to = toeOf(pose, k);
      float ik = Vector3Distance(ankleOf(pose, k), ft.ankleNow);
      if (measure) {
        r.lowestSole = std::min({r.lowestSole, he.y, to.y});
        r.worstIk = std::max(r.worstIk, ik);
      }
      bool same = ft.planted && wasPlanted[k] && at[k].x == ft.at.x && at[k].y == ft.at.y;
      if (measure && ft.planted) {
        float& worst = ft.pitchNow < 0.5f ? r.worstPlantedIk : r.worstToesIk;
        worst = std::max(worst, ik);
        r.worstContactHeight = std::max(r.worstContactHeight, std::min(he.y, to.y));
      }
      if (measure && same) {
        // the point that carries the foot from one picture to the next: the
        // toes while the heel is up, or only now coming down; the heel while
        // the toes are; else either (both down)
        bool toePivot = std::max(to.y, lastToe[k].y) <= std::max(he.y, lastHeel[k].y);
        Vector3 now = toePivot ? to : he, before = toePivot ? lastToe[k] : lastHeel[k];
        r.plantedSlip.push_back(std::hypot(now.x - before.x, now.z - before.z) / kDt);
      }
      if (ft.planted && !wasPlanted[k] && measure) {
        ++r.touchdowns;
        if (!printStarted) {
          printStarted = true;
          firstPrint = ft.at;
          firstBody = b.pos;
        }
        lastPrint = ft.at;
        r.footprintTravel = std::hypot(lastPrint.x - firstPrint.x, lastPrint.y - firstPrint.y);
        r.bodyTravel = std::hypot(b.pos.x - firstBody.x, b.pos.y - firstBody.y);
      }
      wasPlanted[k] = ft.planted;
      at[k] = ft.at;
      lastHeel[k] = he;
      lastToe[k] = to;
    }
    if (measure) {
      const Vector3 hips = Vector3Transform(Vector3Transform({0.0f, 0.97f, 0.0f}, pose.skin[kPelvis]), pose.model);
      const Vector3 neck = Vector3Transform(Vector3Transform({0.0f, 1.49f, 0.0f}, pose.skin[kSpine]), pose.model);
      r.leanAtEnd = std::atan2(std::hypot(neck.x - hips.x, neck.z - hips.z), neck.y - hips.y);
      r.worstLean = std::max(r.worstLean, r.leanAtEnd);
      Vector2 left{std::sin(b.facing), -std::cos(b.facing)};
      Vector3 l = ankleOf(pose, 0), rr = ankleOf(pose, 1);
      r.minFootGap = std::min(r.minFootGap, (l.x - rr.x) * left.x + (l.z - rr.z) * left.y);
    }
  }
  return r;
}

float mean(const std::vector<float>& v) {
  if (v.empty()) return 0;
  double s = 0;
  for (float x : v) s += x;
  return static_cast<float>(s / v.size());
}
float maxOf(const std::vector<float>& v) { return v.empty() ? 0.0f : *std::max_element(v.begin(), v.end()); }

// Straight on at `v` m/s along `heading`.
Path straight(float v, float heading = 0.3f) {
  return [v, heading](float, match::Body& b) {
    b.facing = heading;
    b.turn = 0;
    b.vel = {v * std::cos(heading), v * std::sin(heading)};
    b.pos = {b.pos.x + b.vel.x * kDt, b.pos.y + b.vel.y * kDt};
  };
}

}  // namespace

TEST_CASE("animação: os pés apoiados não deslizam pelo gramado (andando, correndo, em curva, acelerando)") {
  struct Case {
    std::string name;
    Path path;
  };
  std::vector<Case> cases;
  for (float v : {1.0f, 1.5f, 2.5f, 3.5f, 5.0f, 6.5f, 8.0f}) {
    char label[32];
    std::snprintf(label, sizeof label, "reta %.1f m/s", v);
    cases.push_back({label, straight(v)});
  }
  cases.push_back({"curva 5 m/s a 1 rad/s", [](float t, match::Body& b) {
                     float h = 0.3f + 1.0f * t;
                     b.turn = 1.0f;
                     b.facing = h;
                     b.vel = {5.0f * std::cos(h), 5.0f * std::sin(h)};
                     b.pos = {b.pos.x + b.vel.x * kDt, b.pos.y + b.vel.y * kDt};
                   }});
  cases.push_back({"arrancada e freada 0-7 m/s", [](float t, match::Body& b) {
                     float u = std::fmod(t, 3.0f);
                     float v = u < 1.5f ? std::min(7.0f, u * 4.0f) : std::max(0.0f, 7.0f - (u - 1.5f) * 8.0f);
                     b.facing = 0.3f;
                     b.vel = {v * std::cos(0.3f), v * std::sin(0.3f)};
                     b.pos = {b.pos.x + b.vel.x * kDt, b.pos.y + b.vel.y * kDt};
                   }});
  for (const Case& c : cases) {
    for (float hs : {0.92f, 1.0f, 1.1f}) {
      Run r = simulate(c.path, 7.0f, hs);
      float m = mean(r.plantedSlip), mx = maxOf(r.plantedSlip);
      if (hs == 1.0f)
        std::printf("    %-28s pé apoiado: média %.3f m/s, máx %.3f m/s em %zu quadros; contato no máx a %.4f m do chão\n",
                    c.name.c_str(), m, mx, r.plantedSlip.size(), r.worstContactHeight);
      CHECK(r.plantedSlip.size() > 100);
      // the old animation slid 0.8 m/s walking and 7 m/s running
      CHECK(m < 0.03f);
      CHECK(mx < 0.2f);  // less than 3.5 mm in any frame
      // a planted foot really is on the grass (the leg reaches it; up on its
      // toes in a curve it leans with the leg over them, some 5 degrees, the
      // ankle with it)
      CHECK(r.worstContactHeight < 0.006f);
      CHECK(r.worstPlantedIk < 0.006f);
      CHECK(r.worstToesIk < 0.02f);
    }
  }
}

TEST_CASE("animação: a velocidade da passada acompanha a do corpo (pegadas, cadência)") {
  // Footprints advance with the body: with feet that do not slide, the
  // visual speed of the stride is the speed of the player.
  float lastCadence = 0;
  for (float v : {1.3f, 2.5f, 3.5f, 5.0f, 6.5f, 8.0f}) {
    Run r = simulate(straight(v, -1.1f), 7.0f);
    float steps = r.touchdowns / 6.0f;
    float ratio = r.bodyTravel > 0 ? r.footprintTravel / r.bodyTravel : 0;
    std::printf("    %.1f m/s: %.2f passos/s, passo médio %.2f m, pegadas/corpo %.3f\n", v, steps, v / std::max(0.1f, steps), ratio);
    CHECK(std::fabs(ratio - 1.0f) < 0.03f);
    // published cadences: ~1.8 steps/s walking, ~2.7-3.4 running, up to ~4.5 sprinting
    CHECK(steps > lastCadence);
    CHECK(steps > 1.5f);
    CHECK(steps < 4.8f);
    lastCadence = steps;
  }
}

TEST_CASE("animação: passos curtos (pênalti característico) — mais passos e mais curtos na mesma velocidade, sem deslizar") {
  // Body::stepScale < 1 (the short-steps run-up): the same speed with
  // shorter, quicker steps; the footprints still go with the body.
  for (float v : {2.6f, 3.4f}) {
    Path base = straight(v, 0.4f);
    Path shortSteps = [base](float t, match::Body& b) {
      base(t, b);
      b.stepScale = 0.55f;
    };
    Run usual = simulate(base, 7.0f), quick = simulate(shortSteps, 7.0f);
    float usualSteps = usual.touchdowns / 6.0f, quickSteps = quick.touchdowns / 6.0f;
    float ratio = quick.bodyTravel > 0 ? quick.footprintTravel / quick.bodyTravel : 0;
    std::printf("    %.1f m/s: passada normal %.2f passos/s (%.2f m), passos curtos %.2f passos/s (%.2f m); pé apoiado %.3f m/s, pegadas/corpo %.3f\n",
                v, usualSteps, v / std::max(0.1f, usualSteps), quickSteps, v / std::max(0.1f, quickSteps), mean(quick.plantedSlip),
                ratio);
    CHECK(quickSteps > usualSteps * 1.3f);
    CHECK(quickSteps < 5.6f);  // quick, not a blur
    CHECK(std::fabs(ratio - 1.0f) < 0.03f);
    CHECK(mean(quick.plantedSlip) < 0.03f);
    CHECK(maxOf(quick.plantedSlip) < 0.2f);
    CHECK(quick.worstContactHeight < 0.006f);
    CHECK(quick.lowestSole > -0.01f);
  }
}

TEST_CASE("animação: pernas chegam aos pés e a chuteira não entra no gramado") {
  std::vector<Path> paths;
  for (float v : {1.0f, 2.0f, 3.0f, 5.0f, 8.0f, 9.5f}) paths.push_back(straight(v));
  // backwards and to the side, as defenders and keepers do
  paths.push_back([](float, match::Body& b) {
    b.facing = 0.0f;
    b.vel = {-2.0f, 0.0f};
    b.pos = {b.pos.x + b.vel.x * kDt, b.pos.y};
  });
  for (float v : {1.0f, 2.5f})
    paths.push_back([v](float, match::Body& b) {
      b.facing = PI * 0.5f;
      b.vel = {v, 0.0f};
      b.pos = {b.pos.x + b.vel.x * kDt, b.pos.y};
    });
  // turning on the spot, and zigzags
  paths.push_back([](float t, match::Body& b) {
    float h = 2.5f * t;
    b.turn = 2.5f;
    b.facing = h;
    b.vel = {0, 0};
  });
  paths.push_back([](float t, match::Body& b) {
    float h = 0.3f + 1.2f * std::sin(2.0f * t);
    b.turn = (h - b.facing) / kDt;
    b.facing = h;
    b.vel = {4.5f * std::cos(h), 4.5f * std::sin(h)};
    b.pos = {b.pos.x + b.vel.x * kDt, b.pos.y + b.vel.y * kDt};
  });
  float worstIk = 0, lowest = 1;
  for (const Path& p : paths) {
    Run r = simulate(p, 5.0f);
    worstIk = std::max(worstIk, r.worstIk);
    lowest = std::min(lowest, r.lowestSole);
    // before: a leg folded at the hip in the middle of a sprint missed its
    // foot by 54 cm
    CHECK(r.worstIk < 0.03f);
    CHECK(r.lowestSole > -0.005f);
  }
  std::printf("    tornozelo desenhado x pé planejado: pior %.4f m; sola mais baixa %.4f m\n", worstIk, lowest);
}

TEST_CASE("animação: abalado por um contato, ombro a ombro, ofegante — os pés continuam onde pisam e o tronco se recompõe") {
  auto onwards = [](match::Body& b) { b.pos = {b.pos.x + b.vel.x * kDt, b.pos.y + b.vel.y * kDt}; };
  struct Case {
    std::string name;
    Path path;
    float lean, most;  // the trunk leans at least and at most this much (rad)
  };
  std::vector<Case> cases;
  char label[64];
  for (float v : {0.0f, 2.5f, 5.0f, 7.0f}) {
    // a contact every 2.5 s, from one side, from behind, in front (as
    // Match::takeContact leaves a body: the push in his run, his balance gone)
    for (Vector2 push : {Vector2{0.0f, 2.0f}, Vector2{1.8f, 0.6f}, Vector2{-1.6f, -0.8f}}) {
      std::snprintf(label, sizeof label, "abalado a %.1f m/s (%+.1f, %+.1f)", v, push.x, push.y);
      cases.push_back({label,
                       [v, push, onwards](float t, match::Body& b) {
                         const float u = std::fmod(t, 2.5f);
                         b.facing = 0.0f;
                         b.hitAge = u;
                         if (u < kDt) {
                           b.hitPush = push;
                           b.hitHeight = 0.65f;
                           b.stumble = 0.8f;
                         }
                         const float rest = std::exp(-3.5f * u);  // the legs take the push out of his run
                         b.vel = {v + push.x * rest, push.y * rest};
                         onwards(b);
                       },
                       0.10f, 0.95f});
    }
    if (v < 2.0f) continue;
    std::snprintf(label, sizeof label, "ombro a ombro a %.1f m/s", v);
    cases.push_back({label,
                     [v, onwards](float t, match::Body& b) {
                       b.facing = 0.0f;
                       b.jostle = 0.15f * std::clamp(3.0f * std::sin(1.1f * t), -1.0f, 1.0f);
                       b.vel = {v, 0.0f};
                       onwards(b);
                     },
                     0.12f, 0.6f});
  }
  for (float v : {0.0f, 3.0f, 6.0f}) {
    std::snprintf(label, sizeof label, "ofegante a %.1f m/s", v);
    cases.push_back({label,
                     [v, onwards](float, match::Body& b) {
                       b.facing = 0.0f;
                       b.tired = 1.0f;
                       b.vel = {v, 0.0f};
                       onwards(b);
                     },
                     0.05f, 0.6f});
  }
  for (const Case& c : cases) {
    Run r = simulate(c.path, 7.4f);
    std::printf("    %-36s pé apoiado: média %.3f, máx %.3f m/s; tronco até %.0f°, no fim %.0f°; tornozelo a %.3f m, sola %.4f m\n", c.name.c_str(),
                mean(r.plantedSlip), maxOf(r.plantedSlip), r.worstLean * RAD2DEG, r.leanAtEnd * RAD2DEG, r.worstIk, r.lowestSole);
    CHECK(mean(r.plantedSlip) < 0.03f);
    CHECK(maxOf(r.plantedSlip) < 0.25f);
    CHECK(r.worstContactHeight < 0.008f);
    CHECK(r.worstIk < 0.04f);
    CHECK(r.lowestSole > -0.008f);
    CHECK(r.worstLean > c.lean);
    CHECK(r.worstLean < c.most);
  }
}

TEST_CASE("animação: cada jogador corre do seu jeito — braços, cotovelos e tronco variam pouco e sempre igual para o mesmo") {
  struct Look {
    float swing = 0, elbow = 0, lean = 0;
  };
  // at 6 m/s: how far the hands go back and forth, how bent the elbows are,
  // how far the trunk leans
  auto look = [](uint32_t seed) {
    FigureStyle st;
    st.seed = seed;
    match::Body b;
    AnimState s;
    Pose p;
    Look l;
    float lo = 1e9f, hi = -1e9f;
    int n = 0;
    for (int f = 0; f < 60 * 4; ++f) {
      b.vel = {6.0f, 0.0f};
      b.pos = {b.pos.x + 6.0f * kDt, 0.0f};
      PlayerModel::computePose(b, st, f * kDt, kDt, s, p);
      if (f < 60) continue;
      auto at = [&](int bone, Vector3 v) { return Vector3Transform(Vector3Transform(v, p.skin[static_cast<size_t>(bone)]), p.model); };
      const Vector3 shoulder = at(kUpperArmL, {0.19f, 1.43f, 0.0f}), elbow = at(kForearmL, {0.205f, 1.155f, 0.0f});
      const Vector3 wrist = at(kForearmL, {0.215f, 0.90f, 0.01f});
      const Vector3 hips = at(kPelvis, {0.0f, 0.97f, 0.0f}), neck = at(kSpine, {0.0f, 1.49f, 0.0f});
      lo = std::min(lo, elbow.x - shoulder.x);
      hi = std::max(hi, elbow.x - shoulder.x);
      l.elbow += PI - Vector3Angle(Vector3Subtract(shoulder, elbow), Vector3Subtract(wrist, elbow));
      l.lean += std::atan2(neck.x - hips.x, neck.y - hips.y);
      ++n;
    }
    l.swing = hi - lo;
    l.elbow /= static_cast<float>(n);
    l.lean /= static_cast<float>(n);
    return l;
  };
  std::vector<Look> all;
  for (uint32_t seed = 1; seed <= 24; ++seed) all.push_back(look(seed * 7919u));
  auto span = [&](float Look::* f) {
    float lo = 1e9f, hi = -1e9f;
    for (const Look& l : all) {
      lo = std::min(lo, l.*f);
      hi = std::max(hi, l.*f);
    }
    return Vector2{lo, hi};
  };
  const Vector2 swing = span(&Look::swing), elbow = span(&Look::elbow), lean = span(&Look::lean);
  std::printf("    24 jogadores a 6 m/s: cotovelo vai e vem %.2f a %.2f m, dobrado %.0f a %.0f°, tronco à frente %.1f a %.1f°\n", swing.x, swing.y,
              elbow.x * RAD2DEG, elbow.y * RAD2DEG, lean.x * RAD2DEG, lean.y * RAD2DEG);
  CHECK(swing.y > swing.x * 1.15f);
  CHECK(elbow.y - elbow.x > 0.2f);
  CHECK(lean.y - lean.x > 0.03f);
  // all of them the run of a footballer
  CHECK(elbow.x > 60.0f * DEG2RAD && elbow.y < 125.0f * DEG2RAD);
  CHECK(lean.x > 0.02f && lean.y < 0.45f);
  // the same player always runs the same way
  const Look a = look(7919u), b = look(7919u);
  CHECK(a.swing == b.swing && a.elbow == b.elbow && a.lean == b.lean);
  // and the feet of any of them stay where they are put
  for (uint32_t seed : {11u, 222u, 3333u, 44444u}) {
    Run r = simulate(straight(5.0f), 5.0f, 1.0f, FigureRole::Outfield, seed);
    CHECK(mean(r.plantedSlip) < 0.03f);
    CHECK(r.worstIk < 0.03f);
    CHECK(r.lowestSole > -0.005f);
  }
}

TEST_CASE("animação: correndo com o corpo virado para a bola — os joelhos vão à frente, sem saltos, e o quadril segue a corrida") {
  // Most of the running of a match is done turned some 15 to 30 degrees off
  // the way he goes, to the ball. The heel then comes up outside the hip, and
  // the knee must go on past it, ahead of the leg: it was thrown out to the
  // side, back and forward again within three pictures (up to 0.8 m).
  struct Case {
    std::string name;
    float speed;
    std::function<float(float t)> off;  // the way he goes against his facing (rad)
  };
  std::vector<Case> cases;
  char label[64];
  for (float v : {3.5f, 5.0f, 6.5f, 8.0f})
    for (float off : {-0.75f, -0.5f, -0.35f, -0.2f, 0.0f, 0.2f, 0.35f, 0.5f, 0.75f}) {
      if (std::fabs(off) > (v < 5.5f ? 1.0f : v < 7.0f ? 0.55f : 0.4f)) continue;  // (as Match lets him: maxFacingOffset)
      std::snprintf(label, sizeof label, "%.1f m/s, %+.0f graus", v, off * RAD2DEG);
      cases.push_back({label, v, [off](float) { return off; }});
    }
  // the ball going across in front of him, from one side to the other
  cases.push_back({"5.0 m/s, de um lado ao outro", 5.0f, [](float t) { return 0.7f * std::sin(1.6f * t); }});
  cases.push_back({"7.0 m/s, de um lado ao outro", 7.0f, [](float t) { return 0.45f * std::sin(1.6f * t); }});
  // going back watching the play
  cases.push_back({"2.5 m/s, para trás de lado", 2.5f, [](float) { return 2.5f; }});
  float worst = 0.0f, straightOn = 0.0f;
  for (const Case& c : cases) {
    float jolt = 0.0f, knee = 1.0f, twist = 0.0f, slip = 0.0f;
    int n = 0;
    for (float turnedTo : {0.0f, 0.12f}) {  // running straight on, and in a curve
      FigureStyle st;
      st.seed = 7;
      match::Body b;
      AnimState s;
      Pose pose;
      std::array<Vector3, 4> last{}, last2{};
      std::array<Vector2, 2> at{};
      std::array<Vector3, 2> toes{};
      std::array<bool, 2> down{};
      std::deque<std::pair<float, float>> swung;  // {strides so far, the hips against his way}
      float way = 0.4f, sum = 0.0f;
      for (int f = 0; f < 60 * 6; ++f) {
        const float t = f * kDt;
        way += turnedTo * kDt * 5.0f;
        const float facing = way - c.off(t);
        b.turn = f ? std::remainder(facing - b.facing, 2.0f * PI) / kDt : 0.0f;
        b.facing = facing;
        b.vel = {c.speed * std::cos(way), c.speed * std::sin(way)};
        b.pos = {b.pos.x + b.vel.x * kDt, b.pos.y + b.vel.y * kDt};
        PlayerModel::computePose(b, st, t, kDt, s, pose);
        auto joint = [&](int bone, Vector3 v) { return Vector3Transform(Vector3Transform(v, pose.skin[static_cast<size_t>(bone)]), pose.model); };
        const std::array<Vector3, 4> now{joint(kShinL, {0.10f, 0.52f, 0.0f}), joint(kShinR, {-0.10f, 0.52f, 0.0f}), ankleOf(pose, 0), ankleOf(pose, 1)};
        const std::array<Vector3, 2> hip{joint(kPelvis, {0.095f, 0.94f, 0.0f}), joint(kPelvis, {-0.095f, 0.94f, 0.0f})};
        // the way the hips face
        const Vector3 front = Vector3Subtract(joint(kPelvis, {0.0f, 0.97f, 0.2f}), joint(kPelvis, {0.0f, 0.97f, 0.0f}));
        if (t >= 1.0f) {
          for (size_t k = 0; k < now.size(); ++k)
            jolt = std::max(jolt, Vector3Length(Vector3Add(Vector3Subtract(now[k], Vector3Scale(last[k], 2.0f)), last2[k])));
          for (size_t k = 0; k < 2; ++k) {
            // a bent knee is ahead of the line from the hip to the ankle
            const Vector3 leg = Vector3Subtract(now[k + 2], hip[k]), to = Vector3Subtract(now[k], hip[k]);
            const Vector3 off = Vector3Subtract(to, Vector3Scale(leg, Vector3DotProduct(to, leg) / std::max(1e-4f, Vector3LengthSqr(leg))));
            if (Vector3Length(off) > 0.12f) knee = std::min(knee, Vector3DotProduct(Vector3Normalize(off), Vector3Normalize(front)));
            const gait::Foot& ft = s.gait.feet[k];
            const Vector3 toe = toeOf(pose, static_cast<int>(k));
            if (ft.planted && down[k] && ft.at.x == at[k].x && ft.at.y == at[k].y && toe.y < 0.01f)
              slip = std::max(slip, std::hypot(toe.x - toes[k].x, toe.z - toes[k].z) / kDt);
          }
          // the line from one hip to the other (backwards: along the way he goes all the same)
          const Vector3 across = Vector3Subtract(hip[0], hip[1]);
          const float hips = std::remainder(way - std::atan2(across.x, -across.z), PI);
          // (they swing to and fro with the stride: over a whole one of them)
          swung.push_back({s.gait.phase, hips});
          sum += hips;
          while (swung.back().first - swung.front().first > 1.0f) {
            sum -= swung.front().second;
            swung.pop_front();
          }
          if (t >= 2.0f) twist += std::fabs(sum / static_cast<float>(swung.size())), ++n;
        }
        for (size_t k = 0; k < 2; ++k) {
          down[k] = s.gait.feet[k].planted;
          at[k] = s.gait.feet[k].at;
          toes[k] = toeOf(pose, static_cast<int>(k));
        }
        last2 = last;
        last = now;
      }
    }
    twist /= static_cast<float>(std::max(1, n));
    std::printf("    %-30s maior tranco de joelho ou pé %.3f m; joelho à frente %.2f; quadril a %.0f° da corrida; pé apoiado %.2f m/s\n", c.name.c_str(),
                jolt, knee, twist * RAD2DEG, slip);
    if (c.name.find("+0 graus") != std::string::npos || c.name.find("-0 graus") != std::string::npos) straightOn = std::max(straightOn, jolt);
    worst = std::max(worst, jolt);
    CHECK(knee > 0.35f);
    CHECK(twist < 0.26f);
    CHECK(slip < 0.2f);
  }
  std::printf("    maior tranco: %.3f m correndo reto, %.3f m em todas\n", straightOn, worst);
  CHECK(worst < 0.12f);
}

TEST_CASE("animação: passos laterais não cruzam as pernas; parado não dá passos; teletransporte recomeça em pé") {
  for (float v : {0.8f, 1.5f, 2.5f}) {
    for (FigureRole role : {FigureRole::Outfield, FigureRole::Keeper}) {
      Run r = simulate(
          [v](float, match::Body& b) {
            b.facing = PI * 0.5f;
            b.vel = {v, 0.0f};  // towards the body's left
            b.pos = {b.pos.x + b.vel.x * kDt, b.pos.y};
          },
          5.0f, 1.0f, role);
      std::printf("    de lado a %.1f m/s (%s): menor distância entre os tornozelos %.3f m; pé apoiado: média %.3f m/s, máx %.3f m/s\n",
                  v, role == FigureRole::Keeper ? "goleiro" : "jogador", r.minFootGap, mean(r.plantedSlip), maxOf(r.plantedSlip));
      CHECK(r.minFootGap > 0.06f);
      CHECK(mean(r.plantedSlip) < 0.03f);
      CHECK(maxOf(r.plantedSlip) < 0.2f);
    }
  }
  // the editors turn a figure standing on a stand: no steps, nothing slides
  Run turntable = simulate(
      [](float t, match::Body& b) {
        b.facing = 0.4f * t;
        b.turn = 0.0f;
        b.vel = {0, 0};
      },
      4.0f);
  CHECK_EQ(turntable.steppingFrames, 0);
  // the body jumps across the pitch (a restart): the feet are under it at once
  FigureStyle st;
  st.seed = 3;
  match::Body b;
  AnimState s;
  Pose pose;
  for (int f = 0; f < 120; ++f) {
    b.vel = {5.0f, 0.0f};
    b.pos = {b.pos.x + 5.0f * kDt, 0.0f};
    PlayerModel::computePose(b, st, f * kDt, kDt, s, pose);
  }
  b.pos = {b.pos.x + 30.0f, 20.0f};
  b.vel = {0, 0};
  PlayerModel::computePose(b, st, 2.0f, kDt, s, pose);
  for (int k = 0; k < 2; ++k) {
    Vector3 a = ankleOf(pose, k);
    CHECK(std::hypot(a.x - b.pos.x, a.z - b.pos.y) < 0.3f);
    CHECK(std::min(heelOf(pose, k).y, toeOf(pose, k).y) < 0.01f);
  }
}

TEST_CASE("animação: quem arranca ou anda rápido — o calcanhar de trás sobe aos poucos e o quadril não cai nem treme de um quadro para o outro") {
  // Setting off, or walking fast, the body leaves the foot on the ground
  // behind: he pushes off over his toes, the heel coming up as far as the leg
  // needs, and the pelvis stays where it was. (It fell by up to 20 cm in a
  // frame for that leg to reach, the low hip raised the heel, the raised heel
  // let the pelvis up again, and so on in every frame.)
  struct Case {
    const char* name;
    float from, to, accel;  // m/s, m/s, m/s^2: at `from` for 1.4 s, then up to `to`
    float off, turn;        // the way he goes from the way he faces (rad); rad/s
  };
  constexpr Case kCases[] = {
      {"arranca de 1,2 a 4,5 m/s", 1.2f, 4.5f, 6.6f, 0.0f, 0.0f},  {"arranca de 0 a 6 m/s", 0.0f, 6.0f, 7.5f, 0.0f, 0.0f},
      {"arranca de 2 a 7 m/s", 2.0f, 7.0f, 5.0f, 0.0f, 0.0f},      {"arranca de lado, 0,6 rad", 1.0f, 5.0f, 6.0f, 0.6f, 0.0f},
      {"arranca virando", 1.0f, 5.0f, 6.0f, 0.3f, 2.0f},           {"aperta o passo", 1.2f, 2.4f, 2.0f, 0.0f, 0.0f},
      {"anda a 1,9 m/s", 1.9f, 1.9f, 0.0f, 0.0f, 0.0f},            {"anda a 2,2 m/s", 2.2f, 2.2f, 0.0f, 0.0f, 0.0f},
      {"anda a 2,5 m/s", 2.5f, 2.5f, 0.0f, 0.0f, 0.0f},            {"anda a 2,2 m/s, 0,5 rad", 2.2f, 2.2f, 0.0f, 0.5f, 0.0f},
      {"de lado a 2 m/s", 2.0f, 2.0f, 0.0f, 1.45f, 0.0f},          {"de costas a 2,2 m/s", 2.2f, 2.2f, 0.0f, 3.0f, 0.0f},
      {"corre a 5 m/s", 5.0f, 5.0f, 0.0f, 0.0f, 0.0f},
  };
  for (const Case& c : kCases) {
    // (from different moments of the stride)
    float heel = 0.0f, drop = 0.0f, jolt = 0.0f, lowest = 1.0f;
    int trembles = 0;
    for (int run = 0; run < 12; ++run) {
      const float hs = run % 3 == 0 ? 0.92f : run % 3 == 1 ? 1.0f : 1.1f, sets = 1.4f + 0.087f * static_cast<float>(run);
      FigureStyle st;
      st.seed = 7, st.heightScale = hs;
      match::Body b;
      b.height = 1.8f * hs;
      AnimState s;
      Pose pose;
      std::array<bool, 2> down{};
      std::array<float, 2> pitch{}, went{};
      float pelvis = 0.0f, moved = 0.0f;
      bool on = false;
      for (int f = 0; f < 240; ++f) {
        const float t = f * kDt, v = std::min(c.to, c.from + c.accel * std::max(0.0f, t - sets));
        b.turn = c.turn * std::clamp((t - sets) / 0.3f, 0.0f, 1.0f);
        b.facing += b.turn * kDt;
        b.vel = {v * std::cos(b.facing + c.off), v * std::sin(b.facing + c.off)};
        b.pos = {b.pos.x + b.vel.x * kDt, b.pos.y + b.vel.y * kDt};
        PlayerModel::computePose(b, st, t, kDt, s, pose);
        const gait::Plan& p = s.plan;
        if (on && p.stepping && t > 0.8f) {
          for (size_t i = 0; i < 2; ++i) {
            const float d = p.planted[i] && down[i] ? p.pitch[i] - pitch[i] : 0.0f;
            heel = std::max(heel, std::fabs(d));
            trembles += d * went[i] < 0.0f && std::min(std::fabs(d), std::fabs(went[i])) > 0.05f;
            went[i] = d;
          }
          const float d = p.pelvis - pelvis;
          drop = std::max(drop, std::fabs(d)), jolt = std::max(jolt, std::fabs(d - moved));
          trembles += d * moved < 0.0f && std::min(std::fabs(d), std::fabs(moved)) > 0.01f;
          moved = d;
          lowest = std::min(lowest, p.pelvis);
        } else {
          moved = 0.0f, went = {};
        }
        on = p.stepping, down = p.planted, pitch = p.pitch, pelvis = p.pelvis;
      }
    }
    std::printf("    %-26s calcanhar até %.2f rad num quadro; quadril até %.3f m num quadro (tranco %.3f), no mínimo %+.3f m; tremidas %d\n", c.name, heel, drop, jolt,
                lowest, trembles);
    // (the faster he runs the less time the foot has to roll over the toes:
    // sprinters turn it at some 1100 degrees a second)
    CHECK(heel < 0.25f * std::max(1.0f, c.to / 4.8f));
    CHECK(drop < 0.035f);
    CHECK(jolt < 0.03f);
    CHECK_EQ(trembles, 0);
  }
}

TEST_CASE("animação: apitar, apontar, acenar ou reclamar correndo não prende os pés nem joga a cabeça") {
  // The same run with and without something done with the arms in it: the
  // legs are the gait's all the while, and the head, turned to the ball, goes
  // from one look to the other without a jerk.
  using match::Act;
  using match::Gesture;
  struct Does {
    const char* name;
    Act act;
    Gesture gesture;
    float dur;
  };
  const Does all[] = {{"apito", Act::Whistle, Gesture::Point, 0.6f},   {"sinal", Act::Signal, Gesture::Point, 1.2f},
                      {"cartão", Act::Card, Gesture::Point, 1.2f},      {"aponta", Act::Celebrate, Gesture::Point, 1.4f},
                      {"braços para o alto", Act::Celebrate, Gesture::ArmsUp, 1.4f}, {"reclama", Act::React, Gesture::Protest, 1.5f},
                      {"dispensa", Act::React, Gesture::WaveOff, 1.2f}, {"pede calma", Act::React, Gesture::Calm, 1.2f}};
  FigureStyle st;
  auto headYaw = [](const Pose& p) {
    const Matrix m = MatrixMultiply(p.skin[kHead], p.model);
    const Vector3 f = Vector3Subtract(Vector3Transform({0.0f, 0.0f, 1.0f}, m), Vector3Transform({0.0f, 0.0f, 0.0f}, m));
    return std::atan2(f.x, f.z);
  };
  for (const float v : {1.6f, 5.0f, 7.2f}) {
    float feet = 0.0f, knees = 0.0f, head = 0.0f;
    std::string feetAt, kneesAt, headAt;
    for (const Does& d : all)
      for (int start = 60; start < 90; start += 5) {
        match::Body b;
        b.facing = 0.0f;
        b.lookTurn = 1.0f;
        AnimState with, without;
        Pose p, q;
        float last = 0.0f, rate = 0.0f;
        const int over = start + static_cast<int>(d.dur / kDt);
        for (int k = 0; k < over + 30; ++k) {
          b.pos.x += v * kDt;
          b.vel = {v, 0.0f};
          match::Body c = b;
          if (k >= start && k < over) {
            b.act = d.act, b.actDur = d.dur, b.actTime = static_cast<float>(k - start) * kDt;
            b.actParam = d.act == Act::Card ? 1.0f : match::gestureParam(d.gesture);
            b.actDir = {1.0f, 0.0f};
          } else {
            b.act = Act::None, b.actTime = 0.0f;
          }
          c.act = Act::None, c.actTime = 0.0f;
          const float t = static_cast<float>(k) * kDt;
          PlayerModel::computePose(b, st, t, kDt, with, p);
          PlayerModel::computePose(c, st, t, kDt, without, q);
          const float yaw = headYaw(p), r = std::remainder(yaw - last, 2.0f * PI);
          if (k >= start) {
            const std::string at = std::string(d.name) + " aos " + std::to_string(k - start) + " quadros";
            for (int foot = 0; foot < 2; ++foot) {
              const float df = Vector3Distance(ankleOf(p, foot), ankleOf(q, foot));
              if (df > feet) feet = df, feetAt = at;
              const int shin = foot == 0 ? kShinL : kShinR;
              const Vector3 j = restJoint(shin);
              const float dk = Vector3Distance(Vector3Transform(Vector3Transform(j, p.skin[shin]), p.model), Vector3Transform(Vector3Transform(j, q.skin[shin]), q.model));
              if (dk > knees) knees = dk, kneesAt = at;
            }
            if (std::fabs(r - rate) > head) head = std::fabs(r - rate), headAt = at;
          }
          last = yaw, rate = r;
        }
      }
    std::printf("    %.1f m/s: pés a até %.3f m de onde estariam (%s), joelhos %.3f (%s), tranco da cabeça %.3f rad (%s)\n", v, feet, feetAt.c_str(), knees,
                kneesAt.c_str(), head, headAt.c_str());
    CHECK(feet < 0.005f);
    CHECK(knees < 0.01f);
    CHECK(head < 0.06f);
  }
}
