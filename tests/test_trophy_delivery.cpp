// The delivery of the trophy on the stage of a title ceremony, measured on
// the figures as they are drawn (their poses, the trophy between the hands):
// nobody goes through anybody else, the pedestal or the trophy; the hands
// are on the trophy and it never jumps; the captain's face can be seen; the
// others jump together on the beat of the lift. For the three trophies,
// short and tall captains, either side champions, few players left.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "TestFramework.hpp"
#include "TestWindow.hpp"
#include "match/BallHold.hpp"
#include "matchday/TitleCeremony.hpp"
#include "render/Ceremony.hpp"
#include "render/CeremonyRenderer.hpp"
#include "render/CrowdMood.hpp"
#include "render/MatchCamera.hpp"
#include "render/MatchScene.hpp"
#include "render/PlayerModel.hpp"
#include "render/SceneText.hpp"
#include "render/StadiumModel.hpp"
#include "render/TrophyModel.hpp"
#include "raylib.h"
#include "raymath.h"

using namespace rsf;
using matchday::CeremonyStep;
using matchday::TitleCeremony;
namespace pd = render::podium;

namespace {

constexpr int kCast = render::kSceneCast;
constexpr int kStaff0 = render::kSceneFigures + render::kExtraStaff;

struct Capsule {
  Vector3 a{}, b{};
  float r = 0.05f;
  const char* what = "";
};

// The nearest two points of two segments: how far apart.
float between(const Capsule& p, const Capsule& q) {
  const Vector3 d1 = Vector3Subtract(p.b, p.a), d2 = Vector3Subtract(q.b, q.a), r = Vector3Subtract(p.a, q.a);
  const float a = Vector3DotProduct(d1, d1), e = Vector3DotProduct(d2, d2), f = Vector3DotProduct(d2, r);
  float s = 0.0f, t = 0.0f;
  if (a < 1e-8f && e < 1e-8f) return Vector3Length(r);
  if (a < 1e-8f) {
    t = std::clamp(f / e, 0.0f, 1.0f);
  } else {
    const float c = Vector3DotProduct(d1, r);
    if (e < 1e-8f) {
      s = std::clamp(-c / a, 0.0f, 1.0f);
    } else {
      const float b = Vector3DotProduct(d1, d2), den = a * e - b * b;
      s = den > 1e-8f ? std::clamp((b * f - c * e) / den, 0.0f, 1.0f) : 0.0f;
      t = (b * s + f) / e;
      if (t < 0.0f) t = 0.0f, s = std::clamp(-c / a, 0.0f, 1.0f);
      else if (t > 1.0f) t = 1.0f, s = std::clamp((b - c) / a, 0.0f, 1.0f);
    }
  }
  return Vector3Distance(Vector3Add(p.a, Vector3Scale(d1, s)), Vector3Add(q.a, Vector3Scale(d2, t)));
}

// A figure as the solids it is made of (world).
std::vector<Capsule> solids(const render::Pose& pose, float scale) {
  using namespace render;
  auto at = [&](int bone, Vector3 bind) { return Vector3Transform(Vector3Transform(bind, pose.skin[static_cast<size_t>(bone)]), pose.model); };
  auto joint = [&](int bone) { return at(bone, restJoint(bone)); };
  std::vector<Capsule> c;
  auto add = [&](Vector3 a, Vector3 b, float r, const char* what) { c.push_back({a, b, r * scale, what}); };
  add(at(kPelvis, {0.0f, 0.97f, 0.0f}), at(kSpine, {0.0f, 1.36f, 0.0f}), 0.115f, "tronco");
  add(at(kHead, {0.0f, 1.62f, 0.01f}), at(kHead, {0.0f, 1.69f, 0.0f}), 0.085f, "cabeça");
  for (bool left : {true, false}) {
    const int upper = left ? kUpperArmL : kUpperArmR, fore = left ? kForearmL : kForearmR;
    const int thigh = left ? kThighL : kThighR, shin = left ? kShinL : kShinR, foot = left ? kFootL : kFootR;
    const Vector3 hand = left ? pose.handL : pose.handR, ankle = joint(foot);
    add(joint(upper), joint(fore), 0.045f, "braço");
    add(joint(fore), hand, 0.035f, "antebraço");
    add(joint(thigh), joint(shin), 0.07f, "coxa");
    add(joint(shin), ankle, 0.045f, "canela");
    add(ankle, at(foot, Vector3Add(restJoint(foot), Vector3{0.0f, -0.04f, 0.13f})), 0.035f, "pé");
  }
  return c;
}

// How wide a trophy is at each height (its body, and with its handles),
// from its outline.
struct Outline {
  float height = 0.5f;
  std::array<float, 64> body{}, wide{};
  float at(const std::array<float, 64>& of, float y) const {
    if (y < 0.0f || y > height) return 0.0f;
    return of[static_cast<size_t>(std::clamp(static_cast<int>(y / height * 64.0f), 0, 63))];
  }
};

Outline outlineOf(int model) {
  Outline o;
  o.height = render::TrophyModel::handling(model).height;
  constexpr int kSize = 512;
  for (bool side : {false, true}) {  // (from the front with its handles; from the side only its body)
    Image img = render::TrophyModel::silhouette(model, kSize, side);
    ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    const auto* px = static_cast<const Color*>(img.data);
    int y0 = kSize, y1 = -1;
    for (int y = 0; y < kSize; ++y)
      for (int x = 0; x < kSize; ++x)
        if (px[y * kSize + x].a > 127) y0 = std::min(y0, y), y1 = std::max(y1, y);
    const float metre = o.height / static_cast<float>(std::max(1, y1 - y0 + 1));
    for (int k = 0; k < 64; ++k) {
      const int y = std::clamp(y1 - static_cast<int>((k + 0.5f) / 64.0f * static_cast<float>(y1 - y0 + 1)), 0, kSize - 1);
      int far = 0;
      for (int x = 0; x < kSize / 2; ++x)
        if (px[y * kSize + kSize / 2 + x].a > 127) far = x + 1;
      (side ? o.body : o.wide)[static_cast<size_t>(k)] = metre * static_cast<float>(far);
    }
    UnloadImage(img);
  }
  return o;
}

// The pedestal: how wide it is at a height over its foot.
float pedestalRadius(float y) {
  if (y < 0.0f || y > pd::kPlinthHeight) return 0.0f;
  return y < 0.06f ? pd::kPlinthRadius : y < 0.2f ? 0.36f : y < 0.7f ? 0.32f : 0.372f;
}

render::StadiumSpec bowl(int size = 1) {
  render::StadiumSpec s;
  s.size = size;
  s.roof = 1;
  s.distance = 10.0f;
  return s;
}

struct Plan {
  int trophy = 1, champion = 0;
  float captain = 1.80f;  // his height
  uint32_t seed = 1234;
  int gone = 0;           // champions sent off
  float dt = 1.0f / 60.0f;
};

// The ceremony with everybody posed as the scene draws them.
struct Show {
  TitleCeremony c;
  render::CrowdMoodTracker crowd;
  render::MatchCamera cam;
  render::SceneFrame out;
  std::array<render::AnimState, kCast> anim{};
  std::array<render::FigureStyle, kCast> style{};
  std::array<render::Pose, kCast> pose{};
  std::array<bool, kCast> drawn{};
  std::array<uint16_t, kCast> placed{};
  render::CeremonyRenderer::TrophyPlace cup{};
  bool cupShown = false;
  float dt = 1.0f / 60.0f, time = 0.0f;

  Show(const render::StadiumModel& st, const Plan& p) : dt(p.dt) {
    render::SceneFrame f;
    matchday::CeremonyCast cast;
    cast.champion = p.champion;
    // the match at its whistle: everybody somewhere on the pitch, tall and short
    for (int i = 0; i < render::kScenePlayers; ++i) {
      const auto k = static_cast<size_t>(i);
      match::Body& b = f.players[k];
      const int slot = i % match::kPlayersPerTeam;
      b.pos = {-30.0f + 5.2f * static_cast<float>(slot), (i < match::kPlayersPerTeam ? -9.0f : 9.0f) + 2.0f * static_cast<float>(slot % 3)};
      b.height = 1.68f + 0.026f * static_cast<float>((slot * 5 + i / match::kPlayersPerTeam) % 12);
      f.active[k] = true;
      cast.onPitch[k] = true;
      cast.team[k] = i < match::kPlayersPerTeam ? 0 : 1;
      cast.rating[k] = 70 + slot;
      cast.keeper[k] = slot == 0;
      cast.names[k] = "Jogador " + std::to_string(i + 1);
    }
    const int first = p.champion * match::kPlayersPerTeam, captain = first + 7;
    cast.captainRank[static_cast<size_t>(captain)] = 1;
    f.players[static_cast<size_t>(captain)].height = p.captain;
    for (int k = 0, slot = 1; k < p.gone && slot < match::kPlayersPerTeam; ++slot) {
      if (first + slot == captain) continue;
      cast.onPitch[static_cast<size_t>(first + slot)] = f.active[static_cast<size_t>(first + slot)] = false;
      ++k;
    }
    f.officialsVisible = true;
    for (int k = 0; k < render::kSceneOfficials; ++k) f.officials[static_cast<size_t>(k)].pos = {-1.5f + 1.5f * static_cast<float>(k), 0.0f};
    cast.homeName = "Casa";
    cast.awayName = "Visitante";
    cast.competition = "Copa de Teste";
    cast.trophy = render::TrophyModel::handling(p.trophy);
    cast.seed = p.seed;
    c.start(f, cast, st);
    out = f;
    for (int i = 0; i < kCast; ++i) {
      style[static_cast<size_t>(i)].readyStance = false;
      style[static_cast<size_t>(i)].seed = static_cast<uint32_t>(i) * 7919u;
      if (i >= render::kSceneFigures)
        style[static_cast<size_t>(i)].role = i < kStaff0 ? render::FigureRole::Dignitary : render::FigureRole::Staff;
    }
  }

  const match::Body& bodyOf(int i) const {
    if (i < render::kScenePlayers) return out.players[static_cast<size_t>(i)];
    if (i < render::kSceneFigures) return out.officials[static_cast<size_t>(i - render::kScenePlayers)];
    return out.extras[static_cast<size_t>(i - render::kSceneFigures)];
  }

  void step() {
    c.update(dt, crowd);
    time += dt;
    show();
  }
  void show() {
    c.fillFrame(out);
    c.driveCamera(cam, dt);
    for (int i = 0; i < kCast; ++i) {
      const auto k = static_cast<size_t>(i);
      drawn[k] = i < render::kScenePlayers     ? out.active[k]
                 : i < render::kSceneFigures ? out.officialsVisible
                                             : out.extrasActive[k - static_cast<size_t>(render::kSceneFigures)];
      if (!drawn[k]) continue;
      const match::Body& b = bodyOf(i);
      style[k].heightScale = match::hold::bodyScale(b.height);
      if (placed[k] != out.ceremony.placed[k]) placed[k] = out.ceremony.placed[k], anim[k] = render::AnimState{};
      anim[k].gazeAt = out.ceremony.gaze[k].at;
      anim[k].gazeWeight = out.ceremony.gaze[k].weight;
      render::PlayerModel::computePose(b, style[k], time, dt, anim[k], pose[k]);
    }
    cupShown = render::CeremonyRenderer::trophyPlace(out.ceremony, pose.data(), drawn.data(), kCast, &cup);
  }
  // A point of the trophy: `y` up its axis, in the world.
  Vector3 onCup(float y) const {
    const float yaw = cup.yawDeg * DEG2RAD;
    const Vector3 fwd{std::sin(yaw), 0.0f, std::cos(yaw)};
    return Vector3Add(cup.foot, Vector3{-fwd.x * y * std::sin(cup.tilt), y * std::cos(cup.tilt), -fwd.z * y * std::sin(cup.tilt)});
  }
};

struct Worst {
  float value = 0.0f, at = 0.0f;
  int a = -1, b = -1;
  CeremonyStep step = CeremonyStep::Whistle;
  const char *p = "", *q = "";
  void take(float v, const Show& s, int i, int j, const char* x, const char* y) {
    if (v <= value) return;
    value = v, at = s.c.stepTime(), a = i, b = j, step = s.c.step(), p = x, q = y;
  }
  std::string say() const {
    char t[200];
    std::snprintf(t, sizeof(t), "%.3f m (%s %.2f s, %d %s / %d %s)", static_cast<double>(value), ceremonyStepKey(step), static_cast<double>(at), a, p, b, q);
    return t;
  }
};

}  // namespace

TEST_CASE("entrega: ninguém atravessa outra pessoa, o pedestal ou a taça — das medalhas à foto, com as três taças") {
  if (!rsftest::glWindow()) return;
  render::SceneFont font;
  render::StadiumModel st;
  REQUIRE(st.init(bowl(), render::BoardContent{}, 1, font, nullptr));
  const Plan plans[] = {{0, 0, 1.80f, 1234u, 0}, {1, 1, 1.66f, 77u, 1}, {2, 0, 1.97f, 5u, 0}, {1, 0, 1.88f, 901u, 4}};
  for (const Plan& plan : plans) {
    const Outline cup = outlineOf(plan.trophy);
    Show s(st, plan);
    s.c.jumpTo(CeremonyStep::Preparation);
    std::array<Worst, matchday::kCeremonySteps + 1> people, pedestal, trophy;
    float nearest = 9.0f;
    int frames = 0;
    while (!s.c.done() && frames < 60 * 150) {
      s.step();
      ++frames;
      if (s.c.done()) break;
      const auto at = static_cast<size_t>(s.c.step());
      std::array<std::vector<Capsule>, kCast> body;
      for (int i = 0; i < kCast; ++i)
        if (s.drawn[static_cast<size_t>(i)]) body[static_cast<size_t>(i)] = solids(s.pose[static_cast<size_t>(i)], s.style[static_cast<size_t>(i)].heightScale);
      for (int i = 0; i < kCast; ++i) {
        if (body[static_cast<size_t>(i)].empty()) continue;
        const Vector2 pi = s.c.position(i);
        for (int j = i + 1; j < kCast; ++j) {
          if (body[static_cast<size_t>(j)].empty()) continue;
          const Vector2 pj = s.c.position(j);
          const float d = std::hypot(pi.x - pj.x, pi.y - pj.y);
          if (s.c.step() != CeremonyStep::Lap) nearest = std::min(nearest, d);
          if (d > 1.9f) continue;
          for (const Capsule& x : body[static_cast<size_t>(i)])
            for (const Capsule& y : body[static_cast<size_t>(j)]) people[at].take(x.r + y.r - between(x, y), s, i, j, x.what, y.what);
        }
        // the pedestal and the trophy: samples along each solid
        for (const Capsule& x : body[static_cast<size_t>(i)])
          for (int k = 0; k <= 8; ++k) {
            const Vector3 p = Vector3Lerp(x.a, x.b, static_cast<float>(k) / 8.0f);
            if (s.out.ceremony.plinth) {
              const float r = pedestalRadius(p.y - s.out.ceremony.plinthAt.y);
              if (r > 0.0f) pedestal[at].take(r + x.r - std::hypot(p.x - s.out.ceremony.plinthAt.x, p.z - s.out.ceremony.plinthAt.z), s, i, -1, x.what, "pedestal");
            }
            if (s.cupShown) {
              const Vector3 foot = s.onCup(0.0f), up = Vector3Subtract(s.onCup(1.0f), foot), v = Vector3Subtract(p, foot);
              const float y = Vector3DotProduct(v, up), r = cup.at(cup.body, y);
              // (the hands and the wrists of whoever holds it are on it)
              const bool holding = i == s.c.captain() && s.c.trophyHeld() && x.what[0] == 'a';
              if (r > 0.0f && !holding) trophy[at].take(r + x.r - Vector3Length(Vector3Subtract(v, Vector3Scale(up, y))), s, i, -1, x.what, "taça");
            }
          }
      }
    }
    std::printf("    taça %d, capitão de %.2f m, campeão %d, %d expulsos: %.1f s; mais perto %.2f m\n", plan.trophy, static_cast<double>(plan.captain),
                plan.champion, plan.gone, static_cast<double>(frames * s.dt), static_cast<double>(nearest));
    REQUIRE(s.c.done());
    for (size_t k = 0; k < people.size(); ++k) {
      if (people[k].value > 0.0f) std::printf("      pessoas  %s\n", people[k].say().c_str());
      if (pedestal[k].value > 0.0f) std::printf("      pedestal %s\n", pedestal[k].say().c_str());
      if (trophy[k].value > 0.0f) std::printf("      taça     %s\n", trophy[k].say().c_str());
      CHECK(people[k].value < 0.05f);
      CHECK(pedestal[k].value < 0.02f);
      CHECK(trophy[k].value < 0.03f);
    }
  }
  st.shutdown();
}

TEST_CASE("entrega: as mãos ficam na taça e ela nunca salta — as três taças, capitães de 1,62 m a 1,98 m") {
  if (!rsftest::glWindow()) return;
  render::SceneFont font;
  render::StadiumModel st;
  REQUIRE(st.init(bowl(), render::BoardContent{}, 1, font, nullptr));
  for (int model = 0; model < 3; ++model) {
    const Outline cup = outlineOf(model);
    for (float height : {1.62f, 1.80f, 1.98f}) {
      Show s(st, {model, model == 1 ? 1 : 0, height, 31u + static_cast<uint32_t>(model), 0});
      s.c.jumpTo(CeremonyStep::Trophy);
      float hands = 0.0f, over = 0.0f, apart = 0.0f, level = 0.0f, wide = 0.0f, fast = 0.0f, handover = 0.0f, handsAt = 0.0f, fastAt = 0.0f, kiss = 9.0f, top = 0.0f;
      const char *handsIn = "", *fastIn = "";
      Vector3 was{};
      uint16_t cut = 0;
      bool before = false;
      while (!s.c.done()) {
        s.step();
        if (s.c.done()) break;
        const auto& f = s.out.ceremony;
        const int i = s.c.captain();
        const match::Body& b = s.bodyOf(i);
        const render::Pose& p = s.pose[static_cast<size_t>(i)];
        const float hs = s.style[static_cast<size_t>(i)].heightScale;
        CHECK(s.cupShown);
        // the trophy moves like something carried: no jump but at a cut
        const uint16_t placed = f.placed[static_cast<size_t>(i)];
        if (before && placed == cut) {
          const float v = Vector3Distance(s.cup.foot, was) / s.dt;
          if (v > fast) fast = v, fastAt = s.c.stepTime(), fastIn = ceremonyStepKey(s.c.step());
        }
        was = s.cup.foot, cut = placed, before = true;
        if (f.holder != i || s.c.trophyHeldFor() < TitleCeremony::kReached) continue;
        // where the ceremony wants his hands, and where they are (overhead
        // the arms are stretched: on his way they may be a little short of it)
        const Vector3 lead{std::cos(b.facing), 0.0f, std::sin(b.facing)}, left{std::sin(b.facing), 0.0f, -std::cos(b.facing)};
        Vector3 mid{b.pos.x, b.floorY + b.holdFrom.y * hs, b.pos.y};
        mid = Vector3Add(mid, Vector3Add(Vector3Scale(lead, b.holdFrom.x * hs), Vector3Scale(left, b.holdFrom.z * hs)));
        const float half = b.actDir.x;
        const float off = std::max(Vector3Distance(p.handL, Vector3Add(mid, Vector3Scale(left, half))),
                                   Vector3Distance(p.handR, Vector3Subtract(mid, Vector3Scale(left, half))));
        if (s.c.trophyLift() > 0.5f) over = std::max(over, off);
        else if (off > hands) hands = off, handsAt = s.c.stepTime(), handsIn = ceremonyStepKey(s.c.step());
        apart = std::max(apart, std::fabs(Vector3Distance(p.handL, p.handR) - 2.0f * half));
        level = std::max(level, std::fabs(p.handL.y - p.handR.y));
        // taking it off the pedestal, his hands already where it stands
        if (f.grab > 0.0f && f.grab < 1.0f)
          handover = std::max(handover, Vector3Distance(Vector3Scale(Vector3Add(p.handL, p.handR), 0.5f), s.onCup(f.gripHeight)));
        // the palms against it, not in it nor away from it
        if (f.grab >= 1.0f) wide = std::max(wide, std::fabs(half - cup.at(cup.wide, f.gripHeight) - 0.02f));
        // his lips on it at the kiss, and it goes over his head at the lift
        if (s.c.trophyKiss() > 0.999f) {
          const Vector3 lips = Vector3Transform(Vector3Transform(Vector3{0.0f, 1.6045f, 0.1f}, p.skin[render::kHead]), p.model);
          const Vector3 foot = s.onCup(0.0f), up = Vector3Subtract(s.onCup(1.0f), foot), v = Vector3Subtract(lips, foot);
          const float y = Vector3DotProduct(v, up);
          const Vector2 at = render::TrophyModel::handling(model).kiss;
          kiss = std::min(kiss, std::hypot(Vector3Length(Vector3Subtract(v, Vector3Scale(up, y))) - at.x, 0.4f * (y - at.y)));
        }
        if (s.c.step() == CeremonyStep::Lift && s.c.trophyLift() > 0.999f) {
          const Vector3 crown = Vector3Transform(Vector3Transform(Vector3{0.0f, 1.778f, 0.0f}, p.skin[render::kHead]), p.model);
          top = std::max(top, s.cup.foot.y - crown.y);
        }
      }
      std::printf(
          "    taça %d, capitão de %.2f m: mãos a %.1f cm do lugar (%s %.2f s; erguida %.1f), entre elas %.1f cm, desnível %.1f cm, folga na taça %.1f cm, "
          "passagem %.1f cm, até %.2f m/s (%s %.2f s), beijo a %.1f cm, %.0f cm acima da cabeça\n",
          model, static_cast<double>(height), static_cast<double>(100.0f * hands), handsIn, static_cast<double>(handsAt),
          static_cast<double>(100.0f * over), static_cast<double>(100.0f * apart), static_cast<double>(100.0f * level), static_cast<double>(100.0f * wide), static_cast<double>(100.0f * handover), static_cast<double>(fast),
          fastIn, static_cast<double>(fastAt), static_cast<double>(100.0f * kiss), static_cast<double>(100.0f * top));
      CHECK(hands < 0.03f);
      CHECK(over < 0.08f);
      CHECK(apart < 0.02f);
      CHECK(level < 0.03f);
      CHECK(wide < 0.05f);
      CHECK(handover < 0.03f);
      CHECK(fast < 3.5f);
      CHECK(kiss < 0.03f);
      CHECK(top > 0.08f);
    }
  }
  st.shutdown();
}

TEST_CASE("entrega: o rosto do capitão aparece para a câmera ao mostrar a taça, na espera, com ela erguida e na foto") {
  if (!rsftest::glWindow()) return;
  render::SceneFont font;
  render::StadiumModel st;
  REQUIRE(st.init(bowl(), render::BoardContent{}, 1, font, nullptr));
  const Plan plans[] = {{0, 0, 1.80f, 1234u, 0}, {1, 1, 1.64f, 77u, 0}, {2, 0, 1.97f, 5u, 0}, {0, 1, 1.66f, 9u, 3}, {2, 1, 1.70f, 15u, 0}, {1, 0, 1.90f, 21u, 0}};
  for (const Plan& plan : plans) {
    const Outline cup = outlineOf(plan.trophy);
    Show s(st, plan);
    s.c.jumpTo(CeremonyStep::Trophy);
    struct Share {
      int seen = 0, of = 0;
      float worst = -1.0f;
      const char* by = "";
    };
    std::array<Share, 4> share;  // showing it, the end of the wait, overhead, the photo
    const char* names[] = {"mostrando", "espera", "erguida", "foto"};
    std::string blocked[4];
    while (!s.c.done()) {
      s.step();
      if (s.c.done()) break;
      const float held = s.c.trophyHeldFor(), t = s.c.stepTime();
      int k = -1;
      if (s.c.step() == CeremonyStep::Trophy && held > TitleCeremony::kKissed + 0.6f && held < TitleCeremony::kShown) k = 0;
      if (s.c.step() == CeremonyStep::Suspense && t > 1.55f) k = 1;  // (before that he looks round to the others)
      if (s.c.step() == CeremonyStep::Lift && t > 1.1f) k = 2;
      if (s.c.step() == CeremonyStep::Photo) k = 3;
      if (k < 0) continue;
      const int i = s.c.captain();
      const render::Pose& p = s.pose[static_cast<size_t>(i)];
      const Vector3 cam = s.cam.camera().position;
      auto head = [&](Vector3 bind) { return Vector3Transform(Vector3Transform(bind, p.skin[render::kHead]), p.model); };
      const Vector3 nose = Vector3Normalize(Vector3Subtract(head({0.0f, 1.64f, 0.3f}), head({0.0f, 1.64f, 0.0f})));
      std::array<std::vector<Capsule>, kCast> body;
      for (int j = 0; j < kCast; ++j)
        if (s.drawn[static_cast<size_t>(j)]) body[static_cast<size_t>(j)] = solids(s.pose[static_cast<size_t>(j)], s.style[static_cast<size_t>(j)].heightScale);
      // an eye, the other one, the nose, the mouth
      int clear = 0;
      const char* by = "";
      for (Vector3 bind : {Vector3{0.032f, 1.68f, 0.105f}, Vector3{-0.032f, 1.68f, 0.105f}, Vector3{0.0f, 1.645f, 0.13f}, Vector3{0.0f, 1.6045f, 0.105f}}) {
        const Vector3 at = head(bind), to = Vector3Normalize(Vector3Subtract(cam, at));
        const Capsule ray{Vector3Add(at, Vector3Scale(to, 0.01f)), cam, 0.0f, ""};
        bool hidden = Vector3DotProduct(nose, to) < 0.2f;
        if (hidden) by = "virado";
        for (int j = 0; j < kCast && !hidden; ++j)
          for (const Capsule& x : body[static_cast<size_t>(j)]) {
            if (j == i && (x.what[0] == 't' || x.what == std::string("cabeça"))) continue;
            if (between(ray, x) < 0.85f * x.r) hidden = true, by = j == i ? "os braços" : "um companheiro";
          }
        for (float d = 0.01f; d < 1.4f && !hidden; d += 0.01f) {
          const Vector3 foot = s.onCup(0.0f), up = Vector3Subtract(s.onCup(1.0f), foot), v = Vector3Subtract(Vector3Add(at, Vector3Scale(to, d)), foot);
          const float y = Vector3DotProduct(v, up);
          if (Vector3Length(Vector3Subtract(v, Vector3Scale(up, y))) < cup.at(cup.body, y)) hidden = true, by = "a taça";
        }
        clear += hidden ? 0 : 1;
      }
      Share& q = share[static_cast<size_t>(k)];
      ++q.of;
      if (clear >= 2) ++q.seen;
      else if (blocked[k].empty()) blocked[k] = std::string(by) + " aos " + std::to_string(t).substr(0, 4) + " s";
    }
    std::printf("    taça %d, capitão de %.2f m:", plan.trophy, static_cast<double>(plan.captain));
    for (size_t k = 0; k < share.size(); ++k) {
      const float part = static_cast<float>(share[k].seen) / static_cast<float>(std::max(1, share[k].of));
      std::printf(" %s %.0f%%%s%s%s", names[k], static_cast<double>(100.0f * part), blocked[k].empty() ? "" : " (", blocked[k].c_str(), blocked[k].empty() ? "" : ")");
      CHECK(share[k].of > 30);
      CHECK(part > 0.82f);
    }
    std::printf("\n");
  }
  st.shutdown();
}

TEST_CASE("entrega: os companheiros pulam juntos, no compasso de quem ergue a taça") {
  if (!rsftest::glWindow()) return;
  render::SceneFont font;
  render::StadiumModel st;
  REQUIRE(st.init(bowl(), render::BoardContent{}, 1, font, nullptr));
  for (uint32_t seed : {3u, 71u}) {
    Show s(st, {1, 0, 1.80f, seed, 0});
    s.c.jumpTo(CeremonyStep::Lift);
    float cheer = 0.0f, airborne = 0.0f, grounded = 0.0f, highest = 0.0f;
    int inBeat = 0, onBeat = 0;
    while (s.c.step() <= CeremonyStep::Aerial) {
      s.step();
      cheer += s.dt;
      if (cheer < TitleCeremony::kBeat0 + 0.05f) continue;
      const float u = std::fmod(cheer - TitleCeremony::kBeat0, TitleCeremony::kBeat) / TitleCeremony::kBeat;
      int mates = 0, up = 0;
      for (int i = 0; i < kCast; ++i) {
        if (i == s.c.captain() || !s.c.hasMedal(i) || !s.drawn[static_cast<size_t>(i)]) continue;
        ++mates;
        const render::Pose& p = s.pose[static_cast<size_t>(i)];
        const float hs = s.style[static_cast<size_t>(i)].heightScale;
        auto ankle = [&](int bone) { return Vector3Transform(Vector3Transform(render::restJoint(bone), p.skin[static_cast<size_t>(bone)]), p.model).y; };
        const float lift = std::min(ankle(render::kFootL), ankle(render::kFootR)) - s.bodyOf(i).floorY - 0.085f * hs;
        highest = std::max(highest, lift);
        up += lift > 0.12f ? 1 : 0;
      }
      if (mates == 0) continue;
      const float part = static_cast<float>(up) / static_cast<float>(mates);
      if (u > 0.44f && u < 0.56f) airborne += part, ++inBeat;
      if (u < 0.08f || u > 0.94f) grounded += part, ++onBeat;
    }
    REQUIRE(inBeat > 0 && onBeat > 0);
    airborne /= static_cast<float>(inBeat), grounded /= static_cast<float>(onBeat);
    std::printf("    no ar no meio do compasso: %.0f%%; na batida: %.0f%%; salto mais alto %.2f m\n", static_cast<double>(100.0f * airborne),
                static_cast<double>(100.0f * grounded), static_cast<double>(highest));
    CHECK(airborne > 0.35f);
    CHECK(grounded < 0.04f);
    CHECK(highest > 0.3f && highest < 0.6f);
  }
  st.shutdown();
}

TEST_CASE("entrega: Espaço em qualquer instante leva a um momento inteiro — medalhas no peito, taça nas mãos ou no pedestal, ninguém em cima de ninguém") {
  if (!rsftest::glWindow()) return;
  render::SceneFont font;
  render::StadiumModel st;
  REQUIRE(st.init(bowl(), render::BoardContent{}, 1, font, nullptr));
  uint32_t rng = 20261223u;
  auto rnd = [&] {
    rng = rng * 1664525u + 1013904223u;
    return static_cast<float>((rng >> 8) & 0xFFFFu) / 65536.0f;
  };
  float nearest = 9.0f, through = 0.0f;
  std::string pair;
  Worst worst;
  for (int run = 0; run < 14; ++run) {
    Show s(st, {run % 3, run % 2, 1.64f + 0.03f * static_cast<float>(run % 11), 100u + static_cast<uint32_t>(run), run % 4});
    s.c.jumpTo(CeremonyStep::Fans);
    for (int press = 0; press < 12 && !s.c.done(); ++press) {
      const CeremonyStep was = s.c.step();
      const float wait = rnd() * (rnd() < 0.4f ? 0.6f : 0.95f * s.c.stepLength());
      for (float t = 0.0f; t < wait && s.c.step() == was; t += s.dt) s.step();
      if (s.c.step() == was) {
        s.c.next();
        CHECK(static_cast<int>(s.c.step()) == static_cast<int>(was) + 1);
      }
      if (s.c.done()) break;
      // the first moment of the new picture
      for (int k = 0; k < 12 && !s.c.done(); ++k) {
        s.step();
        const CeremonyStep now = s.c.step();
        const auto& f = s.out.ceremony;
        CHECK(f.podium == (now >= CeremonyStep::Preparation));
        if (now >= CeremonyStep::Trophy) CHECK_EQ(s.c.medalsGiven(), s.c.medalsDue());
        if (now >= CeremonyStep::Suspense) CHECK(s.c.trophyHeld());
        if (now >= CeremonyStep::Preparation) {
          CHECK(s.cupShown);
          const match::Body& b = s.bodyOf(s.c.captain());
          if (s.c.trophyHeld()) CHECK(std::hypot(s.cup.foot.x - b.pos.x, s.cup.foot.z - b.pos.y) < 0.75f && s.cup.foot.y > b.floorY + 0.9f);
          else CHECK(Vector3Distance(s.cup.foot, Vector3{pd::kPlinth.x, pd::kHeight + pd::kPlinthHeight, pd::kPlinth.y}) < 0.01f);
          std::array<std::vector<Capsule>, kCast> body;
          for (int i = 0; i < kCast; ++i)
            if (s.drawn[static_cast<size_t>(i)]) body[static_cast<size_t>(i)] = solids(s.pose[static_cast<size_t>(i)], s.style[static_cast<size_t>(i)].heightScale);
          for (int i = 0; i < kCast; ++i)
            for (int j = i + 1; j < kCast; ++j) {
              if (body[static_cast<size_t>(i)].empty() || body[static_cast<size_t>(j)].empty()) continue;
              const float d = std::hypot(s.c.position(i).x - s.c.position(j).x, s.c.position(i).y - s.c.position(j).y);
              if (d < nearest)
                nearest = d, pair = std::string(ceremonyStepKey(now)) + " " + std::to_string(s.c.stepTime()).substr(0, 4) + " s, " + std::to_string(i) + " e " + std::to_string(j);
              if (d > 1.9f) continue;
              for (const Capsule& x : body[static_cast<size_t>(i)])
                for (const Capsule& y : body[static_cast<size_t>(j)]) worst.take(x.r + y.r - between(x, y), s, i, j, x.what, y.what);
            }
        }
      }
    }
    through = std::max(through, worst.value);
  }
  std::printf("    mais perto %.2f m (%s); %s\n", static_cast<double>(nearest), pair.c_str(), worst.say().c_str());
  CHECK(nearest > 0.55f);
  CHECK(through < 0.08f);
  st.shutdown();
}

TEST_CASE("entrega: a 30, 60 e 144 quadros por segundo a cerimônia dura o mesmo e termina igual") {
  if (!rsftest::glWindow()) return;
  render::SceneFont font;
  render::StadiumModel st;
  REQUIRE(st.init(bowl(), render::BoardContent{}, 1, font, nullptr));
  std::array<float, 3> total{}, held{}, medal{};
  std::array<std::array<Vector2, kCast>, 3> end{};
  const float rates[] = {30.0f, 60.0f, 144.0f};
  for (size_t k = 0; k < 3; ++k) {
    Show s(st, {0, 0, 1.80f, 42u, 0, 1.0f / rates[k]});
    while (!s.c.done() && s.time < 200.0f) {
      s.c.update(s.dt, s.crowd);
      s.time += s.dt;
      if (medal[k] == 0.0f && s.c.hasMedal(s.c.captain())) medal[k] = s.time;
      if (held[k] == 0.0f && s.c.trophyHeld()) held[k] = s.time;
      if (s.c.step() == CeremonyStep::Photo)
        for (int i = 0; i < kCast; ++i) end[k][static_cast<size_t>(i)] = s.c.visible(i) ? s.c.position(i) : Vector2{0.0f, -99.0f};
    }
    total[k] = s.time;
    std::printf("    %.0f q/s: medalha do capitão %.2f s, mãos na taça %.2f s, fim %.2f s\n", static_cast<double>(rates[k]), static_cast<double>(medal[k]),
                static_cast<double>(held[k]), static_cast<double>(total[k]));
  }
  for (size_t k : {size_t{0}, size_t{2}}) {
    CHECK(std::fabs(total[k] - total[1]) < 1.0f);
    CHECK(std::fabs(held[k] - held[1]) < 1.0f);
    for (size_t i = 0; i < static_cast<size_t>(kCast); ++i) CHECK(std::hypot(end[k][i].x - end[1][i].x, end[k][i].y - end[1][i].y) < 0.25f);
  }
  st.shutdown();
}
