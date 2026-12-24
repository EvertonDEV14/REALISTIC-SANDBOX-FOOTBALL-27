#pragma once
// A footballer knocked off his feet (stage 3, §8.3 and §8.4): the bones of the
// procedural figure (render/PlayerModel.hpp) become rigid bodies joined at the
// joints, each joint held within the range a human one has, and the body
// falls under gravity from the pose and the speed it had, pushed by the
// contact where it came (low: a trip, the legs taken away; high: a shove).
// The muscles still work while he goes down: the joints are driven towards a
// bracing pose (the arms out to break the fall the way he is going, the chin
// tucked going backwards), as firmly as the player holds himself, and let go
// once he is on the grass; lying there with hardly any movement left, he
// holds himself still. Nothing goes into the grass (the grass pushes back
// and holds by friction, the studs more than the shirt), nor through the
// standing people around him, nor one leg through the other (a leg that
// comes to lie across the other stays there, held by the cloth between them).
//
// Extended position-based dynamics of rigid bodies (Müller, Macklin,
// Chentanez, Jeschke, Kim 2020: many substeps with few passes of the
// constraints, more only where a hard landing needs them): fixed substeps of
// kStep from the moment he was knocked down, so the same fall gives the same
// result however the frames go (a replay shows what the match did; going
// back in time starts it again from the beginning).
#include <array>
#include <cstdint>

#include "raylib.h"

namespace rsf::render::ragdoll {

inline constexpr int kParts = 13;              // one per bone (render/PlayerModel.hpp: Bone)
inline constexpr float kStep = 1.0f / 240.0f;  // s
inline constexpr int kMaxSpheres = 7;
inline constexpr int kMaxObstacles = 6;

// A person standing near the fall (another player, an official): an upright
// capsule from the grass up, in the frame of the fall (figure units). `at`
// is where he is at the moment the fall is advanced to, `vel` how he moves
// (units / s): on the steps before it he was on his way there.
struct Obstacle {
  Vector2 at{};  // x, z
  float radius = 0.24f;
  float height = 1.85f;
  Vector2 vel{};
};

struct Sphere {
  Vector3 c{};
  float r = 0;
};
// The spheres of every part that meet the grass and the others, on the rest
// skeleton (figure units); r = 0: none there.
using Flesh = std::array<std::array<Sphere, kMaxSpheres>, kParts>;
// Those of the usual body: they cover it as it is drawn to within a
// centimetre or so.
const Flesh& usualFlesh();

// How the fall begins. The frame of the fall is the figure's own when he was
// knocked down: the rest skeleton faces +Z, its left side is +X, it is 1.80
// figure units tall and the grass is y = 0.
struct Start {
  std::array<Matrix, kParts> bones{};  // the bone frames he had (rigid), feet on the grass
  // The same a moment before (as if the body had stood still: `vel` and
  // `spin` are apart), and how long before (s; 0: not known): the limbs go
  // on into the fall moving as they were.
  std::array<Matrix, kParts> earlier{};
  float earlierBy = 0.0f;
  Vector3 vel{};    // how he was moving before the contact (figure units / s)
  float spin = 0;   // how fast he was turning (rad/s, about +Y)
  Vector3 push{};   // the change of velocity the contact gave him (figure units / s)
  float pushHeight = 0.4f;  // where it came: 0 the feet .. 1 the shoulders
  float mass = 75.0f;       // kg
  float firm = 0.5f;        // 0..1: how firmly he holds himself (strength, balance)
  // his lengths against the rest skeleton (render::Lengths), and his body
  // before them
  float shoulders = 1.0f, trunk = 1.0f, arms = 1.0f, head = 1.0f;
  Flesh flesh = usualFlesh();
  float heightScale = 1.0f; // metres per figure unit
  // When he starts to get up (s into the fall; < 0: he does not here) and
  // the pose the get-up starts from, lying on his front and on his back: the
  // rotation of each bone in its parent's frame, and that of the trunk (the
  // pelvis) with the head towards +Z, face down, or towards -Z, face up.
  // Before it, the muscles arrange the body that way (kSettle).
  float getUpAt = -1.0f;
  // The way the match takes the body (match::fall): the direction it went
  // down in (figure frame, level) and the speed (m/s; 0: none, the physics
  // goes its own way). The centre of mass is steered along it, gently, while
  // the match still moves him: the body ends where the match has it.
  Vector3 wayDir{0, 0, 1};
  float waySpeed = 0.0f;
  std::array<Quaternion, kParts> lieDown{}, lieUp{};
  Quaternion lieDownPelvis{0, 0, 0, 1}, lieUpPelvis{0, 0, 0, 1};
};

// How long before getting up the body is arranged for it (s).
inline constexpr float kSettle = 0.45f;

// One rigid part (a bone) and how it is made.
struct PartDef {
  int parent = -1;
  Vector3 joint{};   // where it hangs from its parent (parent's bone frame)
  Vector3 rest{};    // and where that is when he stands upright, his arms hanging
  Vector3 com{};     // centre of mass (own bone frame)
  float invMass = 0;
  Vector3 invI{};    // inverse inertia about the centre of mass (bone axes)
  std::array<Sphere, kMaxSpheres> spheres{};  // (their centres in the bone frame)
  int sphereCount = 0;
  Vector3 lo{}, hi{};  // range of the joint: its rotation from the rest pose (parent frame, rotation vector)
  float stiffness = 0; // muscles of the joint (N m / rad, before firmness and mass)
  float muStatic = 0.7f, muDynamic = 0.5f;  // on the grass
};

struct Part {
  Vector3 x{};       // centre of mass (frame of the fall)
  Quaternion q{0, 0, 0, 1};  // orientation of the bone frame
  Vector3 v{}, w{};  // velocity, angular velocity (rad/s)
};

// The limbs that meet one another (the legs; the forearms and the trunk or
// the head): how many pairs of them.
inline constexpr int kLimbPairs = 11;

struct State {
  bool active = false;
  Start start{};
  std::array<PartDef, kParts> def{};
  float totalMass = 75.0f;
  float t = 0;  // simulated time (s since he was knocked down)
  std::array<Part, kParts> now{}, before{};  // the last step and the one before it (drawn between them)
  float landed = -1;   // when the trunk, the head or the hands first came onto the grass (s; < 0 not yet)
  float stillFor = 0;  // how long he has lain still (s)
  float calmFor = 0;   // how long he has hardly moved, lying there (s)
  std::array<Part, kParts> mark{};  // where the parts were a moment ago (to tell when the body is still)
  float markT = -1;  // and when that was (s; < 0 not yet)
  bool asleep = false; // at rest: no more steps
  Vector3 brace{0, 0, 1};  // the way he is falling, smoothed (x left, z forward of the body; y unused)
  float trip = 0;          // how much the contact caught his legs on the run (0..1)
  float swept = 0;         // how much it took his feet from the grass he stood on (0..1)
  Vector3 com0{};          // the centre of mass as he went down
  // What is left of what the pose he went down in had and this body has not:
  // how deep one limb was in another (figure units) and how far a joint was
  // past its range (rad).
  std::array<float, kLimbPairs> crossed{};
  std::array<float, kParts> bent{};
  int settleSide = -1;     // arranged to get up: 0 from his front, 1 from his back (-1 not yet)
  float settleYaw = 0;     // the way his head points along the grass then (rad about +Y, from +Z)
  std::array<Obstacle, kMaxObstacles> obstacles{};
  int obstacleCount = 0;
  // the worst seen so far, for the tests: deepest a sphere was in the grass
  // (figure units) and furthest a joint was past its range (rad), after a step
  float deepest = 0, worstJoint = 0;
};

// The get-up of `start`: when (s into the fall) and the pose it starts from
// lying on his front and on his back (the bone frames of the figure facing
// +Z, its head that way face down and the other way face up).
void getUpFrom(Start& start, float at, const std::array<Matrix, kParts>& faceDown, const std::array<Matrix, kParts>& faceUp);
// Starts the fall (the parts as the bones are, moving as the body did).
void begin(State& s, const Start& start);
// Simulates up to `t` s into the fall (from the beginning again when `t` is
// earlier than what was simulated).
void advance(State& s, float t);
// The bone frames `t` s into the fall (between the last two steps), frame of
// the fall. `t` should be what was last advanced to.
void bones(const State& s, float t, std::array<Matrix, kParts>& out);
// Centre of mass of the whole body (frame of the fall).
Vector3 centreOfMass(const State& s);
// Lying on his back (the chest towards the sky) rather than face down.
bool onBack(const State& s);
// The lowest point of the body's spheres (figure units over the grass).
float lowest(const State& s);
// Furthest any joint is past its range now (rad), besides what is left of how
// it was when he went down.
float jointExcess(const State& s);
// Furthest apart any two parts are now at the joint between them (figure units).
float jointGap(const State& s);

}  // namespace rsf::render::ragdoll
