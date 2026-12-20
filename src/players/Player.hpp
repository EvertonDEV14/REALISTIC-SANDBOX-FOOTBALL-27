#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/Date.hpp"
#include "core/Json.hpp"
#include "players/Appearance.hpp"
#include "players/Attributes.hpp"
#include "players/PenaltyStyle.hpp"
#include "players/Position.hpp"

namespace rsf {

// The foot a player kicks with by choice.
enum class Foot : uint8_t { Right, Left };
const char* footKey(Foot f);      // "right", "left" (as saved)
std::optional<Foot> footFromKey(std::string_view key);
const char* footNamePt(Foot f);   // "Direito", "Esquerdo"
// The foot of a player whose preferred foot is not known (the data has no
// such field): drawn from his id, about one in five left-footed. The 3D
// model has always kicked with this one, so nothing changes for him.
Foot generatedFoot(const std::string& id);

struct Player {
  std::string id;           // unique and stable ("agustin-rossi-1995")
  std::string name;         // display name
  std::string shortName;    // name used on the pitch / tight spaces
  std::string fullName;
  std::string nationality;  // FIFA country code
  std::optional<Date> birthDate;  // only when verified
  int heightCm = 0;               // 0 = unknown
  std::vector<Pos> positions;     // first = main position
  int number = 0;                 // shirt number, 0 = none
  Attributes attributes;
  int potential = 0;
  int captainRank = 0;            // 1 = captain, 2 = vice... 0 = none
  std::string onLoanFrom;
  std::string miniface;           // imported image (path relative to saves/), empty = generated avatar
  Appearance look;                // 3D look (generated from the id unless customized)
  std::optional<Foot> foot;       // preferred foot when known (edited, or given by the data)
  std::optional<PenaltyStyle> penStyle;  // how he takes a penalty, when it was chosen (the editor)
  std::string source;
  bool custom = false;            // created in the editor
  Json extra = Json::object();    // unknown fields kept for forward compatibility

  // Runtime only (not serialized)
  std::string clubId;

  Pos mainPos() const { return positions.empty() ? Pos::CM : positions.front(); }
  bool isGoalkeeper() const { return mainPos() == Pos::GK; }
  bool playsAt(Pos p) const;
  int overall() const;           // at the main position
  int overallAt(Pos p) const;    // raw attribute-based rating at another position
  std::optional<int> age(const Date& on) const;
  int faceStat(size_t index) const;  // the six headline stats (goalkeeper set for GKs)
  // Saved look, or the deterministic generated one.
  Appearance appearance() const { return look.custom ? look : generatedAppearance(id); }
  // The known foot, or the generated one.
  Foot preferredFoot() const { return foot ? *foot : generatedFoot(id); }
  bool rightFooted() const { return preferredFoot() == Foot::Right; }
  // The chosen penalty style, or the generated one.
  PenaltyStyle penaltyStyle() const {
    return penStyle ? *penStyle
                    : generatedPenaltyStyle(id, attributes.get(Attr::Composure), attributes.get(Attr::ShotPower));
  }
};

bool playerFromJson(const Json& j, Player& out, std::string* err);
Json playerToJson(const Player& p);

}  // namespace rsf
