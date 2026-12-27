#pragma once
#include <array>
#include <cstdint>
#include <string>

#include "raylib.h"

// The captured movement of the game: how real people carry the pelvis, the
// trunk and the arms above their legs, walking and running. It was captured
// from 24 men of a biomechanics laboratory (assets/models/motion.bin, made by
// tools/motion/build_motion.py; both archives are under CC BY 4.0, credits in
// motion-CC-BY.txt there). The legs are the work of the gait (render/Gait.hpp):
// the feet stay where they are on the grass, and a stride is as long as the
// way he goes asks for.
namespace rsf::render::motion {

// The body above the legs at a moment of a stride: angles of the figure (rad;
// pelvis, trunk and head: x + tipped ahead, y + turned to his left, z + over
// to his right; shoulders: x + raised ahead, y + twisted outwards, z + out
// from the body; elbows + bent).
struct Upper {
  Vector3 pelvis{}, spine{}, head{}, shL{}, shR{};
  float elL = 0.0f, elR = 0.0f;
  float side = 0.0f;  // the pelvis off its way, to his left (m of the 1.80 m figure)
};

// A stride of the upper body: the mean and the harmonics of its phase of
// each angle (the numbers of build_motion.py: CHANNELS, HEAD).
struct Stride {
  static constexpr int kBody = 71, kHead = 13;
  std::array<float, kBody + kHead> c{};
  // At `phase` strides (the left foot comes down at whole ones).
  Upper at(float phase) const;
  // How the pelvis turns (+ to his left) and lists (+ to his right) through
  // it: the cosine and sine of the phase, and of three times the phase. (The
  // hips are where the legs begin: gait::Options.)
  using Sway = std::array<float, 4>;
  Sway turns() const, lists() const;
};

// One person's own way of walking and running.
struct Way {
  Stride walk, run;           // at the speeds of the file
  float walkTime = 1.0f, runTime = 1.0f;  // how long a stride of his takes, against the others' at that speed ...
  float bounce = 1.0f;        // ... and how high his hips go up and down running
};
// Of a figure, from its seed: between two of the captured people.
Way wayOf(uint32_t seed);

// His stride at `speed` (m/s of the 1.80 m figure), `run` 0 walking .. 1
// running. `onward`: 1 going the way he faces .. 0 sideways (the arms and the
// trunk hardly swing) .. -1 backwards (the stride runs the other way round);
// `duty`: the share of it a foot is on the ground. Between the captured
// speeds as captured (walking 0.8 to 1.4, running 2.2 to 4.7 m/s); beyond
// them the arms go over to those of a sprint, as gait studies have it.
Stride strideOf(const Way& way, float speed, float run, float onward, float duty);

// The walk of somebody dejected: head and shoulders down, the arms hanging.
Stride dejected();

// Whether the file is there. (Without it people walk and run by the formulas
// of the game, as before it.)
bool ready();
// Where it is: <root>/assets/models (read the first time it is needed).
void setAssetFolder(const std::string& folder);

}  // namespace rsf::render::motion
