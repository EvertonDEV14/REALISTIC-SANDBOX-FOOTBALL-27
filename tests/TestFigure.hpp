#pragma once
// People for the tests of the figure (render/Figure, render/PlayerModel): a
// style with his body made, as a match has it, but not on the GPU.
#include <algorithm>
#include <array>
#include <cmath>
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
    return Vector3DotProduct(n, Vector3Subtract(p, at(pose, which))) < 0.0f ? -best : best;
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
