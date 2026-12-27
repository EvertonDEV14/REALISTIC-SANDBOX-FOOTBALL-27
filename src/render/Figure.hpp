#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "players/Appearance.hpp"
#include "raylib.h"
#include "raymath.h"

// The human figure of everybody on the pitch and at the ceremonies: a body
// with a face, hands with fingers and the clothes, made for each person from
// one human (assets/models/figure.bin, written by tools/figure/build_figure.py
// from the CC0 base mesh of the MakeHuman project; see figure-CC0.txt there)
// and the variations of it: origins, muscles, weight, age and some sixty
// traits of the face. What a person looks like is worked out here (Physique)
// and turned into meshes (Mold); how he moves is PlayerModel's.
namespace rsf::render::figure {

// The bones that move the mesh: the game's own (render::Bone, in that order),
// the hands, the joints that turn half as much as the limb after them (they
// keep the volume of a bent shoulder, elbow or knee), two for each group of
// fingers (the middle, ring and little fingers bend together) and the lower
// edge of a shirt: in front of each thigh and behind it, over the seat.
enum MeshBone : int {
  kHandL = 13, kHandR,
  kShoulderHalfL, kShoulderHalfR, kElbowHalfL, kElbowHalfR, kKneeHalfL, kKneeHalfR,
  kThumb1L, kThumb2L, kIndex1L, kIndex2L, kFingers1L, kFingers2L,
  kThumb1R, kThumb2R, kIndex1R, kIndex2R, kFingers1R, kFingers2R,
  kLapL, kLapR, kSeatL, kSeatR,
  kMeshBones
};
static_assert(kMeshBones == 37);  // (the player shader has room for as many)

// Levels of detail: for close shots, for the usual match cameras, and for
// people far away and the ground shadows.
inline constexpr int kLevels = 3;

enum class Part : int { Head, Eyes, Mouth, Arms, Hands, Legs, Socks, Shirt, Shorts, Top, Trousers, Boots };
inline constexpr int kParts = 12;

// The variations of the human, in the order of the file (their names are
// checked when it is read).
enum Morph : int {
  // the whole body (0..1; muscles of the chest, arms and legs, V shape: -1..1)
  mEuropean, mAfrican, mAsian, mStrong, mSlight, mHeavy, mLean, mOlder, mVShape, mChest, mArmMuscle, mLegMuscle,
  // the face (-1..1)
  mHeadWidth, mHeadHeight, mHeadDepth, mNape, mFaceFat, mForeheadHeight, mTemples, mForeheadRound, mEyeSize, mEyeOpen, mEyeBags,
  mNoseWidth, mNoseLength, mNoseDepth, mNoseHump, mNostrils, mNoseBridge, mNoseVolume, mNoseTipWidth, mMouthWidth, mUpperLip,
  mLowerLip, mUpperLipHeight, mLowerLipHeight, mCupidsBow, mPhiltrum, mJawBones, mChinWidth, mChinHeight, mChinForward, mJawDrop,
  mChinCleft, mUnderbite, mCheekBones, mCheekVolume, mCheekInner, mEarSize, mEarWing, mEarLobe, mNeckWidth, mNeckDepth, mDoubleChin,
  mForeheadSlope, mBrowRidge, mBrowHeight, mBrowAngle, mEyeTilt, mEyeInner, mEpicanthus, mEyeFold, mEyeSpacing, mEyeDepth, mNoseTip,
  mNoseCurve, mNoseHeight, mMouthHeight, mMouthCorners, mLaughLines,
  // the outline of the face (0..1)
  mOval, mRound, mSquare, mRectangular, mTriangular, mInvertedTriangular, mDiamond,
  // what the face does (0..1; moved while the game runs: Expression)
  mMouthOpen, mSmile, mTeeth, mSad, mBlink, mBrowsUp, mBrowsDown,
  mGlove,  // the hand of a goalkeeper
  kMorphs
};
inline constexpr int kExpressions = mBrowsDown - mMouthOpen + 1;

// What the face of a figure is doing (0..1 each, in the order of the morphs).
struct Expression {
  std::array<float, kExpressions> w{};
  float& operator[](Morph m) { return w[static_cast<size_t>(m - mMouthOpen)]; }
  float operator[](Morph m) const { return w[static_cast<size_t>(m - mMouthOpen)]; }
};

// The file, unpacked. Positions in metres, a man of 1.80 m with the soles at
// y = 0, facing +Z, his left at +X, his arms halfway between hanging and
// raised (the pose that bends best: the "bind pose").
struct Asset {
  struct Bone {
    Vector3 pivot{};       // where it turns, in the bind pose
    Matrix frame{};        // the axes of the game's bone there (the limbs hang along -Y)
    Vector3 curl{};        // the axis a finger curls about (0 for the rest)
  };
  struct Range {
    int first = 0, count = 0;
  };
  struct Piece {
    Range vertices;
    std::array<Range, kLevels> indices{};
    std::array<int, kLevels> used{};  // the vertices a level needs (the lighter levels' come first)
  };
  struct Shift {  // how a variation moves the vertices of one piece
    int piece = 0;
    float scale = 0.0f;
    std::vector<uint16_t> at;    // vertex, from the piece's first
    std::vector<int8_t> d;       // x of all, y of all, z of all
  };
  std::array<Bone, kMeshBones> bones{};
  std::array<Piece, kParts> pieces{};
  std::vector<Vector3> pos, nrm;
  std::vector<Vector2> uv;
  std::vector<float> aux;              // metres in front of the side seams, or of the axis of a limb
  std::vector<uint8_t> slot;           // render::Slot
  std::vector<std::array<uint8_t, 4>> color, bone, weight;
  std::vector<uint16_t> weld;          // the first vertex with the same normal
  std::vector<uint16_t> index;
  std::vector<uint16_t> touch;         // the points furthest out, whatever he does: those that can touch the ground
  std::array<std::vector<Shift>, kMorphs> morphs;
  std::vector<Vector3> own;            // the normals of the base shape as the game works them out
  // How the hold of its second, third and fourth bones grows along the
  // surface at each vertex (1/m, a direction; the first bone has what they
  // leave): where a joint bends, that is what turns the surface.
  std::vector<std::array<Vector3, 3>> hold;
  // the head
  Vector3 eye{};                       // the middle of his left eye
  float eyeRadius = 0.0f;
  // Maps of the head by longitude and latitude, side by side: the window of
  // the face (lips, edge of the eyelids, creases, beard) and the whole head
  // (scalp, ears, beard), RGBA; and where each texel lies on the base head.
  int mapSide = 0;
  std::vector<uint8_t> faceMap, headMap;
  std::vector<Vector3> facePos, headPos;

  const Piece& piece(Part p) const { return pieces[static_cast<size_t>(p)]; }
};

// Where the model files are (<root>/assets/models). Read the first time they
// are needed; set it before.
void setAssetFolder(const std::string& folder);
// The figure, or nullptr when its files are missing or damaged (the error is
// logged once: people are not drawn then).
const Asset* asset();

// What makes one person's body his own.
struct Physique {
  std::array<float, kMorphs> morph{};
  // Lengths against the 1.80 m skeleton of the poses (1: the same): the
  // trunk, the arms, the breadth of the shoulders, the head.
  float trunk = 1.0f, arms = 1.0f, shoulders = 1.0f, head = 1.0f;
  int age = 26;
};

// What is known of a person that shows in the body.
struct Person {
  int heightCm = 180;
  int age = 26;
  float strength = 0.5f;   // 0..1 (the rating; 0.5 when it is not known)
  float pace = 0.5f;       // 0..1
  bool keeper = false;
};
// His body and face: from the look (the options of the editor), from what is
// known of him, and from the seed (his id), so that nobody is a copy of
// another and everybody looks the same in every match.
Physique physiqueOf(const Appearance& look, const Person& who, uint32_t seed);

// Which clothes: a footballer's or a referee's, a goalkeeper's (long sleeves,
// gloves), a suit or a training top with trousers.
enum class Outfit : uint8_t { Player, Keeper, Suit };
inline constexpr int kOutfits = 3;

// A ball round some points (bind space).
struct Ball {
  Vector3 middle{};
  float radius = 0.0f;
};
// The points of somebody in an outfit that can touch the ground, whatever he
// does (the lowest of them is his lowest point to within a millimetre), and
// the bones that hold them. (Not the studs, which go into the grass.)
struct Touch {
  std::vector<uint16_t> vertex;  // of the asset
  std::vector<Vector3> at;       // bind space, the base shape
  std::vector<std::array<uint8_t, 4>> bone;
  std::vector<std::array<float, 4>> weight;  // (0: no further bone)
  std::vector<float> gives;                  // how far the grass pushes it back (givesWay)
  // The points in patches a few centimetres across, and all the bones that
  // hold something of each: where the ball round a patch does not get to,
  // wherever those bones take it, none of its points needs looking at.
  struct Patch {
    std::vector<uint8_t> bones;
    std::vector<uint16_t> points;
  };
  std::vector<Patch> patches;
  std::vector<uint16_t> patch;  // the one each point is in
  std::vector<Ball> balls;      // round them, on the base shape
};
const Touch& touchOf(Outfit outfit);

// How far (m) the grass pushes a point of the model back against whoever lies
// on it: the lower edge of a shirt (`shirt`: a point of one, bind space `at`)
// hangs loose in front of him, it does not hold him up. The rest does not give
// way. (The player shader lays the same cloth flat on the grass.)
inline float givesWay(bool shirt, Vector3 at) { return shirt ? 0.035f * std::clamp((0.98f - at.y) / 0.05f, 0.0f, 1.0f) : 0.0f; }

// The vertices of one level, as the player shader reads them.
struct Geometry {
  std::vector<float> pos, nrm, uv, uv2;  // uv2: aux, material slot
  std::vector<float> skin;               // 4 x (bone + 0.998 weight)
  std::vector<uint8_t> color;
  // 8 a vertex, for the light where the surface bends: Asset::hold in the two
  // directions `along` gives (x 256), the first three; which of its two ways,
  // the fourth; the other three, the eighth free.
  std::vector<int16_t> fold;
  std::vector<uint16_t> idx;

  size_t vertexCount() const { return pos.size() / 3; }
  size_t triangleCount() const { return idx.size() / 3; }
  Vector3 at(size_t v) const { return {pos[v * 3], pos[v * 3 + 1], pos[v * 3 + 2]}; }
  int slotOf(size_t v) const { return static_cast<int>(uv2[v * 2 + 1] + 0.5f); }
  // The bones a vertex follows: how many (at most 4), which, how much.
  int bonesOf(size_t v, std::array<int, 4>& bone, std::array<float, 4>& weight) const;
};

// Two directions along a surface with the normal `n`, square to each other
// (the first cross the second: the normal). `way`: 1 or -1, by the side n.z is
// on (0: by n itself); it is kept with the vertex, as the normal of a face
// that moves may change sides.
struct Along {
  Vector3 first, second;
  float way;
};
Along along(Vector3 n, float way = 0.0f);

// A vertex of the hair or of the beard hangs on a triangle of the head.
struct Rooted {
  std::array<uint16_t, 3> at{};      // vertices of the head (from its first)
  std::array<float, 3> w{};
  Vector3 off{};                     // from there
};

// Where something rests on the body, and the way out of it there.
struct Rest {
  Vector3 at{}, out{0.0f, 1.0f, 0.0f};
};

// Places on the front of his shirt (on his left side) where whoever squares
// up to him has a hand: a finger at the breastbone, a palm on the chest, the
// shirt taken by the ribs, by the waist and by the collar.
enum Front : int { kFrontJab, kFrontPalm, kFrontShirt, kFrontWaist, kFrontCollar, kFronts };

// One person's figure: the shape of his body and face with the clothes, the
// hair and the beard, at the three levels. No GPU needed.
struct Mold {
  std::array<Geometry, kLevels> level;
  // The closest level only: what moves with the face. The head, the eyes and
  // the mouth are its first vertices; then the hair and the beard.
  int faceVertices = 0;
  int beardFirst = 0;
  std::vector<Rooted> beard;
  // the lips (the middle of the mouth), the crown and the chin of his head
  Vector3 lips{}, crown{}, chin{};
  // where the palm of his left hand rests on top of his head and behind it:
  // on the skin, with his hair pressed down under it
  Rest headTop, headBack;
  // where the palm of someone who hugs him rests on his back, on his left
  // side: high, behind the shoulder, and low, above the waist
  Rest backHigh, backLow;
  std::array<Rest, kFronts> front{};
  std::vector<Vector3> touch;  // where touchOf(outfit) are on him
  std::vector<Ball> balls;     // ... and round each patch of them
  // from the middle of the body to his side above the hips and to the front
  // of the shirt at the breastbone (m)
  float waist = 0.0f, chest = 0.0f;
  // from the hips forward to the front of the shirt over the thighs, and back
  // to the back of it over the seat (m)
  float lap = 0.0f, seat = 0.0f;
  std::array<Vector3, 2> eye{};         // the middles of his eyeballs, left and right
  std::array<float, 2> eyeRadius{};
};
// The first `levels` levels of detail.
bool buildMold(const Physique& body, const Appearance& look, Outfit outfit, uint32_t seed, Mold& out, int levels = kLevels);
// The face vertices of a mold's closest level with the face doing something:
// their positions and normals (3 floats each, faceVertices + the beard).
void applyExpression(const Mold& mold, const Expression& e, std::vector<float>& pos, std::vector<float>& nrm);

// The colour of the skin itself for a tone of the palette: the palette has
// what a skin looks like in the light (a fair one at its own colour would
// burn to white in the sun).
Rgb skinInLight(int tone);
// The picture of the head, twice as wide as `side`: the window of the face on
// the left (0.36 of the way round, from the chin to the forehead), the whole
// head on the right (u 0.5 the middle of the face), both complete: skin,
// lips, eyebrows, stubble, the hair where it meets the skin, the layers
// painted in the editor and an imported face. Alpha: 1 skin .. 0 hair.
Image paintHead(const Appearance& look, const Physique& body, uint32_t seed, int side, const std::string& savesRoot);

}  // namespace rsf::render::figure
