// A player knocked off his feet (stage 3, §8.3 and §8.4): the physics of the
// fall (render/Ragdoll) and the match around it.
//  - The way he goes down follows the contact: tripped while running, onto
//    his front ahead of where he was; shoved in the chest, onto his back;
//    from the side, to that side.
//  - Nothing goes into the grass, nor into a player standing near; the joints
//    keep within a human range; the values stay finite and the body comes to
//    rest lying on the grass.
//  - The same fall gives the same bones however the frames go (and going back
//    in time starts it again).
//  - The match gives the contact: the heavier pushes more, the firmer and the
//    heavier give way less, within bounds; the physiques it estimates are
//    those of footballers.
//  - In a match: fouled, the player falls by the physics where the match has
//    him, then gets up from how the fall left him (on his front or his back)
//    without going into the grass and without a jump of the body.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "TestFigure.hpp"
#include "TestFramework.hpp"
#include "TestWindow.hpp"
#include "controls/Bindings.hpp"
#include "core/Strings.hpp"
#include "leagues/Database.hpp"
#include "match/Match.hpp"
#include "match/MatchAccess.hpp"
#include "match/TeamSheetBuilder.hpp"
#include "matchday/MatchSession.hpp"
#include "raymath.h"
#include "render/PlayerModel.hpp"
#include "render/PreviewStage.hpp"
#include "render/Ragdoll.hpp"

using namespace rsf;
using namespace rsf::render;
namespace rd = rsf::render::ragdoll;
using match::Act;

namespace {

constexpr float kFrame = 1.0f / 60.0f;

// The rest skeleton standing on the grass (figure units, facing +Z), turned
// by `turn` about the origin.
rd::Start standing(Matrix turn = MatrixIdentity()) {
  rd::Start st;
  for (int i = 0; i < rd::kParts; ++i) {
    Vector3 j = restJoint(i);
    st.bones[static_cast<size_t>(i)] = MatrixMultiply(MatrixTranslate(j.x, j.y, j.z), turn);
  }
  return st;
}

// The rest skeleton with some of its joints turned (rad about x, y and z).
rd::Start posed(std::initializer_list<std::pair<int, Vector3>> joints) {
  static constexpr int kOn[rd::kParts] = {-1,      kPelvis, kSpine,  kSpine, kUpperArmL, kSpine, kUpperArmR,
                                          kPelvis, kThighL, kShinL, kPelvis, kThighR,    kShinR};
  rd::Start st;
  for (int i = 0; i < rd::kParts; ++i) {
    const int on = kOn[i];
    Vector3 j = restJoint(i), r{};
    if (on >= 0) j = Vector3Subtract(j, restJoint(on));
    for (const auto& [bone, turn] : joints)
      if (bone == i) r = turn;
    const Matrix own = MatrixMultiply(MatrixRotateXYZ(r), MatrixTranslate(j.x, j.y, j.z));
    st.bones[static_cast<size_t>(i)] = on < 0 ? own : MatrixMultiply(own, st.bones[static_cast<size_t>(on)]);
  }
  return st;
}

bool finite(const Matrix& m) {
  float16 f = MatrixToFloatV(m);
  for (float v : f.v)
    if (!std::isfinite(v)) return false;
  return true;
}

float maxDiff(const Matrix& a, const Matrix& b) {
  float16 x = MatrixToFloatV(a), y = MatrixToFloatV(b);
  float d = 0.0f;
  for (int k = 0; k < 16; ++k) d = std::max(d, std::fabs(x.v[k] - y.v[k]));
  return d;
}

// The spheres of the body where the bones put them (frame of the fall).
template <class F>
void eachSphere(const rd::State& s, const std::array<Matrix, rd::kParts>& w, F f) {
  for (int i = 0; i < rd::kParts; ++i) {
    const rd::PartDef& d = s.def[static_cast<size_t>(i)];
    for (int k = 0; k < d.sphereCount; ++k)
      f(i, Vector3Transform(d.spheres[static_cast<size_t>(k)].c, w[static_cast<size_t>(i)]), d.spheres[static_cast<size_t>(k)].r);
  }
}

struct FallRun {
  bool finite = true;
  float deepest = 0.0f;     // most a sphere went into the grass (figure units)
  float worstJoint = 0.0f;  // most a joint went past its range (rad)
  float intoPeople = 0.0f;  // most a sphere went into a standing player
  Vector3 com0{}, com{};    // centre of mass at the start and at the end
  bool onBack = false;
  float restAt = -1.0f;  // when the body came to rest (s; < 0 never)
  float landed = -1.0f;
  float pelvisY = 0.0f, headY = 0.0f;  // over the grass at the end
  float thrownUp = 0.0f;  // fastest the hips, the waist or the neck went up once he was down (figure units / s)
};

FallRun runFall(const rd::Start& st, float seconds, const std::vector<rd::Obstacle>& people = {}) {
  rd::State s;
  for (size_t k = 0; k < people.size() && k < static_cast<size_t>(rd::kMaxObstacles); ++k) s.obstacles[k] = people[k];
  s.obstacleCount = static_cast<int>(std::min<size_t>(people.size(), rd::kMaxObstacles));
  rd::begin(s, st);
  FallRun r;
  r.com0 = rd::centreOfMass(s);
  std::array<Matrix, rd::kParts> w;
  std::array<float, 3> was{};
  const int frames = static_cast<int>(std::lround(seconds / kFrame));
  for (int f = 1; f <= frames; ++f) {
    const float t = static_cast<float>(f) * kFrame;
    rd::advance(s, t);
    rd::bones(s, t, w);
    for (const Matrix& m : w) r.finite = r.finite && finite(m);
    static_assert(kPelvis == 0 && kSpine == 1 && kHead == 2);
    for (size_t i = 0; i < was.size(); ++i) {
      if (f > 1 && s.landed >= 0.0f) r.thrownUp = std::max(r.thrownUp, (w[i].m13 - was[i]) / kFrame);
      was[i] = w[i].m13;
    }
    eachSphere(s, w, [&](int, Vector3 c, float rad) {
      for (int o = 0; o < s.obstacleCount; ++o) {
        const rd::Obstacle& ob = s.obstacles[static_cast<size_t>(o)];
        if (c.y > ob.height + rad) continue;
        r.intoPeople = std::max(r.intoPeople, ob.radius + rad - std::hypot(c.x - ob.at.x, c.z - ob.at.y));
      }
    });
    if (s.asleep && r.restAt < 0.0f) r.restAt = t;
  }
  r.deepest = s.deepest;
  r.worstJoint = s.worstJoint;
  r.com = rd::centreOfMass(s);
  r.onBack = rd::onBack(s);
  r.landed = s.landed;
  r.pelvisY = s.now[kPelvis].x.y;
  r.headY = s.now[kHead].x.y;
  return r;
}

void report(const char* what, const FallRun& r) {
  std::printf("    %s: centro de massa %+.2f %+.2f m (x, z), %s; no chão em %.2f s, parado em %.2f s; pelve %.2f m, cabeça %.2f m; "
              "no gramado até %.4f m, junta além do limite até %.3f rad\n",
              what, r.com.x - r.com0.x, r.com.z - r.com0.z, r.onBack ? "de costas" : "de bruços", r.landed, r.restAt, r.pelvisY, r.headY,
              r.deepest, r.worstJoint);
}

// a small generator of its own (the same numbers everywhere)
struct Lcg {
  uint64_t x;
  float next() {
    x = x * 6364136223846793005ULL + 1442695040888963407ULL;
    return static_cast<float>((x >> 40) & 0xFFFFFF) / static_cast<float>(0x1000000);
  }
  float in(float a, float b) { return a + (b - a) * next(); }
};

}  // namespace

TEST_CASE("ragdoll: a queda começa exatamente na pose em que o corpo estava (ossos girados em qualquer sentido)") {
  const Matrix turns[] = {MatrixIdentity(),
                          MatrixRotateX(3.1f),
                          MatrixRotateY(3.1f),
                          MatrixRotateZ(3.1f),
                          MatrixMultiply(MatrixRotateZ(0.7f), MatrixMultiply(MatrixRotateX(-1.2f), MatrixRotateY(2.4f))),
                          MatrixRotate(Vector3Normalize({0.3f, 0.9f, -0.4f}), 2.9f)};
  float worst = 0.0f;
  for (const Matrix& turn : turns) {
    rd::Start st = standing(turn);
    // each bone turned in its own frame as well (a pose, not only a turned body)
    for (int i = 0; i < rd::kParts; ++i) {
      Matrix own = MatrixRotateXYZ({0.2f * static_cast<float>(i), -0.13f * static_cast<float>(i), 0.07f * static_cast<float>(i)});
      st.bones[static_cast<size_t>(i)] = MatrixMultiply(own, st.bones[static_cast<size_t>(i)]);
    }
    rd::State s;
    rd::begin(s, st);
    std::array<Matrix, rd::kParts> w;
    rd::bones(s, 0.0f, w);
    for (int i = 0; i < rd::kParts; ++i) worst = std::max(worst, maxDiff(w[static_cast<size_t>(i)], st.bones[static_cast<size_t>(i)]));
  }
  std::printf("    maior diferença entre os ossos dados e os da física no início: %.2e\n", worst);
  CHECK(worst < 2e-4f);
}

// The run of the match crosses the legs closer than flesh allows, and bends a
// joint past what the body of the fall has: that is no contact, and throws
// nobody. (Nothing touches these bodies: whatever moves, the pose moved.)
TEST_CASE("ragdoll: pernas cruzadas e juntas no fim do curso na hora do contato voltam aos poucos, sem lançar ninguém") {
  struct Case {
    const char* name;
    rd::Start start;
  };
  const Case cases[] = {
      {"de pé", posed({})},
      {"coxas uma na outra", posed({{kThighL, {-0.1f, 0.0f, -0.24f}}, {kThighR, {0.1f, 0.0f, 0.24f}}})},
      {"pernas cruzadas, joelho dobrado", posed({{kThighL, {-0.5f, 0.0f, -0.3f}}, {kShinL, {0.9f, 0.0f, 0.0f}}, {kThighR, {-0.3f, 0.0f, 0.25f}}, {kShinR, {0.5f, 0.0f, 0.0f}}})},
      {"coxa atrás do curso", posed({{kThighL, {0.80f, 0.0f, 0.0f}}, {kShinL, {0.6f, 0.0f, 0.0f}}})},
      {"coxa no peito", posed({{kThighR, {-2.4f, 0.8f, 0.0f}}, {kShinR, {2.0f, 0.0f, 0.0f}}})},
      {"cabeça virada para trás", posed({{kHead, {0.0f, 1.5f, 0.0f}}})},
  };
  float upright = 0.0f;
  for (const Case& c : cases) {
    rd::Start st = c.start;
    st.vel = {3.8f, 0.0f, 0.0f};
    st.push = {0.0f, 0.0f, 0.0f};
    rd::State s;
    rd::begin(s, st);
    std::array<Matrix, rd::kParts> w, was = st.bones;
    float fastest = 0.0f, later = 0.0f;
    int bone = 0;
    for (int f = 1; f <= 18; ++f) {
      const float t = static_cast<float>(f) * kFrame;
      rd::advance(s, t);
      rd::bones(s, t, w);
      for (size_t i = 0; i < w.size(); ++i) {
        const Vector3 v = Vector3Scale(Vector3Subtract({w[i].m12, w[i].m13, w[i].m14}, {was[i].m12, was[i].m13, was[i].m14}), 1.0f / kFrame);
        const float gone = Vector3Length(Vector3Subtract(v, st.vel));
        if (f <= 3 && gone > fastest) fastest = gone, bone = static_cast<int>(i);
        if (f > 3) later = std::max(later, gone);
      }
      was = w;
    }
    if (upright == 0.0f) upright = fastest;
    std::printf("    %s: nos três primeiros quadros nada anda a mais de %.2f m/s (osso %d); depois, %.2f m/s\n", c.name, fastest, bone, later);
    CHECK(fastest < upright + 2.0f);
  }
}

TEST_CASE("ragdoll: derrubado correndo cai de bruços à frente; empurrado no peito, de costas; de lado, para o lado") {
  {
    rd::Start st = standing();
    st.vel = {0.0f, 0.0f, 6.0f};
    st.push = {0.0f, 0.0f, 1.2f};
    st.pushHeight = 0.08f;  // the legs taken from behind
    FallRun r = runFall(st, 4.0f);
    report("rasteira correndo a 6 m/s", r);
    CHECK(r.finite);
    CHECK(!r.onBack);
    CHECK(r.com.z - r.com0.z > 0.8f);
    CHECK(std::fabs(r.com.x - r.com0.x) < 0.5f);
  }
  {
    rd::Start st = standing();
    st.push = {0.0f, 0.0f, -2.5f};
    st.pushHeight = 0.85f;  // in the chest, from the front
    FallRun r = runFall(st, 4.0f);
    report("empurrão de frente no peito", r);
    CHECK(r.finite);
    CHECK(r.onBack);
    CHECK(r.com.z - r.com0.z < -0.3f);
  }
  for (float side : {1.0f, -1.0f}) {
    rd::Start st = standing();
    st.push = {2.5f * side, 0.0f, 0.0f};
    st.pushHeight = 0.6f;
    FallRun r = runFall(st, 4.0f);
    report(side > 0 ? "empurrão para a esquerda dele" : "empurrão para a direita dele", r);
    CHECK(r.finite);
    CHECK((r.com.x - r.com0.x) * side > 0.3f);
  }
}

TEST_CASE("ragdoll: em quedas de todo tipo nada entra no gramado, as juntas ficam no limite humano e o corpo para deitado") {
  Lcg g{0x5eed};
  int cases = 0, finiteCases = 0, rested = 0, lying = 0;
  float deepest = 0.0f, worstJoint = 0.0f, latest = 0.0f, highest = 0.0f, thrown = 0.0f;
  for (int c = 0; c < 160; ++c) {
    rd::Start st = standing(MatrixRotateY(g.in(-3.1f, 3.1f)));
    const float hs = g.in(0.92f, 1.08f);
    float va = g.in(-3.14f, 3.14f), vs = g.in(0.0f, 8.0f) / hs;
    float pa = g.in(-3.14f, 3.14f), ps = g.in(0.3f, 4.5f) / hs;
    st.vel = {vs * std::sin(va), 0.0f, vs * std::cos(va)};
    st.push = {ps * std::sin(pa), 0.0f, ps * std::cos(pa)};
    st.pushHeight = g.next();
    st.spin = g.in(-3.0f, 3.0f);
    st.mass = g.in(55.0f, 100.0f);
    st.firm = g.next();
    st.shoulders = g.in(0.92f, 1.09f), st.trunk = g.in(0.96f, 1.04f), st.arms = g.in(0.96f, 1.04f), st.head = g.in(0.97f, 1.04f);
    st.heightScale = hs;
    FallRun r = runFall(st, 4.5f);
    ++cases;
    finiteCases += r.finite ? 1 : 0;
    deepest = std::max(deepest, r.deepest);
    worstJoint = std::max(worstJoint, r.worstJoint);
    thrown = std::max(thrown, r.thrownUp * hs);
    if (r.restAt > 0.0f) {
      ++rested;
      latest = std::max(latest, r.restAt);
    }
    bool down = r.pelvisY < 0.35f && r.headY < 0.45f;
    lying += down ? 1 : 0;
    highest = std::max(highest, r.headY);
    if (!down || r.restAt < 0.0f)
      std::printf("    caso %d: %.1f m/s, empurrão %.1f m/s a %.2f da altura: pelve %.2f, cabeça %.2f, parado em %.2f s\n", c, vs * hs, ps * hs,
                  st.pushHeight, r.pelvisY, r.headY, r.restAt);
  }
  std::printf("    %d quedas: %d com valores finitos, %d paradas (a última em %.2f s), %d deitadas (cabeça até %.2f); "
              "no gramado até %.4f, junta além do limite até %.3f rad; depois de tocar o chão o tronco sobe a no máximo %.2f m/s\n",
              cases, finiteCases, rested, latest, lying, highest, deepest, worstJoint, thrown);
  CHECK_EQ(finiteCases, cases);
  CHECK(deepest < 0.006f);
  // (at a hard landing a limb caught between the trunk and the grass can be
  // past its range for a few hundredths of a second: the grass has the last
  // word, and no more than about 9 degrees)
  CHECK(worstJoint < 0.15f);
  CHECK_EQ(rested, cases);
  CHECK(latest < 4.0f);
  CHECK_EQ(lying, cases);
  // (flesh does not bounce: one end of him may swing up as the other comes
  // down, but the grass does not throw him back)
  CHECK(thrown < 3.5f);
}

TEST_CASE("ragdoll: a mesma queda dá os mesmos ossos em qualquer ritmo de quadros, e voltar no tempo a recomeça") {
  rd::Start st = standing(MatrixRotateY(0.6f));
  st.vel = {1.5f, 0.0f, 5.0f};
  st.push = {-1.0f, 0.0f, 1.5f};
  st.pushHeight = 0.2f;
  st.spin = 1.2f;
  st.mass = 82.0f;
  st.firm = 0.7f;
  rd::State a, b, c;
  rd::begin(a, st);
  rd::begin(b, st);
  rd::begin(c, st);
  const float end = 1.5f;
  for (int f = 1; f <= 90; ++f) rd::advance(a, std::min(end, static_cast<float>(f) * kFrame));
  rd::advance(a, end);
  const float gaps[] = {1.0f / 37.0f, 1.0f / 90.0f, 1.0f / 24.0f, 1.0f / 144.0f, 1.0f / 50.0f};
  float t = 0.0f;
  for (int k = 0; t < end; ++k) {
    t = std::min(end, t + gaps[k % 5]);
    rd::advance(b, t);
  }
  rd::advance(c, end);
  std::array<Matrix, rd::kParts> wa, wb, wc;
  rd::bones(a, end, wa);
  rd::bones(b, end, wb);
  rd::bones(c, end, wc);
  float d1 = 0.0f, d2 = 0.0f;
  for (int i = 0; i < rd::kParts; ++i) {
    d1 = std::max(d1, maxDiff(wa[static_cast<size_t>(i)], wb[static_cast<size_t>(i)]));
    d2 = std::max(d2, maxDiff(wa[static_cast<size_t>(i)], wc[static_cast<size_t>(i)]));
  }
  // back in time: from the beginning again
  rd::advance(a, 0.7f);
  rd::State fresh;
  rd::begin(fresh, st);
  rd::advance(fresh, 0.7f);
  std::array<Matrix, rd::kParts> w1, w2;
  rd::bones(a, 0.7f, w1);
  rd::bones(fresh, 0.7f, w2);
  float d3 = 0.0f;
  for (int i = 0; i < rd::kParts; ++i) d3 = std::max(d3, maxDiff(w1[static_cast<size_t>(i)], w2[static_cast<size_t>(i)]));
  std::printf("    a 60 quadros/s contra quadros irregulares: %.2e; contra um passo só: %.2e; voltando a 0,7 s: %.2e\n", d1, d2, d3);
  CHECK(d1 == 0.0f);
  CHECK(d2 == 0.0f);
  CHECK(d3 == 0.0f);
}

TEST_CASE("ragdoll: quem cai não atravessa um jogador de pé ao lado") {
  float worst = 0.0f;
  for (float x : {-0.25f, 0.0f, 0.3f}) {
    rd::Start st = standing();
    st.vel = {0.0f, 0.0f, 5.0f};
    st.push = {0.0f, 0.0f, 1.5f};
    st.pushHeight = 0.1f;
    rd::Obstacle o;
    o.at = {x, 0.9f};
    FallRun r = runFall(st, 3.0f, {o});
    std::printf("    jogador de pé 0,9 m à frente (%+.2f m de lado): entra nele até %.4f m; centro de massa %+.2f %+.2f m\n", x, r.intoPeople,
                r.com.x - r.com0.x, r.com.z - r.com0.z);
    worst = std::max(worst, r.intoPeople);
    CHECK(r.finite);
  }
  CHECK(worst < 0.005f);
}

// People around him wherever they may be — against him as he goes down,
// standing over him, running across him — and however few frames a second
// there are: they nudge him, they never throw him. (Against the same fall
// with nobody near.)
TEST_CASE("ragdoll: gente em volta, parada ou correndo por cima dele, nunca arremessa quem caiu") {
  Lcg rng{0x5EEDFACE};
  int finite = 0, falls = 0;
  float alone = 0.0f, among = 0.0f, faster = -1e9f, bodyFaster = -1e9f, further = -1e9f, deepest = 0.0f, worstJoint = 0.0f;
  for (int k = 0; k < 120; ++k) {
    rd::Start st = standing();
    const float dir = rng.in(-PI, PI), speed = rng.in(0.0f, 7.5f), side = rng.in(-PI, PI);
    st.vel = {speed * std::sin(dir), 0.0f, speed * std::cos(dir)};
    const float push = rng.in(0.3f, 3.5f);
    st.push = {push * std::sin(side), 0.0f, push * std::cos(side)};
    st.pushHeight = rng.in(0.0f, 1.0f);
    st.firm = rng.in(0.0f, 1.0f);
    // where each one passes nearest to him, when, and how fast he goes there
    struct Passer {
      Vector2 at, vel;
      float when;
    };
    std::vector<Passer> people(static_cast<size_t>(1 + k % 4));
    for (Passer& q : people) {
      const float a = rng.in(-PI, PI), v = k % 3 == 0 ? 0.0f : rng.in(0.0f, 9.0f), off = rng.in(0.0f, 0.9f), b = rng.in(-PI, PI);
      const float along = rng.in(0.0f, 0.8f) * speed * 0.5f;  // (somewhere along the way he goes)
      q.at = {off * std::sin(b) + along * std::sin(dir), off * std::cos(b) + along * std::cos(dir)};
      q.vel = {v * std::sin(a), v * std::cos(a)};
      q.when = rng.in(0.0f, 1.5f);
    }
    const float dt = std::array<float, 4>{1.0f / 144.0f, 1.0f / 60.0f, 1.0f / 25.0f, 1.0f / 8.0f}[static_cast<size_t>(k / 4 % 4)];
    // the fastest a part went, and the body as a whole along the grass
    struct Speeds {
      float part = 0.0f, body = 0.0f;
      Vector3 com{};
      bool ok = true;
    };
    auto run = [&](bool withPeople) {
      Speeds r;
      rd::State s;
      auto place = [&](float t) {
        s.obstacleCount = 0;
        if (!withPeople) return;
        for (const Passer& q : people) {
          rd::Obstacle o;
          o.at = {q.at.x + q.vel.x * (t - q.when), q.at.y + q.vel.y * (t - q.when)};
          o.vel = q.vel;
          s.obstacles[static_cast<size_t>(s.obstacleCount++)] = o;
        }
      };
      place(0.0f);
      rd::begin(s, st);
      for (float t = dt; t < 3.0f; t += dt) {
        place(t);
        rd::advance(s, t);
        Vector3 v{};
        float mass = 0.0f;
        for (int i = 0; i < rd::kParts; ++i) {
          const rd::Part& p = s.now[static_cast<size_t>(i)];
          const float m = 1.0f / s.def[static_cast<size_t>(i)].invMass, l = Vector3Length(p.v);
          r.ok = r.ok && std::isfinite(l);
          r.part = std::max(r.part, l);
          v = Vector3Add(v, Vector3Scale(p.v, m));
          mass += m;
        }
        r.body = std::max(r.body, std::hypot(v.x, v.z) / mass);
      }
      r.com = rd::centreOfMass(s);
      deepest = std::max(deepest, s.deepest);
      worstJoint = std::max(worstJoint, s.worstJoint);
      return r;
    };
    const Speeds a = run(false), w = run(true);
    ++falls;
    if (w.ok) ++finite;
    alone = std::max(alone, a.part);
    among = std::max(among, w.part);
    faster = std::max(faster, w.part - a.part);
    bodyFaster = std::max(bodyFaster, w.body - a.body);
    further = std::max(further, std::hypot(w.com.x, w.com.z) - std::hypot(a.com.x, a.com.z));
  }
  std::printf("    %d quedas com 1 a 4 pessoas em volta, de 144 a 8 quadros/s: %d finitas; parte mais rápida a %.1f m/s (as mesmas quedas sem ninguém: "
              "%.1f); por queda, até %+.1f m/s numa parte e %+.1f m/s no corpo; vai no máximo %+.2f m além de onde iria sozinho; no gramado até %.4f m; "
              "junta além do limite até %.3f rad\n",
              falls, finite, among, alone, faster, bodyFaster, further, deepest, worstJoint);
  CHECK_EQ(finite, falls);
  CHECK(among < alone + 2.0f);
  // (nobody gives the whole body more than a nudge: half a metre a second at
  // the contact, and what he gets turning about someone he leans on; taking
  // the overlap back at once gave it over 70)
  CHECK(bodyFaster < 1.5f);
  CHECK(further < 1.2f);  // (nor takes him along: stopped by them, he stays short of it)
  CHECK(deepest < 0.006f);
  CHECK(worstJoint < 0.2f);
}

// ---------------------------------------------------------------------------
// The match: the contact and the physique
// ---------------------------------------------------------------------------
namespace {

Database& ragDb() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("ragdoll-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  return db;
}

match::MatchConfig ragConfig(uint64_t seed) {
  Database& db = ragDb();
  const Club* h = db.club("bra-flamengo");
  const Club* a = db.club("bra-palmeiras");
  match::MatchConfig cfg;
  cfg.teams[0] = match::makeTeamSheet(db, *h, "home", autoLineup(db.squad(h->id), formationById("4-3-3"), 9));
  cfg.teams[1] = match::makeTeamSheet(db, *a, "away", autoLineup(db.squad(a->id), formationById("4-4-2"), 9));
  cfg.humanTeam = -1;
  cfg.halfMinutes = 10.0f;
  cfg.seed = seed;
  return cfg;
}

// A match in play (the computer on both sides).
struct Lab {
  match::Match m;
  explicit Lab(uint64_t seed) : m(ragConfig(seed)) {
    for (int k = 0; k < 60 * 15 && m.phase() != match::Phase::Play; ++k) m.step();
  }
  int outfield(int team, int skip = -1) const {
    for (int k = 0; k < match::kPlayersPerTeam; ++k) {
      int i = m.first(team) + k;
      if (i != skip && m.players[static_cast<size_t>(i)].active && !m.players[static_cast<size_t>(i)].keeper) return i;
    }
    return -1;
  }
};

}  // namespace

TEST_CASE("ragdoll: o contato do jogo — o mais pesado empurra mais, o mais firme e o mais pesado cedem menos, dentro de limites") {
  REQUIRE(ragDb().club("bra-flamengo") != nullptr);
  Lab lab(11);
  REQUIRE(lab.m.phase() == match::Phase::Play);
  const int vic = lab.outfield(0), off = lab.outfield(1);
  REQUIRE(vic >= 0);
  REQUIRE(off >= 0);
  auto push = [&](float offMass, float vicMass, float vicFirm, float closingSpeed) {
    match::Body& v = lab.m.players[static_cast<size_t>(vic)].body;
    match::Body& o = lab.m.players[static_cast<size_t>(off)].body;
    v.pos = {0.0f, 10.0f};
    v.vel = {0.0f, 0.0f};
    v.mass = vicMass;
    v.firm = vicFirm;
    o.pos = {-0.6f, 10.0f};
    o.vel = {closingSpeed, 0.0f};
    o.mass = offMass;
    match::MatchAccess::knock(lab.m, vic, off, 0.5f, 0.4f);
    return v.hitPush;
  };
  Vector2 base = push(75.0f, 75.0f, 0.5f, 6.0f);
  float b = Vector2Length(base);
  float heavierOff = Vector2Length(push(95.0f, 75.0f, 0.5f, 6.0f));
  float firmer = Vector2Length(push(75.0f, 75.0f, 0.9f, 6.0f));
  float heavierVic = Vector2Length(push(75.0f, 95.0f, 0.5f, 6.0f));
  float wild = Vector2Length(push(110.0f, 52.0f, 0.0f, 30.0f));
  float soft = Vector2Length(push(52.0f, 110.0f, 1.0f, 0.0f));
  std::printf("    empurrão (m/s): 75 contra 75 kg %.2f; atacante de 95 kg %.2f; vítima mais firme %.2f; vítima de 95 kg %.2f; "
              "extremos %.2f e %.2f\n",
              b, heavierOff, firmer, heavierVic, wild, soft);
  CHECK(base.x > 0.0f);  // away from the one who came in
  CHECK(heavierOff > b + 0.1f);
  CHECK(firmer < b - 0.1f);
  CHECK(heavierVic < b - 0.1f);
  CHECK(wild <= 4.5f + 1e-4f);
  CHECK(soft >= 0.3f - 1e-4f);
}

TEST_CASE("ragdoll: massa e firmeza estimadas de todos os jogadores do banco são de jogadores de futebol") {
  Database& db = ragDb();
  int n = 0, outOfRange = 0;
  double sum = 0.0;
  float lo = 1e9f, hi = 0.0f, bmiLo = 1e9f, bmiHi = 0.0f;
  for (const Club* c : db.allClubs()) {
    for (const Player& p : db.squad(c->id)) {
      match::Body b;
      match::setPhysique(b, p, match::skillsFrom(p));
      float bmi = b.mass / (b.height * b.height);
      ++n;
      sum += b.mass;
      lo = std::min(lo, b.mass);
      hi = std::max(hi, b.mass);
      bmiLo = std::min(bmiLo, bmi);
      bmiHi = std::max(bmiHi, bmi);
      if (b.mass < 52.0f || b.mass > 110.0f || b.firm < 0.0f || b.firm > 1.0f) ++outOfRange;
    }
  }
  std::printf("    %d jogadores: massa de %.1f a %.1f kg (média %.1f), IMC de %.1f a %.1f\n", n, lo, hi, n ? sum / n : 0.0, bmiLo, bmiHi);
  CHECK(n > 1000);
  CHECK_EQ(outOfRange, 0);
  CHECK(sum / n > 68.0 && sum / n < 82.0);
  CHECK(bmiLo > 18.5f);
  CHECK(bmiHi < 30.0f);
}

// ---------------------------------------------------------------------------
// The match: fouled, down by the physics and up again
// ---------------------------------------------------------------------------
namespace {

// The player of a match as he is drawn there: his own body.
FigureStyle someone(const match::Body& b, uint32_t seed) {
  rsftest::Who who;
  who.heightCm = static_cast<int>(std::lround(b.height * 100.0f));
  who.id = "queda-" + std::to_string(seed);
  FigureStyle st = rsftest::person(who);
  st.seed = seed;
  return st;
}

std::array<Vector3, kBoneCount> joints(const Pose& p) {
  std::array<Vector3, kBoneCount> j{};
  for (int i = 0; i < kBoneCount; ++i)
    j[static_cast<size_t>(i)] = Vector3Transform(Vector3Transform(restJoint(i), p.skin[static_cast<size_t>(i)]), p.model);
  return j;
}

// How much the move of a joint changed from one frame to the next, at most
// (m). In the air it is a pop of the pose; of a limb coming down on the grass
// it is the grass that stops it (`landing`: a foot at the end of a leg
// swinging down comes at up to 9 m/s, 0.15 m a frame).
struct Jolts {
  static constexpr float kAir = 0.12f, kLanding = 0.19f;  // what is allowed of each
  float air = 0.0f, landing = 0.0f;
  int airBone = -1;
  const char* airWhen = "";
  std::array<Vector3, kBoneCount> last{}, last2{};
  int frames = 0;

  void feel(const std::array<Vector3, kBoneCount>& j, bool count, const char* when) {
    for (size_t k = 0; k < j.size() && count && frames >= 2; ++k) {
      const float d = Vector3Length(Vector3Add(Vector3Subtract(j[k], Vector3Scale(last[k], 2.0f)), last2[k]));
      const bool lands = std::min(j[k].y, last[k].y) < 0.22f && last[k].y < last2[k].y - 0.01f;
      if (lands) landing = std::max(landing, d);
      else if (d > air) air = d, airBone = static_cast<int>(k), airWhen = when;
    }
    last2 = last;
    last = j;
    ++frames;
  }
};

// Where the fall began, as the renderer works it out (fall::distance).
Vector2 fallAnchor(const match::Body& b) {
  const float sp = Vector2Length(b.fallVel);
  if (sp < 1e-4f) return b.pos;
  const float d = match::fall::distance(sp, b.actTime) / sp;
  return {b.pos.x - b.fallVel.x * d, b.pos.y - b.fallVel.y * d};
}

struct KnockRun {
  bool knocked = false, fromRag = false, onBack = false, stood = false;
  int fallFrames = 0, upFrames = 0;
  float lowest = 1.0f, maxLift = 0.0f;
  Jolts jolts;
  float anchorStep = 0.0f;   // most where the fall began moved in a frame (m)
  float lieGap = 0.0f;       // lying, how far the pelvis is from where the match has him (m)
  float headUp = 0.0f;       // up again: the head over the grass (m)
};

// The victim knocked down in front of the camera of the test: the match goes
// on, his figure is posed each frame as the scene does it.
KnockRun watchFall(match::Match& m, int vic) {
  const FigureStyle st = someone(m.players[static_cast<size_t>(vic)].body, 7);
  AnimState s;
  Pose pose;
  KnockRun r;
  const rsftest::BodyPoints pts(st);
  Act lastAct = Act::None;
  Vector2 lastFrom{};
  bool haveFrom = false;
  float upEnd = -1.0f;
  float t = 10.0f;
  for (int f = 0; f < 60 * 6; ++f, t += kFrame) {
    if (f > 0) m.step();
    const match::Body& b = m.players[static_cast<size_t>(vic)].body;
    const bool knocked = match::fall::knockedDown(b);
    PlayerModel::computePose(b, st, t, kFrame, s, pose);
    std::array<Vector3, kBoneCount> j = joints(pose);
    if (knocked) {
      r.knocked = true;
      ++r.fallFrames;
      Vector2 from = fallAnchor(b);
      if (haveFrom) r.anchorStep = std::max(r.anchorStep, Vector2Distance(from, lastFrom));
      lastFrom = from;
      haveFrom = true;
      Vector3 pelvis = j[kPelvis];
      r.lieGap = std::hypot(pelvis.x - b.pos.x, pelvis.z - b.pos.y);
    }
    if (b.act == Act::GetUp && lastAct == Act::Fall) {
      r.fromRag = s.upFromRag;
      r.onBack = s.upOnBack;
    }
    if (b.act == Act::GetUp) ++r.upFrames;
    if (lastAct == Act::GetUp && b.act != Act::GetUp) upEnd = t;
    // (RAG_TRACE=1: a line a frame from the fall on, to look into a failure)
    if (std::getenv("RAG_TRACE") && r.knocked) {
      float jm = 0.0f;
      int jb = -1;
      if (r.jolts.frames >= 2)
        for (int i = 0; i < kBoneCount; ++i) {
          const size_t k = static_cast<size_t>(i);
          float d = Vector3Length(Vector3Add(Vector3Subtract(j[k], Vector3Scale(r.jolts.last[k], 2.0f)), r.jolts.last2[k]));
          if (d > jm) jm = d, jb = i;
        }
      Vector2 from = fallAnchor(b);
      int lowBone = -1;
      pts.lowest(pose, &lowBone);
      std::printf("      f %3d act %d t %.3f kn %d lift %.3f (osso %d) low %+.3f salto %.3f (osso %d) pos %+.2f %+.2f vel %+.2f %+.2f anc %+.3f %+.3f pelve %+.2f %.2f %+.2f\n",
                  f, static_cast<int>(b.act), b.actTime, knocked ? 1 : 0, pose.groundLift, lowBone, pts.lowest(pose), jm, jb, b.pos.x, b.pos.y,
                  b.vel.x, b.vel.y, from.x, from.y, j[kPelvis].x, j[kPelvis].y, j[kPelvis].z);
    }
    const bool after = r.knocked && (knocked || b.act == Act::GetUp || (upEnd > 0.0f && t < upEnd + 0.5f));
    if (after) {
      r.lowest = std::min(r.lowest, pts.lowest(pose));
      r.maxLift = std::max(r.maxLift, pose.groundLift);
    }
    // (through the fall, the get-up and the fade into the gait that follows;
    // the gait's own steps are tested with it)
    r.jolts.feel(j, after && (knocked || b.act == Act::GetUp || t < upEnd + 0.2f),
                 b.act == Act::Fall ? "caindo" : b.act == Act::GetUp ? "levantando" : "de pé");
    if (upEnd > 0.0f && t >= upEnd + 0.5f && !r.stood) {
      r.stood = true;
      r.headUp = pose.head.y;
    }
    lastAct = b.act;
    if (r.stood) break;
  }
  return r;
}

void reportKnock(const char* what, const KnockRun& r) {
  std::printf("    %s: %d quadros caindo pela física, %d levantando (%s, %s); corpo mais baixo %+.4f m (correção de chão até %.3f m); "
              "maior tranco de uma junta no ar %.3f m (%s), batendo no gramado %.3f m; início da queda andou até %.4f m num quadro; deitado a %.2f m de onde o jogo o tem; "
              "de pé, cabeça a %.2f m\n",
              what, r.fallFrames, r.upFrames, r.fromRag ? "de onde a queda o deixou" : "animação comum", r.onBack ? "de costas" : "de bruços",
              r.lowest, r.maxLift, r.jolts.air, r.jolts.airWhen, r.jolts.landing, r.anchorStep, r.lieGap, r.headUp);
}

}  // namespace

TEST_CASE("ragdoll: falta numa partida — cai pela física onde o jogo o tem e levanta de bruços ou de costas sem entrar no gramado") {
  REQUIRE(ragDb().club("bra-flamengo") != nullptr);
  // tripped from behind while running with the ball: onto his front
  {
    Lab lab(21);
    REQUIRE(lab.m.phase() == match::Phase::Play);
    const int vic = lab.outfield(0), off = lab.outfield(1);
    match::Body& v = lab.m.players[static_cast<size_t>(vic)].body;
    match::Body& o = lab.m.players[static_cast<size_t>(off)].body;
    v.pos = {0.0f, 20.0f};
    v.vel = {6.0f, 0.0f};
    v.facing = 0.0f;
    o.pos = {-0.7f, 20.0f};
    o.vel = {7.0f, 0.0f};
    o.facing = 0.0f;
    match::MatchAccess::knock(lab.m, vic, off, 0.10f, 0.9f);
    match::MatchAccess::foul(lab.m, off, vic, 0.5f);
    REQUIRE(match::fall::knockedDown(v));
    KnockRun r = watchFall(lab.m, vic);
    reportKnock("rasteira por trás correndo", r);
    CHECK(r.knocked);
    CHECK(r.fallFrames > 40);
    CHECK(r.fromRag);
    CHECK(!r.onBack);
    CHECK(r.lowest > -0.006f);
    CHECK(r.maxLift < 0.03f);
    CHECK(r.jolts.air < Jolts::kAir);
    CHECK(r.jolts.landing < Jolts::kLanding);
    CHECK(r.anchorStep < 0.02f);
    CHECK(r.lieGap < 0.7f);
    CHECK(r.stood);
    CHECK(r.headUp > 1.4f);  // (on his feet; setting off again he leans into it)
  }
  // shoved in the chest from the front, standing: onto his back
  {
    Lab lab(22);
    REQUIRE(lab.m.phase() == match::Phase::Play);
    const int vic = lab.outfield(0), off = lab.outfield(1);
    match::Body& v = lab.m.players[static_cast<size_t>(vic)].body;
    match::Body& o = lab.m.players[static_cast<size_t>(off)].body;
    v.pos = {0.0f, -20.0f};
    v.vel = {0.0f, 0.0f};
    v.facing = 0.0f;
    o.pos = {0.7f, -20.0f};
    o.vel = {-5.0f, 0.0f};
    o.facing = PI;
    match::MatchAccess::knock(lab.m, vic, off, 0.85f, 1.2f);
    match::MatchAccess::foul(lab.m, off, vic, 0.4f);
    REQUIRE(match::fall::knockedDown(v));
    KnockRun r = watchFall(lab.m, vic);
    reportKnock("empurrão de frente no peito", r);
    CHECK(r.knocked);
    CHECK(r.fromRag);
    CHECK(r.onBack);
    CHECK(r.lowest > -0.006f);
    CHECK(r.maxLift < 0.03f);
    CHECK(r.jolts.air < Jolts::kAir);
    CHECK(r.jolts.landing < Jolts::kLanding);
    CHECK(r.anchorStep < 0.02f);
    CHECK(r.lieGap < 0.7f);
    CHECK(r.stood);
    CHECK(r.headUp > 1.5f);
  }
}

// The game's own way to the screen (MatchSession: whole simulation steps, the
// frame drawn between two of them) at any frame rate, a player brought down
// twice at two ends of the pitch: his figure is where the match has him from
// the contact to his feet again, both times.
TEST_CASE("ragdoll: no jogo, de 144 a 8 quadros por segundo, a figura cai e levanta onde a partida tem o jogador, também na segunda queda") {
  REQUIRE(ragDb().club("bra-flamengo") != nullptr);
  controls::ControlMap map = controls::defaultControls();
  controls::AimInfo aim;
  for (float dt : {1.0f / 144.0f, 1.0f / 60.0f, 1.0f / 25.0f, 1.0f / 8.0f}) {
    matchday::MatchSession session(ragConfig(23));
    match::Match& m = session.match();
    for (int k = 0; k < 60 * 15 && m.phase() != match::Phase::Play; ++k) session.frame(match::kDt, true, map, aim, false);
    REQUIRE(m.phase() == match::Phase::Play);
    int vic = -1, off = -1;
    for (int k = 0; k < match::kPlayersPerTeam; ++k) {
      if (vic < 0 && !m.players[static_cast<size_t>(m.first(0) + k)].keeper) vic = m.first(0) + k;
      if (off < 0 && !m.players[static_cast<size_t>(m.first(1) + k)].keeper) off = m.first(1) + k;
    }
    const FigureStyle st = someone(m.players[static_cast<size_t>(vic)].body, 7);
    AnimState s;
    Pose pose;
    SceneFrame frame;
    float t = 10.0f;
    // (the same frame the scene poses)
    auto draw = [&] {
      session.fillFrame(frame, t);
      peopleNear(frame, vic, s);
      PlayerModel::computePose(frame.players[static_cast<size_t>(vic)], st, t, dt, s, pose);
      const Vector3 pelvis = joints(pose)[kPelvis];
      const match::Body& b = frame.players[static_cast<size_t>(vic)];
      return std::hypot(pelvis.x - b.pos.x, pelvis.z - b.pos.y);
    };
    for (float k = 0.0f; k < 0.5f; k += dt, t += dt) {
      session.frame(dt, true, map, aim, false);
      draw();
    }
    for (int fall = 0; fall < 2; ++fall) {
      // (back in play, wherever the ball is)
      for (int k = 0; k < 60 * 40 && m.phase() != match::Phase::Play; ++k) {
        session.frame(match::kDt, true, map, aim, false);
        t += match::kDt;
        draw();
      }
      REQUIRE(m.phase() == match::Phase::Play);
      const float x = fall == 0 ? -20.0f : 22.0f, y = fall == 0 ? 12.0f : -15.0f;
      match::Body& v = m.players[static_cast<size_t>(vic)].body;
      match::Body& o = m.players[static_cast<size_t>(off)].body;
      v.pos = {x, y};
      v.vel = {6.0f, 0.0f};
      v.facing = 0.0f;
      v.act = Act::None;
      o.pos = {x - 0.7f, y};
      o.vel = {7.0f, 0.0f};
      o.facing = 0.0f;
      o.act = Act::None;
      match::MatchAccess::knock(m, vic, off, 0.10f, 0.9f);
      match::MatchAccess::foul(m, off, vic, 0.5f);
      REQUIRE(match::fall::knockedDown(v));
      float falling = 0.0f, rising = 0.0f;
      int down = 0, up = 0;
      bool done = false;
      for (float k = 0.0f; k < 6.0f && !done; k += dt) {
        session.frame(dt, true, map, aim, false);
        t += dt;
        const float gap = draw();
        const Act act = frame.players[static_cast<size_t>(vic)].act;
        if (act == Act::Fall) falling = std::max(falling, gap), ++down;
        if (act == Act::GetUp) rising = std::max(rising, gap), ++up;
        done = down > 0 && act != Act::Fall && act != Act::GetUp;
      }
      std::printf("    %.0f quadros/s, queda %d: %d quadros caindo, a figura a até %.2f m do jogador; %d levantando, até %.2f m\n", 1.0f / dt, fall + 1,
                  down, falling, up, rising);
      CHECK(done);
      CHECK(down > 0);
      CHECK(up > 0);
      CHECK(falling < 0.8f);
      CHECK(rising < 0.8f);
    }
  }
}

// Every fall a match between two sides of the computer has, as its tackles
// give them: each one's figure stays where the match has him, over the grass,
// and gets up. (RSF_RAGDOLL_FALLS=1: a line for each.)
TEST_CASE("ragdoll: todas as quedas de partidas inteiras — a figura fica onde o jogo tem o jogador, sobre o gramado, e levanta") {
  REQUIRE(ragDb().club("bra-flamengo") != nullptr);
  controls::ControlMap map = controls::defaultControls();
  controls::AimInfo aim;
  int falls = 0, stood = 0, backs = 0;
  float worstGap = 0.0f, worstLying = 0.0f, lowest = 1.0f, worstLift = 0.0f, worstAir = 0.0f, worstLanding = 0.0f;
  double sumLying = 0.0;
  struct Rate {
    uint64_t seed;
    float dt;
  };
  for (const Rate& rate : {Rate{31, 1.0f / 60.0f}, Rate{32, 1.0f / 60.0f}, Rate{33, 1.0f / 20.0f}, Rate{34, 1.0f / 60.0f}, Rate{35, 1.0f / 20.0f},
                          Rate{36, 1.0f / 60.0f}}) {
    matchday::MatchSession session(ragConfig(rate.seed));
    match::Match& m = session.match();
    std::array<FigureStyle, kScenePlayers> st;
    std::vector<rsftest::BodyPoints> pts;
    std::array<AnimState, kScenePlayers> anim;
    std::array<int, kScenePlayers> seen{};
    struct Now {
      bool down = false, rising = false;
      float gap = 0.0f, lying = 0.0f, low = 1.0f, lift = 0.0f;
      int lowBone = -1;  // where and when he was lowest
      Act lowAct = Act::None;
      float lowT = 0.0f;
      Jolts jolts;
    };
    std::array<Now, kScenePlayers> now;
    for (int i = 0; i < kScenePlayers; ++i) {
      st[static_cast<size_t>(i)] = someone(m.players[static_cast<size_t>(i)].body, static_cast<uint32_t>(100 + i));
      pts.emplace_back(st[static_cast<size_t>(i)]);
      seen[static_cast<size_t>(i)] = -10;
    }
    SceneFrame frame;
    Pose pose;
    float t = 0.0f;
    for (int f = 0; t < 60.0f * 9.0f && m.phase() != match::Phase::FullTime; ++f, t += rate.dt) {
      session.frame(rate.dt, true, map, aim, false);
      session.fillFrame(frame, t);
      for (int i = 0; i < kScenePlayers; ++i) {
        const size_t k = static_cast<size_t>(i);
        const match::Body& b = frame.players[k];
        const bool ground = b.act == Act::Fall || b.act == Act::GetUp;
        // (the ones by the ball, and whoever is down: a contact comes there)
        const bool near = std::hypot(b.pos.x - frame.ball.pos.x, b.pos.y - frame.ball.pos.z) < 6.0f;
        if (!frame.active[k] || (!near && !ground && !now[k].down)) continue;
        if (seen[k] != f - 1) anim[k] = AnimState{};
        seen[k] = f;
        peopleNear(frame, i, anim[k]);
        PlayerModel::computePose(b, st[k], t, rate.dt, anim[k], pose);
        Now& n = now[k];
        const bool knocked = match::fall::knockedDown(b);
        if (knocked && !n.down) {
          n = Now{};
          n.down = true;
          ++falls;
        }
        if (!n.down) continue;
        const std::array<Vector3, kBoneCount> j = joints(pose);
        const float gap = std::hypot(j[kPelvis].x - b.pos.x, j[kPelvis].z - b.pos.y);
        n.gap = std::max(n.gap, gap);
        if (knocked) n.lying = gap;
        n.lift = std::max(n.lift, pose.groundLift);
        if (ground) {
          int bone = -1;
          const float low = pts[k].lowest(pose, &bone);
          if (low < n.low) n.low = low, n.lowBone = bone, n.lowAct = b.act, n.lowT = b.actTime;
        }
        n.jolts.feel(j, rate.dt < 0.02f && ground, b.act == Act::Fall ? "caindo" : "levantando");
        if (b.act == Act::GetUp && !n.rising) {
          n.rising = true;
          if (anim[k].upFromRag && anim[k].upOnBack) ++backs;
        }
        if (!ground) {
          // on his feet again
          ++stood;
          n.down = false;
          worstGap = std::max(worstGap, n.gap);
          worstLying = std::max(worstLying, n.lying);
          sumLying += n.lying;
          lowest = std::min(lowest, n.low);
          worstLift = std::max(worstLift, n.lift);
          worstAir = std::max(worstAir, n.jolts.air);
          worstLanding = std::max(worstLanding, n.jolts.landing);
          if (std::getenv("RSF_RAGDOLL_FALLS"))
            std::printf("      semente %d t %.2f jogador %d: até %.2f m do jogo, deitado %.2f m, mais baixo %+.4f m (osso %d, %s há %.2f s), "
                        "correção %.3f m, tranco no ar %.3f m (osso %d, %s), no gramado %.3f m\n",
                        static_cast<int>(rate.seed), t, i, n.gap, n.lying, n.low, n.lowBone, n.lowAct == Act::Fall ? "caindo" : "levantando",
                        n.lowT, n.lift, n.jolts.air, n.jolts.airBone, n.jolts.airWhen, n.jolts.landing);
        }
      }
    }
    // (one still down when the time ran out is not counted)
    for (const Now& n : now)
      if (n.down) --falls;
  }
  std::printf("    %d quedas, %d de pé de novo (%d de costas); figura a até %.2f m do jogador durante a queda, deitada a %.2f m em média (até %.2f m); "
              "corpo mais baixo %+.4f m, correção de chão até %.3f m, maior tranco de uma junta no ar %.3f m, batendo no gramado %.3f m\n",
              falls, stood, backs, worstGap, falls ? sumLying / falls : 0.0, worstLying, lowest, worstLift, worstAir, worstLanding);
  CHECK(falls >= 10);
  CHECK_EQ(stood, falls);
  CHECK(worstGap < 0.9f);
  CHECK(worstLying < 0.7f);
  CHECK(lowest > -0.006f);
  CHECK(worstLift < 0.03f);
  CHECK(worstAir < Jolts::kAir);
  CHECK(worstLanding < Jolts::kLanding);
}

// The get-up on its own (from the moment the fall's bones have been taken
// over, kRagBlend): from the front and from the back, the body lying turned
// any way from the way he will stand.
TEST_CASE("ragdoll: o levantar, de bruços ou de costas e virado para qualquer lado, não entra no gramado nem dá trancos") {
  float worstLift = 0.0f, worstPop = 0.0f, lowestHead = 9.0f;
  for (bool back : {false, true}) {
    for (float yaw : {0.0f, 1.3f, -2.4f, PI}) {
      FigureStyle st;
      st.seed = 7;
      AnimState s;
      Pose pose;
      match::Body b;
      b.act = Act::GetUp;
      b.actDur = match::fall::kGetUp;
      b.actTime = 0.30f;
      PlayerModel::computePose(b, st, 1.0f, kFrame, s, pose);
      s.upFromRag = true;
      s.upOnBack = back;
      s.upShift = {0.06f, 0.0f, -0.04f};
      s.upYaw = yaw;
      std::array<Vector3, kBoneCount> last{}, last2{};
      int n = 0;
      for (float t = 0.30f; t < b.actDur - 1e-4f; t += kFrame, ++n) {
        b.actTime = t;
        PlayerModel::computePose(b, st, 1.0f + t, kFrame, s, pose);
        std::array<Vector3, kBoneCount> j = joints(pose);
        worstLift = std::max(worstLift, pose.groundLift);
        if (n >= 2)
          for (size_t k = 0; k < j.size(); ++k)
            worstPop = std::max(worstPop, Vector3Length(Vector3Add(Vector3Subtract(j[k], Vector3Scale(last[k], 2.0f)), last2[k])));
        last2 = last;
        last = j;
      }
      lowestHead = std::min(lowestHead, pose.head.y);
    }
  }
  std::printf("    8 levantadas: correção de chão até %.3f m, maior tranco de uma junta %.3f m, cabeça no fim a %.2f m ou mais\n", worstLift,
              worstPop, lowestHead);
  // (the worst is the body turned right round, half a turn to unwind as he
  // comes up onto the knees and steps forward: about 0.08 m/frame² of a
  // knee coming up; a knee thrown round, or an arm locked straight, from
  // one frame to the next is twice that)
  CHECK(worstLift < 0.02f);
  CHECK(worstPop < 0.09f);
  CHECK(lowestHead > 1.4f);
}

// The fall and the get-up drawn (the figure and the shaders of the match),
// seen from the side, a frame every tenth of a second: every frame has the
// figure in it. RSF_RAGDOLL_OUT=<folder> saves the frames, to look at them.
TEST_CASE("ragdoll: a queda e o levantar desenhados quadro a quadro, de perto") {
  if (!rsftest::glWindow()) return;
  REQUIRE(ragDb().club("bra-flamengo") != nullptr);
  const char* out = std::getenv("RSF_RAGDOLL_OUT");
  if (out) std::filesystem::create_directories(out);
  struct Case {
    const char* name;
    uint64_t seed;
    bool trip;
  };
  for (const Case& c : {Case{"rasteira", 21, true}, Case{"empurrao", 22, false}}) {
    Lab lab(c.seed);
    REQUIRE(lab.m.phase() == match::Phase::Play);
    const int vic = lab.outfield(0), off = lab.outfield(1);
    match::Body& v = lab.m.players[static_cast<size_t>(vic)].body;
    match::Body& o = lab.m.players[static_cast<size_t>(off)].body;
    v.pos = {0.0f, c.trip ? 20.0f : -20.0f};
    v.vel = {c.trip ? 6.0f : 0.0f, 0.0f};
    v.facing = 0.0f;
    o.pos = {c.trip ? -0.7f : 0.7f, v.pos.y};
    o.vel = {c.trip ? 7.0f : -5.0f, 0.0f};
    o.facing = c.trip ? 0.0f : PI;
    match::MatchAccess::knock(lab.m, vic, off, c.trip ? 0.10f : 0.85f, c.trip ? 0.9f : 1.2f);
    match::MatchAccess::foul(lab.m, off, vic, 0.5f);
    REQUIRE(match::fall::knockedDown(v));
    render::PreviewStage stage;
    const int heightCm = static_cast<int>(std::lround(v.height * 100.0f));
    Kit kit;
    Appearance look;
    std::string warning;
    stage.setFigure(kit, look, 9, heightCm, FigureRole::Outfield, "ragdoll", rsftest::tempDir("ragdoll-frames").string(), BootSpec{}, &warning);
    REQUIRE(stage.hasFigure());
    const FigureStyle st = render::PreviewStage::figureStyle(kit, look, 9, heightCm, FigureRole::Outfield, "ragdoll");
    AnimState s;
    Pose pose;
    int frames = 0, drawn = 0, upAt = -1;
    float t = 10.0f;
    for (int f = 0; f < 60 * 6; ++f, t += kFrame) {
      if (f > 0) lab.m.step();
      const match::Body& b = lab.m.players[static_cast<size_t>(vic)].body;
      PlayerModel::computePose(b, st, t, kFrame, s, pose);
      // (down, then half a second more on his feet: the fade into the gait)
      const bool down = b.act == Act::Fall || b.act == Act::GetUp;
      if (!down && upAt < 0) upAt = f;
      if (upAt >= 0 && f > upAt + 30) break;
      if (f % 6 != 0) continue;
      // (the figure kept over the middle of the floor: the camera goes with it)
      const Vector3 pelvis = joints(pose)[kPelvis];
      Pose local = pose;
      local.model.m12 -= pelvis.x;
      local.model.m14 -= pelvis.z;
      // (from the side of the way he goes down)
      REQUIRE(stage.begin(480, 360, {0.0f, 0.55f, 0.0f}, 4.2f, 0.0f, 12.0f, Color{150, 190, 230, 255}, Color{200, 220, 240, 255}));
      stage.drawFloor(6.0f, Color{70, 140, 60, 255});
      stage.drawPose(local);
      stage.end();
      Image img = LoadImageFromTexture(stage.texture());
      ImageFlipVertical(&img);
      ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
      // the figure: what is neither the sky nor the grass of the floor
      int figure = 0;
      const Color* px = static_cast<const Color*>(img.data);
      for (int k = 0; k < img.width * img.height; ++k) {
        const Color q = px[k];
        const bool sky = q.b > q.r + 25 && q.b > 180;
        const bool grass = q.g > q.r + 30 && q.g > q.b + 30;
        if (!sky && !grass) ++figure;
      }
      ++frames;
      if (figure > img.width * img.height / 200) ++drawn;
      if (out) ExportImage(img, (std::string(out) + str::fmt("/%s-%03d.png", c.name, f)).c_str());
      UnloadImage(img);
    }
    std::printf("    %s: %d quadros desenhados de %d, com o jogador neles\n", c.name, drawn, frames);
    CHECK(frames > 20);
    CHECK(drawn == frames);
  }
}
