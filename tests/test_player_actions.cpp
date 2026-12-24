// Kicks, standing tackles and headers of the procedural footballer: the
// supporting foot stays where it is put down, nothing goes into the grass,
// the boot is at the ball and the leg goes through it the moment the ball is
// struck (however long the ball took to come) and the walking/running goes on
// from the feet the action leaves.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "TestFigure.hpp"
#include "TestFramework.hpp"
#include "match/BallHold.hpp"
#include "match/MatchPlayer.hpp"
#include "raymath.h"
#include "render/PlayerModel.hpp"

using namespace rsf;
using namespace rsf::render;
using match::Act;
using match::KickType;

namespace {

constexpr float kDt = 1.0f / 60.0f;
constexpr float kBallAhead = 0.38f;  // m: how far ahead of his body the ball is as he strikes it

Vector3 solePoint(const Pose& p, int foot, float z) {
  float x = foot == 0 ? 0.10f : -0.10f;
  return Vector3Transform(Vector3Transform({x, 0.004f, z}, p.skin[foot == 0 ? kFootL : kFootR]), p.model);
}
Vector3 ankleOf(const Pose& p, int foot) {
  float x = foot == 0 ? 0.10f : -0.10f;
  return Vector3Transform(Vector3Transform({x, 0.085f, 0.0f}, p.skin[foot == 0 ? kFootL : kFootR]), p.model);
}

struct ActionRun {
  float meanSlip = 0, maxSlip = 0;  // a sole on the grass in two frames running: how far it moved (m/s)
  int groundFrames = 0;
  float lowestSole = 1;             // below 0: into the grass
  // at the frame the boot meets the ball (the step before the match strikes
  // it: in that step the ball goes, and that is where the renderer draws it)
  float gap = 1e9f;                 // the kicking boot from the ball (m; below 0: in it)
  float kickAhead = 0;              // kicking ankle ahead of the supporting one, along the kick
  float plantBeside = 0;            // the supporting ankle to its own side of the ball
  float kickToe = 1;                // height of the tip of the kicking boot
  float kickSpeed = 0;              // forward speed of the kicking ankle (m/s)
  float bodySpeed = 0;
  float kickTurn = 0;               // the kicking boot turned out (+, the inside of it to the ball) or in (-), sin of the angle
  float trunkLean = 0;              // the head ahead of the pelvis along the kick (m): over the ball (+) or back (-)
  float followAcross = 0;           // the kicking ankle at the top of the follow-through: across the body (+) or out to its side (-), m
  float followHigh = 0;             // and its height (m)
  // header: frames between the highest head and the frame the ball is met,
  // and how fast the head goes forward then (m/s, the body's speed taken off)
  int headPeakOff = 99;
  float headThrough = 0;
};

// Runs straight on at `v`, starts the action at 2 s and runs on for a second
// after it, the way the match does it: each step the act time goes on, the
// ball is struck once the wind-up is over and the ball has come (`hitDelay`
// after the wind-up; meanwhile the match tells in how many steps it expects
// it: here `etaLate` times too long, an error that shrinks as the ball comes
// near, as the match's does), the follow-through goes on for hold::kFollow
// after the strike, and the body brakes to about half speed (as fast as the
// match lets a player brake) while kicking or heading.
ActionRun runAction(Act act, KickType kt, float v, float dur, float param, bool rightFooted = true, float hitDelay = 0.0f,
                    float etaLate = 0.0f, bool shaped = false, Vector2 contact = {0.0f, 0.0f}) {
  FigureStyle st = rsftest::person();
  st.seed = 11;
  st.rightFooted = rightFooted;
  const rsftest::BodyPoints points(st);
  match::Body b;
  b.height = 1.8f;
  b.vel = {v, 0.0f};
  AnimState s;
  Pose pose;
  ActionRun r;
  const float t0 = 2.0f;
  const float accel = 6.3f;  // MatchPlayer::accel() of an average player
  float end = -1.0f;
  bool started = false;
  Vector3 lastHe[2]{{0, 1, 0}, {0, 1, 0}}, lastTo[2]{{0, 1, 0}, {0, 1, 0}};
  Vector3 lastKickAnkle{}, lastHead{};
  float headBest = -1.0f;
  int headBestFrame = 0, metFrame = -1;
  double slipSum = 0;
  for (int f = 0; f < 300; ++f) {
    float t = f * kDt;
    if (!started && t >= t0) {
      started = true;
      b.act = act;
      b.actTime = 0.0f;
      b.actDur = dur;
      b.actDir = {1.0f, 0.0f};
      b.actParam = param;
      b.actKick = kt;
      b.actHit = -1.0f;
      b.actShaped = shaped;
      b.actContact = contact;
      b.actMeets = act == Act::Kick;
      b.actBall = {kBallAhead, match::kBallRadius, 0.0f};
    }
    if (b.act != Act::None) {
      b.actTime += kDt;
      if (act != Act::Tackle && b.actHit < 0.0f) {
        float strike = dur + hitDelay;
        if (b.actTime >= strike - 1e-4f) {
          b.actHit = b.actTime;
          b.actEta = -1.0f;
        } else {
          int steps = 0;  // (the act clock as the match runs it)
          for (float at = b.actTime; at < strike - 1e-4f; at += kDt) ++steps;
          b.actEta = static_cast<float>(steps) * kDt * (1.0f + etaLate);
          if (steps == 1) metFrame = f;
        }
      }
      bool over = act == Act::Tackle ? b.actTime >= dur : (b.actHit >= 0.0f && b.actTime >= b.actHit + match::hold::kFollow);
      if (over) {
        b.act = Act::None;
        b.actEta = -1.0f;
        end = t;
      }
    }
    float want = (b.act == Act::Kick || b.act == Act::Header) ? 0.55f * v : (b.act == Act::Tackle ? 0.6f * v : v);
    float dv = want - b.vel.x, maxDv = accel * (dv < 0.0f ? 1.7f : 1.0f) * kDt;
    b.vel.x += std::clamp(dv, -maxDv, maxDv);
    b.vel.y = 0.0f;
    b.pos = {b.pos.x + b.vel.x * kDt, b.pos.y};
    PlayerModel::computePose(b, st, t, kDt, s, pose);
    bool window = t >= t0 - 0.2f && (end < 0.0f || t <= end + 0.8f);
    for (int k = 0; k < 2; ++k) {
      Vector3 he = solePoint(pose, k, -0.055f), to = solePoint(pose, k, 0.205f);
      if (window) {
        r.lowestSole = std::min(r.lowestSole, std::min(he.y, to.y));
        // the heel and the tip of the boot: each one that touches the grass
        // in this frame and the last (a foot coming down flat about its heel
        // moves its toes, but not along the grass)
        float sl = -1.0f;
        if (he.y < 0.004f && lastHe[k].y < 0.004f) sl = std::hypot(he.x - lastHe[k].x, he.z - lastHe[k].z) / kDt;
        if (to.y < 0.004f && lastTo[k].y < 0.004f) sl = std::max(sl, std::hypot(to.x - lastTo[k].x, to.z - lastTo[k].z) / kDt);
        if (sl >= 0.0f) {
          slipSum += sl;
          ++r.groundFrames;
          r.maxSlip = std::max(r.maxSlip, sl);
        }
      }
      lastHe[k] = he;
      lastTo[k] = to;
    }
    int kick = s.strike.plant == 0 ? 1 : 0;
    Vector3 ka = ankleOf(pose, kick);
    if (f == metFrame && act == Act::Kick) {
      const Vector3 ball{b.pos.x + kBallAhead, match::kBallRadius, b.pos.y}, stands = ankleOf(pose, s.strike.plant);
      for (size_t i = 0; i < points.size(); ++i)
        if (points.slot(i) == kSlotBoots && points.bone(i) == (kick == 0 ? kFootL : kFootR))
          r.gap = std::min(r.gap, Vector3Distance(points.at(pose, i), ball) - match::kBallRadius);
      r.kickAhead = ka.x - stands.x;
      r.plantBeside = (kick == 1 ? -1.0f : 1.0f) * (stands.z - ball.z);
      r.kickToe = solePoint(pose, kick, 0.205f).y;
      r.kickSpeed = (ka.x - lastKickAnkle.x) / kDt;
      r.bodySpeed = b.vel.x;
      // the boot, heel to toe, on the grass plane (the kick goes along +x;
      // the kicker's right is +z)
      Vector3 heel = solePoint(pose, kick, -0.055f), toe = solePoint(pose, kick, 0.205f);
      float dx = toe.x - heel.x, dz = toe.z - heel.z, l = std::hypot(dx, dz);
      float out = l > 1e-4f ? dz / l : 0.0f;
      r.kickTurn = kick == 1 ? out : -out;  // (1: the right foot)
      Vector3 pelvis = Vector3Transform(Vector3Transform({0.0f, 0.97f, 0.0f}, pose.skin[kPelvis]), pose.model);
      r.trunkLean = pose.head.x - pelvis.x;
    }
    if (act == Act::Kick && b.act == Act::Kick && b.actHit >= 0.0f && ka.y > r.followHigh) {
      // the top of the follow-through (the right foot crosses the body to
      // the left: -z; the left foot to the right)
      r.followAcross = kick == 1 ? -(ka.z - b.pos.y) : (ka.z - b.pos.y);
      r.followHigh = ka.y;
    }
    lastKickAnkle = ka;
    if (act == Act::Header && b.act == Act::Header && pose.head.y > headBest) {
      headBest = pose.head.y;
      headBestFrame = f;
    }
    if (f == metFrame && act == Act::Header) r.headThrough = (pose.head.x - lastHead.x) / kDt - b.vel.x;
    lastHead = pose.head;
  }
  if (r.groundFrames > 0) r.meanSlip = static_cast<float>(slipSum / r.groundFrames);
  if (act == Act::Header && metFrame >= 0) r.headPeakOff = std::abs(headBestFrame - metFrame);
  return r;
}

}  // namespace

TEST_CASE("animação: chutes e carrinho em pé — pé de apoio fixo, nada entra no gramado, a perna passa pela bola no toque") {
  struct Case {
    const char* name;
    Act act;
    KickType kt;
    float v, dur, power;
    bool right;
    float delay, etaLate;
  };
  // (wind-ups as the match gives them: Match.cpp windup())
  const Case cases[] = {
      {"passe de lado do pé 3 m/s", Act::Kick, KickType::Pass, 3.0f, 0.155f, 0.5f, true, 0.0f, 0.0f},
      {"chute de peito do pé 5 m/s", Act::Kick, KickType::Shot, 5.0f, 0.26f, 0.9f, true, 0.0f, 0.0f},
      {"chute em sprint 8 m/s", Act::Kick, KickType::Shot, 8.0f, 0.26f, 0.9f, true, 0.0f, 0.0f},
      {"cruzamento 4 m/s (canhoto)", Act::Kick, KickType::Cross, 4.0f, 0.25f, 0.8f, false, 0.0f, 0.0f},
      {"chute parado", Act::Kick, KickType::Shot, 0.0f, 0.26f, 0.9f, true, 0.0f, 0.0f},
      {"bola que demora 0,15 s a chegar", Act::Kick, KickType::Pass, 2.0f, 0.155f, 0.5f, true, 0.15f, 0.0f},
      {"bola que demora 0,4 s, 4 m/s", Act::Kick, KickType::Pass, 4.0f, 0.155f, 0.5f, true, 0.40f, 0.0f},
      {"bola chega antes do previsto (+25%)", Act::Kick, KickType::Shot, 4.0f, 0.26f, 0.9f, true, 0.30f, 0.25f},
      {"carrinho em pé 3 m/s", Act::Tackle, KickType::Pass, 3.0f, 0.42f, 0.0f, true, 0.0f, 0.0f},
  };
  for (const Case& c : cases) {
    ActionRun r = runAction(c.act, c.kt, c.v, c.dur, c.power, c.right, c.delay, c.etaLate);
    std::printf("    %-36s pé no chão: média %.3f m/s, máx %.3f m/s (%d quadros); sola mais baixa %+.4f m", c.name, r.meanSlip, r.maxSlip,
                r.groundFrames, r.lowestSole);
    if (c.act == Act::Kick)
      std::printf("; no toque: chuteira a %+.3f m da bola, pé %.2f m à frente do apoio (a %.2f m do lado da bola), ponta a %.3f m, %.1f m/s (corpo %.1f)",
                  r.gap, r.kickAhead, r.plantBeside, r.kickToe, r.kickSpeed, r.bodySpeed);
    std::printf("\n");
    CHECK(r.groundFrames > 20);
    CHECK(r.meanSlip < 0.05f);
    CHECK(r.maxSlip < 0.5f);  // less than 8 mm in any frame (the old kick slid with the body)
    CHECK(r.lowestSole > -0.005f);
    if (c.act == Act::Kick) {
      // when the ball is struck the boot is at it, low, and going through it
      // faster than the body; the other foot stands beside the ball. The
      // instep meets it in front of that foot; the inside of the foot, turned
      // to it, about level with it. (Told wrongly when the ball would come,
      // much more so than the match ever does, it is still nearly there.)
      CHECK(std::fabs(r.gap) < (c.etaLate > 0.0f ? 0.07f : 0.03f));
      CHECK(r.plantBeside > 0.08f);
      CHECK(r.plantBeside < 0.40f);
      CHECK(r.kickAhead > (c.kt == KickType::Pass ? -0.12f : 0.08f));
      CHECK(r.kickToe < 0.06f);
      CHECK(r.kickSpeed > r.bodySpeed + 1.0f);
    }
  }
}

TEST_CASE("animação: falta pelo ponto de contato — parte interna com o pé aberto, trivela com o pé fechado, por baixo o corpo para trás") {
  // a free kick struck from a run-up (5 m/s) with the stronger foot, where
  // the kicker chose on the ball (x + its right side, y + its top)
  struct Case {
    const char* name;
    bool right;
    Vector2 contact;
  };
  const Case cases[] = {
      {"destro, parte interna (lado direito da bola)", true, {0.6f, -0.2f}},
      {"destro, centro da bola", true, {0.0f, 0.0f}},
      {"destro, trivela (lado esquerdo da bola)", true, {-0.6f, -0.2f}},
      {"destro, embaixo no centro", true, {0.0f, -0.8f}},
      {"destro, em cima no centro", true, {0.0f, 0.7f}},
      {"canhoto, parte interna (lado esquerdo da bola)", false, {-0.6f, -0.2f}},
      {"canhoto, trivela (lado direito da bola)", false, {0.6f, -0.2f}},
  };
  ActionRun got[7];
  int k = 0;
  for (const Case& c : cases) {
    ActionRun r = runAction(Act::Kick, KickType::Shot, 5.0f, 0.26f, 0.75f, c.right, 0.0f, 0.0f, true, c.contact);
    got[k++] = r;
    std::printf("    %-46s sola mais baixa %+.4f m; no toque: chuteira a %+.3f m da bola, pé %.2f m à frente, ponta a %.3f m, %.1f m/s; "
                "pé aberto %+.2f; cabeça %+.2f m à frente da bacia; no alto do movimento o pé está %+.2f m para dentro, a %.2f m de altura\n",
                c.name, r.lowestSole, r.gap, r.kickAhead, r.kickToe, r.kickSpeed, r.kickTurn, r.trunkLean, r.followAcross, r.followHigh);
    CHECK(r.lowestSole > -0.005f);
    CHECK(r.meanSlip < 0.05f);
    CHECK(std::fabs(r.gap) < 0.03f);
    CHECK(r.kickAhead > 0.08f);
    CHECK(r.kickToe < 0.07f);
    CHECK(r.kickSpeed > r.bodySpeed + 1.0f);
  }
  // the inside of the foot: the boot turned out, the swing carried across
  // the body; the outside of it: the boot no more open than through the
  // middle (the hip turns it in only so far) and the swing out to its side
  CHECK(got[0].kickTurn > got[1].kickTurn + 0.15f);
  CHECK(got[2].kickTurn < got[0].kickTurn - 0.25f);
  CHECK(got[2].kickTurn < got[1].kickTurn + 0.02f);
  CHECK(got[0].followAcross > got[1].followAcross + 0.03f);
  CHECK(got[2].followAcross < got[1].followAcross - 0.04f);
  // the same for a left-footed kicker
  CHECK(got[5].kickTurn > got[1].kickTurn + 0.15f);
  CHECK(got[6].kickTurn < got[5].kickTurn - 0.25f);
  CHECK(got[5].followAcross > got[1].followAcross + 0.03f);
  CHECK(got[6].followAcross < got[1].followAcross - 0.04f);
  // under the ball the trunk goes back and the foot follows through high;
  // over it, the trunk over the ball and the foot through low
  CHECK(got[3].trunkLean < got[1].trunkLean - 0.03f);
  CHECK(got[4].trunkLean > got[1].trunkLean + 0.01f);
  CHECK(got[3].followHigh > got[1].followHigh + 0.08f);
  CHECK(got[4].followHigh < got[1].followHigh - 0.05f);
}

TEST_CASE("animação: cabeceio — mais alto no toque na bola, pés saem e voltam ao gramado sem arrastar") {
  struct Case {
    float jump, delay;
  };
  for (Case c : {Case{0.0f, 0.0f}, Case{0.6f, 0.0f}, Case{1.0f, 0.0f}, Case{0.6f, 0.3f}}) {
    ActionRun r = runAction(Act::Header, KickType::Header, 2.0f, 0.16f, c.jump, true, c.delay);
    std::printf("    salto %.1f, bola %.1f s depois: cabeça mais alta a %d quadro(s) do toque, indo à frente a %.1f m/s; pé no chão: "
                "média %.3f, máx %.3f m/s; sola mais baixa %+.4f m\n",
                c.jump, c.delay, r.headPeakOff, r.headThrough, r.meanSlip, r.maxSlip, r.lowestSole);
    CHECK(r.headPeakOff <= 2);
    // the head goes through the ball (the snap of the trunk), at the speed of
    // a header, not of a jerk from one frame to the next
    CHECK(r.headThrough > 1.0f);
    CHECK(r.headThrough < 8.0f);
    CHECK(r.meanSlip < 0.05f);
    CHECK(r.maxSlip < 0.5f);
    CHECK(r.lowestSole > -0.005f);
  }
}
