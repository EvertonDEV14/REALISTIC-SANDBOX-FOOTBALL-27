#pragma once
#include <array>
#include <string>

#include "match/MatchPlayer.hpp"
#include "players/Appearance.hpp"
#include "raylib.h"
#include "render/Shaders.hpp"
#include "teams/Kit.hpp"

namespace rsf::render {

// Rigid bones of the procedural footballer (rest pose faces +Z, 1.80 m).
enum Bone : int {
  kPelvis, kSpine, kHead, kUpperArmL, kForearmL, kUpperArmR, kForearmR, kThighL, kShinL, kFootL, kThighR, kShinR, kFootR,
  kBoneCount
};
inline constexpr int kBoneSlots = 16;  // uniform array size (3 rows each)

// Material slots (colors come from the kit and the appearance).
enum Slot : int { kSlotShirt, kSlotSleeve, kSlotShorts, kSlotSocks, kSlotSkin, kSlotFace, kSlotHair, kSlotBoots, kSlotGloves,
                  kSlotBeard, kSlotForearm, kSlotProp, kSlotPropCloth, kSlotSpare, kSlotCount };

enum class FigureRole : uint8_t { Outfield, Keeper, Referee, Assistant };

// Everything needed to draw one person (built once per match).
struct FigureStyle {
  std::array<Vector4, kSlotCount> slots{};
  float pattern = 0;
  Vector3 shirt2{1, 1, 1}, shirt3{1, 1, 1};
  Vector4 number{-1, 0, 0, 0};  // tens (-1 none), ones, visible
  Vector3 numberColor{1, 1, 1};
  float hairStyle = 2, beardStyle = 0;
  Texture2D kitTexture{};   // optional
  Texture2D headTexture{};  // face + painted hair (owned)
  float heightScale = 1.0f;
  float build = 1.0f;
  Vector3 headScale{1, 1, 1};
  FigureRole role = FigureRole::Outfield;
  bool rightFooted = true;
  uint32_t seed = 0;
};

// Builds the style of a player from kit, appearance and height.
FigureStyle makeFigureStyle(const Kit& kit, const Appearance& look, int number, int heightCm, FigureRole role,
                            const std::string& seedKey);
// Referee kit that contrasts with both teams.
Kit officialsKit(const Kit& home, const Kit& away);
void releaseFigureStyle(FigureStyle& s);
// Face and painted hair texture (left half face, right half hair). `savesRoot`
// resolves imported face images.
Image buildHeadImage(const Appearance& look, const std::string& savesRoot);

// Per-figure animation memory (smoothing between frames).
struct AnimState {
  bool init = false;
  float kickLeg = 1.0f;  // +1 right foot, -1 left foot
  match::Act lastAct = match::Act::None;
  float idlePhase = 0.0f;
  float lean = 0.0f;
  float bank = 0.0f;
  // Cross-fade between actions: the last output pose is frozen when the
  // action changes and faded out over a few frames.
  float fade = 0.0f;
  std::array<float, 40> from{};
  std::array<float, 40> last{};
};

struct Pose {
  std::array<Matrix, kBoneSlots> skin{};  // bind space -> figure space
  Matrix model{};                         // figure space -> world
  Vector3 handR{}, handL{}, head{};        // world positions
  float propStyle = 0;                     // 1 assistant flag, 2 card
  Vector3 propColor{1, 1, 0};
};

class PlayerModel {
 public:
  bool init(int limbSegments, const std::string& fontFile);
  void shutdown();
  bool ready() const { return mesh_.vaoId != 0; }

  // Animation from the simulated body (dt = frame time for smoothing).
  static void computePose(const match::Body& body, const FigureStyle& st, float time, float dt, AnimState& state, Pose& out);

  void draw(const ShaderLib& lib, const FigureStyle& st, const Pose& pose, Vector4 tint = {0, 0, 0, 0});
  // Flattened onto the ground with `shadowMatrix` (shadow pass, flat white).
  void drawShadow(const ShaderLib& lib, const FigureStyle& st, const Pose& pose, const Matrix& shadowMatrix);

  const Texture2D& digits() const { return digits_; }
  size_t triangles() const { return static_cast<size_t>(mesh_.triangleCount); }

 private:
  void uploadPose(const ShaderLib& lib, const FigureStyle& st, const Pose& pose);
  Mesh mesh_{};
  Material material_{};
  Texture2D digits_{};
  Texture2D white_{};
};

}  // namespace rsf::render
