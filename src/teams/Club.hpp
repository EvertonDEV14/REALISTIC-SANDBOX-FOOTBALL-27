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
  std::string anthem;  // played during the match presentation
  std::string chant;   // crowd chant loop at home matches
  std::string goal;    // sound/music after the club scores
};

// Supporters of the club as shown in the stadium.
struct CrowdLook {
  float clubShare = 0.7f;  // share of fans wearing club colors (0..1)
  bool customColors = false;
  Rgb colorA{200, 30, 40}, colorB{255, 255, 255};  // used when customColors
  float flags = 0.035f;    // share of fans waving flags (0..0.2)
};

// A supporters' banner: a text, a picture or both (a banner with neither is
// dropped when saved). The picture is a media file, stored like crestImage
// (relative to the game folder); older saves have no picture.
struct BannerSpec {
  std::string text;  // up to 28 characters
  Rgb background{20, 40, 120};
  Rgb color{255, 255, 255};
  std::string image;  // optional picture ("" = text only)
};

// Match-day identity: crowd, banners and the flag waved in the stands.
struct ClubMatchday {
  CrowdLook crowd;
  std::vector<BannerSpec> banners;  // empty = generated from the club name and colors
  int flagPattern = 0;              // 0 vertical bands, 1 horizontal, 2 diagonal, 3 quarters, 4 cross
  bool isDefault() const;
};
const char* flagPatternLabel(int p);
inline constexpr int kFlagPatternCount = 5;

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
  ClubMatchday matchday;
  std::string source;
  bool custom = false;  // created by the player in the editor
  Json extra = Json::object();

  const Kit* kitByType(KitType t) const;
  const Kit* kitById(const std::string& id) const;
  const Kit& homeKit() const;  // always valid (creates a fallback when missing)
  std::vector<const Kit*> outfieldKits() const;
  const Kit* goalkeeperKit() const;                 // primary goalkeeper kit
  std::vector<const Kit*> goalkeeperKits() const;   // primary first, then the secondary ones
};

bool clubFromJson(const Json& j, Club& out, std::string* err);
Json clubToJson(const Club& c);
// Ensures home/away kits and two goalkeeper kits (primary and secondary)
// exist (used for new clubs and old files). A missing secondary goalkeeper
// kit is generated in a colour far from the club's other kits.
void ensureDefaultKits(Club& c);

}  // namespace rsf
