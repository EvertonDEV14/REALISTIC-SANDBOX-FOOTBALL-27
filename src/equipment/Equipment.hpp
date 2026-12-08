#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/Color.hpp"
#include "core/Json.hpp"
#include "core/Paths.hpp"

namespace rsf {

// Printed design of the built-in ball (used when no texture is imported).
enum class BallPattern : uint8_t { Swoosh, Classic, Stripes, Plain };
inline constexpr int kBallPatternCount = 4;
const char* ballPatternKey(BallPattern p);
const char* ballPatternLabel(BallPattern p);
BallPattern ballPatternFromKey(std::string_view k);

// A ball created in the equipment editor.
struct BallDesign {
  std::string id;  // "ball-<hex>"
  std::string name;
  BallPattern pattern = BallPattern::Swoosh;
  Rgb primary{245, 245, 245}, secondary{30, 90, 200}, accent{230, 60, 60};
  std::string texture;  // imported image wrapped around the ball (relative to saves/), empty = pattern
  std::string model;    // imported 3D model (relative to saves/), empty = built-in sphere
};

// A pair of boots. Without a model only the color is used (built-in boots);
// with a model, ONE boot (right foot) is imported and mirrored for the left.
struct BootDesign {
  std::string id;  // "boots-<hex>"
  std::string name;
  Rgb color{25, 25, 30};
  std::string model;      // relative to saves/, empty = built-in boots
  int yaw = 0;            // 0, 90, 180, 270: turns the model so the toe points forward
  bool zUp = false;       // model made with Z as the vertical axis
  bool leftFoot = false;  // the imported boot is a left boot (mirrored for the right)
  float scale = 1.0f;     // 0.7 .. 1.3 over the automatic fit to the foot
  float lift = 0.0f;      // -0.03 .. 0.03 m
  bool tint = false;      // multiply the model's colors by `color`
};

Json ballToJson(const BallDesign& b);
bool ballFromJson(const Json& j, BallDesign& out);
Json bootsToJson(const BootDesign& b);
bool bootsFromJson(const Json& j, BootDesign& out);

// Balls and boots of the player (saves/equipment.json), used automatically
// by every match: the chosen match ball, and default boots for players
// without their own.
class EquipmentLibrary {
 public:
  bool load(const AppPaths& paths, std::string* warning);
  bool save(std::string* err) const;
  bool readOnly() const { return readOnly_; }

  const std::vector<BallDesign>& balls() const { return balls_; }
  const std::vector<BootDesign>& boots() const { return boots_; }
  const BallDesign* ball(const std::string& id) const;
  const BootDesign* boot(const std::string& id) const;

  // Adds (empty id) or replaces an entry and saves. Returns its id, empty on failure.
  std::string putBall(BallDesign b, std::string* err);
  std::string putBoots(BootDesign b, std::string* err);
  bool removeBall(const std::string& id, std::string* err);
  bool removeBoots(const std::string& id, std::string* err);

  // Ball used in matches ("" = the game's ball).
  const std::string& matchBall() const { return matchBall_; }
  bool setMatchBall(const std::string& id, std::string* err);
  // Boots for players that have none of their own ("" = each player's color).
  const std::string& defaultBoots() const { return defaultBoots_; }
  bool setDefaultBoots(const std::string& id, std::string* err);

  // True when some design uses this saved file (texture or model).
  bool uses(const std::string& relativeFile) const;

 private:
  AppPaths paths_;
  std::vector<BallDesign> balls_;
  std::vector<BootDesign> boots_;
  std::string matchBall_, defaultBoots_;
  bool readOnly_ = false;
};

}  // namespace rsf
