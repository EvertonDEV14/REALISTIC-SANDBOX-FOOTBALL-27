#include "render/NetCloth.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace rsf::render {

using namespace match;

namespace {

constexpr float kSide = kGoalHalfWidth + 0.02f;   // side panels just outside the inner edge of the posts
constexpr float kFront = kPostRadius * 0.85f;     // the net is hooked to the back of the posts and the crossbar
constexpr float kContact = kBallRadius + 0.012f;  // the ball plus the thickness of the cords
constexpr float kMaxStep = 1.0f / 360.0f;         // longest substep (s)
constexpr float kMaxKnotSpeed = 40.0f;            // m/s
constexpr float kMinDepth = 0.0f;                 // no knot comes forward of the goal line (m behind it)

float powPos(float x, float e) { return std::pow(std::max(0.0f, x), e); }

// Across the roof the sag grows from a quarter of it along the sides to all of
// it in the middle; on average it is this share of the sag in the middle.
float roofProfile(float u) { return 0.25f + 0.75f * std::sin(PI * u); }
constexpr float kRoofProfileMean = 0.25f + 0.75f * 2.0f / PI;

}  // namespace

NetCloth::Tuning NetCloth::tuning(NetTension t) {
  Tuning k{};
  // the roof hangs as low as the roof of the pocket the ball physics uses
  k.roofSag = netRoofSag(t) / kRoofProfileMean;
  // A net has hardly any resistance to shearing its meshes or to folding: the
  // cords hold it. Weak shear and bending let the knots slide sideways as a
  // wave goes through, the cords curving as in the reference video.
  if (t == NetTension::Firm) {
    k.backBulge = 0.05f;
    k.sideBulge = 0.03f;
    k.ropeSag = 0.03f;
    k.stretch = 2.0e-6f;
    k.rope = 2.0e-7f;
    k.shear = 4.0e-4f;
    k.bend = 2.0e-3f;
    k.pull = 60.0f;
    k.damping = 5.5f;
  } else {
    k.backBulge = 0.15f;
    k.sideBulge = 0.08f;
    k.ropeSag = 0.07f;
    k.stretch = 1.2e-5f;
    k.rope = 1.0e-6f;
    k.shear = 2.0e-3f;
    k.bend = 1.0e-2f;
    k.pull = 16.0f;
    k.damping = 1.6f;
  }
  return k;
}

Vector3 NetCloth::world(Vector3 l) const { return {static_cast<float>(end_) * (kHalfLength + l.x), l.y, l.z}; }

int NetCloth::addKnot(Vector3 local, bool pin) {
  rest_.push_back(world(local));
  inv_.push_back(pin ? 0.0f : 1.0f);
  out_.push_back({0.0f, 0.0f, 0.0f});
  return static_cast<int>(rest_.size()) - 1;
}

void NetCloth::addLink(int a, int b, float compliance, bool cord) {
  if (a == b) return;
  if (inv_[static_cast<size_t>(a)] == 0.0f && inv_[static_cast<size_t>(b)] == 0.0f) return;
  const Vector3 span = Vector3Subtract(rest_[static_cast<size_t>(b)], rest_[static_cast<size_t>(a)]);
  // the solver measures |span + (disp b - disp a)|: exactly this length while the net hangs still
  const float rest = Vector3Length(span);
  links_.push_back({a, b, span, rest, compliance, cord});
}

void NetCloth::buildPanels() {
  const float W = kSide, D = kGoalDepthGround, H = kNetBackTopHeight;
  const float s = static_cast<float>(end_);
  const int nx = std::max(8, static_cast<int>(std::lround(2.0f * W / spacing_)));
  const int ny = std::max(4, static_cast<int>(std::lround(H / spacing_)));
  const int nd = std::max(3, static_cast<int>(std::lround((D - kFront) / spacing_)));

  // ---- back: hangs from the rope between the stanchions, pegged to the ground ----
  Panel& back = panels_[kBack];
  back.cols = nx;
  back.rows = ny;
  back.outward = {s, 0.0f, 0.0f};
  for (int j = 0; j <= ny; ++j)
    for (int i = 0; i <= nx; ++i) {
      float u = static_cast<float>(i) / nx, v = static_cast<float>(j) / ny;
      float bow = std::sin(PI * u);
      // the slack gathers low down, where the net bellies out
      float depth = D + tun_.backBulge * bow * std::sin(PI * powPos(v, 0.75f));
      float y = H * v - tun_.ropeSag * bow * powPos(v, 4.0f);
      bool pin = j == 0 || (j == ny && (i == 0 || i == nx));
      back.knot.push_back(addKnot({depth, y, -W + 2.0f * W * u}, pin));
      back.span.push_back({2.0f * W * u, H * v});
    }
  // ---- roof: from the crossbar back to the rope, sagging in between ----
  Panel& roof = panels_[kRoof];
  roof.cols = nx;
  roof.rows = nd;
  roof.outward = {0.0f, 1.0f, 0.0f};
  for (int j = 0; j <= nd; ++j)
    for (int i = 0; i <= nx; ++i) {
      float u = static_cast<float>(i) / nx, t = static_cast<float>(j) / nd;
      int k;
      if (j == nd) {
        k = back.at(i, ny);
      } else {
        float depth = lerpf(kFront, D, t);
        float y = H - tun_.roofSag * roofProfile(u) * std::sin(PI * t);
        k = addKnot({depth, y, -W + 2.0f * W * u}, j == 0);
      }
      roof.knot.push_back(k);
      roof.span.push_back({2.0f * W * u, (D - kFront) * t});
    }
  // ---- sides: from the posts to the back, between the ground and the roof ----
  for (int side = 0; side < 2; ++side) {
    Panel& p = panels_[kSideNeg + side];
    const float zs = side == 0 ? -1.0f : 1.0f;
    p.cols = nd;
    p.rows = ny;
    p.outward = {0.0f, 0.0f, zs};
    for (int j = 0; j <= ny; ++j)
      for (int i = 0; i <= nd; ++i) {
        float t = static_cast<float>(i) / nd, v = static_cast<float>(j) / ny;
        int k;
        if (i == nd) {
          k = back.at(side == 0 ? 0 : nx, j);
        } else if (j == ny) {
          k = roof.at(side == 0 ? 0 : nx, i);
        } else {
          float depth = lerpf(kFront, D, t);
          float z = zs * (W + tun_.sideBulge * std::sin(PI * t) * std::sin(PI * powPos(v, 0.75f)));
          k = addKnot({depth, H * v, z}, i == 0 || j == 0);
        }
        p.knot.push_back(k);
        p.span.push_back({(D - kFront) * t, H * v});
      }
  }
  // ---- outward direction of every knot (edges: between their panels) ----
  for (const Panel& p : panels_)
    for (int k : p.knot) {
      auto id = static_cast<size_t>(k);
      // a shared knot is listed once per panel it belongs to
      out_[id] = Vector3Add(out_[id], p.outward);
    }
  for (Vector3& o : out_) {
    float l = Vector3Length(o);
    o = l > 1e-6f ? Vector3Scale(o, 1.0f / l) : Vector3{0.0f, 1.0f, 0.0f};
  }
  // ---- cords, seam ropes, shear and bending (each pair once) ----
  std::unordered_set<uint64_t> seen;
  const auto n = static_cast<uint64_t>(rest_.size());
  auto link = [&](int a, int b, float compliance, bool cord) {
    uint64_t key = static_cast<uint64_t>(std::min(a, b)) * n + static_cast<uint64_t>(std::max(a, b));
    if (!seen.insert(key).second) return;
    addLink(a, b, compliance, cord);
  };
  for (int pi = 0; pi < 4; ++pi) {
    const Panel& p = panels_[static_cast<size_t>(pi)];
    for (int j = 0; j <= p.rows; ++j)
      for (int i = 0; i <= p.cols; ++i) {
        const int a = p.at(i, j);
        if (i < p.cols) {
          // along u: the rope at the top of the back panel and along the tops of the sides
          bool rope = (pi == kBack && j == p.rows) || (pi != kBack && pi != kRoof && j == p.rows);
          link(a, p.at(i + 1, j), rope ? tun_.rope : tun_.stretch, true);
        }
        if (j < p.rows) {
          // along v: the seams between the back and the sides, the roof and the sides
          bool rope = (pi == kBack && (i == 0 || i == p.cols)) || (pi == kRoof && (i == 0 || i == p.cols)) ||
                      (pi >= kSideNeg && i == p.cols);
          link(a, p.at(i, j + 1), rope ? tun_.rope : tun_.stretch, true);
        }
        if (i < p.cols && j < p.rows) {
          link(a, p.at(i + 1, j + 1), tun_.shear, false);
          link(p.at(i + 1, j), p.at(i, j + 1), tun_.shear, false);
        }
        if (i + 2 <= p.cols) link(a, p.at(i + 2, j), tun_.bend, false);
        if (j + 2 <= p.rows) link(a, p.at(i, j + 2), tun_.bend, false);
      }
  }
  // ---- solve order: in batches of links that share no knot ----
  // Links next to each other in the list used to share a knot, so each one
  // waited for the one before it. Within a batch they are independent and the
  // processor overlaps them; the result is the same kind of sweep.
  std::vector<uint64_t> used(rest_.size(), 0);  // batches each knot already takes part in
  std::vector<uint8_t> batch(links_.size(), 0);
  for (size_t q = 0; q < links_.size(); ++q) {
    auto a = static_cast<size_t>(links_[q].a), b = static_cast<size_t>(links_[q].b);
    const uint64_t taken = used[a] | used[b];
    int c = 0;
    while (c < 63 && (taken >> c) & 1u) ++c;
    batch[q] = static_cast<uint8_t>(c);
    used[a] |= uint64_t{1} << c;
    used[b] |= uint64_t{1} << c;
  }
  std::vector<size_t> order(links_.size());
  for (size_t q = 0; q < order.size(); ++q) order[q] = q;
  std::stable_sort(order.begin(), order.end(), [&](size_t x, size_t y) { return batch[x] < batch[y]; });
  std::vector<Link> sorted;
  sorted.reserve(links_.size());
  for (size_t q : order) sorted.push_back(links_[q]);
  links_ = std::move(sorted);
}

void NetCloth::build(int end, float spacing, NetTension tension) {
  *this = NetCloth{};
  end_ = end >= 0 ? 1 : -1;
  spacing_ = std::clamp(spacing, 0.1f, 0.5f);
  tension_ = tension;
  tun_ = tuning(tension);
  buildPanels();
  pos_ = rest_;
  disp_.assign(rest_.size(), Vector3{0.0f, 0.0f, 0.0f});
  prevDisp_ = disp_;
  vel_ = disp_;
  settled_ = true;
  ++revision_;
}

void NetCloth::collide(Vector3 c, int inside) {
  // Knots within `reach` of the ball's path shape the pocket: the one in
  // front of its centre goes round the ball, the others a little less, so
  // the cloth between them never cuts through it.
  const float reach = kContact + 0.6f * spacing_;
  const float reach2 = reach * reach;
  const float behind = 0.45f;  // a knot the ball has already passed this frame is still caught
  for (size_t i = 0; i < disp_.size(); ++i) {
    if (inv_[i] == 0.0f) continue;
    const Vector3 d = Vector3Subtract(Vector3Add(rest_[i], disp_[i]), c);
    const Vector3& n = out_[i];
    const float along = Vector3DotProduct(d, n);
    const float lat2 = Vector3DotProduct(d, d) - along * along;
    if (lat2 >= reach2) continue;
    const float need = kContact * std::sqrt(1.0f - lat2 / reach2);
    if (inside) {
      if (along >= need || along < -behind) continue;
      disp_[i] = Vector3Add(disp_[i], Vector3Scale(n, need - along));
    } else {
      if (along <= -need || along > behind) continue;
      disp_[i] = Vector3Subtract(disp_[i], Vector3Scale(n, need + along));
    }
  }
}

void NetCloth::substep(float h, Vector3 ball, int inside, float time, float wind) {
  const float keep = std::exp(-tun_.damping * h);
  const size_t n = disp_.size();
  for (size_t i = 0; i < n; ++i) {
    prevDisp_[i] = disp_[i];
    if (inv_[i] == 0.0f) continue;
    // the tension the net is hung with pulls it back to its shape
    Vector3 a = Vector3Scale(disp_[i], -tun_.pull);
    if (wind > 0.0f) {
      const Vector3& r = rest_[i];
      float w = wind * 0.9f *
                (std::sin(time * 1.7f + r.x * 0.9f + r.z * 1.3f) + 0.6f * std::sin(time * 3.1f + r.y * 2.0f + r.z * 0.7f));
      a = Vector3Add(a, Vector3Scale(out_[i], w));
    }
    vel_[i] = Vector3Scale(Vector3Add(vel_[i], Vector3Scale(a, h)), keep);
    disp_[i] = Vector3Add(disp_[i], Vector3Scale(vel_[i], h));
  }
  const float h2 = h * h;
  for (const Link& l : links_) {
    Vector3& pa = disp_[static_cast<size_t>(l.a)];
    Vector3& pb = disp_[static_cast<size_t>(l.b)];
    const Vector3 d = Vector3Add(l.span, Vector3Subtract(pb, pa));
    const float len = Vector3Length(d);
    if (len < 1e-6f) continue;
    const float c = len - l.rest;
    if (l.cord && c < 0.0f) continue;  // a cord pushed together just goes slack
    const float wa = inv_[static_cast<size_t>(l.a)], wb = inv_[static_cast<size_t>(l.b)];
    const float lambda = -c / (wa + wb + l.compliance / h2);
    const Vector3 g = Vector3Scale(d, lambda / len);
    pa = Vector3Subtract(pa, Vector3Scale(g, wa));
    pb = Vector3Add(pb, Vector3Scale(g, wb));
  }
  if (ball.y > -10.0f) collide(ball, inside);
  // The net hangs behind the goal line and nothing pushes it out in front of
  // it: a knot never comes forward of the line (a last guard; the ball's side
  // is what keeps the net in the goal, see step).
  const float s = static_cast<float>(end_);
  for (size_t i = 0; i < n; ++i) {
    if (inv_[i] == 0.0f) continue;
    const float depth = s * (rest_[i].x + disp_[i].x) - kHalfLength;
    if (depth < kMinDepth) disp_[i].x += s * (kMinDepth - depth);
  }
  const float invH = 1.0f / h;
  for (size_t i = 0; i < n; ++i) {
    if (inv_[i] == 0.0f) continue;
    Vector3 v = Vector3Scale(Vector3Subtract(disp_[i], prevDisp_[i]), invH);
    const float sp = Vector3Length(v);
    if (sp > kMaxKnotSpeed) v = Vector3Scale(v, kMaxKnotSpeed / sp);
    vel_[i] = v;
  }
}

void NetCloth::step(float dt, const BallState& ball, float time, float wind) {
  if (pos_.empty() || dt <= 0.0f) return;
  dt = std::min(dt, 0.05f);
  const float depth = static_cast<float>(end_) * ball.pos.x - kHalfLength;
  const bool near = depth > -1.0f && depth < kGoalDepthGround + 1.2f && std::fabs(ball.pos.z) < kSide + 1.2f &&
                    ball.pos.y < kNetBackTopHeight + 1.2f;
  // the ball's path since the last frame (a ball placed elsewhere for a
  // restart does not sweep through the net)
  Vector3 from = haveBall_ ? lastBall_ : ball.pos;
  if (Vector3Distance(from, ball.pos) > 4.0f) from = ball.pos;
  lastBall_ = ball.pos;
  haveBall_ = true;
  if (near) wake();
  // Which side of the cloth the ball is on: inside once it went in between
  // the posts (the flag of the ball physics), and still inside after the
  // keeper picks it up from the net. The match clears the flag then (the ball
  // is in his hands, out of the physics' pocket), but the ball is inside the
  // box until he carries it out through the mouth of the goal; taken for a
  // ball outside, it pulled every knot it touched through to the pitch side
  // and the net went out of the goal with him, stuck to his hands. Outside
  // again once it is in front of the goal line (or taken away for a restart).
  if (ball.inGoal == end_) inside_ = true;
  else if (depth < -kBallRadius || !near) inside_ = false;
  if (settled_) return;
  const int inside = inside_ ? 1 : 0;
  const int n = std::clamp(static_cast<int>(std::ceil(dt / kMaxStep)), 2, 24);
  const float h = dt / static_cast<float>(n);
  for (int k = 0; k < n; ++k) {
    Vector3 c = near ? Vector3Lerp(from, ball.pos, (static_cast<float>(k) + 1.0f) / static_cast<float>(n))
                     : Vector3{0.0f, -50.0f, 0.0f};
    substep(h, c, inside, time + h * static_cast<float>(k), wind);
  }
  for (size_t i = 0; i < pos_.size(); ++i) pos_[i] = Vector3Add(rest_[i], disp_[i]);
  ++revision_;
  // asleep again once still with the ball away
  if (!near && maxSpeed() < 0.02f) {
    quiet_ += dt;
    if (quiet_ > 0.5f) settled_ = true;
  } else {
    quiet_ = 0.0f;
  }
}

float NetCloth::maxOffset() const {
  float m = 0.0f;
  for (const Vector3& d : disp_) m = std::max(m, Vector3Length(d));
  return m;
}

float NetCloth::maxSpeed() const {
  float m = 0.0f;
  for (const Vector3& v : vel_) m = std::max(m, Vector3Length(v));
  return m;
}

float NetCloth::offsetAlong(int k) const {
  auto i = static_cast<size_t>(k);
  return Vector3DotProduct(disp_[i], out_[i]);
}

int NetCloth::nearestKnot(Vector3 p) const {
  int best = -1;
  float bd = 1e30f;
  for (size_t i = 0; i < rest_.size(); ++i) {
    if (inv_[i] == 0.0f) continue;
    float d = Vector3Distance(rest_[i], p);
    if (d < bd) {
      bd = d;
      best = static_cast<int>(i);
    }
  }
  return best;
}

float NetCloth::closestToBall(Vector3 c) const {
  float m = 1e30f;
  for (const Vector3& p : pos_) m = std::min(m, Vector3Distance(p, c));
  return m;
}

}  // namespace rsf::render
