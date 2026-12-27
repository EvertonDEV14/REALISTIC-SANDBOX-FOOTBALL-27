// The captured movement (render/Motion: real people walking and running, from
// two archives under CC BY 4.0): that the file is whole and what comes out of
// it is a person's, that the figure shows it with the feet still on the grass,
// and that nobody needs it to walk.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <deque>
#include <string>
#include <vector>

#include "TestFigure.hpp"
#include "TestFramework.hpp"
#include "core/Paths.hpp"
#include "match/MatchPlayer.hpp"
#include "raymath.h"
#include "render/Gait.hpp"
#include "render/Motion.hpp"
#include "render/PlayerModel.hpp"

using namespace rsf;
using namespace rsf::render;

namespace {

constexpr float kDt = 1.0f / 60.0f;

// Every angle of a moment of a stride, by name.
struct Angle {
  const char* name;
  float at;
};
std::vector<Angle> anglesOf(const motion::Upper& u) {
  return {{"bacia x", u.pelvis.x}, {"bacia y", u.pelvis.y}, {"bacia z", u.pelvis.z}, {"tronco x", u.spine.x}, {"tronco y", u.spine.y}, {"tronco z", u.spine.z},
          {"ombro E x", u.shL.x},  {"ombro E y", u.shL.y},  {"ombro E z", u.shL.z},  {"ombro D x", u.shR.x},  {"ombro D y", u.shR.y},  {"ombro D z", u.shR.z},
          {"cotovelo E", u.elL},   {"cotovelo D", u.elR}};
}

motion::Stride strideAt(uint32_t seed, float speed, float onward = 1.0f) {
  return motion::strideOf(motion::wayOf(seed), speed, gait::runAmount(speed), onward, gait::duty(speed));
}

struct Span {
  float lo = 1e9f, hi = -1e9f, sum = 0.0f;
  int n = 0;
  void add(float v) { lo = std::min(lo, v), hi = std::max(hi, v), sum += v, ++n; }
  float mean() const { return n > 0 ? sum / static_cast<float>(n) : 0.0f; }
  float wide() const { return hi - lo; }
};

// Somebody who goes along by himself.
struct Walker {
  FigureStyle st;
  match::Body b;
  AnimState s;
  Pose pose;
  float t = 0.0f;

  explicit Walker(FigureStyle style) : st(std::move(style)) { b.height = 1.8f * st.heightScale; }
  explicit Walker(uint32_t seed) { st.seed = seed; }
  void step(float speed) { goes(speed, b.facing, b.facing); }
  // goes one way (rad) and looks another
  void goes(float speed, float way, float facing) {
    b.turn = t > 0.0f ? std::remainder(facing - b.facing, 2.0f * PI) / kDt : 0.0f, b.facing = facing;
    b.vel = {speed * std::cos(way), speed * std::sin(way)};
    b.pos = {b.pos.x + b.vel.x * kDt, b.pos.y + b.vel.y * kDt};
    if (b.act != match::Act::None && (b.actTime += kDt) >= b.actDur) b.act = match::Act::None;
    PlayerModel::computePose(b, st, t, kDt, s, pose);
    t += kDt;
  }
  void bowsHead(float seconds) {
    b.act = match::Act::React, b.actTime = 0.0f, b.actDur = seconds, b.actParam = match::gestureParam(match::Gesture::HeadDown);
  }
  Vector3 at(int bone, Vector3 v) const { return Vector3Transform(Vector3Transform(v, pose.skin[static_cast<size_t>(bone)]), pose.model); }
  // the elbows, the wrists, the base of the neck and the top of the head,
  // against where he is
  std::array<Vector3, 6> joints() const {
    std::array<Vector3, 6> j{at(kForearmL, {0.205f, 1.155f, 0.0f}), at(kForearmR, {-0.205f, 1.155f, 0.0f}), at(kForearmL, {0.21f, 0.885f, 0.0f}),
                             at(kForearmR, {-0.21f, 0.885f, 0.0f}), at(kSpine, {0.0f, 1.49f, 0.0f}),        at(kHead, {0.0f, 1.78f, 0.0f})};
    for (Vector3& p : j) p.x -= b.pos.x, p.z -= b.pos.y;
    return j;
  }
  float elbow(bool left) const {
    const float side = left ? 1.0f : -1.0f;
    const int upper = left ? kUpperArmL : kUpperArmR, fore = left ? kForearmL : kForearmR;
    const Vector3 e = at(fore, {side * 0.205f, 1.155f, 0.0f});
    return Vector3Angle(Vector3Subtract(e, at(upper, {side * 0.19f, 1.43f, 0.0f})), Vector3Subtract(at(fore, {side * 0.21f, 0.885f, 0.0f}), e));
  }
};

// The worst jolt of a joint (how far it is from where it was going, m).
struct Jolt {
  std::deque<std::array<Vector3, 6>> last;
  float worst = 0.0f;
  int joint = -1;
  float when = 0.0f;
  void feel(const Walker& w) {
    last.push_back(w.joints());
    if (last.size() < 3) return;
    if (last.size() > 3) last.pop_front();
    for (size_t k = 0; k < 6; ++k) {
      const float d = Vector3Length(Vector3Add(Vector3Subtract(last[2][k], Vector3Scale(last[1][k], 2.0f)), last[0][k]));
      if (d > worst) worst = d, joint = static_cast<int>(k), when = w.t;
    }
  }
};
const char* const kJoint[] = {"cotovelo E", "cotovelo D", "punho E", "punho D", "pescoço", "cabeça"};

constexpr float kSpeeds[] = {0.5f, 0.9f, 1.3f, 1.7f, 2.1f, 2.6f, 3.3f, 4.2f, 5.5f, 7.0f, 8.5f, 9.5f};

}  // namespace

TEST_CASE("movimento capturado: o arquivo vem inteiro, toda passada fecha sem saltos e nenhuma junta passa do alcance de uma pessoa") {
  REQUIRE(motion::ready());
  int opened = 0, uneven = 0, far = 0, fast = 0;
  float worstTurn = 0.0f;
  std::string what;
  for (uint32_t k = 1; k <= 60; ++k)
    for (const float speed : kSpeeds)
      for (const float onward : {1.0f, 0.4f, 0.0f, -1.0f}) {
        const uint32_t seed = k * 7919u;
        const motion::Stride s = strideAt(seed, speed, onward);
        // (how long a stride takes: gait::duty of it on the ground; the
        // quickest there is, 0.45 s, for every one of them)
        constexpr int kParts = 48;
        constexpr float kQuickest = 0.45f;
        const std::vector<Angle> first = anglesOf(s.at(0.0f)), end = anglesOf(s.at(1.0f));
        std::vector<Angle> before = first;
        for (size_t i = 0; i < first.size(); ++i) opened += std::fabs(first[i].at - end[i].at) > 1e-4f;
        for (int p = 1; p <= kParts; ++p) {
          const float phase = static_cast<float>(p) / kParts;
          const motion::Upper u = s.at(phase), half = s.at(phase + 0.5f);
          uneven += std::fabs(u.elL - half.elR) + Vector3Distance(u.shL, half.shR) + std::fabs(u.pelvis.y + half.pelvis.y) + std::fabs(u.spine.x - half.spine.x) > 1e-3f;
          const std::vector<Angle> now = anglesOf(u);
          for (size_t i = 0; i < now.size(); ++i) {
            const float turn = std::fabs(now[i].at - before[i].at) * kParts / kQuickest;
            if (turn > worstTurn) worstTurn = turn, what = std::string(now[i].name) + " a " + std::to_string(speed);
            fast += turn > 22.0f;
            far += !std::isfinite(now[i].at);
          }
          far += std::fabs(u.pelvis.x) > 0.5f || std::fabs(u.pelvis.y) > 0.4f || std::fabs(u.pelvis.z) > 0.3f;
          far += std::fabs(u.spine.x) > 0.5f || std::fabs(u.spine.y) > 0.6f || std::fabs(u.spine.z) > 0.3f || std::fabs(u.side) > 0.08f;
          // (one of the people measured walks with the forearms across his belly)
          for (const Vector3& sh : {u.shL, u.shR}) far += sh.x < -1.35f || sh.x > 1.3f || std::fabs(sh.y) > 1.0f || sh.z < -0.25f || sh.z > 0.75f;
          for (const float el : {u.elL, u.elR}) far += el < -0.05f || el > 2.5f;
          before = now;
        }
      }
  std::printf("    60 pessoas, 12 velocidades, 4 direções: a junta mais rápida vira a %.1f rad/s (%s m/s)\n", worstTurn, what.c_str());
  CHECK_EQ(opened, 0);
  CHECK_EQ(uneven, 0);
  CHECK_EQ(far, 0);
  CHECK_EQ(fast, 0);
}

TEST_CASE("movimento capturado: andando, correndo e disparando como as pessoas medidas, e cada um do seu jeito") {
  REQUIRE(motion::ready());
  struct Look {
    Span elbow, swing, twist, time;  // of the people: how bent the elbow, how far the arm goes and the trunk turns, how long a stride takes
    int against = 0;                 // the arm behind him while the leg of its side swings ahead
  };
  auto look = [](float speed) {
    Look l;
    for (uint32_t k = 1; k <= 200; ++k) {
      const uint32_t seed = k * 104729u;
      const motion::Way way = motion::wayOf(seed);
      const motion::Stride s = strideAt(seed, speed);
      Span elbow, arm, trunk;
      for (int p = 0; p < 32; ++p) {
        const motion::Upper u = s.at(static_cast<float>(p) / 32.0f);
        elbow.add(u.elL), arm.add(u.shL.x), trunk.add(u.spine.y);
      }
      l.elbow.add(elbow.mean()), l.swing.add(arm.wide()), l.twist.add(trunk.wide());
      l.time.add(gait::runAmount(speed) > 0.5f ? way.runTime : way.walkTime);
      // (the left foot lands at whole strides: at 0.8 that leg swings ahead)
      l.against += s.at(0.8f).shL.x < s.at(0.8f).shR.x - 0.05f && s.at(0.3f).shL.x > s.at(0.3f).shR.x + 0.05f;
    }
    return l;
  };
  const Look walk = look(1.39f), run = look(3.33f), sprint = look(8.5f);
  for (const auto& [name, l] : {std::pair{"andando a 1,39 m/s", walk}, std::pair{"correndo a 3,33 m/s", run}, std::pair{"disparando a 8,5 m/s", sprint}})
    std::printf("    %-22s cotovelo %.2f (%.2f a %.2f) rad, braço vai e vem %.2f (%.2f a %.2f), tronco vira %.2f (%.2f a %.2f), passada %.2f a %.2f do tempo comum\n", name,
                l.elbow.mean(), l.elbow.lo, l.elbow.hi, l.swing.mean(), l.swing.lo, l.swing.hi, l.twist.mean(), l.twist.lo, l.twist.hi, l.time.lo, l.time.hi);
  // the arms go against the legs, of all of them
  CHECK_EQ(walk.against, 200);
  CHECK_EQ(run.against, 200);
  CHECK_EQ(sprint.against, 200);
  // the 24 men: elbows 0.68 +- 0.19 rad walking, 1.87 +- 0.13 running
  CHECK(std::fabs(walk.elbow.mean() - 0.68f) < 0.12f);
  CHECK(std::fabs(run.elbow.mean() - 1.87f) < 0.10f);
  // everybody his own: between two of them, never the same for all
  CHECK(walk.elbow.wide() > 0.35f && run.elbow.wide() > 0.25f);
  CHECK(run.swing.hi > run.swing.lo * 1.8f);
  CHECK(run.time.wide() > 0.10f && run.time.lo > 0.85f && run.time.hi < 1.15f);
  // a sprinter's arms go further than anybody's at an easy run
  CHECK(sprint.swing.lo > run.swing.mean() * 1.5f);
  // the same person always the same
  const motion::Upper a = strideAt(12345u, 3.0f).at(0.3f), b = strideAt(12345u, 3.0f).at(0.3f);
  CHECK(a.elL == b.elL && a.shL.x == b.shL.x && a.spine.y == b.spine.y);
}

TEST_CASE("movimento capturado: o boneco mostra a passada das pessoas — cotovelos, bacia e tronco como no arquivo") {
  REQUIRE(motion::ready());
  Span elbow, trunk;
  for (const float speed : {1.2f, 1.6f, 3.0f, 4.4f, 6.0f})
    for (const uint32_t seed : {3u, 77u, 1234u, 99991u}) {
      Walker w(seed);
      for (int f = 0; f < 60 * 4; ++f) {
        w.step(speed);
        if (f < 90) continue;
        const motion::Upper u = motion::strideOf(motion::wayOf(seed), speed, w.s.carriage, 1.0f, gait::duty(speed)).at(w.s.gait.phase);
        for (const bool left : {true, false}) elbow.add(std::fabs(w.elbow(left) - (left ? u.elL : u.elR)));
        // how far the chest is turned against the way he goes
        const Vector3 across = Vector3Subtract(w.at(kSpine, {0.19f, 1.43f, 0.0f}), w.at(kSpine, {-0.19f, 1.43f, 0.0f}));
        trunk.add(std::fabs(std::atan2(-across.x, -across.z) - (u.pelvis.y + u.spine.y)));
      }
    }
  std::printf("    cotovelo desenhado e capturado: %.3f rad de diferença em média, até %.3f; peito %.3f, até %.3f\n", elbow.mean(), elbow.hi, trunk.mean(), trunk.hi);
  CHECK(elbow.mean() < 0.02f && elbow.hi < 0.08f);
  CHECK(trunk.mean() < 0.04f && trunk.hi < 0.12f);
}

TEST_CASE("movimento capturado: de parado ao disparo e de volta, braços, tronco e cabeça mudam sem trancos") {
  REQUIRE(motion::ready());
  Jolt worst;
  for (uint32_t k = 1; k <= 12; ++k) {
    Walker w(k * 7919u);
    Jolt j;
    // standing, off to a walk, a jog, a sprint, back to a walk and still
    const float want[] = {0.0f, 1.3f, 3.2f, 8.2f, 4.0f, 1.2f, 0.0f};
    float v = 0.0f;
    for (int f = 0; f < 60 * 14; ++f) {
      const float to = want[std::min<size_t>(static_cast<size_t>(f) / 120, 6)];
      v += std::clamp(to - v, -5.5f * kDt, 4.0f * kDt);
      w.step(v);
      if (f > 30) j.feel(w);
    }
    if (j.worst > worst.worst) worst = j;
  }
  std::printf("    12 pessoas: maior tranco %.3f m (%s, aos %.2f s)\n", worst.worst, kJoint[std::max(0, worst.joint)], worst.when);
  CHECK(worst.worst < 0.05f);
}

TEST_CASE("movimento capturado: girar andando, ser parado ou empurrado de repente e parar com um pé atrás não dão tranco em braço nem em perna") {
  REQUIRE(motion::ready());
  // What a match does to somebody: he looks round while he walks (hips and
  // chest turned against each other, a hand over a thigh), a knock takes his
  // speed or gives him some within one picture, he comes to a stop with a foot
  // still behind him and sways there. In whole matches elbows went .33 m off
  // their way and feet in the air .31 m, from one picture to the next. (Here
  // .42, .40, .42 and .25 m before; a knee nearly straight still gives by up
  // to .19 where the hip above it is thrown about.)
  enum Case { TurnsWalking, Stopped, Pushed, ComesToAStop, kCases };
  const char* const kNames[kCases] = {"gira andando", "parado de repente", "empurrado", "para com um pé atrás"};
  const char* const kPoints[] = {"cotovelo E", "cotovelo D", "punho E", "punho D", "joelho E", "joelho D", "tornozelo E", "tornozelo D"};
  for (int c = 0; c < kCases; ++c) {
    float worst = 0.0f, when = 0.0f;
    int point = 0;
    uint32_t who = 0;
    for (uint32_t k = 1; k <= 24; ++k) {
      Walker w(k * 7919u);
      uint32_t dice = k * 2654435761u + static_cast<uint32_t>(c);
      auto chance = [&dice] {  // 0..1
        dice ^= dice << 13, dice ^= dice >> 17, dice ^= dice << 5;
        return static_cast<float>(dice >> 8) / static_cast<float>(1u << 24);
      };
      std::array<std::array<Vector3, 8>, 3> p{};
      // (how he goes and where to, over the ground; which way he looks, against that)
      Vector2 vel{1.6f, 0.0f}, to = vel;
      float looks = 0.0f, next = 0.8f, facing = 0.0f;
      auto along = [](float speed, float way) { return Vector2{speed * std::cos(way), speed * std::sin(way)}; };
      for (int f = 0; f < 60 * 12; ++f) {
        const float t = static_cast<float>(f) * kDt, way = std::atan2(vel.y, vel.x), speed = std::hypot(vel.x, vel.y);
        if (t >= next) {
          switch (static_cast<Case>(c)) {
            case TurnsWalking:
              to = along(1.0f + 1.6f * chance(), 0.0f), looks = 2.8f * chance() - 1.4f, next = t + 0.25f + 0.5f * chance();
              break;
            case Stopped:
              // (up to a run, then most of it gone at once)
              vel = along((0.15f + 0.4f * chance()) * speed, way), to = along(2.5f + 3.5f * chance(), way), next = t + 1.3f + 0.6f * chance();
              break;
            case Pushed:
              vel = along(speed + 1.0f + 1.5f * chance(), way + 1.2f * chance() - 0.6f), to = along(1.0f + 2.0f * chance(), way), next = t + 0.8f + 0.6f * chance();
              break;
            default:
              // (goes, stops within a step, sways about where he stands)
              if (speed > 1.2f || chance() < 0.75f) to = along(0.10f + 0.25f * chance(), 2.0f * PI * chance()), next = t + 0.10f + 0.20f * chance();
              else to = along(1.6f + 1.6f * chance(), 2.0f * PI * chance()), next = t + 0.6f + 0.5f * chance();
              break;
          }
        }
        const Vector2 more{to.x - vel.x, to.y - vel.y};
        const float share = std::min(1.0f, 6.0f * kDt / std::max(1e-4f, std::hypot(more.x, more.y)));
        vel = {vel.x + more.x * share, vel.y + more.y * share};
        const float goes = std::atan2(vel.y, vel.x);
        facing += std::clamp(std::remainder((c == ComesToAStop && speed < 0.6f ? facing : goes + looks) - facing, 2.0f * PI), -12.0f * kDt, 12.0f * kDt);
        w.goes(std::hypot(vel.x, vel.y), goes, facing);
        p[0] = p[1], p[1] = p[2];
        p[2] = {w.at(kForearmL, {0.205f, 1.155f, 0.0f}), w.at(kForearmR, {-0.205f, 1.155f, 0.0f}), w.at(kForearmL, {0.21f, 0.885f, 0.0f}), w.at(kForearmR, {-0.21f, 0.885f, 0.0f}),
                w.at(kShinL, {0.10f, 0.52f, 0.0f}),      w.at(kShinR, {-0.10f, 0.52f, 0.0f}),      w.at(kFootL, {0.10f, 0.085f, 0.0f}),    w.at(kFootR, {-0.10f, 0.085f, 0.0f})};
        for (Vector3& q : p[2]) q.x -= w.b.pos.x, q.z -= w.b.pos.y;
        if (f < 30) continue;
        for (size_t i = 0; i < p[2].size(); ++i) {
          const float d = Vector3Length(Vector3Add(Vector3Subtract(p[2][i], Vector3Scale(p[1][i], 2.0f)), p[0][i]));
          if (d > worst) worst = d, point = static_cast<int>(i), when = t, who = k;
        }
      }
    }
    std::printf("    %-22s maior tranco %.3f m (%s, pessoa %u, aos %.2f s)\n", kNames[c], worst, kPoints[point], who, when);
    CHECK(worst < 0.20f);
  }
}

TEST_CASE("movimento capturado: parado, andando ou correndo, mãos e antebraços passam ao lado da camisa e do calção sem atravessá-los") {
  REQUIRE(motion::ready());
  // The people measured whose hands go closest to them (their arms as they
  // are, on bodies of ours, went up to 9 cm into the shirt and 5 into the
  // shorts), and some others.
  float shirt = 1.0f, shorts = 1.0f;
  std::string whoShirt, whoShorts;
  int k = 0;
  for (const uint32_t seed : {3u, 30u, 36u, 39u, 13u, 21u, 8u}) {
    rsftest::Who w;
    w.id = std::string("braços ") + static_cast<char>('a' + k % 3), w.build = std::array{0.92f, 1.0f, 1.12f}[static_cast<size_t>(k % 3)], w.heightCm = 172 + 6 * (k % 4);
    ++k;
    Walker he(rsftest::person(w));
    he.st.seed = seed * 7919u;
    const rsftest::BodyPoints pts(he.st);
    REQUIRE(!pts.empty());
    std::vector<size_t> arms;  // (the hands and the bare forearms)
    for (size_t i = 0; i < pts.size(); i += 5) {
      const int bone = pts.bone(i);
      if ((pts.slot(i) == kSlotSkin || pts.slot(i) == kSlotForearm) && (bone == kForearmL || bone == kForearmR || bone >= kBoneCount)) arms.push_back(i);
    }
    for (const float speed : {0.0f, 1.3f, 1.7f, 2.6f, 4.2f, 5.5f, 8.5f}) {
      he.s = AnimState{};
      for (int f = 0; f < 60 + 54; ++f) {
        he.step(speed);
        if (f < 60 || f % 6 != 0) continue;
        const rsftest::Surface above = pts.surface(he.pose, [&](size_t i) { return pts.slot(i) == kSlotShirt && (pts.bone(i) == kPelvis || pts.bone(i) == kSpine); });
        const rsftest::Surface below = pts.surface(he.pose, [&](size_t i) { return pts.slot(i) == kSlotShorts; });
        for (size_t i : arms) {
          const Vector3 p = pts.at(he.pose, i);
          const float a = above.distance(p), b = below.distance(p);
          const std::string who = std::to_string(seed) + " a " + std::to_string(speed) + " m/s, osso " + std::to_string(pts.bone(i));
          if (a < shirt) shirt = a, whoShirt = who;
          if (b < shorts) shorts = b, whoShorts = who;
        }
      }
    }
  }
  std::printf("    o ponto do braço mais perto da camisa: %.1f cm (%s); do calção: %.1f cm (%s)\n", shirt * 100.0f, whoShirt.c_str(), shorts * 100.0f, whoShorts.c_str());
  CHECK(shirt > -0.012f);
  CHECK(shorts > -0.012f);
}

TEST_CASE("movimento capturado: de cabeça baixa, andando os braços balançam soltos e os pés ficam onde pisam; parado, só pendem") {
  REQUIRE(motion::ready());
  float worstJolt = 0.0f, worstSlip = 0.0f;
  Span chin, chinStill, wrists, armWalks, armStill;
  for (const uint32_t seed : {5u, 66u, 777u, 8888u}) {
    for (const float speed : {1.2f, 0.0f}) {
      Walker w(seed);
      Jolt j;
      Vector3 sole[2]{};
      Vector2 print[2]{};
      bool was[2] = {false, false};
      Span arm;
      for (int f = 0; f < 60 * 7; ++f) {
        if (f == 120) w.bowsHead(4.0f);
        w.step(speed);
        if (f > 60) j.feel(w);
        for (int k = 0; k < 2; ++k) {
          // (the tip of the boot, while the foot is flat on the grass)
          const gait::Foot& foot = w.s.gait.feet[static_cast<size_t>(k)];
          const Vector3 toe = w.at(k == 0 ? kFootL : kFootR, {k == 0 ? 0.10f : -0.10f, 0.004f, 0.205f});
          const bool flat = foot.planted && foot.pitchNow < 0.3f && foot.pitchNow > -0.02f;
          if (f > 125 && flat && was[k] && print[k].x == foot.at.x && print[k].y == foot.at.y)
            worstSlip = std::max(worstSlip, std::hypot(toe.x - sole[k].x, toe.z - sole[k].z) / kDt);
          was[k] = flat, print[k] = foot.at, sole[k] = toe;
        }
        if (f < 150 || f > 60 * 5 + 40) continue;
        const Vector3 up = Vector3Subtract(w.at(kHead, {0.0f, 1.78f, 0.0f}), w.at(kHead, {0.0f, 1.55f, 0.0f}));
        (speed > 0.0f ? chin : chinStill).add(std::atan2(up.x * std::cos(w.b.facing) + up.z * std::sin(w.b.facing), up.y));
        const Vector3 wrist = w.at(kForearmL, {0.21f, 0.885f, 0.0f}), shoulder = w.at(kUpperArmL, {0.19f, 1.43f, 0.0f});
        wrists.add(wrist.y);
        arm.add(wrist.x - shoulder.x);
      }
      (speed > 0.0f ? armWalks : armStill).add(arm.wide());
      worstJolt = std::max(worstJolt, j.worst);
    }
  }
  std::printf("    cabeça à frente %.0f a %.0f° andando, %.0f a %.0f° parado; mão vai e vem %.2f a %.2f m andando, %.3f parado; maior tranco %.3f m; pé apoiado %.3f m/s\n",
              chin.lo * RAD2DEG, chin.hi * RAD2DEG, chinStill.lo * RAD2DEG, chinStill.hi * RAD2DEG, armWalks.lo, armWalks.hi, armStill.hi, worstJolt, worstSlip);
  CHECK(chin.lo > 0.55f && chin.hi < 1.15f);
  CHECK(chinStill.lo > 0.55f && chinStill.hi < 1.15f);
  CHECK(wrists.hi < 1.05f);
  CHECK(armWalks.lo > 0.12f && armStill.hi < 0.06f);  // (standing: his breathing)
  CHECK(worstJolt < 0.04f);
  CHECK(worstSlip < 0.10f);
}

TEST_CASE("movimento capturado: sem o arquivo, ou com ele estragado, todos continuam andando e correndo pelas fórmulas do jogo") {
  const std::string home = pathToUtf8(rsftest::root() / "assets" / "models");
  const std::filesystem::path none = rsftest::tempDir("sem-movimento"), broken = rsftest::tempDir("movimento-estragado");
  std::vector<unsigned char> file;
  std::string err;
  REQUIRE(readFileBytes(pathFromUtf8(home) / "motion.bin", file, &err));
  file.resize(file.size() / 2);
  REQUIRE(writeFileBytes(broken / "motion.bin", file.data(), file.size(), &err));
  for (const std::filesystem::path& folder : {none, broken}) {
    motion::setAssetFolder(pathToUtf8(folder));
    CHECK(!motion::ready());
    Jolt j;
    Walker w(7u);
    float v = 0.0f, lowest = 1.0f;
    bool sound = true;
    Span arm;
    for (int f = 0; f < 60 * 8; ++f) {
      v += std::clamp((f < 300 ? 5.0f : 0.0f) - v, -5.5f * kDt, 4.0f * kDt);
      if (f == 60 * 7) w.bowsHead(1.0f);
      w.step(v);
      if (f > 30) j.feel(w);
      for (const Vector3& p : w.joints()) sound = sound && std::isfinite(p.x + p.y + p.z);
      for (const int k : {0, 1}) lowest = std::min(lowest, w.at(k == 0 ? kFootL : kFootR, {k == 0 ? 0.10f : -0.10f, 0.004f, 0.205f}).y);
      if (f > 180 && f < 300) arm.add(w.at(kForearmL, {0.21f, 0.885f, 0.0f}).x - w.at(kUpperArmL, {0.19f, 1.43f, 0.0f}).x);
    }
    CHECK(sound);
    CHECK(arm.wide() > 0.2f);
    CHECK(j.worst < 0.06f);
    CHECK(lowest > -0.005f);
  }
  motion::setAssetFolder(home);
  CHECK(motion::ready());
}
