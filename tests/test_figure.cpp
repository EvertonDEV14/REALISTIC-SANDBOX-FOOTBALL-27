// The human model and what the pose of a person does with it (render/Figure,
// render/PlayerModel): a body and a face of one's own, the eyelids over the
// eyes, the clothes over the body, the hands where a gesture brings them.
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "TestFigure.hpp"
#include "TestFramework.hpp"
#include "core/Parallel.hpp"
#include "match/Clash.hpp"
#include "match/Hug.hpp"
#include "match/MatchPlayer.hpp"
#include "raymath.h"
#include "render/PlayerModel.hpp"

using namespace rsf;
using namespace rsf::render;
using match::Act;
using match::Gesture;
using match::gestureParam;
using rsftest::BodyPoints;
using rsftest::Surface;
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

// How far along a ray a triangle is (< 0: not on it).
float along(Vector3 from, Vector3 dir, Vector3 a, Vector3 b, Vector3 c) {
  const Vector3 e1 = Vector3Subtract(b, a), e2 = Vector3Subtract(c, a), h = Vector3CrossProduct(dir, e2);
  const float det = Vector3DotProduct(e1, h);
  if (std::fabs(det) < 1e-12f) return -1.0f;
  const Vector3 s = Vector3Subtract(from, a), q = Vector3CrossProduct(s, e1);
  const float u = Vector3DotProduct(s, h) / det, v = Vector3DotProduct(dir, q) / det;
  return u < -1e-4f || v < -1e-4f || u + v > 1.0001f ? -1.0f : Vector3DotProduct(e2, q) / det;
}

}  // namespace

TEST_CASE("paralelo: cada parte do trabalho é feita uma vez, qualquer que seja o tamanho") {
  for (int count : {0, 1, 3, 64, 1000, 4097}) {
    std::vector<std::atomic<int>> done(static_cast<size_t>(count));
    std::atomic<bool> within{true};
    inParallel(count, [&](int first, int last) {
      if (first < 0 || last > count || first >= last) within = false;
      for (int i = first; i < last; ++i) ++done[static_cast<size_t>(i)];
    });
    int once = 0;
    for (const std::atomic<int>& d : done) once += d == 1;
    CHECK(within);
    CHECK_EQ(once, count);
  }
}

TEST_CASE("boneco: ninguém é cópia de ninguém, e cada um é sempre o mesmo") {
  // the same options of the editor, the same height: only the person differs
  const Appearance look = rsf::generatedAppearance("um só");
  constexpr int kPeople = 24;
  std::vector<FigureStyle> all;
  float smallest[4] = {9.0f, 9.0f, 9.0f, 9.0f}, largest[4] = {};
  for (int i = 0; i < kPeople; ++i) {
    FigureStyle st = makeFigureStyle(Kit{}, look, 10, 180, FigureRole::Outfield, "pessoa-" + std::to_string(i));
    REQUIRE(rsftest::shape(st, look));
    const float lengths[4] = {st.body.trunk, st.body.arms, st.body.shoulders, st.body.head};
    for (int k = 0; k < 4; ++k) smallest[k] = std::min(smallest[k], lengths[k]), largest[k] = std::max(largest[k], lengths[k]);
    all.push_back(std::move(st));
  }
  // (of men of one height, within what people are)
  std::printf("    tronco %.3f a %.3f, braços %.3f a %.3f, ombros %.3f a %.3f, cabeça %.3f a %.3f\n", smallest[0], largest[0], smallest[1], largest[1],
              smallest[2], largest[2], smallest[3], largest[3]);
  for (int k = 0; k < 4; ++k) {
    CHECK(largest[k] - smallest[k] > 0.015f);
    CHECK(smallest[k] > 0.88f);
    CHECK(largest[k] < 1.10f);
  }
  float face = 1.0f, body = 1.0f;
  for (int i = 0; i < kPeople; ++i) {
    for (int j = 0; j < i; ++j) {
      const figure::Mold &a = all[static_cast<size_t>(i)].mesh->mold, &b = all[static_cast<size_t>(j)].mesh->mold;
      float df = 0.0f, db = 0.0f;
      int nf = 0, nb = 0;
      const size_t n = std::min(a.level[0].vertexCount(), b.level[0].vertexCount());
      for (size_t v = 0; v < n; ++v) {
        const int slot = a.level[0].slotOf(v);
        if (slot != b.level[0].slotOf(v) || slot == kSlotHair || slot == kSlotBeard) continue;
        // (each against its own chin: the shape, not where the head is)
        const bool head = slot == kSlotFace;
        const Vector3 p = head ? Vector3Subtract(a.level[0].at(v), a.chin) : a.level[0].at(v), q = head ? Vector3Subtract(b.level[0].at(v), b.chin) : b.level[0].at(v);
        (head ? df : db) += Vector3Distance(p, q);
        ++(head ? nf : nb);
      }
      if (nf) face = std::min(face, df / static_cast<float>(nf));
      if (nb) body = std::min(body, db / static_cast<float>(nb));
    }
  }
  std::printf("    os dois mais parecidos: rosto %.1f mm e corpo %.1f mm em média\n", 1000.0f * face, 1000.0f * body);
  CHECK(face > 0.0010f);
  CHECK(body > 0.0005f);
  FigureStyle again = makeFigureStyle(Kit{}, look, 10, 180, FigureRole::Outfield, "pessoa-3");
  REQUIRE(rsftest::shape(again, look));
  CHECK(again.mesh->mold.level[0].pos == all[3].mesh->mold.level[0].pos);
  CHECK(again.mesh->mold.level[0].color == all[3].mesh->mold.level[0].color);
}

TEST_CASE("boneco: a forma de cada um é inteira — pontos, ossos e triângulos certos nos três níveis") {
  for (int i = 0; i < 20; ++i) {
    Who who{160 + 2 * i, i % 5 == 0 ? FigureRole::Keeper : i % 7 == 0 ? FigureRole::Staff : FigureRole::Outfield, "inteiro-" + std::to_string(i)};
    who.hair = static_cast<HairStyle>(i % kHairStyleCount), who.beard = static_cast<BeardStyle>(i % kBeardStyleCount);
    const FigureStyle st = rsftest::person(who, figure::kLevels);
    REQUIRE(st.mesh != nullptr);
    size_t before = 1u << 30;
    for (const figure::Geometry& g : st.mesh->mold.level) {
      const size_t n = g.vertexCount();
      REQUIRE(n > 500);
      CHECK(n < 65536);
      CHECK(g.triangleCount() < before);  // lighter from one to the next
      before = g.triangleCount();
      bool finite = true, inside = true, held = true, indexed = true;
      float hair = 0.0f;
      for (size_t v = 0; v < n; ++v) {
        const Vector3 p = g.at(v);
        finite = finite && std::isfinite(p.x + p.y + p.z) && std::isfinite(g.nrm[v * 3] + g.nrm[v * 3 + 1] + g.nrm[v * 3 + 2]);
        inside = inside && std::fabs(p.x) < 0.95f && p.y > -0.03f && p.y < 2.1f && std::fabs(p.z) < 0.45f;
        std::array<int, 4> bone{};
        std::array<float, 4> weight{};
        const int bones = g.bonesOf(v, bone, weight);
        float sum = 0.0f;
        for (int k = 0; k < bones; ++k) sum += weight[static_cast<size_t>(k)], held = held && bone[static_cast<size_t>(k)] < figure::kMeshBones;
        held = held && std::fabs(sum - 1.0f) < 0.01f;
        if (g.slotOf(v) == kSlotHair || g.slotOf(v) == kSlotBeard) hair = std::max(hair, Vector3Distance(p, {0.0f, 1.66f, 0.03f}));
      }
      for (uint16_t k : g.idx) indexed = indexed && k < n;
      CHECK(finite);
      CHECK(inside);
      CHECK(held);
      CHECK(indexed);
      CHECK(hair < 0.40f);  // (the ends of long hair, on the shoulders)
    }
  }
}

TEST_CASE("boneco: as pálpebras fecham sobre os olhos, e uma expressão só mexe no rosto") {
  for (const Who& who : people()) {
    const FigureStyle st = rsftest::person(who);
    REQUIRE(st.mesh != nullptr);
    const figure::Mold& m = st.mesh->mold;
    const figure::Geometry& g = m.level[0];
    // the share of what is seen of an eye from the front that the lids cover
    auto covered = [&](const std::vector<float>& pos) {
      const auto at = [&](size_t v) { return Vector3{pos[v * 3], pos[v * 3 + 1], pos[v * 3 + 2]}; };
      int all = 0, shut = 0;
      for (int e = 0; e < 2; ++e) {
        const Vector3 c = m.eye[static_cast<size_t>(e)];
        const float r = m.eyeRadius[static_cast<size_t>(e)];
        for (float yaw = -30.0f; yaw <= 30.0f; yaw += 5.0f)
          for (float pitch = -15.0f; pitch <= 15.0f; pitch += 5.0f) {
            const Vector3 d = Vector3Normalize({std::sin(yaw * DEG2RAD), std::sin(pitch * DEG2RAD), std::cos(yaw * DEG2RAD)});
            bool skin = false;
            for (size_t t = 0; t + 2 < g.idx.size() && !skin; t += 3) {
              const size_t a = g.idx[t], b = g.idx[t + 1], k = g.idx[t + 2];
              if (static_cast<int>(std::max({a, b, k})) >= m.faceVertices || g.slotOf(a) != kSlotFace) continue;
              const Vector3 p = at(a);
              if (Vector3Distance(p, c) > 0.045f) continue;
              skin = along(c, d, p, at(b), at(k)) > r;
            }
            ++all, shut += skin;
          }
      }
      return static_cast<float>(shut) / static_cast<float>(all);
    };
    std::vector<float> rest, shown, normals;
    figure::Expression none, blink, shout;
    blink[figure::mBlink] = 1.0f;
    shout[figure::mMouthOpen] = 1.0f, shout[figure::mBrowsDown] = 1.0f;
    figure::applyExpression(m, none, rest, normals);
    const float open = covered(rest);
    figure::applyExpression(m, blink, shown, normals);
    const float closed = covered(shown);
    figure::applyExpression(m, shout, shown, normals);
    REQUIRE(shown.size() == rest.size());
    float face = 0.0f, behind = 0.0f;
    for (size_t v = 0; v < static_cast<size_t>(m.faceVertices); ++v) {
      const Vector3 p{rest[v * 3], rest[v * 3 + 1], rest[v * 3 + 2]}, q{shown[v * 3], shown[v * 3 + 1], shown[v * 3 + 2]};
      const float d = Vector3Distance(p, q);
      (p.z < 0.0f ? behind : face) = std::max(p.z < 0.0f ? behind : face, d);
    }
    std::printf("    %d cm: olhos abertos cobertos em %.0f%%, piscando %.0f%%; grito move o rosto até %.0f mm e a nuca %.1f mm\n", who.heightCm, 100.0f * open,
                100.0f * closed, 1000.0f * face, 1000.0f * behind);
    CHECK(open < 0.75f);
    CHECK(closed > 0.995f);
    CHECK(face > 0.008f);
    CHECK(behind < 0.0005f);
  }
}

TEST_CASE("boneco: a camisa fica por cima do calção com a coxa erguida, sem que ele a atravesse") {
  struct Sample {
    const char* name;
    Act act;
    float param, dur, into;
  };
  const std::array<Sample, 5> samples = {{{"sentado", Act::React, gestureParam(Gesture::Sit), 6.0f, 2.5f}, {"agachado", Act::React, gestureParam(Gesture::Crouch), 4.0f, 1.6f},
                                          {"de joelhos", Act::React, gestureParam(Gesture::KneelHead), 4.0f, 1.6f}, {"carrinho", Act::Slide, 0.0f, 1.15f, 0.5f},
                                          {"mãos nos joelhos", Act::React, gestureParam(Gesture::Winded), 4.0f, 1.6f}}};
  for (const Who& who : people()) {
    const FigureStyle st = rsftest::person(who);
    REQUIRE(st.mesh != nullptr);
    const BodyPoints body(st);
    const Pose stand = during(st, Act::None, 0.0f, 1.0f, 0.1f);
    // How far a point of the shorts is out through the shirt: the cloth of the
    // shirt just under it, on the way into the body (0: none there); `over`:
    // the cloth above it, on the way out (0: it is not covered).
    const std::vector<std::array<size_t, 3>> shirt = body.triangles(kSlotShirt);
    std::vector<Vector3> placed(body.size());
    const auto place = [&](const Pose& p) {
      for (const auto& t : shirt)
        for (size_t k : t) placed[k] = body.at(p, k);
    };
    const auto cloth = [&](const Pose& p, size_t i, float way) {
      const Vector3 at = body.at(p, i), dir = Vector3Scale(body.out(p, i), way);
      float near = 0.0f;
      for (const auto& t : shirt) {
        if (Vector3Distance(placed[t[0]], at) > 0.10f) continue;
        const float d = along(at, dir, placed[t[0]], placed[t[1]], placed[t[2]]);
        const Vector3 face = Vector3CrossProduct(Vector3Subtract(placed[t[1]], placed[t[0]]), Vector3Subtract(placed[t[2]], placed[t[0]]));
        if (d > 0.0005f && d < (way > 0.0f ? 0.06f : 0.025f) && (near == 0.0f || d < near) && Vector3DotProduct(face, body.out(p, i)) > 0.0f) near = d;
      }
      return near;
    };
    place(stand);
    std::vector<size_t> under;  // the points of the shorts the shirt covers, standing
    for (size_t i = 0; i < body.size(); ++i)
      if (body.slot(i) == kSlotShorts && cloth(stand, i, 1.0f) > 0.0f && cloth(stand, i, -1.0f) == 0.0f) under.push_back(i);
    REQUIRE(under.size() > 50);
    std::string line;
    for (const Sample& s : samples) {
      const Pose p = during(st, s.act, s.param, s.dur, s.into);
      place(p);
      float out = 0.0f;
      int through = 0;
      for (size_t i : under)
        if (const float d = cloth(p, i, 1.0f) == 0.0f ? cloth(p, i, -1.0f) : 0.0f; d > 0.0f) out = std::max(out, d), through += d > 0.002f;
      char text[80];
      std::snprintf(text, sizeof text, "%s %.1f mm (%d), ", s.name, 1000.0f * out, through);
      line += text;
      CHECK(through <= 2);  // (a point in a fold)
    }
    std::printf("    %d cm, do calção para fora da camisa (pontos a mais de 2 mm): %sde %zu\n", who.heightCm, line.c_str(), under.size());
  }
}

// The hem of the shirt between two raised thighs: it is held by both and lies
// across them, it does not hang down in the middle.
TEST_CASE("boneco: sentado ou agachado, a barra da camisa fica estendida de uma coxa à outra, sem pender no meio") {
  struct Sample {
    const char* name;
    Act act;
    float param, dur, into;
  };
  const std::array<Sample, 4> samples = {{{"sentado", Act::React, gestureParam(Gesture::Sit), 6.0f, 2.5f}, {"agachado", Act::React, gestureParam(Gesture::Crouch), 4.0f, 1.6f},
                                          {"um joelho no chão", Act::React, gestureParam(Gesture::PhotoKneel), 4.0f, 1.6f}, {"carrinho", Act::Slide, 0.0f, 1.15f, 0.5f}}};
  for (const Who& who : people()) {
    const FigureStyle st = rsftest::person(who);
    REQUIRE(st.mesh != nullptr);
    const BodyPoints body(st);
    std::string line;
    for (const Sample& s : samples) {
      const Pose p = during(st, s.act, s.param, s.dur, s.into);
      const auto joint = [&](int bone) { return Vector3Transform(Vector3Transform(render::restJoint(bone), p.skin[static_cast<size_t>(bone)]), p.model); };
      // the plane the two thighs lie in: along them, across from one to the
      // other, and out of the lap
      const Vector3 hips = Vector3Scale(Vector3Add(joint(render::kThighL), joint(render::kThighR)), 0.5f);
      const Vector3 knees = Vector3Scale(Vector3Add(joint(render::kShinL), joint(render::kShinR)), 0.5f);
      const Vector3 along = Vector3Normalize(Vector3Subtract(knees, hips));
      const Vector3 across = Vector3Normalize(Vector3Subtract(joint(render::kThighL), joint(render::kThighR)));
      const Vector3 up = Vector3Normalize(Vector3CrossProduct(along, across));
      float low = 1.0f;
      int points = 0;
      for (size_t i = 0; i < body.size(); ++i) {
        if (body.slot(i) != kSlotShirt) continue;
        const Vector3 d = Vector3Subtract(body.at(p, i), hips);
        if (Vector3DotProduct(d, along) < 0.05f || std::fabs(Vector3DotProduct(d, across)) > 0.05f) continue;
        low = std::min(low, Vector3DotProduct(d, up));
        ++points;
      }
      char text[80];
      std::snprintf(text, sizeof text, "%s %+.1f cm, ", s.name, 100.0f * low);
      line += text;
      CHECK(points > 20);
      CHECK(low > 0.02f);  // (the middle of the thighs is at 0, their top some 7 cm above)
    }
    std::printf("    %d cm, o ponto mais baixo da camisa entre as coxas, acima do meio delas: %s\n", who.heightCm, line.c_str());
  }
}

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

TEST_CASE("boneco: as mãos na cabeça pousam nela, com o cabelo de cada pessoa, sem atravessá-la") {
  struct Head {
    HairStyle hair;
    const char* name;
  };
  const std::array<Head, 6> heads = {{{HairStyle::Bald, "careca"}, {HairStyle::Afro, "black power"}, {HairStyle::Short, "curto"},
                                      {HairStyle::Long, "comprido"}, {HairStyle::Mohawk, "moicano"}, {HairStyle::Curly, "cacheado"}}};
  const std::array<std::pair<match::Gesture, const char*>, 4> gestures = {{{Gesture::HandsOnHead, "em pé"}, {Gesture::Crouch, "agachado"},
                                                                    {Gesture::KneelHead, "ajoelhado"}, {Gesture::LookUp, "atrás da cabeça"}}};
  for (size_t k = 0; k < people().size(); ++k) {
    Who who = people()[k];
    who.hair = heads[k].hair;
    const FigureStyle st = rsftest::person(who);
    REQUIRE(st.mesh != nullptr);
    const BodyPoints body(st);
    for (const auto& [gesture, name] : gestures) {
      const Pose p = during(st, Act::React, gestureParam(gesture), 4.0f, 1.6f);
      const auto skin = body.placed(p, [&](size_t i) { return body.slot(i) == kSlotFace; });
      const auto head = body.placed(p, [&](size_t i) { return body.slot(i) == kSlotFace || body.slot(i) == kSlotHair; });
      std::array<BodyPoints::Placed, 2> hand;
      std::array<float, 2> on{};
      float deep = 0.0f, across = 0.0f;
      for (int h : {0, 1}) {
        hand[static_cast<size_t>(h)] = body.placed(p, [&](size_t i) { return handOf(body, i) == h; });
        // the middle of the palm, on the skin or on the hair (or in it)
        const auto palm = body.placed(p, [&](size_t i) { return body.bone(i) == (h == 0 ? figure::kHandL : figure::kHandR) && body.palm(i) > 0.9f; });
        REQUIRE(!palm.at.empty());
        // (behind the head the right hand lies over the left one)
        float near = 1.0f;
        for (Vector3 q : palm.at) near = std::min({near, head.distance(q), h == 1 && gesture == Gesture::LookUp ? hand[0].distance(q) : 1.0f});
        on[static_cast<size_t>(h)] = near;
        for (Vector3 q : hand[static_cast<size_t>(h)].at) deep = std::min(deep, skin.distance(q));
      }
      for (Vector3 q : hand[0].at) across = std::min(across, hand[1].distance(q));
      std::printf("    %d cm, %s, %s: palmas a %.1f e %.1f cm da cabeça, no máximo %.1f mm dentro dela, uma na outra %.1f mm\n", who.heightCm, heads[k].name, name,
                  100.0f * on[0], 100.0f * on[1], -1000.0f * deep, -1000.0f * across);
      CHECK(on[0] < 0.010f);
      CHECK(on[1] < 0.020f);
      CHECK(deep > -0.010f);
      CHECK(across > -0.013f);
    }
  }
}

TEST_CASE("boneco: a luz segue as dobras — a superfície dobrada vira como a forma, sentado, agachado, correndo ou de braços erguidos") {
  const FigureStyle st = rsftest::person({180, FigureRole::Outfield, "luz"});
  REQUIRE(st.mesh != nullptr);
  const figure::Geometry& g = st.mesh->mold.level[0];
  const size_t n = g.vertexCount();
  REQUIRE(g.fold.size() == n * 8);
  // one normal for the points of one place that face the same way
  std::vector<size_t> one(n);
  std::map<std::array<long, 4>, std::vector<size_t>> at;
  for (size_t v = 0; v < n; ++v) {
    const Vector3 p = g.at(v), up{g.nrm[v * 3], g.nrm[v * 3 + 1], g.nrm[v * 3 + 2]};
    std::vector<size_t>& here = at[{std::lround(p.x * 2e4f), std::lround(p.y * 2e4f), std::lround(p.z * 2e4f), g.slotOf(v)}];
    one[v] = v;
    for (size_t u : here)
      if (up.x * g.nrm[u * 3] + up.y * g.nrm[u * 3 + 1] + up.z * g.nrm[u * 3 + 2] > 0.9f) one[v] = one[u];
    here.push_back(v);
  }
  // the points whose normal is more than 25 degrees off the shape as it is
  // bent (%), of one material: as the figure is lit, and as the bones alone
  // would turn it
  auto off = [&](const Pose& pose, int slot, float& plainly) {
    std::vector<Vector3> now(n), up(n);
    for (size_t v = 0; v < n; ++v) now[v] = skinPoint(pose, g, v);
    for (size_t t = 0; t + 2 < g.idx.size(); t += 3) {
      const size_t k[3] = {g.idx[t], g.idx[t + 1], g.idx[t + 2]};
      const Vector3 c = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(now[k[1]], now[k[0]]), Vector3Subtract(now[k[2]], now[k[0]])));
      for (size_t j = 0; j < 3; ++j) {
        const Vector3 e = Vector3Normalize(Vector3Subtract(now[k[(j + 1) % 3]], now[k[j]])), f = Vector3Normalize(Vector3Subtract(now[k[(j + 2) % 3]], now[k[j]]));
        up[one[k[j]]] = Vector3Add(up[one[k[j]]], Vector3Scale(c, std::acos(std::clamp(Vector3DotProduct(e, f), -1.0f, 1.0f))));
      }
    }
    int of = 0, wrong = 0, wrongPlainly = 0;
    const float far = std::cos(25.0f * DEG2RAD);
    for (size_t v = 0; v < n; ++v) {
      if (g.slotOf(v) != slot) continue;
      ++of;
      const Vector3 real = Vector3Normalize(up[one[v]]);
      wrong += Vector3DotProduct(skinNormal(pose, g, v), real) < far ? 1 : 0;
      std::array<int, 4> bone{};
      std::array<float, 4> weight{};
      const int bones = g.bonesOf(v, bone, weight);
      Vector3 plain{};
      for (size_t k = 0; k < static_cast<size_t>(bones); ++k) {
        const Matrix& m = pose.mesh[static_cast<size_t>(bone[k])];
        const Vector3 q{g.nrm[v * 3], g.nrm[v * 3 + 1], g.nrm[v * 3 + 2]};
        plain = Vector3Add(plain, Vector3Scale(Vector3Subtract(Vector3Transform(q, m), Vector3Transform(Vector3{}, m)), weight[k]));
      }
      wrongPlainly += Vector3DotProduct(Vector3Normalize(plain), real) < far ? 1 : 0;
    }
    plainly = 100.0f * static_cast<float>(wrongPlainly) / static_cast<float>(std::max(1, of));
    return 100.0f * static_cast<float>(wrong) / static_cast<float>(std::max(1, of));
  };
  struct Bend {
    const char* name;
    int slot;
    Pose pose;
  };
  match::Body runner;
  runner.height = 1.8f, runner.vel = {8.8f, 0.0f};
  AnimState s;
  Pose sprint;
  for (int f = 0; f < 118; ++f) {
    runner.pos.x += runner.vel.x * kDt;
    PlayerModel::computePose(runner, st, static_cast<float>(f) * kDt, kDt, s, sprint);
  }
  const std::vector<Bend> bends = {
      {"sentado, calção", kSlotShorts, during(st, Act::React, gestureParam(Gesture::Sit), 2.0f, 1.4f)},
      {"agachado, calção", kSlotShorts, during(st, Act::React, gestureParam(Gesture::Crouch), 2.0f, 1.4f)},
      {"agachado, pernas", kSlotLeg, during(st, Act::React, gestureParam(Gesture::Crouch), 2.0f, 1.4f)},
      {"no arranque, calção", kSlotShorts, sprint},
      {"braços erguidos, camisa", kSlotShirt, during(st, Act::Celebrate, gestureParam(Gesture::ArmsUp), 2.0f, 1.2f)},
  };
  // (standing: what the smoothing of the hems and seams is worth)
  const Pose still = during(st, Act::None, 0.0f, 0.0f, 0.0f);
  for (const Bend& b : bends) {
    float plainStill = 0.0f, plain = 0.0f;
    const float base = off(still, b.slot, plainStill), bent = off(b.pose, b.slot, plain);
    std::printf("    %s: %.1f%% dos pontos a mais de 25 graus da forma (de pé %.1f%%); só com os ossos seriam %.1f%%\n", b.name, bent, base, plain);
    CHECK(bent < base + 4.0f);
    CHECK(bent < 0.55f * plain);
  }
}

TEST_CASE("boneco: o abraço — as mãos espalmadas nas costas do outro, peito com peito, as cabeças lado a lado, ninguém dentro de ninguém") {
  struct Pair {
    Who a, b;
    float deep;  // how far an arm may press into him (m; the chest turns a little with the way his feet stand)
  };
  // (a very short and a very tall one: there is less room between his arm and
  // the flank of the other)
  const Pair pairs[] = {
      {{180, FigureRole::Outfield, "a"}, {180, FigureRole::Outfield, "b"}, 0.028f},
      {{175, FigureRole::Outfield, "c", 0.95f}, {186, FigureRole::Outfield, "d", 1.05f}, 0.028f},
      {{170, FigureRole::Outfield, "e", 1.1f}, {174, FigureRole::Outfield, "f", 0.9f}, 0.028f},
      {{178, FigureRole::Outfield, "m", 1.18f}, {178, FigureRole::Outfield, "n", 1.18f}, 0.028f},
      {{178, FigureRole::Outfield, "o", 0.85f}, {178, FigureRole::Outfield, "p", 0.85f}, 0.028f},
      {{168, FigureRole::Outfield, "k"}, {190, FigureRole::Outfield, "l", 1.05f}, 0.028f},
      {{162, FigureRole::Outfield, "q", 0.9f}, {203, FigureRole::Outfield, "r", 1.1f}, 0.050f},
  };
  for (const Pair& pair : pairs) {
    std::array<FigureStyle, 2> st = {rsftest::person(pair.a), rsftest::person(pair.b)};
    std::array<match::Body, 2> b;
    std::array<AnimState, 2> s;
    std::array<Pose, 2> pose;
    for (size_t k = 0; k < 2; ++k) {
      b[k].height = static_cast<float>(k == 0 ? pair.a.heightCm : pair.b.heightCm) / 100.0f;
      b[k].pos = {k == 0 ? -0.5f : 0.5f, 0.0f};
      s[k].mate = {&b[1 - k], &st[1 - k], &pose[1 - k]};
    }
    // the first waits, the other walks into his arms, as after a goal
    float t = 0.0f;
    for (int f = 0; f < 150; ++f, t += kDt) {
      if (f == 30)
        for (match::Body& q : b) q.act = Act::Celebrate, q.actParam = gestureParam(Gesture::Hug), q.actDur = match::hug::kLength, q.actTime = 0.0f;
      if (f >= 30) {
        b[1].vel = match::hug::approach(b[1], b[0], 2.0f);
        b[1].pos = Vector2Add(b[1].pos, Vector2Scale(b[1].vel, kDt));
      }
      for (size_t k = 0; k < 2; ++k) {
        b[k].facing = match::hug::facing(b[k], b[1 - k]);
        PlayerModel::computePose(b[k], st[k], t, kDt, s[k], pose[k]);
        if (f >= 30) b[k].actTime += kDt;
      }
    }
    const std::array<BodyPoints, 2> body = {BodyPoints(st[0]), BodyPoints(st[1])};
    for (size_t k = 0; k < 2; ++k) {
      const BodyPoints &me = body[k], &him = body[1 - k];
      auto armOf = [](const BodyPoints& p, size_t i) {
        const int bone = p.bone(i);
        if (const int hand = handOf(p, i); hand >= 0) return hand;
        if (bone == kUpperArmL || bone == kForearmL || bone == figure::kElbowHalfL) return 0;
        return bone == kUpperArmR || bone == kForearmR || bone == figure::kElbowHalfR ? 1 : -1;
      };
      const Surface his = him.surface(pose[1 - k], [&](size_t i) { return armOf(him, i) < 0 && (him.slot(i) == kSlotShirt || him.slot(i) == kSlotShorts || him.slot(i) == kSlotFace); });
      const Surface trunk = him.surface(pose[1 - k], [&](size_t i) { return armOf(him, i) < 0 && him.slot(i) == kSlotShirt; });
      const Surface head = him.surface(pose[1 - k], [&](size_t i) { return him.slot(i) == kSlotFace; });
      const Matrix toHim = MatrixInvert(pose[1 - k].model);
      std::array<float, 2> palm{1.0f, 1.0f}, hand{1.0f, 1.0f}, arm{1.0f, 1.0f}, behind{1.0f, 1.0f};
      float chest = 1.0f, heads = 1.0f;
      for (size_t i = 0; i < me.size(); ++i) {
        const int a = armOf(me, i), slot = me.slot(i);
        const Vector3 p = me.at(pose[k], i);
        if (a >= 0) {
          const size_t side = static_cast<size_t>(a);
          const bool isHand = handOf(me, i) >= 0;
          const float d = his.distance(p);
          (isHand ? hand : arm)[side] = std::min((isHand ? hand : arm)[side], d);
          if ((me.bone(i) == figure::kHandL || me.bone(i) == figure::kHandR) && me.palm(i) > 0.9f) {
            palm[side] = std::min(palm[side], trunk.distance(p));
            behind[side] = std::min(behind[side], Vector3Transform(p, toHim).z);
          }
        } else if (slot == kSlotShirt) {
          chest = std::min(chest, trunk.distance(p));
        } else if (slot == kSlotFace) {
          heads = std::min(heads, head.distance(p));
        }
      }
      const Who& who = k == 0 ? pair.a : pair.b;
      std::printf("    %d cm com %d cm: palmas a %.1f e %.1f cm das costas, mãos %.1f e %.1f cm, braços %.1f e %.1f cm (negativo: dentro), peito a %.1f cm, cabeças a %.1f cm\n",
                  who.heightCm, k == 0 ? pair.b.heightCm : pair.a.heightCm, palm[0] * 100, palm[1] * 100, hand[0] * 100, hand[1] * 100, arm[0] * 100, arm[1] * 100,
                  chest * 100, heads * 100);
      for (size_t side = 0; side < 2; ++side) {
        CHECK(palm[side] > -0.012f);
        CHECK(palm[side] < 0.028f);
        CHECK(behind[side] < -0.03f);  // (on his back, not on his side)
        CHECK(hand[side] > -0.028f);
        CHECK(arm[side] > -pair.deep);
      }
      CHECK(chest > 0.0f);
      CHECK(chest < 0.065f);
      CHECK(heads > 0.005f);
    }
  }
}

namespace {

// Which arm a point belongs to (0 left, 1 right, -1 neither).
int armOf(const BodyPoints& p, size_t i) {
  const int bone = p.bone(i);
  if (const int hand = handOf(p, i); hand >= 0) return hand;
  if (bone == kUpperArmL || bone == kForearmL || bone == figure::kElbowHalfL) return 0;
  return bone == kUpperArmR || bone == kForearmR || bone == figure::kElbowHalfR ? 1 : -1;
}

}  // namespace

TEST_CASE("boneco: o confronto — dedo, palmas e punhos no peito do outro, os pés firmes, ninguém dentro de ninguém, braço nenhum salta") {
  namespace clash = match::clash;
  enum Moment { kFace, kShoved, kGripped, kHeld };
  const char* names[] = {"dedo no peito", "empurrão", "pela camisa", "segurando"};
  struct Pair {
    Who a, b;
    float deep;  // how far an arm may press into him or be against his (m)
  };
  const Pair pairs[] = {
      {{180, FigureRole::Outfield, "a"}, {180, FigureRole::Outfield, "b"}, 0.060f},
      {{175, FigureRole::Outfield, "c", 0.95f}, {186, FigureRole::Outfield, "d", 1.05f}, 0.060f},
      {{170, FigureRole::Outfield, "e", 1.1f}, {174, FigureRole::Outfield, "f", 0.9f}, 0.060f},
      {{190, FigureRole::Outfield, "l", 1.05f}, {168, FigureRole::Outfield, "k"}, 0.060f},
      {{162, FigureRole::Outfield, "q", 0.9f}, {203, FigureRole::Outfield, "r", 1.1f}, 0.095f},
  };
  // how far in and how far off the hands may be, in the moment they are on him
  // (m; the finger jabs: from his chest to a hand's breadth off it), the
  // largest jolt of a joint (second difference at 60 fps, m)
  const float in[] = {-0.015f, -0.075f, -0.035f, -0.095f}, off[] = {0.12f, 0.035f, 0.025f, 0.035f}, jerk[] = {0.02f, 0.11f, 0.12f, 0.14f};
  for (const Moment what : {kFace, kShoved, kGripped, kHeld}) {
    float nearest = 1.0f, farthest = -1.0f, deepest = 1.0f, chests = 1.0f, jolt = 0.0f, slips = 0.0f;
    std::string joltAt, deepAt;
    for (const Pair& pair : pairs) {
      // 0: the offender; 1: who jabs at him, shoves him, holds him back
      std::array<FigureStyle, 2> st = {rsftest::person(pair.a), rsftest::person(pair.b)};
      const std::array<BodyPoints, 2> body = {BodyPoints(st[0]), BodyPoints(st[1])};
      std::array<match::Body, 2> b;
      std::array<AnimState, 2> s;
      std::array<Pose, 2> pose;
      for (size_t k = 0; k < 2; ++k) b[k].height = static_cast<float>(k == 0 ? pair.a.heightCm : pair.b.heightCm) / 100.0f;
      const float between = clash::gap(b[0], b[1], what == kGripped ? clash::kGripGap : what == kHeld ? clash::kHoldGap : clash::kFaceGap);
      b[0].pos = {-between, 0.0f};
      b[1].facing = PI;
      auto does = [&](size_t k, match::Gesture g, float dur, float how) {
        b[k].act = Act::React, b[k].actParam = gestureParam(g), b[k].actDur = dur, b[k].actTime = 0.0f, b[k].actSpeed = how;
      };
      std::array<std::array<Vector3, kBoneCount>, 2> last{}, before{};
      std::array<Vector3, 2> stood{};
      const float lasts = what == kShoved ? clash::kShove : 2.2f;
      const int begins = 60;
      for (int f = 0; f < begins + static_cast<int>(lasts / kDt); ++f) {
        const float t = static_cast<float>(f - begins) * kDt;
        if (f == begins) {
          if (what == kFace) does(0, Gesture::FaceOff, 2.6f, 0.0f), does(1, Gesture::FaceOff, 2.6f, 1.0f);
          if (what == kShoved) does(0, Gesture::FaceOff, 9.0f, 0.0f), does(1, Gesture::Shove, clash::kShove, 0.0f);
          if (what == kGripped) does(0, Gesture::Grab, 4.8f, 0.0f), does(1, Gesture::Grab, 4.8f, 1.0f);
          if (what == kHeld) does(0, Gesture::FaceOff, 9.0f, 0.0f), does(1, Gesture::HoldBack, 9.0f, 0.0f);
        }
        // moved as the match moves them (MatchClash.cpp)
        std::array<Vector2, 2> want{};
        if (f >= begins && what == kShoved) {
          if (t >= clash::kShoveHit && b[0].act != Act::None) b[0].act = Act::None, b[0].hitPush = {-1.7f, 0.0f}, b[0].hitHeight = 0.8f, b[0].hitAge = 0.0f;
          if (t < clash::kShoveOut) want[1].x = -0.55f;
          if (t > clash::kShoveHit && t < clash::kShoveHit + 0.42f) want[0].x = -1.55f;
        }
        if (f >= begins && what == kGripped) want[0].x = want[1].x = 0.45f * clash::tug(t) * std::clamp(t / 0.4f, 0.0f, 1.0f);
        if (f >= begins && what == kHeld) want[0].x = -1.35f * match::smooth01(t / 0.35f) * (1.0f - match::smooth01((t - 0.8f) / 0.5f));
        for (size_t k = 0; k < (what == kHeld ? 1u : 2u); ++k) {
          const Vector2 dv = Vector2Subtract(want[k], b[k].vel);
          const float most = (k == 0 && what == kShoved ? 40.0f : 6.0f) * kDt, l = Vector2Length(dv);
          b[k].vel = l > most ? Vector2Add(b[k].vel, Vector2Scale(dv, most / l)) : want[k];
          b[k].pos = Vector2Add(b[k].pos, Vector2Scale(b[k].vel, kDt));
        }
        if (what == kHeld) {
          // he takes hold of him from the side they come from and gets in
          // front of him as the man goes back
          const float a = 0.26f + 0.7f * (1.0f - match::smooth01(t / 0.7f)), reach = clash::gap(b[0], b[1], clash::kHoldGap + 0.14f * std::min(1.0f, Vector2Length(b[0].vel) / 1.1f));
          const Vector2 at = Vector2Add(b[0].pos, Vector2Scale({std::cos(a), -std::sin(a)}, reach));
          b[1].vel = f > 0 ? Vector2Scale(Vector2Subtract(at, b[1].pos), 1.0f / kDt) : Vector2{0.0f, 0.0f};
          b[1].pos = at;
          b[1].facing = match::angleOf(Vector2Subtract(b[0].pos, at));
        } else {
          for (size_t k = 0; k < 2; ++k) b[k].facing = clash::facing(b[k], b[1 - k]);
        }
        for (size_t k = 0; k < 2; ++k) {
          s[k].mate = {&b[1 - k], &st[1 - k], &pose[1 - k]};
          if (what == kHeld && k == 0) s[k].mate = {};
          PlayerModel::computePose(b[k], st[k], 10.0f + t, kDt, s[k], pose[k]);
          if (f >= begins) b[k].actTime += kDt;
          b[k].hitAge += kDt;
          for (int bone = 0; bone < kBoneCount; ++bone) {
            const size_t i = static_cast<size_t>(bone);
            const Vector3 p = Vector3Transform(Vector3Transform(restJoint(bone), pose[k].skin[i]), pose[k].model);
            const float j = Vector3Length(Vector3Add(Vector3Subtract(p, Vector3Scale(last[k][i], 2.0f)), before[k][i]));
            // (the one who is shoved: his is the shove)
            if (f > 10 && j > jolt && !(what == kShoved && k == 0)) {
              jolt = j;
              char where[96];
              std::snprintf(where, sizeof where, "%d cm, articulação %d, %.2f s", k == 0 ? pair.a.heightCm : pair.b.heightCm, bone, t);
              joltAt = where;
            }
            before[k][i] = last[k][i], last[k][i] = p;
          }
        }
        // nose to nose the feet stay where they stand
        if (what == kFace && f == begins - 1) stood = {last[0][kFootL], last[1][kFootR]};
        if (what == kFace && f >= begins) slips = std::max({slips, Vector3Distance(stood[0], last[0][kFootL]), Vector3Distance(stood[1], last[1][kFootR])});
        const bool on = what == kShoved ? t >= clash::kShoveHit && t < 0.46f : t > 0.45f;
        if (f < begins || f % (what == kShoved ? 4 : 13) != 0) continue;
        for (size_t k = 0; k < 2; ++k) {
          const BodyPoints &me = body[k], &him = body[1 - k];
          const Surface trunk = him.surface(pose[1 - k], [&](size_t i) { return armOf(him, i) < 0 && (him.slot(i) == kSlotShirt || him.slot(i) == kSlotShorts); });
          std::array<float, 2> hand{1.0f, 1.0f};
          const Vector3 his = Vector3Transform(Vector3Transform({0.0f, 1.25f, 0.0f}, pose[1 - k].skin[kSpine]), pose[1 - k].model);
          for (size_t i = 0; i < me.size(); i += 2) {
            const int a = armOf(me, i);
            if (a < 0 && me.slot(i) != kSlotShirt) continue;
            const Vector3 p = me.at(pose[k], i);
            if (Vector3Distance(p, his) > (a < 0 ? 0.40f : 0.45f)) continue;  // (nowhere near)
            const float d = trunk.distance(p);
            if (a < 0) {
              chests = std::min(chests, d);
              continue;
            }
            if (handOf(me, i) >= 0) hand[static_cast<size_t>(a)] = std::min(hand[static_cast<size_t>(a)], d);
            if (d + pair.deep < deepest) {
              deepest = d + pair.deep;
              char where[96];
              std::snprintf(where, sizeof where, "%d cm, osso %d, %.2f s: %.1f cm", k == 0 ? pair.a.heightCm : pair.b.heightCm, me.bone(i), t, d * 100.0f);
              deepAt = where;
            }
          }
          // whose hands are on him: both of who shoves, holds, has him by the
          // shirt; the finger of the one who came
          const bool hands = on && (what == kGripped || k == 1);
          if (!hands) continue;
          for (size_t side = what == kFace ? 1 : 0; side < 2; ++side) {
            nearest = std::min(nearest, hand[side]);
            farthest = std::max(farthest, hand[side]);
          }
        }
      }
    }
    std::printf("    %s: mãos entre %.1f e %.1f cm do peito, o mais fundo %s, camisas a %.1f cm, maior tranco %.3f m (%s), pés andam %.3f m\n", names[what], nearest * 100, farthest * 100,
                deepAt.c_str(), chests * 100, jolt, joltAt.c_str(), slips);
    CHECK(nearest > in[what]);
    CHECK(farthest < off[what]);
    CHECK(deepest > 0.0f);
    CHECK(chests > 0.08f);
    CHECK(jolt < jerk[what]);
    CHECK(slips < 0.01f);
  }
}
