#pragma once
#include <array>
#include <cstdint>
#include <vector>

#include "match/Ball.hpp"
#include "raylib.h"

namespace rsf::render {

// The cloth of one goal net, a box net as in the reference pictures: the back
// panel hangs from a rope between the tops of the two stanchions behind the
// goal and is pegged to the ground frame; the roof runs from the crossbar to
// that rope; the two side panels close the box from the posts to the back.
// The panels are sewn together (their edges share the same knots), so a shot
// into the back also tugs at the roof and at the sides.
//
// Every knot moves in 3D (extended position based dynamics with small
// substeps): cords that stretch a little and pull their neighbours, a weak
// resistance to shearing and bending, the pull of the whole net back to the
// shape it is hung in, and damping. The ball pushes the knots out of its way
// from the side it is on (inside the goal once it crossed the line, outside
// otherwise), following the real ball of the match between two frames, so
// the bulge depends on where, how fast and from which direction it came.
// A firm net is hung tight: its cords give less, it is pulled back harder and
// its swinging dies out quickly. A loose one hangs lower, gives more and
// swings for longer.
class NetCloth {
 public:
  enum Part : int { kBack = 0, kRoof = 1, kSideNeg = 2, kSidePos = 3 };

  struct Panel {
    int cols = 0, rows = 0;     // cells: u across (or back along a side), v up (or back along the roof)
    std::vector<int> knot;      // (cols + 1) * (rows + 1) knot indices, row by row
    std::vector<Vector2> span;  // metres along the flat panel from its first knot (texture coordinates)
    Vector3 outward{};          // outward normal of the flat panel (world)
    int at(int i, int j) const { return knot[static_cast<size_t>(j * (cols + 1) + i)]; }
  };

  struct Tuning {
    float roofSag, backBulge, sideBulge, ropeSag;  // the shape the net hangs in (m)
    float stretch;   // compliance of the cords (lower = stiffer)
    float rope;      // compliance of the ropes along the seams and the top of the back
    float shear;     // compliance against shearing the meshes
    float bend;      // compliance against folding
    float pull;      // pull of the whole net back to its hung shape (1/s^2)
    float damping;   // 1/s
  };
  static Tuning tuning(match::NetTension t);

  // end = +1 (goal at x = +52.5) or -1; spacing = distance between knots (m).
  void build(int end, float spacing, match::NetTension tension);
  // Advances the cloth with the ball as it is drawn this frame. Asleep while
  // the ball is far and the net is still (nothing is computed then).
  void step(float dt, const match::BallState& ball, float time, float wind);
  // Something hit the net (a Net / OuterNet event): no waiting for the ball
  // check of the next frame.
  void wake() { settled_ = false; quiet_ = 0.0f; }

  const std::vector<Vector3>& positions() const { return pos_; }
  const std::vector<Vector3>& hung() const { return rest_; }      // shape at rest
  const std::vector<Vector3>& outward() const { return out_; }    // outward direction of each knot
  const std::array<Panel, 4>& panels() const { return panels_; }
  size_t knots() const { return pos_.size(); }
  size_t links() const { return links_.size(); }
  bool pinned(int k) const { return inv_[static_cast<size_t>(k)] == 0.0f; }
  float spacing() const { return spacing_; }
  int end() const { return end_; }
  match::NetTension tension() const { return tension_; }
  bool settled() const { return settled_; }
  // Frame counter of the last change of the knots (meshes upload on change).
  uint32_t revision() const { return revision_; }

  // Measurements (tests, diagnostics).
  float maxOffset() const;                 // largest distance of a knot from where it hangs (m)
  float maxSpeed() const;                  // fastest knot (m/s)
  float offsetAlong(int k) const;          // displacement of a knot along its outward direction (m)
  int nearestKnot(Vector3 p) const;        // closest free knot to a point (of the hung shape)
  float closestToBall(Vector3 c) const;    // distance from a point to the nearest knot (m)

 private:
  struct Link {
    int a, b;
    Vector3 span;  // from a to b in the hung shape
    float rest, compliance;
    bool cord;  // only resists stretching (a cord goes slack when pushed together)
  };
  int addKnot(Vector3 local, bool pin);
  void addLink(int a, int b, float compliance, bool cord);
  void buildPanels();
  void substep(float h, Vector3 ball, int inside, float time, float wind);
  void collide(Vector3 c, int inside);
  Vector3 world(Vector3 local) const;  // (depth behind the line, height, across) -> world

  int end_ = 1;
  float spacing_ = 0.24f;
  match::NetTension tension_ = match::NetTension::Loose;
  Tuning tun_{};
  // The knots are integrated as displacements from the hung shape. Near the
  // goal line (|x| = 52.5 m) a float resolves only about 4 micrometres, more
  // than a knot moves in one substep as the net comes to rest, so absolute
  // positions froze centimetres away from the shape; small displacements
  // keep the full precision. pos_ = rest_ + disp_ (updated every step).
  std::vector<Vector3> pos_, disp_, prevDisp_, vel_, rest_, out_;
  std::vector<float> inv_;
  std::vector<Link> links_;
  std::array<Panel, 4> panels_;
  Vector3 lastBall_{0.0f, -50.0f, 0.0f};
  bool haveBall_ = false;
  bool inside_ = false;  // the ball is inside the box (went in, or is carried out of it), see step
  bool settled_ = true;
  float quiet_ = 0.0f;
  uint32_t revision_ = 0;
};

}  // namespace rsf::render
