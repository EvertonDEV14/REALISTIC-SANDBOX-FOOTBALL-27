#pragma once
#include <array>
#include <string>
#include <vector>

#include "core/Color.hpp"
#include "core/Json.hpp"

namespace rsf {

// Look of a player on the pitch (3D model, face, hair, boots). Players
// without saved appearance get a deterministic generated look from their id,
// so every player looks the same in every match.
enum class HairStyle : uint8_t { Bald, Buzz, Short, Medium, Long, Afro, Curly, Mohawk, Ponytail, Bun };
inline constexpr int kHairStyleCount = 10;
enum class BeardStyle : uint8_t { None, Stubble, Goatee, Short, Full, Moustache };
inline constexpr int kBeardStyleCount = 6;

const char* hairStyleKey(HairStyle h);
const char* hairStyleLabel(HairStyle h);
HairStyle hairStyleFromKey(std::string_view k, HairStyle fallback);
const char* beardStyleKey(BeardStyle b);
const char* beardStyleLabel(BeardStyle b);
BeardStyle beardStyleFromKey(std::string_view k, BeardStyle fallback);

// Skin tones offered by the editors (light to dark).
inline constexpr int kSkinToneCount = 10;
Rgb skinTone(int index);
// Natural hair colors offered by the editors (any color can be picked too).
inline constexpr int kHairPaletteCount = 10;
Rgb hairPalette(int index);

enum class FaceMode : uint8_t {
  Generated,  // drawn from the parameters below
  Photo,      // imported PNG/JPG placed over the face
  Ai,         // image produced by a face AI provider (see customization/FaceAi)
};
const char* faceModeKey(FaceMode m);
FaceMode faceModeFromKey(std::string_view k);

// Imported face image framing (Photo / Ai modes).
struct FaceImage {
  std::string file;      // relative to saves/
  float scale = 1.0f;    // 0.5 .. 2
  float offsetX = 0.0f;  // -0.5 .. 0.5 (fraction of the face width)
  float offsetY = 0.0f;
  float aspect = 1.0f;   // horizontal stretch 0.6 .. 1.6
  float opacity = 1.0f;
  std::string source;    // "import" or "ai:<provider>"
};

// One painted layer of the hair editor (mask 64x32 over the scalp, value 0..255).
struct HairLayer {
  std::string name;
  Rgb color{40, 28, 20};
  float opacity = 1.0f;
  bool visible = true;
  std::vector<uint8_t> mask;  // kHairMaskW * kHairMaskH, empty = nothing painted
};
inline constexpr int kHairMaskW = 64;
inline constexpr int kHairMaskH = 32;

struct Appearance {
  bool custom = false;  // saved by the player (otherwise generated)
  int skin = 3;         // 0 .. kSkinToneCount-1
  HairStyle hair = HairStyle::Short;
  Rgb hairColor{40, 28, 20};
  BeardStyle beard = BeardStyle::None;
  Rgb beardColor{40, 28, 20};
  int faceShape = 0;   // 0 oval, 1 round, 2 square, 3 long
  int eyes = 0;        // 0 .. 3
  Rgb eyeColor{70, 50, 35};
  int brows = 0;       // 0 .. 3
  int nose = 1;        // 0 small, 1 medium, 2 large
  int mouth = 0;       // 0 .. 3
  float build = 1.0f;  // 0.88 slim .. 1.14 strong
  Rgb bootColor{25, 25, 30};
  std::string bootModel;  // equipment id of an imported boot model (empty = built-in)
  Rgb gloveColor{240, 240, 240};
  FaceMode faceMode = FaceMode::Generated;
  FaceImage face;
  std::vector<HairLayer> hairLayers;  // painted hair (drawn over the hair color)
};

// Generated look for a player id (stable across sessions).
Appearance generatedAppearance(const std::string& playerId);

Json appearanceToJson(const Appearance& a);
Appearance appearanceFromJson(const Json& j, const std::string& playerId);

// Base64 helpers for the painted hair masks.
std::string encodeMask(const std::vector<uint8_t>& mask);
std::vector<uint8_t> decodeMask(const std::string& text, size_t expected);

}  // namespace rsf
