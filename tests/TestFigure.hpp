#pragma once
// People for the tests of the figure (render/Figure, render/PlayerModel): a
// style with his body made, as a match has it, but not on the GPU.
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "raylib.h"
#include "raymath.h"
#include "render/PlayerModel.hpp"

namespace rsftest {

struct Who {
  int heightCm = 180;
  rsf::render::FigureRole role = rsf::render::FigureRole::Outfield;
  std::string id = "teste";
  float build = 1.0f;
  // (no hair: it is pressed flat between a head and the grass)
  rsf::HairStyle hair = rsf::HairStyle::Bald;
  rsf::BeardStyle beard = rsf::BeardStyle::None;
};

// Makes the shape of a style: what render::dressFigure does, without the
// meshes on the GPU and the picture of the head.
inline bool shape(rsf::render::FigureStyle& st, const rsf::Appearance& look, int levels = 1) {
  auto body = std::make_shared<rsf::render::FigureMesh>();
  if (!rsf::render::figure::buildMold(st.body, look, st.outfit, st.seed, body->mold, levels)) return false;
  st.len.waist = body->mold.waist, st.len.chest = body->mold.chest, st.len.lap = body->mold.lap, st.len.seat = body->mold.seat;
  st.len.lips = body->mold.lips, st.len.headTop = body->mold.headTop, st.len.headBack = body->mold.headBack;
  st.len.backHigh = body->mold.backHigh, st.len.backLow = body->mold.backLow, st.len.front = body->mold.front;
  st.mesh = std::move(body);
  return true;
}

inline rsf::render::FigureStyle person(const Who& who = {}, int levels = 1) {
  rsf::Appearance look = rsf::generatedAppearance(who.id);
  look.build = who.build, look.hair = who.hair, look.beard = who.beard;
  rsf::render::FigureStyle st = rsf::render::makeFigureStyle(rsf::Kit{}, look, 10, who.heightCm, who.role, who.id);
  shape(st, look, levels);
  return st;
}

// A part of a body as a pose has it (world): how far something is from the
// very surface, negative behind it.
class Surface {
 public:
  struct Triangle {
    std::array<Vector3, 3> at{};
    std::array<bool, 3> open{};  // from each corner to the next: nothing beyond that side
    Vector3 out{}, middle{};
    float reach = 0.0f;
  };
  void add(Triangle t) {
    t.out = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(t.at[1], t.at[0]), Vector3Subtract(t.at[2], t.at[0])));
    t.middle = Vector3Scale(Vector3Add(t.at[0], Vector3Add(t.at[1], t.at[2])), 1.0f / 3.0f);
    for (const Vector3& p : t.at) t.reach = std::max(t.reach, Vector3Distance(p, t.middle));
    all_.push_back(t);
  }
  bool empty() const { return all_.empty(); }
  float distance(Vector3 p) const {
    float best = 1e9f, side = 1.0f;
    for (const Triangle& t : all_) {
      if (Vector3Distance(p, t.middle) - t.reach > best + 1e-5f) continue;
      bool edge = false;
      const Vector3 d = Vector3Subtract(p, nearest(t, p, edge));
      const float l = Vector3Length(d), up = Vector3DotProduct(d, t.out);
      // (at a corner, or a side, two of them share: the one that faces it more;
      // past the end of the surface it is not behind it)
      const float s = edge ? 1.0f : up;
      if (l < best - 1e-6f) best = l, side = s;
      else if (l < best + 1e-6f && std::fabs(s) > std::fabs(side)) best = std::min(best, l), side = s;
    }
    return side < 0.0f ? -best : best;
  }

 private:
  static Vector3 nearest(const Triangle& t, Vector3 p, bool& edge) {
    const Vector3 a = t.at[0], b = t.at[1], c = t.at[2];
    const Vector3 ab = Vector3Subtract(b, a), ac = Vector3Subtract(c, a), ap = Vector3Subtract(p, a), bp = Vector3Subtract(p, b), cp = Vector3Subtract(p, c);
    const float d1 = Vector3DotProduct(ab, ap), d2 = Vector3DotProduct(ac, ap), d3 = Vector3DotProduct(ab, bp), d4 = Vector3DotProduct(ac, bp);
    const float d5 = Vector3DotProduct(ab, cp), d6 = Vector3DotProduct(ac, cp);
    const float va = d3 * d6 - d5 * d4, vb = d5 * d2 - d1 * d6, vc = d1 * d4 - d3 * d2;
    if (d1 <= 0.0f && d2 <= 0.0f) return edge = t.open[0] || t.open[2], a;
    if (d3 >= 0.0f && d4 <= d3) return edge = t.open[0] || t.open[1], b;
    if (d6 >= 0.0f && d5 <= d6) return edge = t.open[1] || t.open[2], c;
    if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) return edge = t.open[0], Vector3Add(a, Vector3Scale(ab, d1 / (d1 - d3)));
    if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) return edge = t.open[2], Vector3Add(a, Vector3Scale(ac, d2 / (d2 - d6)));
    if (va <= 0.0f && d4 - d3 >= 0.0f && d5 - d6 >= 0.0f)
      return edge = t.open[1], Vector3Add(b, Vector3Scale(Vector3Subtract(c, b), (d4 - d3) / (d4 - d3 + d5 - d6)));
    const float k = 1.0f / (va + vb + vc);
    return Vector3Add(a, Vector3Add(Vector3Scale(ab, vb * k), Vector3Scale(ac, vc * k)));
  }
  std::vector<Triangle> all_;
};

// The points of his body and of his clothes at the closest level, with the
// bones that hold each.
class BodyPoints {
 public:
  explicit BodyPoints(const rsf::render::FigureStyle& st) {
    using namespace rsf::render;
    if (!st.mesh) return;
    const figure::Geometry& g = st.mesh->mold.level[0];
    std::vector<size_t> number(g.vertexCount(), kNone);
    for (size_t v = 0; v < g.vertexCount(); ++v) {
      Point p;
      p.at = g.at(v), p.slot = g.slotOf(v), p.palm = static_cast<float>(g.color[v * 4 + 2]) / 255.0f;
      p.normal = {g.nrm[v * 3], g.nrm[v * 3 + 1], g.nrm[v * 3 + 2]};
      if (p.slot == kSlotBoots && g.color[v * 4 + 1] > 127) continue;  // the studs go into the grass
      p.bones = g.bonesOf(v, p.bone, p.weight);
      number[v] = points_.size();
      points_.push_back(p);
    }
    for (size_t t = 0; t + 2 < g.idx.size(); t += 3)
      if (const std::array<size_t, 3> k = {number[g.idx[t]], number[g.idx[t + 1]], number[g.idx[t + 2]]}; k[0] != kNone && k[1] != kNone && k[2] != kNone)
        triangles_.push_back(k);
  }
  bool empty() const { return points_.empty(); }
  size_t size() const { return points_.size(); }
  int slot(size_t i) const { return points_[i].slot; }
  // the palm of a hand (1), its back (0) or between
  float palm(size_t i) const { return points_[i].palm; }
  // the bone that holds most of it (figure::MeshBone)
  int bone(size_t i) const { return points_[i].bone[0]; }
  // where a pose puts it (world)
  Vector3 at(const rsf::render::Pose& pose, size_t i) const {
    const Point& p = points_[i];
    Vector3 out{};
    for (size_t k = 0; k < static_cast<size_t>(p.bones); ++k)
      out = Vector3Add(out, Vector3Scale(Vector3Transform(p.at, pose.mesh[static_cast<size_t>(p.bone[k])]), p.weight[k]));
    // (the grass presses the loose edge of the shirt, as far as it gives way)
    if (out.y < 0.0f) out.y = std::min(0.0f, out.y + rsf::render::figure::givesWay(p.slot == rsf::render::kSlotShirt, p.at));
    return Vector3Transform(out, pose.model);
  }
  // the way out of the body there (world)
  Vector3 out(const rsf::render::Pose& pose, size_t i) const {
    const Matrix m = MatrixMultiply(pose.mesh[static_cast<size_t>(points_[i].bone[0])], pose.model);
    return Vector3Normalize(Vector3Subtract(Vector3Transform(points_[i].normal, m), Vector3Transform(Vector3{}, m)));
  }
  // the triangles of one material (the numbers of their points)
  std::vector<std::array<size_t, 3>> triangles(int slot) const {
    std::vector<std::array<size_t, 3>> of;
    for (const std::array<size_t, 3>& t : triangles_)
      if (points_[t[0]].slot == slot) of.push_back(t);
    return of;
  }
  // The surface of the points `which` says (by their number), as a pose has it.
  template <class Which>
  Surface surface(const rsf::render::Pose& pose, Which takes) const {
    // (a point drawn twice, along a seam of the picture, is one place)
    std::map<std::array<long, 4>, size_t> place;
    std::vector<size_t> where(points_.size(), 0);
    std::vector<Vector3> now(points_.size());
    for (size_t i = 0; i < points_.size(); ++i) {
      if (!takes(i)) continue;
      const Vector3 p = points_[i].at;
      where[i] = place.try_emplace({std::lround(p.x * 2e4f), std::lround(p.y * 2e4f), std::lround(p.z * 2e4f), points_[i].slot}, place.size()).first->second;
      now[i] = at(pose, i);
    }
    std::map<std::pair<size_t, size_t>, int> sides;
    std::vector<const std::array<size_t, 3>*> taken;
    for (const std::array<size_t, 3>& t : triangles_) {
      if (!takes(t[0]) || !takes(t[1]) || !takes(t[2])) continue;
      taken.push_back(&t);
      for (size_t k = 0; k < 3; ++k) ++sides[std::minmax(where[t[k]], where[t[(k + 1) % 3]])];
    }
    Surface s;
    for (const std::array<size_t, 3>* t : taken) {
      Surface::Triangle q;
      for (size_t k = 0; k < 3; ++k) q.at[k] = now[(*t)[k]], q.open[k] = sides[std::minmax(where[(*t)[k]], where[(*t)[(k + 1) % 3]])] < 2;
      s.add(q);
    }
    return s;
  }
  // How far `p` (world) is from the nearest point of the body that `take`s
  // part (by its material slot), negative inside the body: behind the skin
  // or the cloth nearest to it.
  template <class Take>
  float distance(const rsf::render::Pose& pose, Vector3 p, Take take) const {
    return distanceTo(pose, p, [&](size_t i) { return take(points_[i].slot); });
  }
  // the same for the points `which` says (by their number)
  template <class Which>
  float distanceTo(const rsf::render::Pose& pose, Vector3 p, Which takes) const {
    float best = 1e9f;
    size_t which = 0;
    for (size_t i = 0; i < points_.size(); ++i) {
      if (!takes(i)) continue;
      const float d = Vector3Distance(at(pose, i), p);
      if (d < best) best = d, which = i;
    }
    if (best > 1e8f) return best;
    const Point& q = points_[which];
    const Matrix m = MatrixMultiply(pose.mesh[static_cast<size_t>(q.bone[0])], pose.model);
    const Vector3 n = Vector3Subtract(Vector3Transform(q.normal, m), Vector3Transform(Vector3{}, m));
    if (Vector3DotProduct(n, Vector3Subtract(p, at(pose, which))) >= 0.0f) return best;
    // (one point's way out tells little of a place further off, past a fold
    // of the cloth or beside an edge: the body has to be all around it)
    return best > 0.03f && around(pose, p, takes) < 0.5f ? best : -best;
  }
  // How far the parts `which` says close around `p`: 1 inside of them, 0 well
  // outside (the share of all the ways from it that end at their inside).
  template <class Which>
  float around(const rsf::render::Pose& pose, Vector3 p, Which takes) const {
    std::vector<Vector3> to(points_.size());
    for (size_t i = 0; i < points_.size(); ++i)
      if (takes(i)) to[i] = Vector3Subtract(at(pose, i), p);
    double all = 0.0;
    for (const std::array<size_t, 3>& t : triangles_) {
      if (!takes(t[0]) || !takes(t[1]) || !takes(t[2])) continue;
      const Vector3 a = to[t[0]], b = to[t[1]], c = to[t[2]];
      const float la = Vector3Length(a), lb = Vector3Length(b), lc = Vector3Length(c);
      const float turns = Vector3DotProduct(a, Vector3CrossProduct(b, c));
      const float flat = la * lb * lc + Vector3DotProduct(a, b) * lc + Vector3DotProduct(b, c) * la + Vector3DotProduct(c, a) * lb;
      all += 2.0 * std::atan2(static_cast<double>(turns), static_cast<double>(flat));
    }
    return static_cast<float>(all / (4.0 * 3.14159265358979));
  }
  // Where a pose puts the points `which` says, with the way out of the body
  // at each (to measure many of them against each other).
  struct Placed {
    std::vector<Vector3> at, out;
    // how far `p` is from the nearest of them, negative behind it
    float distance(Vector3 p) const {
      float best = 1e9f;
      size_t which = 0;
      for (size_t i = 0; i < at.size(); ++i)
        if (const float d = Vector3DistanceSqr(at[i], p); d < best) best = d, which = i;
      if (at.empty()) return best;
      return std::copysign(std::sqrt(best), Vector3DotProduct(out[which], Vector3Subtract(p, at[which])));
    }
  };
  template <class Which>
  Placed placed(const rsf::render::Pose& pose, Which takes) const {
    Placed out;
    for (size_t i = 0; i < points_.size(); ++i) {
      if (!takes(i)) continue;
      const Matrix m = MatrixMultiply(pose.mesh[static_cast<size_t>(points_[i].bone[0])], pose.model);
      out.at.push_back(at(pose, i));
      out.out.push_back(Vector3Subtract(Vector3Transform(points_[i].normal, m), Vector3Transform(Vector3{}, m)));
    }
    return out;
  }
  float lowest(const rsf::render::Pose& pose, int* bone = nullptr) const {
    float low = 1e9f;
    for (size_t i = 0; i < points_.size(); ++i) {
      const float y = at(pose, i).y;
      if (y >= low) continue;
      low = y;
      if (bone) *bone = points_[i].bone[0];
    }
    return low;
  }
  // of the shirt between two heights of the standing figure (the belly 0.90
  // to 1.08, the chest 1.15 to 1.36)
  float lowestShirt(const rsf::render::Pose& pose, float from, float to) const {
    float low = 1e9f;
    for (size_t i = 0; i < points_.size(); ++i)
      if (points_[i].slot == rsf::render::kSlotShirt && points_[i].at.y > from && points_[i].at.y < to) low = std::min(low, at(pose, i).y);
    return low;
  }
  // of the seat of the shorts: their back below the hips
  float lowestSeat(const rsf::render::Pose& pose) const {
    float low = 1e9f;
    for (size_t i = 0; i < points_.size(); ++i)
      if (points_[i].slot == rsf::render::kSlotShorts && points_[i].at.y < 0.95f && points_[i].at.z < -0.03f) low = std::min(low, at(pose, i).y);
    return low;
  }

 private:
  struct Point {
    Vector3 at{}, normal{0, 1, 0};
    int slot = 0, bones = 0;
    float palm = 0.0f;
    std::array<int, 4> bone{};
    std::array<float, 4> weight{};
  };
  static constexpr size_t kNone = static_cast<size_t>(-1);
  std::vector<Point> points_;
  std::vector<std::array<size_t, 3>> triangles_;
};

}  // namespace rsftest
