#pragma once
#include <array>
#include <string>
#include <vector>

#include "core/Color.hpp"
#include "raylib.h"
#include "render/GroundShadows.hpp"
#include "render/Gfx.hpp"
#include "render/SceneText.hpp"
#include "render/Shaders.hpp"
#include "teams/Stadium.hpp"

namespace rsf::render {

// Layout of the generated stadium with every "auto" value resolved.
// The advertising boards' line along the sides: |z| = kBoardLineZ (on the
// far side a gate in front of the tunnel, whose canopy ends at the boards).
inline constexpr float kBoardLineZ = 38.5f;
// That canopy, a half ellipse on short walls: half its width, the height of
// the walls and of the arch over them, and the line its mouth is at (it goes
// back from there to the stand, at every stadium).
namespace canopy {
inline constexpr float kHalf = 2.0f, kWall = 0.2f, kRise = 2.6f, kMouthZ = -kBoardLineZ - 0.35f;
}

struct StadiumSpec {
  int size = 1;              // 0 small, 1 medium, 2 large
  float distance = 10.0f;    // touch/goal line to the first row (m)
  int roof = 1;              // 0 open, 1 partial (side stands), 2 covered
  bool closedCorners = false;
  bool masts = true;         // floodlight masts (otherwise lights on the roof edge)
  bool track = false;        // running track (distant stands)
  Rgb seatA{140, 145, 155};  // seat colours (two-tone rows)
  Rgb seatB{120, 125, 135};
  Rgb accent{40, 70, 160};   // structure accent (home club)
  std::string modelPath;     // imported model (absolute), empty = none
  float modelScale = 1.0f, modelYaw = 0.0f, modelOffsetY = 0.0f;
  bool modelOnly = false;
};

// Resolves a stored layout ("auto" from the capacity) with the home club colours.
StadiumSpec resolveStadium(const StadiumLayout& layout, int capacity, Rgb clubPrimary, Rgb clubSecondary,
                           const std::string& absoluteModelPath);

// One slot of the LED boards, ready to paint: a picture (fitted without
// distortion), a text, or both (the picture as a logo beside the text).
struct BoardAd {
  std::string text;
  std::string image;  // absolute UTF-8 path; empty = text only
  Rgb background{18, 22, 30};
  Rgb color{240, 240, 240};
  bool cover = false;  // the picture fills the slot, cropping its edges (else the whole picture with bands)
};

// What the LED boards show: the slots of the match (ads, see ads/AdCatalog),
// or plain messages in the club colours when there are none.
struct BoardContent {
  std::vector<BoardAd> ads;           // slot by slot (kBoardSlots, repeated when fewer)
  std::vector<std::string> messages;  // used when `ads` is empty
  Rgb homeA{30, 60, 160}, homeB{255, 255, 255};
  Rgb awayA{200, 40, 40}, awayB{255, 255, 255};
};

// Boards: kBoardSlots slots of kBoardSlotMetres each, repeated around the
// pitch; every 7 s they all move one slot along. A slot is painted as
// kBoardSlotPixels × kBoardSlotHeightPixels texels.
inline constexpr int kBoardSlots = 8;
inline constexpr float kBoardSlotMetres = 8.0f;
inline constexpr float kBoardFaceMetres = 0.908f;  // height of the (slightly tilted) front face
inline constexpr int kBoardSlotPixels = 512, kBoardSlotHeightPixels = 64;
// World width / height of one texel of a slot (8 m over 512 texels against
// 0.908 m over 64): pictures are fitted with it, so they look right in 3D.
inline constexpr float kBoardTexelAspect =
    (kBoardSlotMetres / kBoardSlotPixels) / (kBoardFaceMetres / kBoardSlotHeightPixels);

// Paints the board slots side by side into a kBoardSlots × kBoardSlotPixels
// wide image (the boards' texture; also used by the editor's preview).
Image paintBoardAtlas(const BoardContent& content, const SceneFont& font);

// Sections of the stands (separate meshes so the camera can hide the stand it is in).
enum StandSection : int { kFar = 0, kRight = 1, kNear = 2, kLeft = 3, kCornerFR = 4, kCornerNR = 5, kCornerNL = 6, kCornerFL = 7,
                          kSectionCount = 8 };

// Space each stand section takes (steps, seats, walls, roof), for the
// camera's culling (visibleSectionsFor): boxes with a small margin around all
// of its geometry; none for a section the stadium does not have.
struct StandVolumes {
  std::array<BoundingBox, kSectionCount> box{};
  std::array<bool, kSectionCount> present{};
  float front = 10.0f;  // distance of the first row beyond the lines
};
// From the same layout buildStands() makes the stands of (no stands: an
// imported model only).
StandVolumes standVolumes(const StadiumSpec& spec);

struct Seat {
  Vector3 pos;      // tread position (feet)
  float yaw;        // facing the pitch (radians, model faces +Z)
  uint8_t section;  // StandSection
  uint8_t zone;     // 0 home, 1 away, 2 neutral
  uint8_t tier;
  uint8_t standing; // standing area (ultras)
};

struct BannerSlot {
  Vector3 center;   // on a tier front
  Vector3 normal;   // facing the pitch
  Vector3 along;    // horizontal direction of the text
  float width, height;
  uint8_t section;
  uint8_t zone;
};

// Procedural stadium (stands with tiers and seats, corners, roofs,
// floodlights, LED boards, tunnel, dugouts, corner flags, surroundings) and
// the optional imported model.
class StadiumModel {
 public:
  bool init(const StadiumSpec& spec, const BoardContent& boards, int detail, const SceneFont& font, std::string* warning);
  void shutdown();

  void update(float dt, float time, float wind);
  // visible[i] = draw stand section i (the camera can hide the stand it looks from).
  void drawOpaque(const ShaderLib& lib, const std::array<bool, kSectionCount>& visible, bool nightBoost, bool tunnelGateOpen) const;
  void drawTransparent(const ShaderLib& lib) const;  // dugout shells
  void drawShadowCasters(const ShaderLib& lib, const Matrix& flatten) const;  // corner flags, dugouts

  const StadiumSpec& spec() const { return spec_; }
  const std::vector<Seat>& seats() const { return seats_; }
  const std::vector<BannerSlot>& bannerSlots() const { return banners_; }
  const std::vector<Vector3>& lamps() const { return lamps_; }
  std::vector<ShadowLight> floodlightShadows(int maxLights) const;
  Vector3 tunnelMouth() const { return tunnel_; }   // where the teams walk out
  float standFront() const { return front_; }       // distance of the first row beyond the lines
  const StandVolumes& standVolumes() const { return volumes_; }
  // Box around the geometry this model drew for a stand section (meshes
  // still in memory), to check standVolumes() against it. Empty: min > max.
  BoundingBox sectionMeshBounds(int section) const;
  size_t triangles() const;
  bool hasImportedModel() const { return modelLoaded_; }

 private:
  void buildStands(int detail);
  void buildBoards(const BoardContent& boards, const SceneFont& font);
  void buildProps(int detail);
  void buildLights(int detail);

  StadiumSpec spec_;
  float front_ = 10.0f;
  StandVolumes volumes_;
  std::array<gfx::MeshBatch, kSectionCount> stands_;   // concrete steps and walls (vertex colours)
  std::array<gfx::MeshBatch, kSectionCount> seatMesh_; // seats (alpha-cut seat texture)
  std::array<gfx::MeshBatch, kSectionCount> roofLights_; // lamps under each stand's roof edge
  gfx::MeshBatch structure_;   // roofs, masts, walls, surroundings
  gfx::MeshBatch lightsMesh_;  // emissive lamp panels
  Mesh boards_{};              // LED boards (emissive, textured)
  Mesh gate_{};                // board segment in front of the tunnel
  Mesh shells_{};              // dugout roofs (transparent)
  Mesh flags_{};               // corner flags (cloth, dynamic)
  Mesh poles_{};               // corner flag poles
  Texture2D boardTex_{};
  Texture2D seatTex_{};
  Material material_{};
  std::vector<Seat> seats_;
  std::vector<BannerSlot> banners_;
  std::vector<Vector3> lamps_;
  std::vector<Vector3> mastHeads_;
  Vector3 tunnel_{0, 0, -45};
  float boardSlide_ = 0.0f;
  int boardSlides_ = 8;
  float flagTime_ = 0.0f;
  std::vector<float> flagVerts_;
  Model model_{};
  bool modelLoaded_ = false;
  Matrix modelXf_{};
};

}  // namespace rsf::render
