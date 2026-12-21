// The goal net against the reference pictures and video: a box net hung from
// two stanchions behind the goal, white square meshes of 12 cm, a roof that
// droops, and a cloth that gives where the ball hits, passes the push on,
// swings and settles back into its shape; firm and loose nets that differ as
// asked; the pocket of the ball physics that keeps the ball in; the cost of
// the cloth; and the option in the settings.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <vector>

#include "TestFramework.hpp"
#include "core/Json.hpp"
#include "core/Paths.hpp"
#include "leagues/Database.hpp"
#include "match/Ball.hpp"
#include "match/Match.hpp"
#include "matchday/MatchBuilder.hpp"
#include "quickmatch/MatchSetup.hpp"
#include "render/GoalNet.hpp"
#include "render/NetCloth.hpp"
#include "render/Quality.hpp"
#include "storage/Settings.hpp"

using namespace rsf;
using namespace rsf::match;
using render::GoalNet;
using render::NetCloth;

namespace {

// A shot from the edge of the box into the goal at x = +52.5, followed by the
// cloth as the renderer follows it (the ball of the match, frame by frame).
// The ball lies in the net for 2 s, then it is taken out for the kick-off and
// the net is watched for 7 s more.
struct ShotTrace {
  float peakImpact = 0.0f;  // outward push of the knot where the ball was aimed (m)
  float peakMax = 0.0f;     // largest displacement of any knot (m)
  float farDelay = -1.0f;   // time until a knot 2 m away moves 1 cm (s, -1 = never)
  float overshoot = 0.0f;   // deepest swing of the impact knot past its place, inwards, after the ball left (m, <= 0)
  int flips = 0;            // times that knot swung from one side to the other after the ball left
  float settle = -1.0f;     // time after the ball left until the net is back and still (s, -1 = never)
  float minGap = 1e9f;      // closest knot to the centre of the ball while it is in the goal (m)
  float centroidY = 0.0f, centroidZ = 0.0f;  // where the net moved most, 0.1 s after the first contact
  bool asleep = false;      // asleep again at the end
  float residual = 1.0f;    // farthest knot from its place at the end (m)
  bool ballStayed = true;   // the ball never came back out of the goal
  bool wentIn = false;      // the ball went into the goal
};

ShotTrace shoot(NetTension tension, float speed, Vector3 aim, float spacing = 0.24f) {
  NetCloth cloth;
  cloth.build(1, spacing, tension);
  BallPhysics ph;
  ph.env.setNetTension(tension);
  BallState b;
  b.pos = {41.5f, kBallRadius, 0.0f};
  b.vel = Vector3Scale(Vector3Normalize(Vector3Subtract(aim, b.pos)), speed);
  // aimed over the drop of the ball on its way, so it reaches the net at the height aimed at
  b.vel.y += 0.5f * kGravity * Vector3Distance(aim, b.pos) / speed;
  b.onGround = false;
  ShotTrace r;
  const int impactKnot = cloth.nearestKnot({kHalfLength + kGoalDepthGround, aim.y, aim.z});
  const int farKnot = cloth.nearestKnot({kHalfLength + kGoalDepthGround, 1.8f, aim.z > 0.0f ? aim.z - 2.0f : aim.z + 2.0f});
  const float release = 2.0f;
  float firstContact = -1.0f, lastSign = 0.0f;
  bool centroidTaken = false, wasIn = false;
  for (int i = 0; i < 60 * 9; ++i) {
    const float t = static_cast<float>(i) * kDt;
    if (t < release) {
      ph.step(b, kDt, nullptr);
      if (wasIn && !b.inGoal) r.ballStayed = false;
      wasIn = wasIn || b.inGoal != 0;
    } else if (b.pos.x > 50.0f) {
      b = BallState{};  // on the centre spot for the kick-off
    }
    cloth.step(kDt, b, t, 0.0f);
    const float off = cloth.maxOffset();
    if (firstContact < 0.0f && off > 0.02f) firstContact = t;
    r.peakMax = std::max(r.peakMax, off);
    r.peakImpact = std::max(r.peakImpact, cloth.offsetAlong(impactKnot));
    if (r.farDelay < 0.0f && firstContact >= 0.0f && std::fabs(cloth.offsetAlong(farKnot)) > 0.01f) r.farDelay = t - firstContact;
    if (b.inGoal) r.minGap = std::min(r.minGap, cloth.closestToBall(b.pos));
    if (!centroidTaken && firstContact >= 0.0f && t - firstContact >= 0.1f) {
      double w = 0.0, wy = 0.0, wz = 0.0;
      const auto& p = cloth.positions();
      const auto& h = cloth.hung();
      for (size_t k = 0; k < p.size(); ++k) {
        double d = Vector3Distance(p[k], h[k]);
        w += d;
        wy += d * h[k].y;
        wz += d * h[k].z;
      }
      if (w > 0.0) {
        r.centroidY = static_cast<float>(wy / w);
        r.centroidZ = static_cast<float>(wz / w);
      }
      centroidTaken = true;
    }
    if (t > release + 0.05f) {
      const float o = cloth.offsetAlong(impactKnot);
      r.overshoot = std::min(r.overshoot, o);
      const float sg = o > 0.004f ? 1.0f : (o < -0.004f ? -1.0f : 0.0f);
      if (sg != 0.0f && lastSign != 0.0f && sg != lastSign) ++r.flips;
      if (sg != 0.0f) lastSign = sg;
      if (r.settle < 0.0f && off < 0.01f && cloth.maxSpeed() < 0.05f) r.settle = t - release;
    }
  }
  r.asleep = cloth.settled();
  r.residual = cloth.maxOffset();
  r.wentIn = wasIn;
  return r;
}

const Vector3 kAimBack{54.6f, 0.9f, -1.5f};

}  // namespace

TEST_CASE("rede do gol: caixa como nas referências (fundo vertical, teto caído, postes atrás do gol)") {
  float midSag[2] = {0.0f, 0.0f};
  for (NetTension t : {NetTension::Firm, NetTension::Loose}) {
    NetCloth c;
    c.build(1, 0.24f, t);
    const auto& P = c.panels();
    const auto& R = c.hung();
    const auto& back = P[NetCloth::kBack];
    const auto& roof = P[NetCloth::kRoof];
    const float backX = kHalfLength + kGoalDepthGround;
    // the back panel hangs straight down 2 m behind the line, pegged to the ground frame
    for (int i = 0; i <= back.cols; ++i) {
      const Vector3 g = R[static_cast<size_t>(back.at(i, 0))];
      const Vector3 top = R[static_cast<size_t>(back.at(i, back.rows))];
      CHECK(std::fabs(g.x - backX) < 1e-3f);
      CHECK(std::fabs(top.x - backX) < 0.02f);
      CHECK(g.y < 1e-3f);
      CHECK(c.pinned(back.at(i, 0)));
    }
    // the rope at the top of the back is as high as the top of the crossbar at the corners
    CHECK(std::fabs(R[static_cast<size_t>(back.at(0, back.rows))].y - kNetBackTopHeight) < 1e-3f);
    CHECK(std::fabs(R[static_cast<size_t>(back.at(back.cols, back.rows))].y - kNetBackTopHeight) < 1e-3f);
    // the roof starts at the crossbar (pinned) and is sewn to the rope of the back
    for (int i = 0; i <= roof.cols; ++i) {
      CHECK(c.pinned(roof.at(i, 0)));
      CHECK(std::fabs(R[static_cast<size_t>(roof.at(i, 0))].y - kNetBackTopHeight) < 1e-3f);
      CHECK_EQ(roof.at(i, roof.rows), back.at(i, back.rows));
    }
    // the sides are sewn to the back and to the roof, just outside the inner edge of the posts
    const auto& sn = P[NetCloth::kSideNeg];
    const auto& sp = P[NetCloth::kSidePos];
    for (int j = 0; j <= back.rows; ++j) {
      CHECK_EQ(sn.at(sn.cols, j), back.at(0, j));
      CHECK_EQ(sp.at(sp.cols, j), back.at(back.cols, j));
    }
    for (int i = 0; i <= sn.cols; ++i) {
      CHECK_EQ(sn.at(i, sn.rows), roof.at(0, i));
      CHECK_EQ(sp.at(i, sp.rows), roof.at(roof.cols, i));
    }
    for (int j = 0; j < sn.rows; ++j) {
      CHECK(std::fabs(std::fabs(R[static_cast<size_t>(sn.at(0, j))].z) - kGoalHalfWidth) < 0.05f);
      CHECK(c.pinned(sn.at(0, j)));
    }
    // the roof droops, more in the middle than along the sides...
    const int half = roof.rows / 2;
    const float mid = R[static_cast<size_t>(roof.at(roof.cols / 2, half))].y;
    const float edge = R[static_cast<size_t>(roof.at(0, half))].y;
    CHECK(mid < edge - 0.02f);
    midSag[t == NetTension::Firm ? 0 : 1] = kNetBackTopHeight - mid;
    // ...and on average as low as the roof of the pocket of the ball physics
    float sum = 0.0f;
    for (int i = 0; i <= roof.cols; ++i) sum += R[static_cast<size_t>(roof.at(i, half))].y;
    const float mean = sum / static_cast<float>(roof.cols + 1);
    const float d = R[static_cast<size_t>(roof.at(0, half))].x - kHalfLength;
    CHECK(std::fabs(mean - netRoofY(d, netRoofSag(t))) < 0.03f);
    // the other goal is the mirror image
    NetCloth m;
    m.build(-1, 0.24f, t);
    REQUIRE(m.knots() == c.knots());
    for (size_t k = 0; k < c.knots(); ++k) {
      CHECK(std::fabs(m.hung()[k].x + R[k].x) < 1e-4f);
      CHECK(std::fabs(m.hung()[k].y - R[k].y) < 1e-4f);
    }
  }
  // a loose net hangs lower than a firm one, as deep as in the reference video
  CHECK(midSag[0] < midSag[1]);
  CHECK(midSag[1] > 0.3f);
  CHECK(midSag[0] > 0.08f && midSag[0] < 0.25f);
  // the stanchions stand behind and outside the back corners and are taller than the crossbar
  for (int end : {-1, 1})
    for (int side : {-1, 1}) {
      const Vector3 base = GoalNet::stanchionBase(end, side);
      CHECK(static_cast<float>(end) * base.x > kHalfLength + kGoalDepthGround);
      CHECK(static_cast<float>(side) * base.z > kGoalHalfWidth + 0.02f);
      CHECK(base.y == 0.0f);
    }
  CHECK(GoalNet::stanchionHeight() > kGoalHeight + 0.4f);
  // square meshes of 12 cm, the texture repeats every 4 x 4 meshes
  CHECK_EQ(render::kNetMeshCell, 0.12f);
  CHECK_EQ(render::kNetTile, 4.0f * render::kNetMeshCell);
}

TEST_CASE("rede do gol: textura branca de malha quadrada que continua visível de longe") {
  Image img = render::netMeshImage();
  REQUIRE(img.data != nullptr);
  CHECK_EQ(img.width, render::kNetTexSize);
  CHECK_EQ(img.height, render::kNetTexSize);
  const auto* px = static_cast<const Color*>(img.data);
  const int S = img.width, cell = S / 4;
  auto at = [&](int x, int y) { return px[static_cast<size_t>(y * S + x)]; };
  // a cord along both directions at every edge of a mesh, an open hole in the middle
  for (int k = 0; k < 4; ++k) {
    const int c = k * cell, m = c + cell / 2;
    for (int j = 0; j < 4; ++j) {
      const int n = j * cell + cell / 2;
      CHECK(at(c, n).a > 200);
      CHECK(at(n, c).a > 200);
      CHECK(at(m, n).a == 0);
    }
  }
  // square meshes: the pattern is the same along x and along y
  int asym = 0, dim = 0;
  double coverage = 0.0;
  for (int y = 0; y < S; ++y)
    for (int x = 0; x < S; ++x) {
      if (std::abs(static_cast<int>(at(x, y).a) - static_cast<int>(at(y, x).a)) > 1) ++asym;
      const Color c = at(x, y);
      coverage += c.a / 255.0;
      // white cords: no grey veil
      if (c.a > 128 && (c.r < 215 || c.r != c.g || c.g != c.b)) ++dim;
    }
  CHECK_EQ(asym, 0);
  CHECK_EQ(dim, 0);
  coverage /= static_cast<double>(S * S);
  CHECK(coverage > 0.10 && coverage < 0.35);
  UnloadImage(img);
  // the smaller levels keep the cords thicker than a plain average
  Image mip = render::netMeshMipmapped();
  REQUIRE(mip.data != nullptr);
  CHECK_EQ(mip.mipmaps, 8);
  const auto* bytes = static_cast<const unsigned char*>(mip.data);
  size_t offset = 0;
  int size = S;
  double level0 = 0.0;
  for (int level = 0; level < 4; ++level) {
    double cov = 0.0;
    int grey = 0;
    for (int i = 0; i < size * size; ++i) {
      const unsigned char* p = bytes + offset + static_cast<size_t>(i) * 4;
      cov += p[3] / 255.0;
      if (p[3] > 128 && p[0] < 215) ++grey;
    }
    cov /= static_cast<double>(size * size);
    if (level == 0) level0 = cov;
    if (level == 3) CHECK(cov > 1.5 * level0);
    CHECK_EQ(grey, 0);
    offset += static_cast<size_t>(size) * size * 4;
    size /= 2;
  }
  UnloadImage(mip);
}

TEST_CASE("rede do gol: parada na forma em que foi pendurada, dorme sem a bola e não gasta nada") {
  for (NetTension t : {NetTension::Firm, NetTension::Loose}) {
    NetCloth c;
    c.build(1, 0.24f, t);
    CHECK(c.settled());
    BallState far;  // on the centre spot
    c.wake();
    float time = 0.0f;
    for (int i = 0; i < 120; ++i, time += kDt) c.step(kDt, far, time, 0.0f);
    CHECK(c.maxOffset() < 1e-5f);
    CHECK(c.settled());
    const uint32_t rev = c.revision();
    for (int i = 0; i < 60; ++i, time += kDt) c.step(kDt, far, time, 0.0f);
    CHECK_EQ(c.revision(), rev);
    // the ball coming close wakes it before it touches
    BallState near;
    near.pos = {kHalfLength - 0.5f, 1.0f, 0.0f};
    c.step(kDt, near, time, 0.0f);
    CHECK(!c.settled());
  }
}

TEST_CASE("rede do gol: o chute deforma onde bate, propaga, oscila, amortece e volta à forma") {
  const ShotTrace r = shoot(NetTension::Loose, 24.0f, kAimBack);
  std::printf("    solta a 24 m/s: impacto %.2f m, maior desvio %.2f m, longe após %.2f s, recuo %.3f m, %d trocas de lado, "
              "assenta %.2f s após a saída da bola, folga %.3f m\n",
              r.peakImpact, r.peakMax, r.farDelay, r.overshoot, r.flips, r.settle, r.minGap);
  CHECK(r.ballStayed);
  // deformation where the ball hits
  CHECK(r.peakImpact > 0.15f);
  // the push travels through the cords: a knot 2 m away moves, later
  CHECK(r.farDelay > 0.02f && r.farDelay < 1.5f);
  // after the ball leaves the net swings past its shape and back...
  CHECK(r.flips >= 2);
  CHECK(r.overshoot < -0.02f);
  // ...the swinging dies out and the net hangs as before, asleep again
  CHECK(r.settle > 0.3f && r.settle < 6.0f);
  CHECK(r.asleep);
  CHECK(r.residual < 0.01f);
  // the ball never goes through the cloth: no knot inside it
  CHECK(r.minGap > kBallRadius - 0.005f);
}

TEST_CASE("rede do gol: a firme deforma menos, oscila menos e volta mais rápido que a solta") {
  const ShotTrace firm = shoot(NetTension::Firm, 24.0f, kAimBack);
  const ShotTrace loose = shoot(NetTension::Loose, 24.0f, kAimBack);
  std::printf("    firme: desvio %.2f m, recuo %.3f, %d trocas, assenta %.2f s | solta: desvio %.2f m, recuo %.3f, %d trocas, "
              "assenta %.2f s\n",
              firm.peakMax, firm.overshoot, firm.flips, firm.settle, loose.peakMax, loose.overshoot, loose.flips, loose.settle);
  CHECK(firm.ballStayed && loose.ballStayed);
  CHECK(firm.peakMax < 0.8f * loose.peakMax);
  CHECK(firm.peakImpact < loose.peakImpact);
  CHECK(std::fabs(firm.overshoot) < std::fabs(loose.overshoot));
  CHECK(firm.flips <= loose.flips);
  REQUIRE(firm.settle >= 0.0f && loose.settle >= 0.0f);
  CHECK(firm.settle < loose.settle);
  CHECK(firm.asleep && loose.asleep);
  CHECK(firm.minGap > kBallRadius - 0.005f);
}

TEST_CASE("rede do gol: a deformação segue a força e a direção da bola") {
  for (NetTension t : {NetTension::Firm, NetTension::Loose}) {
    const ShotTrace soft = shoot(t, 12.0f, kAimBack);
    const ShotTrace hard = shoot(t, 28.0f, kAimBack);
    CHECK(hard.peakMax > 1.8f * soft.peakMax);
    CHECK(hard.peakImpact > soft.peakImpact);
  }
  // where the ball goes is where the net moves
  const ShotTrace left = shoot(NetTension::Loose, 22.0f, {54.6f, 0.9f, -2.2f});
  const ShotTrace right = shoot(NetTension::Loose, 22.0f, {54.6f, 0.9f, 2.2f});
  CHECK(left.centroidZ < -0.3f);
  CHECK(right.centroidZ > 0.3f);
  const ShotTrace low = shoot(NetTension::Loose, 22.0f, {54.6f, 0.3f, 0.8f});
  const ShotTrace high = shoot(NetTension::Loose, 22.0f, {54.6f, 1.9f, 0.8f});
  CHECK(low.centroidY < high.centroidY);
}

TEST_CASE("rede do gol: bola nos quatro cantos — a rede segura a bola, cede no canto e volta à forma") {
  for (NetTension t : {NetTension::Firm, NetTension::Loose}) {
    float topY = 0.0f, bottomY = 0.0f;
    for (float y : {0.3f, 2.1f})
      for (float z : {-3.2f, 3.2f}) {
        const ShotTrace c = shoot(t, 24.0f, {54.6f, y, z});
        CHECK(c.wentIn);
        CHECK(c.ballStayed);
        CHECK(c.minGap > kBallRadius - 0.005f);  // the ball never goes through the cloth
        CHECK(c.peakMax > 0.1f);
        // the net gives on the side the ball went to
        CHECK(c.centroidZ * z > 0.0f);
        CHECK(std::fabs(c.centroidZ) > 1.5f);
        (y > 1.0f ? topY : bottomY) += c.centroidY * 0.5f;
        CHECK(c.asleep);
        CHECK(c.residual < 0.01f);
      }
    CHECK(topY > bottomY + 0.3f);
  }
}

TEST_CASE("rede do gol: o bolsão da física segura a bola conforme a tensão escolhida") {
  float deepest[2] = {0.0f, 0.0f};
  for (NetTension t : {NetTension::Firm, NetTension::Loose}) {
    BallPhysics ph;
    ph.env.setNetTension(t);
    CHECK_EQ(ph.env.netRoofSag, netRoofSag(t));
    // a hard shot stays in the goal
    BallState b;
    b.pos = {41.5f, kBallRadius, 0.0f};
    b.vel = Vector3Scale(Vector3Normalize(Vector3Subtract(Vector3{54.6f, 1.0f, -2.0f}, b.pos)), 28.0f);
    b.vel.y += 1.0f;
    b.onGround = false;
    bool in = false, out = false;
    float back = 0.0f;
    for (int i = 0; i < 60 * 5; ++i) {
      const int was = b.inGoal;
      ph.step(b, kDt, nullptr);
      in = in || b.inGoal == 1;
      out = out || (was && !b.inGoal);
      back = std::max(back, b.pos.x - kHalfLength + kBallRadius - kGoalDepthGround);
    }
    CHECK(in);
    CHECK(!out);
    deepest[t == NetTension::Firm ? 0 : 1] = back;
    // a ball rising into the roof from inside is caught by it
    BallState r;
    r.pos = {49.0f, 1.0f, 0.4f};
    r.vel = {14.0f, 6.0f, 0.0f};
    r.onGround = false;
    bool rin = false, rout = false;
    for (int i = 0; i < 60 * 4; ++i) {
      const int was = r.inGoal;
      ph.step(r, kDt, nullptr);
      rin = rin || r.inGoal == 1;
      rout = rout || (was && !r.inGoal);
    }
    CHECK(rin);
    CHECK(!rout);
    // the outer side netting still stops a ball coming from outside
    BallState s;
    s.pos = {53.4f, 0.6f, 8.0f};
    s.vel = {0.0f, 0.5f, -15.0f};
    s.onGround = false;
    std::vector<BallContact> cs;
    bool outer = false, entered = false;
    for (int i = 0; i < 60 * 2; ++i) {
      cs.clear();
      ph.step(s, kDt, &cs);
      for (const BallContact& c : cs) outer = outer || c.kind == ContactKind::OuterNet;
      entered = entered || s.inGoal != 0 || s.pos.z < kGoalHalfWidth - 0.05f;
    }
    CHECK(outer);
    CHECK(!entered);
  }
  // the ball goes deeper into a loose net, but both catch it
  CHECK(deepest[0] > 0.05f && deepest[0] < 0.35f);
  CHECK(deepest[1] > 0.2f && deepest[1] < 0.6f);
  CHECK(deepest[0] < deepest[1]);
}

namespace {

// After a goal the keeper walks into the goal, picks the ball up from the
// back of the net and carries it out to throw it to halfway (MatchCeremony).
// The match clears the ball's "in the goal" flag once it is in his hands; the
// cloth follows that ball as it is drawn. Measured: how far the net is pulled
// out of the goal towards the pitch, and how close a knot stays to the ball
// once it is out in front of the goal line.
struct CarryTrace {
  float dragged = 0.0f;   // farthest a knot came forward of where it hangs, towards the pitch (m)
  float nearOut = 1e9f;   // closest knot to the ball while it is out in front of the line (m)
  float residual = 1.0f;  // farthest knot from its place at the end (m)
  bool asleep = false;
};

CarryTrace carryOut(NetTension tension, Vector3 aim) {
  NetCloth cloth;
  cloth.build(1, 0.24f, tension);
  BallPhysics ph;
  ph.env.setNetTension(tension);
  BallState b;
  b.pos = {41.5f, kBallRadius, 0.0f};
  const float speed = 22.0f;
  b.vel = Vector3Scale(Vector3Normalize(Vector3Subtract(aim, b.pos)), speed);
  b.vel.y += 0.5f * kGravity * Vector3Distance(aim, b.pos) / speed;
  b.onGround = false;
  float t = 0.0f;
  // the shot, and the ball lying in the net
  for (int i = 0; i < 60 * 2; ++i, t += kDt) {
    ph.step(b, kDt, nullptr);
    cloth.step(kDt, b, t, 0.0f);
  }
  CarryTrace r;
  if (b.inGoal != 1) return r;
  // in the keeper's hands: the flag cleared, the ball raised to his chest
  // where it lay, then carried out at a walk to 3.5 m in front of the goal
  b.inGoal = 0;
  b.vel = b.spin = Vector3{0.0f, 0.0f, 0.0f};
  const Vector3 from = b.pos;
  const Vector3 chest{from.x - 0.35f, 1.15f, from.z * 0.8f};
  const Vector3 out{kHalfLength - 3.5f, 1.15f, from.z * 0.5f};
  const float lift = 0.5f, walk = Vector3Distance(chest, out) / 1.5f;
  const auto& pos = cloth.positions();
  const auto& hung = cloth.hung();
  for (int i = 0; i < 60 * 9; ++i, t += kDt) {
    const float s = static_cast<float>(i) * kDt;
    if (s < lift) b.pos = Vector3Lerp(from, chest, s / lift);
    else if (s < lift + walk) b.pos = Vector3Lerp(chest, out, (s - lift) / walk);
    else b.pos = out;
    cloth.step(kDt, b, t, 0.0f);
    for (size_t k = 0; k < pos.size(); ++k) r.dragged = std::max(r.dragged, hung[k].x - pos[k].x);
    if (b.pos.x < kHalfLength - 0.3f) r.nearOut = std::min(r.nearOut, cloth.closestToBall(b.pos));
  }
  r.residual = cloth.maxOffset();
  r.asleep = cloth.settled();
  return r;
}

}  // namespace

TEST_CASE("rede do gol: o goleiro tira a bola do fundo da rede e a rede não vai junto (não gruda nele)") {
  for (NetTension tension : {NetTension::Loose, NetTension::Firm})
    for (Vector3 aim : {kAimBack, Vector3{54.6f, 0.4f, 2.6f}, Vector3{54.6f, 1.9f, 0.4f}}) {
      const CarryTrace r = carryOut(tension, aim);
      std::printf("    %s, chute em (%.1f, %.1f): rede puxada para fora %.2f m, nó mais perto da bola fora do gol %.2f m, "
                  "folga final %.3f m\n",
                  tension == NetTension::Firm ? "firme" : "solta", aim.y, aim.z, r.dragged, r.nearOut, r.residual);
      // the swing of a net let go of (it recoils past its shape a little), not a net pulled out of the goal
      CHECK(r.dragged < 0.3f);
      // no part of the net goes out with the ball in his hands
      CHECK(r.nearOut > 0.6f);
      // and it hangs as before once he is out
      CHECK(r.residual < 0.02f);
      CHECK(r.asleep);
    }
}

TEST_CASE("rede do gol: custo do tecido por qualidade gráfica") {
  using render::Quality;
  CHECK(!render::profileFor(Quality::Minimal).clothSim);  // static nets on the lowest level
  size_t lastKnots = 0;
  for (Quality q : {Quality::Low, Quality::Medium, Quality::High, Quality::Ultra}) {
    const render::QualityProfile p = render::profileFor(q);
    CHECK(p.clothSim);
    NetCloth c;
    c.build(1, p.netSpacing, NetTension::Loose);
    CHECK(c.knots() > lastKnots);  // finer cloth on higher levels
    lastKnots = c.knots();
  }
  // the finest cloth with the ball in it: well within a frame
  NetCloth c;
  c.build(1, render::profileFor(Quality::Ultra).netSpacing, NetTension::Loose);
  BallPhysics ph;
  ph.env.setNetTension(NetTension::Loose);
  BallState b;
  b.pos = {41.5f, kBallRadius, 0.0f};
  b.vel = Vector3Scale(Vector3Normalize(Vector3Subtract(kAimBack, b.pos)), 26.0f);
  b.onGround = false;
  double ms = 0.0;
  int active = 0;
  for (int i = 0; i < 60 * 3; ++i) {
    ph.step(b, kDt, nullptr);
    const auto t0 = std::chrono::steady_clock::now();
    c.step(kDt, b, static_cast<float>(i) * kDt, 0.0f);
    const double dt = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    if (!c.settled()) {
      ms += dt;
      ++active;
    }
  }
  REQUIRE(active > 0);
  const double avg = ms / active;
  std::printf("    tecido Ultra (%zu nós): %.3f ms por quadro com a bola na rede\n", c.knots(), avg);
  CHECK(avg < 8.0);
}

TEST_CASE("configurações: tensão da rede é salva, vai para a partida e valores antigos ou inválidos usam a solta") {
  Settings d;
  CHECK_EQ(d.netTension, std::string("loose"));
  CHECK_EQ(std::string(netTensionLabel("loose")), std::string("Solta"));
  CHECK_EQ(std::string(netTensionLabel("firm")), std::string("Firme"));
  AppPaths paths;
  paths.root = rsftest::root();
  paths.saves = rsftest::tempDir("settings-net");
  std::string warn, err;
  Settings s = loadSettings(paths, &warn);
  s.netTension = "firm";
  REQUIRE(saveSettings(paths, s, &err));
  CHECK_EQ(loadSettings(paths, &warn).netTension, std::string("firm"));
  // a value nobody knows falls back to the default
  const char* odd = R"({"schemaVersion": 2, "match": {"netTension": "bambu", "halfLengthMinutes": 6}})";
  REQUIRE(writeFileBytes(paths.saves / "settings.json", odd, std::strlen(odd)));
  Settings o = loadSettings(paths, &warn);
  CHECK_EQ(o.netTension, std::string("loose"));
  CHECK_EQ(o.halfLengthMinutes, 6);
  // a file written before the option existed keeps its values and gets the default
  const char* old = R"({"schemaVersion": 2, "match": {"halfLengthMinutes": 8, "offside": false}})";
  REQUIRE(writeFileBytes(paths.saves / "settings.json", old, std::strlen(old)));
  Settings p = loadSettings(paths, &warn);
  CHECK_EQ(p.netTension, std::string("loose"));
  CHECK_EQ(p.halfLengthMinutes, 8);
  CHECK(!p.offside);
  std::filesystem::remove_all(paths.saves);
  // the choice reaches the ball physics and the scene of the match
  AppPaths dbp;
  dbp.root = rsftest::root();
  dbp.saves = rsftest::tempDir("net-db");
  Database db;
  db.loadAll(dbp, &err);
  for (const char* key : {"firm", "loose"}) {
    Settings prefs;
    prefs.netTension = key;
    MatchSetup m;
    m.home.clubId = "bra-flamengo";
    m.away.clubId = "bra-palmeiras";
    prepareMatchDefaults(db, m, prefs);
    matchday::MatchBundle b = matchday::buildMatch(db, m, prefs, db.paths());
    const NetTension want = std::strcmp(key, "firm") == 0 ? NetTension::Firm : NetTension::Loose;
    CHECK(b.config.netTension == want);
    CHECK(b.scene.netTension == want);
    Match match(b.config);
    BallEnvironment env;
    env.setNetTension(want);
    CHECK_EQ(match.physics.env.netStiffness, env.netStiffness);
    CHECK_EQ(match.physics.env.netRoofSag, netRoofSag(want));
  }
  std::filesystem::remove_all(dbp.saves);
}
