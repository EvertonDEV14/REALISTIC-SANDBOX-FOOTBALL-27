#pragma once
#include <optional>
#include <string>
#include <vector>

#include "core/Color.hpp"
#include "core/Date.hpp"
#include "core/Json.hpp"

namespace rsf {

struct League {
  std::string id;
  std::string name;       // "Campeonato Brasileiro Série A"
  std::string shortName;  // "Brasileirão"
  std::string country;
  std::string season;     // "2026" or "2026/27"
  std::optional<Date> seasonStart;  // official first matchday (when verified)
  std::optional<Date> seasonEnd;    // official last matchday (when verified)
  int tier = 1;
  std::string format;
  std::vector<std::string> clubs;     // club ids
  std::vector<std::string> promoted;  // club ids promoted for this season
  std::vector<std::string> relegatedLastSeason;  // names (clubs not registered in the game)
  Rgb primary{40, 60, 160}, secondary{255, 255, 255};
  std::string logoImage;  // imported logo (relative to saves/)
  std::string source;

  bool isPromoted(const std::string& clubId) const;
};

bool leagueFromJson(const Json& j, League& out, std::string* err);
Json leagueToJson(const League& l);

struct Universe {
  std::string id;
  std::string name;
  std::string description;
  std::string seasonLabel;
  Date referenceDate{2026, 12, 1};
  std::vector<std::string> leagues;
  std::string sources;
};

bool universeFromJson(const Json& j, Universe& out, std::string* err);

}  // namespace rsf
