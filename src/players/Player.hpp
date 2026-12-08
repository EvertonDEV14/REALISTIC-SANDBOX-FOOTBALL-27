#pragma once
#include <optional>
#include <string>
#include <vector>

#include "core/Date.hpp"
#include "core/Json.hpp"
#include "players/Appearance.hpp"
#include "players/Attributes.hpp"
#include "players/Position.hpp"

namespace rsf {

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
};

bool playerFromJson(const Json& j, Player& out, std::string* err);
Json playerToJson(const Player& p);

}  // namespace rsf
