// The human model and what the pose of a person does with it (render/Figure,
// render/PlayerModel): the hands where a gesture brings them.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "TestFigure.hpp"
#include "TestFramework.hpp"
#include "match/MatchPlayer.hpp"
#include "raymath.h"
#include "render/PlayerModel.hpp"

using namespace rsf;
using namespace rsf::render;
using match::Act;
using match::Gesture;
using match::gestureParam;
using rsftest::BodyPoints;
using rsftest::Who;

namespace {

constexpr float kDt = 1.0f / 60.0f;

// Standing for a second and a half, then `into` seconds of an action (which
// takes `dur`).
Pose during(const FigureStyle& st, Act act, float param, float dur, float into, float speed = 0.0f) {
  match::Body b;
  b.height = st.heightScale * 1.8f;
  AnimState s;
  Pose p;
  float t = 0.0f;
  for (int f = 0; f < 90; ++f, t += kDt) PlayerModel::computePose(b, st, t, kDt, s, p);
  b.act = act, b.actParam = param, b.actDur = dur, b.actSpeed = speed, b.actDir = {std::cos(b.facing), std::sin(b.facing)};
  for (b.actTime = 0.0f; b.actTime < into; b.actTime += kDt, t += kDt) PlayerModel::computePose(b, st, t, kDt, s, p);
  return p;
}

const std::vector<Who>& people() {
  static const std::vector<Who> all = {
      {180, FigureRole::Outfield, "a"},        {162, FigureRole::Outfield, "b", 0.85f}, {203, FigureRole::Outfield, "c", 1.18f},
      {174, FigureRole::Outfield, "d", 1.15f}, {190, FigureRole::Outfield, "e", 0.88f}, {184, FigureRole::Referee, "f"},
  };
  return all;
}

// The middle of his mouth (world).
Vector3 mouthOf(const FigureStyle& st, const Pose& p) {
  return Vector3Transform(Vector3Transform(st.mesh->mold.lips, p.mesh[kHead]), p.model);
}

// 0 left hand, 1 right hand, -1 something else.
int handOf(const BodyPoints& body, size_t i) {
  const int bone = body.bone(i);
  if (bone == figure::kHandL || (bone >= figure::kThumb1L && bone <= figure::kFingers2L)) return 0;
  if (bone == figure::kHandR || (bone >= figure::kThumb1R && bone <= figure::kFingers2R)) return 1;
  return -1;
}

}  // namespace

TEST_CASE("boneco: o dedo do silêncio e o apito chegam aos lábios de cada pessoa, sem entrar no rosto") {
  for (const Who& who : people()) {
    const FigureStyle st = rsftest::person(who);
    REQUIRE(st.mesh != nullptr);
    const BodyPoints body(st);
    const auto face = [](int slot) { return slot == kSlotFace; };
    // the finger upright on the lips
    const Pose hush = during(st, Act::Celebrate, gestureParam(Gesture::Shush), 2.6f, 1.2f);
    const Vector3 mouth = mouthOf(st, hush);
    float finger = 1.0f, low = 9.0f, high = 0.0f, deep = 0.0f;
    for (size_t i = 0; i < body.size(); ++i) {
      const int bone = body.bone(i);
      const bool index = bone == figure::kIndex1R || bone == figure::kIndex2R;
      if (!index && bone != figure::kHandR && bone != figure::kThumb1R && bone != figure::kThumb2R && bone != figure::kFingers1R && bone != figure::kFingers2R) continue;
      const Vector3 q = body.at(hush, i);
      if (index) finger = std::min(finger, Vector3Distance(q, mouth)), low = std::min(low, q.y), high = std::max(high, q.y);
      if (Vector3Distance(q, mouth) < 0.09f) deep = std::min(deep, body.distance(hush, q, face));
    }
    // ... and the whistle in them
    const Pose blow = during(st, Act::Whistle, 0.0f, 1.0f, 0.5f);
    const float whistle = Vector3Distance(blow.whistle, mouthOf(st, blow));
    std::printf("    %d cm: dedo a %.1f cm dos lábios (de %+.1f a %+.1f cm), no máximo %.1f mm dentro do rosto; apito a %.1f cm\n", who.heightCm, 100.0f * finger,
                100.0f * (low - mouth.y), 100.0f * (high - mouth.y), -1000.0f * deep, 100.0f * whistle);
    CHECK(finger < 0.012f);
    CHECK(low < mouth.y - 0.02f);
    CHECK(high > mouth.y + 0.015f);
    CHECK(deep > -0.005f);  // (pressed on the lips)
    CHECK(whistle < 0.008f);
  }
}

TEST_CASE("boneco: palma com palma ao aplaudir e ao pedir, sem os dedos de uma mão atravessarem a outra") {
  struct Sample {
    const char* name;
    match::Gesture gesture;
    float speed, into;
  };
  // (the claps come 2.6 times a second, the hands together half way through:
  // at 1.35 s, and widest apart at 1.54 s)
  const std::array<Sample, 4> samples = {{{"aplauso", Gesture::Applaud, 0.0f, 1.355f}, {"aplauso no alto", Gesture::Applaud, 1.0f, 1.355f},
                                          {"aplauso aberto", Gesture::Applaud, 0.0f, 1.54f}, {"pedido", Gesture::Plead, 0.0f, 1.2f}}};
  for (const Who& who : people()) {
    const FigureStyle st = rsftest::person(who);
    REQUIRE(st.mesh != nullptr);
    const BodyPoints body(st);
    std::array<std::vector<size_t>, 2> hand;
    for (size_t i = 0; i < body.size(); ++i)
      if (const int h = handOf(body, i); h >= 0) hand[static_cast<size_t>(h)].push_back(i);
    for (const Sample& s : samples) {
      const Pose p = during(st, Act::Celebrate, gestureParam(s.gesture), 4.0f, s.into, s.speed);
      float gap = 1.0f, deep = 0.0f;
      for (size_t i : hand[0]) {
        const float d = body.distanceTo(p, body.at(p, i), [&](size_t k) { return handOf(body, k) == 1; });
        gap = std::min(gap, std::fabs(d)), deep = std::min(deep, d);
      }
      std::printf("    %d cm, %s: mãos a %.1f cm, no máximo %.1f mm uma na outra\n", who.heightCm, s.name, 100.0f * gap, -1000.0f * deep);
      if (std::string(s.name) == "aplauso aberto") CHECK(gap > 0.08f);
      else CHECK(gap < 0.008f);
      CHECK(deep > -0.005f);
    }
  }
}
