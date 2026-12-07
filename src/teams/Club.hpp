#pragma once
#include <string>
#include <vector>

#include "core/Color.hpp"
#include "core/Json.hpp"
#include "teams/Crest.hpp"
#include "teams/Kit.hpp"

namespace rsf {

struct ClubInfo {
  int founded = 0;  // 0 = unknown
  std::vector<std::string> nicknames;
  std::string headCoach;
  std::string president;
  std::string notes;  // free text written in the editor
};

// Club-specific audio (media library paths relative to saves/).
struct ClubAudio {
  std::string anthem;
  std::string chant;
};

struct Club {
  std::string id;
  std::string name;       // "Flamengo"
  std::string fullName;   // "Clube de Regatas do Flamengo"
  std::string shortName;  // "FLA" (3-4 letters)
  std::string country;    // FIFA code
  std::string city;
  std::string region;
  std::string leagueId;   // empty for clubs outside the registered leagues
  Rgb primary{30, 60, 160};
  Rgb secondary{255, 255, 255};
  CrestSpec crest;
  std::string crestImage;  // imported crest (relative to saves/), empty = provisional crest
  std::vector<Kit> kits;
  std::string stadiumId;
  ClubInfo info;
  ClubAudio audio;
  std::string source;
  bool custom = false;  // created by the player in the editor
  Json extra = Json::object();

  const Kit* kitByType(KitType t) const;
  const Kit* kitById(const std::string& id) const;
  const Kit& homeKit() const;  // always valid (creates a fallback when missing)
  std::vector<const Kit*> outfieldKits() const;
  const Kit* goalkeeperKit() const;
};

bool clubFromJson(const Json& j, Club& out, std::string* err);
Json clubToJson(const Club& c);
// Ensures home/away/goalkeeper kits exist (used for new clubs and old files).
void ensureDefaultKits(Club& c);

}  // namespace rsf
