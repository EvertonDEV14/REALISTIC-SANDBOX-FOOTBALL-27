#pragma once
// Pieces of polished metal, enamel, stone and fabric for the metal shader
// (render/Shaders, "metal": uv2 = metalness and roughness): the trophies
// (render/TrophyModel) and the pedestal they stand on (render/CeremonyRenderer)
// are made of them.
#include <vector>

#include "raylib.h"
#include "render/Gfx.hpp"

namespace rsf::render::metal {

// uv2 of the metal shader: (metalness, roughness)
struct Finish {
  float metal, rough;
};
inline constexpr Finish kPolished{1.0f, 0.07f};
inline constexpr Finish kSatin{1.0f, 0.26f};
inline constexpr Finish kStone{0.0f, 0.30f};
inline constexpr Finish kEnamel{0.0f, 0.16f};
inline constexpr Finish kFabric{0.0f, 0.62f};

inline constexpr Color kSilver{242, 240, 235, 255};
inline constexpr Color kGold{255, 198, 88, 255};
inline constexpr Color kStoneColor{30, 30, 35, 255};

inline constexpr float kTau = 6.28318530718f;

inline Vector2 uv2(Finish f) { return {f.metal, f.rough}; }

// A surface of revolution around the y axis from (radius, height) points.
// A profile going up faces outwards, one going down faces the axis (the
// inside of a cup). Smooth along the profile: a crease is a new call.
void lathe(gfx::MeshBuilder& mb, const std::vector<Vector2>& prof, int segs, Color col, Finish f);
// A flat ring (a disc with r0 = 0) at height y, facing up.
void disc(gfx::MeshBuilder& mb, float r0, float r1, float y, int segs, Color col, Finish f);

Vector3 bezier(Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3, float t);
std::vector<Vector3> bezierPath(Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3, int samples);
std::vector<Vector3> tangents(const std::vector<Vector3>& path);
// A round tube along a path (the handles), its frame carried along without twisting.
void tube(gfx::MeshBuilder& mb, const std::vector<Vector3>& path, float radius, int segs, Color col, Finish f);
// A ring (torus) around `axis` through `center`.
void torus(gfx::MeshBuilder& mb, Vector3 center, Vector3 axis, float ringR, float tubeR, int segU, int segV, Color col, Finish f);
// A flat strip along a path, `side` its width's direction, its end cut in a
// swallow-tail (the ribbons).
void strip(gfx::MeshBuilder& mb, const std::vector<Vector3>& path, Vector3 side, float width, Color col, Finish f);
// The same, its width along another direction at each point (it twists).
void strip(gfx::MeshBuilder& mb, const std::vector<Vector3>& path, const std::vector<Vector3>& sides, float width, Color col, Finish f);

}  // namespace rsf::render::metal
