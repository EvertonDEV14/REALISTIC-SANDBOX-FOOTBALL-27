#pragma once
#include <array>
#include <memory>
#include <string>

#include "match/MatchPlayer.hpp"
#include "players/Appearance.hpp"
#include "raylib.h"
#include "render/Figure.hpp"
#include "render/Gait.hpp"
#include "render/Gfx.hpp"
#include "render/Ragdoll.hpp"
#include "render/Shaders.hpp"
#include "render/Strike.hpp"
#include "teams/Kit.hpp"

namespace rsf::render {

// Bones of the poses (rest pose: standing, the arms hanging, facing +Z,
// 1.80 m); the model has these and some more (figure::MeshBone).
enum Bone : int {
  kPelvis, kSpine, kHead, kUpperArmL, kForearmL, kUpperArmR, kForearmR, kThighL, kShinL, kFootL, kThighR, kShinR, kFootR,
  kBoneCount
};
// Where a bone hangs from its parent in the rest skeleton (bind space).
Vector3 restJoint(int bone);

// Material slots (colors come from the kit and the appearance). The sleeves
// are a part of the shirt (kSlotSleeve is their colour); kSlotForearm: the
// bare arms; kSlotLeg: the bare legs between the shorts and the socks;
// kSlotSkin: the hands without gloves; kSlotShorts: shorts or trousers.
enum Slot : int { kSlotShirt, kSlotSleeve, kSlotShorts, kSlotSocks, kSlotSkin, kSlotFace, kSlotHair, kSlotBoots, kSlotGloves,
                  kSlotBeard, kSlotForearm, kSlotProp, kSlotPropCloth, kSlotSpare, kSlotLeg, kSlotEye, kSlotCount };

// Dignitary: an authority of the competition at a title ceremony (a dark
// suit, a white shirt and a tie). Staff: the champions' coach and his
// assistants (the club's training top and trousers). Both in long sleeves
// and trousers.
enum class FigureRole : uint8_t { Outfield, Keeper, Referee, Assistant, Dignitary, Staff };

// Lengths of a person against the 1.80 m skeleton of the poses (1: the same),
// and the measures of his clothes that his hands, a medal and the lower edge
// of his shirt go by (m).
struct Lengths {
  float trunk = 1.0f, arms = 1.0f, shoulders = 1.0f, head = 1.0f;
  float waist = 0.155f;  // from the middle to his side, above the hips
  float chest = 0.150f;  // from the spine to the front of the shirt at the breastbone
  float lap = 0.155f;    // from the hips to the front of the shirt over the thighs
  float seat = 0.110f;   // and to the back of it
  // of his head, in the model: the middle of his mouth, and where the palm of
  // his left hand rests on top of it and behind it
  Vector3 lips{0.0f, 1.600f, 0.142f};
  figure::Rest headTop{{0.070f, 1.734f, 0.025f}, {0.94f, 0.34f, -0.03f}}, headBack{{0.033f, 1.709f, -0.061f}, {0.40f, 0.14f, -0.91f}};
  // ... and on his back, where whoever hugs him has a hand
  figure::Rest backHigh{{0.05f, 1.36f, -0.125f}, {0.0f, 0.0f, -1.0f}}, backLow{{0.06f, 1.17f, -0.110f}, {0.0f, 0.0f, -1.0f}};
  // ... and on his chest, where whoever squares up to him has one (figure::Front)
  std::array<figure::Rest, figure::kFronts> front{{{{0.030f, 1.355f, 0.140f}, {0.0f, 0.0f, 1.0f}},
                                                   {{0.088f, 1.335f, 0.130f}, {0.1f, 0.0f, 1.0f}},
                                                   {{0.100f, 1.215f, 0.120f}, {0.1f, 0.0f, 1.0f}},
                                                   {{0.105f, 1.060f, 0.120f}, {0.1f, 0.0f, 1.0f}},
                                                   {{0.075f, 1.405f, 0.110f}, {0.1f, 0.2f, 1.0f}}}};
};

// The body of one person on the GPU, a mesh for each level of detail (see
// dressFigure), and what the closest one needs to move with the face.
struct FigureMesh {
  std::array<Mesh, figure::kLevels> level{};
  figure::Mold mold;
  figure::Expression shown{};  // what the closest level shows now
  // figure::Geometry::fold of each level, a buffer of our own beside those of
  // raylib, and the attributes of the shader it is tied to so far
  std::array<unsigned int, figure::kLevels> fold{};
  std::array<int, figure::kLevels> tiedA{}, tiedB{};
  FigureMesh() = default;
  FigureMesh(const FigureMesh&) = delete;
  FigureMesh& operator=(const FigureMesh&) = delete;
  ~FigureMesh();
};

// Everything needed to draw one person (built once per match).
struct FigureStyle {
  std::array<Vector4, kSlotCount> slots{};
  float pattern = 0;
  Vector3 shirt2{1, 1, 1}, shirt3{1, 1, 1};
  Vector4 number{-1, 0, 0, 0};  // tens (-1 none), ones, visible
  Vector3 numberColor{1, 1, 1};
  Texture2D kitTexture{};             // optional
  Texture2D headTexture{};            // the picture of the head (owned; dressFigure)
  std::shared_ptr<FigureMesh> mesh;   // his body (owned; dressFigure)
  float heightScale = 1.0f;
  Lengths len;
  figure::Physique body;  // his shape
  figure::Outfit outfit = figure::Outfit::Player;
  FigureRole role = FigureRole::Outfield;
  bool rightFooted = true;
  uint32_t seed = 0;
  // A keeper standing still in a match takes his crouched ready stance.
  // Off the pitch (portraits, editors) he stands like everybody else.
  bool readyStance = true;
};

// What is known of a person that shows in his body (0: not known).
struct PersonFacts {
  int age = 0;
  float strength = 0.0f, pace = 0.0f;  // 0..1 (the ratings)
};

// What the records of a player say of it. The age is the one he had at the
// date of the squads' data: a career does not change his face.
PersonFacts factsOf(const Player& p);

// Builds the style of a player from kit, appearance, height and what is known
// of him: colours, body and face (no GPU needed; dressFigure makes the meshes).
FigureStyle makeFigureStyle(const Kit& kit, const Appearance& look, int number, int heightCm, FigureRole role,
                            const std::string& seedKey, const PersonFacts& facts = {});
// Makes what is drawn of a style: the meshes of his body (all levels, or only
// the closest one for a portrait) and the picture of his head, `headSide`
// texels high. `savesRoot` resolves imported face images. Needs the GPU.
void dressFigure(FigureStyle& s, const Appearance& look, int headSide, const std::string& savesRoot, bool closestOnly = false);
// Referee kit that contrasts with both teams and, when given, with both
// goalkeepers (Law 4: keepers must stand out from the match officials too).
Kit officialsKit(const Kit& home, const Kit& away, const Kit* homeKeeper = nullptr, const Kit* awayKeeper = nullptr);
void releaseFigureStyle(FigureStyle& s);

// How a hand is held: the fingers bent (rad: the thumb, the index and the
// other three, each at its root and further out) and the wrist turned from
// the line of the forearm (in the frame of the forearm).
struct HandShape {
  float thumb1 = 0.14f, thumb2 = 0.17f, index1 = 0.31f, index2 = 0.38f, fingers1 = 0.44f, fingers2 = 0.52f;
  Quaternion wrist{0.0f, 0.0f, 0.0f, 1.0f};
};

// Per-figure animation memory (smoothing between frames).
struct Pose;
struct AnimState {
  bool init = false;
  match::Act lastAct = match::Act::None;
  float lastGesture = -1.0f;  // the match::Gesture of the last Celebrate / React pose
  float idlePhase = 0.0f;
  // How he speeds up, brakes and turns (world XZ, m/s^2), smoothed, from the
  // velocities he was drawn with: the body leans on it and the feet push
  // against it, whoever moves him (the match, a ceremony, a replay).
  Vector2 accel{};
  Vector2 lastVel{};
  bool velKnown = false;
  float turning = 0.0f;  // how fast he turns on the spot or on the run (rad/s, smoothed, no sign)
  // Shaken by a contact and still on his feet (Body::hitPush, Body::stumble):
  // how far the trunk swings over the legs (world XZ, rad: the way the chest
  // goes) and how fast; it swings back as he finds his balance.
  Vector2 sway{};
  Vector2 swayVel{};
  float contactAge = 1.0e3f;  // Body::hitAge of the last pose (a new contact starts it again)
  float breath = 0.0f;   // how far his breathing has run ahead of a rested man's (rad)
  float guard = 0.0f;    // a keeper: how far down in his ready stance (0..1), eased
  float carriage = 0.0f;  // how far the trunk and the arms have gone over from a walk to a run (0..1)
  float stride = 0.0f, strideVel = 0.0f;  // how far they have taken up the stride from standing (0..1), and how fast (1/s)
  // Walking and running: feet planted in the world while on the ground (the
  // legs are solved to them), see render/Gait.hpp; the plan of this frame.
  gait::State gait;
  gait::Plan plan;
  std::array<float, 2> liftTurn{};     // how far the leg of a foot in the air was turned out at the hip as it left the grass
  std::array<Vector3, 2> liftOver{};   // ... and how far its ankle had gone over from where the gait has it (figure space)
  std::array<bool, 2> inAir{};
  // A kick or a standing tackle: the foot that carries the body and the one
  // that goes through the ball, see render/Strike.hpp. Once the ball is
  // struck the gait goes on from those feet.
  strike::State strike;
  // Which way each knee points about the line from the hip to the ankle (rad,
  // from straight ahead, + inwards), how fast it goes round (rad/s), and the
  // way the legs of the pose had it.
  struct Knee {
    float at = 0.0f, rate = 0.0f, want = 0.0f;
    bool known = false;
  };
  std::array<Knee, 2> knee{};
  float sunk = 0.0f;  // the pelvis lower for the foot that carries him to be within reach (figure metres)
  // the cross-fade from the last pose takes the feet along too (not when the
  // new action starts from the feet of the gait, nor when the one that ended
  // had handed them back to it)
  bool fadeFeet = true;
  // Cross-fade between actions: the last output pose is kept when the action
  // changes and faded out over a few frames. What it had of the gait goes on
  // meanwhile (somebody whistling at a run would have his feet held back
  // where they were otherwise), what it had of the action stays: the share
  // of that in the trunk and the arms and in the pelvis and the legs (which
  // a whistle or a gesture leaves to the gait).
  float fade = 0.0f;
  std::array<float, 72> from{};
  std::array<float, 72> last{};
  std::array<float, 72> fromGait{}, lastGait{};  // the gait alone at those moments
  struct Own {
    float arms = 0.0f, legs = 0.0f;
  };
  Own own, fromOwn;
  float lastWeight = 0.0f;  // of the action in it (0: walking, running or standing alone)
  // the last pose had its legs by their angles on the ground (lying,
  // sliding, diving, getting up), and so does the one faded from
  bool lastGround = false, fadeGround = false;
  // Hands on the ball (arms solved towards it): weight of each arm (0 left,
  // 1 right) and its last solution, faded out when the hands let go.
  std::array<float, 2> ikWeight{};
  std::array<float, 2> ikHeld{}, ikGone{};  // letting go: the weight they had, how far gone it is (0..1)
  std::array<Quaternion, 2> ikRot{};
  std::array<float, 2> ikElbow{};
  // which way round an elbow goes that is kept out of the grass with the hands
  // on the ball (0: it is not in it)
  std::array<float, 2> elbowRound{};
  // how far each arm is turned at the shoulder to go round his own body (a
  // rotation vector in the frame of the chest)
  std::array<Vector3, 2> armRound{};
  // ... and of its wrist, when a gesture places the hand by a part of it
  std::array<bool, 2> ikHand{};
  std::array<Quaternion, 2> ikWrist{};
  struct WristOff {
    Vector3 at{};  // ... from the place of that part, in the chest's frame
    bool known = false;
  };
  std::array<WristOff, 2> wristOff{};
  float bend = 0.0f;  // how far he is bent down to a low ball (0..1): he straightens up gradually
  float bendWalks = 0.0f;  // ... and how much of it from the hips, on the move (0..1)
  // Ball caught in a dive: where it was in the hands (figure space), the
  // keeper gets up with it from there.
  bool diveBallSet = false;
  Vector3 diveBall{};
  // Getting up after a dive to the side (+1 / -1, 0 from the front): the
  // body rises from where the dive left it, lying on that side.
  float upSide = 0.0f;
  // the ankles (world) as a dive began: the feet push off from there
  std::array<Vector3, 2> diveFeet{};
  std::array<float, 2> diveKnees{};  // and the way the knees pointed (rad about the line from hip to ankle)
  bool diveFeetSet = false;
  // Who was drawn last (what he was doing), and the bones of the last two
  // poses (figure space, the last one first), where he was, the way he faced
  // and how long after the one before each came (s; 0: none before it): the
  // physics of a fall, or the legs of a kick, take over from them, moving as
  // they did.
  match::Body body;
  struct Drawn {
    std::array<Matrix, kBoneCount> bones{};
    Vector2 pos{};
    float facing = 0.0f, dt = 0.0f;
    // the feet (0 left, 1 right) as the legs were asked for: heading, pitch (+
    // toes down), and how far the leg is turned out at the hip
    std::array<float, 2> yaw{}, pitch{}, turn{};
  };
  std::array<Drawn, 2> drawn{};
  // A slide tackle: where the body comes to rest (world, from how the match
  // slows it down); the player gets up onto his feet there. `upSlide` while
  // he gets up from one.
  Vector2 slideRest{};
  float slideRun = 0.0f;  // how far it had to go when the slide began (m)
  bool upSlide = false;
  // Knocked down by a contact (match::fall::knockedDown): the physics of the
  // fall (render/Ragdoll), simulated in the frame the body had when it went
  // down (facing `ragFacing`; where that was, the match tells each frame), and
  // the bones it showed last (world): the get-up starts from them.
  ragdoll::State rag;
  float ragFacing = 0.0f;
  Vector2 ragFrom{};  // where the fall began, as the last pose had it (world)
  Vector2 ragVel{};   // the velocity it started with (Body::fallVel: another one is another fall)
  std::array<Matrix, kBoneCount> ragWorld{};
  bool ragShown = false;  // the last pose was the physics'
  float ragTime = 0.0f;   // ... so long into the fall (s) ...
  float upRagTime = 0.0f; // ... and how long that was as the get-up began: the body goes on moving while it takes over
  // Getting up from it: on his back (sitting up first) or his front, and
  // where the body lay against the pose he gets up from (figure units at
  // the pelvis, and the turn about it), which fade as he gets up.
  bool upFromRag = false, upOnBack = false;
  Vector3 upShift{};
  float upYaw = 0.0f;
  // a leg the fall left far round from where he gets up (under his chest, up
  // past his head): how long it takes to come round his side (s; 0: it goes
  // with the rest of the body); the turns round him and about itself the fall
  // had that leg at, the frame before (it is still moving)
  std::array<float, 2> legRound{};
  std::array<Vector2, 2> legFrom{};
  // ... and the turn each bone goes through on the way there, from where to
  // where, as it was the frame before (it goes on the way round it began: see
  // blendSkeleton)
  std::array<Quaternion, kBoneCount> upTurn{}, upTurnFrom{};
  bool upTurnSet = false;
  // ... and how his arms were turned the frame before (0 left, 1 right: the
  // upper arm against the trunk, the forearm against it)
  std::array<std::array<Quaternion, 2>, 2> armTurn{};
  bool armTurnSet = false;
  // People standing near this one (where they are and how they move, world
  // XZ), set by the scene before each pose: a falling body does not go
  // through them.
  struct Near {
    Vector2 at{}, vel{};
  };
  std::array<Near, ragdoll::kMaxObstacles> near{};
  int nearCount = 0;
  // Whoever he has in his arms (match::Body::mate), set by the scene before
  // each pose: that one's body now, his figure, and his last pose (null: not
  // drawn yet). Nobody: his arms are open for someone.
  struct Mate {
    const match::Body* body = nullptr;
    const FigureStyle* style = nullptr;
    const Pose* pose = nullptr;
  };
  Mate mate;
  // Looking at a point of the world whatever the pose (a ceremony: see
  // CeremonyFrame::gaze), set by the scene before each pose: how much of the
  // turn of the head goes to it (0: as the pose has it), and where the head is
  // turned to by now (rad, + to the left and + up), easing from one thing to
  // the next.
  Vector3 gazeAt{};
  float gazeWeight = 0.0f;
  float gazeOn = 0.0f, gazeTurn = 0.0f, gazeUp = 0.0f;
  // From one gesture of the hands to the next one an arm goes over from where
  // the last had it: the arm then, and how much of it is left.
  struct ArmWas {
    Quaternion rot{0.0f, 0.0f, 0.0f, 1.0f}, wrist{0.0f, 0.0f, 0.0f, 1.0f};
    float elbow = 0.0f, weight = 0.0f, left = 0.0f;
    bool placed = false;
  };
  std::array<ArmWas, 2> armWas{};
  bool armGesture = false;  // the hands were a gesture's in the last pose
  // The hands (0 left, 1 right) and the face, easing from one thing to the next.
  std::array<HandShape, 2> hands{};
  figure::Expression face{};
};

// The lips of whoever kisses a trophy (match::Gesture::Trophy, the head
// bowed to it): how far in front of the body's axis and how high, in the
// frame of the 1.80 m figure.
inline constexpr Vector2 kKissLips{0.155f, 1.57f};

// The referee's card in the right hand (its frame: from the wrist, the
// fingers along -y, the thumb towards +z): held by its edge between the thumb
// and the index finger, its face to the front of the hand, so with the arm
// raised it faces whoever he shows it to (a real card is about 7.6 x 10.4 cm).
inline constexpr Vector3 kCardCentre{0.053f, -0.142f, 0.060f};
inline constexpr Vector3 kCardHalf{0.038f, 0.052f, 0.0035f};
// His whistle, in the same frame: between the pads of the two, its mouthpiece
// out of them this way, to this far from the middle of it.
inline constexpr Vector3 kWhistleGrip{0.0565f, -0.1055f, 0.055f}, kWhistleOut{0.676f, -0.627f, 0.388f};
inline constexpr float kWhistleReach = 0.030f;

struct Pose {
  std::array<Matrix, kBoneCount> skin{};           // rest skeleton -> figure space
  std::array<Matrix, figure::kMeshBones> mesh{};   // bind space of the model -> figure space
  Matrix model{};                         // figure space -> world
  Vector3 handR{}, handL{}, head{};        // world positions
  // Ball held by this figure (keeper, throw-in taker): the centre of the
  // ball between the hands, or falling from them for a kick (world).
  bool holdsBall = false;
  Vector3 ball{};
  int propStyle = 0;                       // 1 assistant flag, 2 card, 3 whistle
  Vector3 propColor{1, 1, 0};
  // The card the referee holds up (propStyle 2): its centre and the normal
  // of its face (world). The face is shown to the player, not to the sides.
  Vector3 card{}, cardFace{};
  Vector3 whistle{};  // the end of the mouthpiece of his whistle (propStyle 3; world)
  // How far the whole figure had to be lifted (figure metres) so that no
  // part of it is in the ground: 0 for a pose that keeps itself on it. A
  // part landing on the grass first (the knees of a fall) is lifted a
  // little; much more is a pose going through the ground.
  float groundLift = 0;
  // The middle of the chest, on the shirt, and the way it faces (world): a
  // medal hangs there.
  Vector3 chest{}, chestFwd{0, 0, 1};
  figure::Expression face{};
};

// Levels of detail of a figure (figure::kLevels): full for close shots,
// middle for the usual match cameras, and light for people small on screen
// and for the ground shadows (the shadow texture has about 10-25 texels per
// metre, so the finer geometry would never show there).
inline constexpr int kFigureLods = figure::kLevels;
inline constexpr int kLodFull = 0, kLodMiddle = 1, kLodLight = 2;
inline constexpr int kPropStyles = 4;  // 0 none, 1 assistant flag, 2 card, 3 whistle

// Where a pose puts a vertex of the model (figure space, before pose.model):
// the bones that hold it, by their weights, as the player shader does.
Vector3 skinPoint(const Pose& pose, const figure::Geometry& g, size_t vertex);
// ... and which way the surface faces there, bent as the pose bends it (as
// the shader of the figures has it).
Vector3 skinNormal(const Pose& pose, const figure::Geometry& g, size_t vertex);

// Height in pixels of something `heightM` tall seen at `distance` metres.
float projectedHeightPx(const Camera3D& cam, float heightM, float distance, int viewportHeight);
// Level for a figure `heightPx` tall: full above `fullAbovePx`, light below
// `lightBelowPx`, with a margin around both so that a figure does not switch
// every frame.
int nextFigureLod(int current, float heightPx, float fullAbovePx, float lightBelowPx);

class PlayerModel {
 public:
  bool init(const std::string& fontFile);
  void shutdown();
  bool ready() const { return ready_; }

  // Animation from the simulated body (dt = frame time for smoothing).
  static void computePose(const match::Body& body, const FigureStyle& st, float time, float dt, AnimState& state, Pose& out);

  // A style with its body (dressFigure).
  void draw(const ShaderLib& lib, const FigureStyle& st, const Pose& pose, Vector4 tint = {0, 0, 0, 0}, int lod = kLodFull);
  // Flattened onto the ground with `shadowMatrix` (shadow pass, flat white,
  // light level).
  void drawShadow(const ShaderLib& lib, const FigureStyle& st, const Pose& pose, const Matrix& shadowMatrix);

  const Texture2D& digits() const { return digits_; }
  // Triangles sent to the GPU for one figure at a level.
  size_t triangles(const FigureStyle& st, const Pose& pose, int lod) const;

 private:
  void uploadPose(const ShaderLib& lib, const Pose& pose);
  void drawParts(const FigureStyle& st, const Pose& pose, const Matrix& xf, int lod);
  bool ready_ = false;
  std::array<Mesh, kPropStyles> prop_{};
  Material material_{};
  Texture2D digits_{};
  Texture2D white_{};
};

}  // namespace rsf::render
