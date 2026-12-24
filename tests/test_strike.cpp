// Kicks in whole matches (stage 3, §8.1, §8.2): what the match knows of a kick
// ahead of time and what the figure makes of it (render/Strike).
//  - From the first step of a kick the match says where the ball will be as it
//    is struck, and which way the body will be turned: near enough at once,
//    nearly exactly in the last steps.
//  - In the picture of the strike the boot of the foot that kicks is on the
//    ball, neither beside it nor in it.
//  - On the way there, and after it, no joint is thrown from one place to
//    another between two pictures: the legs go on from where they were.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "TestFigure.hpp"
#include "TestFramework.hpp"
#include "controls/Bindings.hpp"
#include "leagues/Database.hpp"
#include "match/Match.hpp"
#include "match/TeamSheetBuilder.hpp"
#include "matchday/MatchSession.hpp"
#include "raymath.h"
#include "render/PlayerModel.hpp"

using namespace rsf;
using namespace rsf::render;
using match::Act;

namespace {

constexpr float kFrame = 1.0f / 60.0f;
constexpr size_t kPeople = 22;
constexpr float kNear = 6.0f;  // m from the ball: who is drawn here

Database& database() {
  static Database db;
  static bool loaded = false;
  if (!loaded) {
    AppPaths p;
    p.root = rsftest::root();
    p.saves = rsftest::tempDir("strike-db");
    std::string err;
    db.loadAll(p, &err);
    loaded = true;
  }
  return db;
}

match::MatchConfig config(uint64_t seed) {
  Database& db = database();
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

std::array<Vector3, kBoneCount> joints(const Pose& p) {
  std::array<Vector3, kBoneCount> j{};
  for (int i = 0; i < kBoneCount; ++i)
    j[static_cast<size_t>(i)] = Vector3Transform(Vector3Transform(restJoint(i), p.skin[static_cast<size_t>(i)]), p.model);
  return j;
}

// A kick of the match as it was struck.
struct Struck {
  float first = -1.0f, before = -1.0f;  // how far off the place of the ball was told as it began, and in the last step before (figure metres)
  float turn = 0.0f;                    // ... and the way he would be turned, as it began (rad)
  bool told = false;                    // from the very first step
  float gap = 1e9f;                     // the boot from the ball in the picture of the strike (m; below 0: in it)
  bool reach = false;                   // a ball a leg gets to from there
};

// What was seen of a few minutes of play around the ball.
struct Seen {
  std::vector<Struck> kicks;
  long frames = 0, during = 0;                   // pictures of players, and those of a kick
  std::array<int, 3> jolts{}, atKick{};          // joints further off the way they went than 0.12, 0.18, 0.25 m a picture
  float worst = 0.0f;
  std::string where;
};

const Seen& seen() {
  static Seen all;
  if (all.frames > 0) return all;
  controls::ControlMap map = controls::defaultControls();
  controls::AimInfo aim;
  std::array<FigureStyle, kPeople> st;
  std::vector<rsftest::BodyPoints> pts;
  std::array<std::array<std::vector<size_t>, 2>, kPeople> boots;  // left, right
  for (uint64_t seed : {uint64_t{40}, uint64_t{41}, uint64_t{42}}) {
    matchday::MatchSession session(config(seed));
    match::Match& m = session.match();
    if (pts.empty()) {
      for (size_t i = 0; i < st.size(); ++i) {
        rsftest::Who who;
        who.heightCm = static_cast<int>(std::lround(m.players[i].body.height * 100.0f));
        who.id = "chute-" + std::to_string(i);
        st[i] = rsftest::person(who);
        st[i].seed = static_cast<uint32_t>(100 + i);
        st[i].rightFooted = m.players[i].info.rightFooted();
        pts.emplace_back(st[i]);
        for (size_t v = 0; v < pts.back().size(); ++v)
          if (pts.back().slot(v) == kSlotBoots) {
            const int bone = pts.back().bone(v);
            boots[i][bone == kFootL || bone == kShinL ? 0 : 1].push_back(v);
          }
      }
    }
    struct Now {
      AnimState anim;
      int last = -10, since = 0;  // picture he was last drawn in; how many in a row
      std::array<Vector3, kBoneCount> was{}, before{};
      Act act = Act::None;
      bool struck = false;
      std::vector<Vector3> told;
      std::vector<float> turn;
      int blind = 0;
      float gap[2]{1e9f, 1e9f}, act_[2]{};  // the last two pictures: the boot from the ball, the clock of the act
    };
    std::array<Now, kPeople> now{};
    SceneFrame frame;
    float t = 0.0f;
    for (int f = 0; t < 130.0f; ++f, t += kFrame) {
      session.frame(kFrame, true, map, aim, false);
      session.fillFrame(frame, t);
      for (size_t k = 0; k < now.size(); ++k) {
        const match::Body& b = frame.players[k];
        if (!frame.active[k] || std::hypot(b.pos.x - frame.ball.pos.x, b.pos.y - frame.ball.pos.z) > kNear) continue;
        Now& n = now[k];
        if (n.last != f - 1) n = Now{};
        n.last = f;
        ++n.since, ++all.frames;
        Pose pose;
        PlayerModel::computePose(b, st[k], t, kFrame, n.anim, pose);
        const std::array<Vector3, kBoneCount> j = joints(pose);
        const bool kick = b.act == Act::Kick;
        if (kick && n.act != Act::Kick) n.told.clear(), n.turn.clear(), n.blind = 0;
        if (kick) ++all.during;
        // (a fall, a set of the scene and the like throw him about by right)
        if (n.since > 45 && b.act != Act::Fall && b.act != Act::GetUp && std::hypot(b.vel.x, b.vel.y) < 9.5f) {
          float jolt = 0.0f;
          int which = 0;
          for (int q = 0; q < kBoneCount; ++q) {
            const size_t z = static_cast<size_t>(q);
            const float v = Vector3Length(Vector3Add(Vector3Subtract(j[z], Vector3Scale(n.was[z], 2.0f)), n.before[z]));
            if (v > jolt) jolt = v, which = q;
          }
          const float limit[3] = {0.12f, 0.18f, 0.25f};
          for (size_t q = 0; q < 3; ++q)
            if (jolt > limit[q]) ++all.jolts[q], all.atKick[q] += kick ? 1 : 0;
          if (jolt > all.worst) {
            all.worst = jolt;
            char text[96];
            std::snprintf(text, sizeof text, "semente %d t %.3f jogador %d osso %d ação %d", static_cast<int>(seed), t, static_cast<int>(k), which,
                          static_cast<int>(b.act));
            all.where = text;
          }
        }
        n.before = n.was, n.was = j;
        if (kick && b.actHit < 0.0f) {
          if (b.actMeets) n.told.push_back(b.actBall), n.turn.push_back(b.actOff);
          else ++n.blind;
        }
        const int foot = n.anim.strike.plant == 0 ? 1 : 0;
        n.gap[1] = n.gap[0], n.act_[1] = n.act_[0];
        n.gap[0] = 1e9f, n.act_[0] = b.actTime;
        if (kick)
          for (size_t v : boots[k][static_cast<size_t>(foot)])
            n.gap[0] = std::min(n.gap[0], Vector3Distance(pts[k].at(pose, v), frame.ball.pos) - match::kBallRadius);
        const bool struck = kick && b.actHit >= 0.0f;
        if (struck && !n.struck && n.act == Act::Kick) {
          Struck s;
          s.told = n.blind == 0 && !n.told.empty();
          if (!n.told.empty()) {
            s.first = Vector3Distance(n.told.front(), b.actBall), s.before = Vector3Distance(n.told.back(), b.actBall);
            s.turn = std::fabs(std::remainder(n.turn.front() - b.actOff, 2.0f * PI));
          }
          // (the picture nearest to the touch: the step before the match has the ball go)
          const float met = b.actHit - match::kDt;
          const size_t nearest = std::fabs(n.act_[0] - met) <= std::fabs(n.act_[1] - met) ? 0 : 1;
          s.gap = n.gap[nearest];
          s.reach = std::hypot(b.actBall.x, b.actBall.z) < 0.72f && b.actBall.y < 0.6f;
          all.kicks.push_back(s);
        }
        n.struck = struck;
        n.act = b.act;
      }
    }
  }
  return all;
}

// The value below which a share of them are.
float below(std::vector<float> v, float share) {
  if (v.empty()) return 0.0f;
  std::sort(v.begin(), v.end());
  return v[std::min(v.size() - 1, static_cast<size_t>(share * static_cast<float>(v.size())))];
}

}  // namespace

TEST_CASE("chute na partida: desde o primeiro passo o jogo diz onde a bola vai estar no toque, e para onde o corpo vai estar virado") {
  REQUIRE(database().club("bra-flamengo") != nullptr);
  const Seen& s = seen();
  std::vector<float> first, before, turn;
  int told = 0;
  for (const Struck& k : s.kicks) {
    told += k.told ? 1 : 0;
    if (k.first >= 0.0f) first.push_back(k.first), before.push_back(k.before), turn.push_back(k.turn);
  }
  std::printf("    %d chutes, %d com a bola prevista desde o começo; erro no começo: metade até %.3f m, 90%% até %.3f m (corpo: 90%% até %.3f rad); "
              "no último passo antes: 95%% até %.3f m\n",
              static_cast<int>(s.kicks.size()), told, below(first, 0.5f), below(first, 0.9f), below(turn, 0.9f), below(before, 0.95f));
  CHECK(s.kicks.size() > 60);
  CHECK(told >= static_cast<int>(0.95f * static_cast<float>(s.kicks.size())));
  CHECK(below(first, 0.5f) < 0.03f);
  CHECK(below(first, 0.9f) < 0.12f);
  CHECK(below(turn, 0.9f) < 0.10f);
  CHECK(below(before, 0.95f) < 0.02f);
}

TEST_CASE("chute na partida: no quadro do toque a chuteira está na bola, em partidas inteiras") {
  const Seen& s = seen();
  std::vector<float> off;
  int reach = 0, beside = 0, in = 0;
  for (const Struck& k : s.kicks) {
    if (!k.reach) continue;  // (the match strikes balls a leg does not get to)
    ++reach;
    off.push_back(std::fabs(k.gap));
    beside += k.gap > 0.10f ? 1 : 0;
    in += k.gap < -0.06f ? 1 : 0;
  }
  std::printf("    %d chutes com a bola ao alcance da perna: a chuteira a até %.3f m da bola na metade deles, %.3f m em 90%%; a mais de 10 cm em %d, "
              "mais de 6 cm dentro dela em %d\n",
              reach, below(off, 0.5f), below(off, 0.9f), beside, in);
  CHECK(reach > 50);
  CHECK(below(off, 0.5f) < 0.025f);
  CHECK(below(off, 0.9f) < 0.05f);
  CHECK(beside <= reach / 25);
  CHECK(in <= reach / 25);
}

TEST_CASE("chute na partida: ninguém tem uma junta jogada de um quadro para o outro, chutando, correndo ou voltando a correr") {
  const Seen& s = seen();
  std::printf("    %ld quadros de jogadores perto da bola, %ld chutando: trancos de mais de 12, 18 e 25 cm: %d, %d e %d (durante o chute %d, %d e %d); "
              "o maior %.3f m (%s)\n",
              s.frames, s.during, s.jolts[0], s.jolts[1], s.jolts[2], s.atKick[0], s.atKick[1], s.atKick[2], s.worst, s.where.c_str());
  const float kicks = static_cast<float>(s.kicks.size()), thousand = static_cast<float>(s.frames) / 1000.0f;
  CHECK(s.frames > 20000);
  // before: more than two for each kick, one in four of more than 25 cm
  CHECK(static_cast<float>(s.atKick[0]) < 0.5f * kicks);
  CHECK(static_cast<float>(s.atKick[1]) < 0.08f * kicks);
  CHECK(static_cast<float>(s.jolts[0]) < 12.0f * thousand);
  CHECK(static_cast<float>(s.jolts[1]) < 3.0f * thousand);
}
