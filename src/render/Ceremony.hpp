#pragma once
// What the 3D scene of a final shows for its presentation and its title
// ceremony (official Etapa 3, item 5), besides the people: the podium with
// its steps and its backdrop in the competition's colours, the trophy (on
// its pedestal or in the hands of whoever holds it), the medals round the
// necks, the confetti in the champions' colours, the fireworks over the
// roof, the flares and the coloured smoke in the supporters' stands, the
// paper thrown from them and the photographers' flashes.
//
// The particles are worked out from the time since they started, not
// carried from frame to frame: the same moment always looks the same, and a
// stretch skipped costs nothing.
#include <array>
#include <cstdint>
#include <string>

#include "raylib.h"

namespace rsf::render {

// The podium of the ceremony: on the pitch in front of the far stand (where
// the tunnel and the authorities' seats are), at the halfway line, facing the
// main stand and its cameras (+Z), its floor 0.45 m over the grass, with
// steps up at both ends and a backdrop behind it.
namespace podium {
inline constexpr float kZ = -28.4f;         // the middle of its floor (world z)
inline constexpr float kHalfLength = 6.0f;  // along the halfway line (x)
inline constexpr float kHalfDepth = 1.6f;
inline constexpr float kHeight = 0.45f;     // its floor over the grass
inline constexpr float kSteps = 1.2f;       // how far the steps at each end reach out
inline constexpr float kStepWidth = 2.2f;   // and how wide they are (from the front edge back)
inline constexpr float kFront = kZ + kHalfDepth;
inline constexpr float kBack = kZ - kHalfDepth;
inline constexpr float kBackdropZ = kBack - 0.6f;
inline constexpr float kBackdropHalfWidth = 7.6f, kBackdropHeight = 5.2f;
// The trophy's pedestal, in front of the middle of the floor: its height and
// how far its foot reaches from its axis.
inline constexpr Vector2 kPlinth{0.0f, kFront - 0.45f};
inline constexpr float kPlinthHeight = 0.95f;
inline constexpr float kPlinthRadius = 0.4f;
// The low round dais (two steps) the same pedestal stands on in the middle
// of the pitch while the teams walk out for a final.
inline constexpr float kDaisRadius = 1.15f, kDaisHeight = 0.14f;
// Height of the floor under the feet at `p` (world x, z): the podium's
// floor, rising over its steps; 0 on the grass.
float floorAt(Vector2 p);
}  // namespace podium

// What a final brings to its scene (built once, with the scene).
struct CeremonySetup {
  bool on = false;    // a final: its podium, its trophy, its effects
  int trophy = 0;     // TrophyModel
  Color primary{40, 60, 160, 255}, secondary{255, 255, 255, 255};  // the competition's colours
  std::string title;  // the competition's name, on the backdrop
};

// Room for every figure of the scene (players, officials and the extras of
// a ceremony), indexed as the scene indexes them.
inline constexpr int kCeremonyCast = 32;

// What of it is on show in a frame.
struct CeremonyFrame {
  bool podium = false;       // the podium and its backdrop
  bool plinth = false;       // the pedestal (with the trophy on it, unless somebody holds it)
  Vector3 plinthAt{podium::kPlinth.x, podium::kHeight, podium::kPlinth.y};  // the foot of the pedestal
  bool dais = false;         // the round dais under it (on the grass: the walk-out of a final)
  // The ribbons on the trophy's handles: the competition's colours; each
  // finalist's fans' on one handle, the home team's on the left (`fans`);
  // the champions' (`colors`).
  enum class Ribbons : uint8_t { Competition, Finalists, Champions };
  Ribbons ribbons = Ribbons::Competition;
  // The trophy in its own shot: the spotlights on it (0..1) and how far
  // their reflections have gone round it (radians).
  float shine = 0.0f, shineTurn = 0.0f;
  int holder = -1;           // the figure holding the trophy (-1: nobody)
  float grab = 1.0f;         // the holder taking it from the plinth: 0 still on it .. 1 in his hands
  float lift = 0.0f;         // in his hands: 0 at the chest .. 1 raised overhead
  std::array<bool, kCeremonyCast> medal{};  // figures with a medal round the neck
  float confettiAge = -1.0f;   // since the confetti cannons by the podium fired (< 0: not yet)
  float fireworksAge = -1.0f;  // since the first rocket went up
  float flaresAge = -1.0f;     // since the flares and the smoke were lit in the stands
  float paperAge = -1.0f;      // since the paper started coming down from the stands
  int fansSide = 0;            // whose stands: 0 home, 1 away (flares and smoke)
  bool bothEnds = false;       // the paper and the smoke in the stands of both sides
  float flash = 0.0f;          // the photographers' flashes this frame (0..1)
  std::array<Color, 3> colors{Color{230, 230, 235, 255}, Color{40, 60, 160, 255}, Color{250, 210, 60, 255}};  // the champions'
  // each side's fans' own colours (home A, home B, away A, away B): the smoke
  // and the paper when both ends are lit (bothEnds: the walk-out of a final)
  std::array<Color, 4> fans{Color{200, 30, 40, 255}, Color{255, 255, 255, 255}, Color{40, 60, 160, 255}, Color{255, 255, 255, 255}};
};

}  // namespace rsf::render
