#pragma once
// What the 3D scene of a final shows for its presentation and its title
// ceremony (official Etapa 3, item 5), besides the people: the stage with
// its steps and its arch in the competition's colours, the trophy (on
// its pedestal or in the hands of whoever holds it), the medals round the
// necks, the confetti in the champions' colours, the jets of sparks and
// smoke behind the arch, the fireworks over the roof, the flares and the
// coloured smoke in the supporters' stands, the paper thrown from them and
// the photographers' flashes. And, of the people, what they look at.
//
// The particles are worked out from the time since they started, not
// carried from frame to frame: the same moment always looks the same, and a
// stretch skipped costs nothing.
#include <array>
#include <cstdint>
#include <string>

#include "raylib.h"

namespace rsf::render {

// The stage of the ceremony: on the pitch in front of the far stand (where
// the tunnel and the authorities' seats are), at the halfway line, facing the
// main stand and its cameras (+Z), its floor 0.45 m over the grass, with
// steps up at both ends, a step along its front, a low riser at its back for
// the second row and an arch behind it.
namespace podium {
inline constexpr float kZ = -28.4f;         // the middle of its floor (world z)
inline constexpr float kHalfLength = 6.0f;  // along the halfway line (x)
inline constexpr float kHalfDepth = 1.6f;
inline constexpr float kHeight = 0.45f;     // its floor over the grass
inline constexpr float kSteps = 1.2f;       // how far the steps at each end reach out
inline constexpr float kStepWidth = 2.2f;   // and how wide they are (from the front edge back)
inline constexpr float kFront = kZ + kHalfDepth;
inline constexpr float kBack = kZ - kHalfDepth;
inline constexpr float kApron = 0.55f, kApronHeight = 0.22f;  // the step along its front
inline constexpr float kRiser = 0.2f, kRiserDepth = 0.72f, kRiserHalf = 4.8f;  // the riser: height, depth, half its length
// The arch behind it: a band standing on two legs, its crown a half circle
// round (0, kArchCentre) from kArchInner to kArchOuter; the stands are seen
// through it.
inline constexpr float kArchZ = kBack - 0.42f, kArchHalfDepth = 0.24f;
inline constexpr float kArchOuter = 3.95f, kArchInner = 2.72f, kArchCentre = 1.05f;
inline constexpr float kArchTop = kArchCentre + kArchOuter;
// A lighting tower at each end, behind; nothing of the stage beyond kStageBack.
inline constexpr float kTowerX = 6.6f, kTowerZ = kBack - 0.75f, kTowerHeight = 4.7f;
inline constexpr float kStageBack = kBack - 1.1f;
// The jets of sparks and smoke that go up with the trophy: nozzles on the
// grass behind the arch, fanned out from its middle.
inline constexpr int kJets = 9;
inline constexpr float kJetsHalf = 5.4f, kJetZ = kStageBack - 0.5f;
// The trophy's pedestal, in front of the middle of the floor: its height and
// how far its foot reaches from its axis.
inline constexpr Vector2 kPlinth{0.0f, kFront - 0.45f};
inline constexpr float kPlinthHeight = 0.95f;
inline constexpr float kPlinthRadius = 0.4f;
// The low round dais (two steps) the same pedestal stands on in the middle
// of the pitch while the teams walk out for a final.
inline constexpr float kDaisRadius = 1.15f, kDaisHeight = 0.14f;
// Height of the floor under the feet at `p` (world x, z): the stage's floor
// and its riser, rising over the steps; 0 on the grass.
float floorAt(Vector2 p);
}  // namespace podium

// What a final brings to its scene (built once, with the scene).
struct CeremonySetup {
  bool on = false;    // a final: its podium, its trophy, its effects
  int trophy = 0;     // TrophyModel
  Color primary{40, 60, 160, 255}, secondary{255, 255, 255, 255};  // the competition's colours
  std::string title;  // the competition's name, on the arch, the stage and the pedestal
  std::string stage;  // the match that decides it ("FINAL"), on the arch's plate (empty: none)
};

// Room for every figure of the scene (players, officials and the extras of
// a ceremony), indexed as the scene indexes them.
inline constexpr int kCeremonyCast = 32;

// What of it is on show in a frame.
struct CeremonyFrame {
  bool podium = false;       // the stage and its arch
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
  // The figure with its hands on the trophy (-1: nobody): `grab` 0 the trophy
  // still stands on the pedestal .. 1 it is held, between the two hands, which
  // are `gripHeight` over its foot (TrophyHandling); its top leans `tilt`
  // towards him (radians).
  int holder = -1;
  float grab = 1.0f;
  float gripHeight = 0.4f;
  float tilt = 0.0f;
  std::array<bool, kCeremonyCast> medal{};  // figures with a medal round the neck
  float confettiAge = -1.0f;   // since the confetti cannons by the podium fired (< 0: not yet)
  float jetsAge = -1.0f;       // since the jets of sparks and smoke behind the arch went up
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
  // A presentation, not a match: the keepers stand like everybody else
  // (FigureStyle::readyStance off).
  bool parade = false;
  // What each figure looks at, whatever its pose: a point of the world and
  // how much of the turn of the head goes to it, 0 (the head as the pose has
  // it) .. 1.
  struct Gaze {
    Vector3 at{};
    float weight = 0.0f;
  };
  std::array<Gaze, kCeremonyCast> gaze{};
  // How many times each figure has been put somewhere else at once (a cut):
  // it starts afresh there, no step and no gesture carried over from before.
  std::array<uint16_t, kCeremonyCast> placed{};
};

}  // namespace rsf::render
