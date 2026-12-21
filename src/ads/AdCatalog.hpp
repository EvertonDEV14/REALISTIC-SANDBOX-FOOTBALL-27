#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/Color.hpp"
#include "core/Json.hpp"

namespace rsf {

// Advertising on the LED boards around the pitch.
//
// Ads are kept in lists, one per scope: the default list (every match), a
// competition (a registered league/championship, or friendlies), a club (its
// home matches) and a stadium (every match played there). A universe keeps
// its lists in saves/universes/<id>/ads.json; without that file (saves made
// before this feature) every match shows the built-in default list, which is
// exactly what the boards showed before.

inline constexpr int kAdSlots = 8;     // the boards rotate through 8 slots, one step every 7 s
inline constexpr int kMaxAdText = 32;  // characters of an ad text
inline constexpr const char* kFriendlyCompetitionId = "amistoso";
inline constexpr int kAdCatalogVersion = 1;

enum class AdFit : uint8_t {
  Contain,  // the whole picture, centred, with bands in the background colour
  Cover,    // fills the board, cropping what overflows (never stretched)
};
const char* adFitKey(AdFit f);
AdFit adFitFromKey(std::string_view key);
const char* adFitLabel(AdFit f);

// Colours of an ad: its own, or those of the home or away club of the match.
enum class AdColors : uint8_t { Custom, Home, Away };
const char* adColorsKey(AdColors c);
AdColors adColorsFromKey(std::string_view key);
const char* adColorsLabel(AdColors c);

struct AdSpec {
  std::string image;  // media library file (relative to saves/); empty = text only
  std::string text;   // the text, or the brand name beside the picture; tokens:
                      // {casa} {visitante} {estadio} {competicao}
  Rgb background{18, 22, 30};
  Rgb color{240, 240, 240};
  AdColors colors = AdColors::Custom;
  AdFit fit = AdFit::Contain;
  bool empty() const;  // nothing to show
  bool operator==(const AdSpec&) const = default;
};
Json adToJson(const AdSpec& a);
AdSpec adFromJson(const Json& j);

enum class AdScope : uint8_t { Default, Competition, Club, Stadium };
const char* adScopeKey(AdScope s);
std::optional<AdScope> adScopeFromKey(std::string_view key);
const char* adScopeLabel(AdScope s);  // "Padrão", "Competição", "Clube", "Estádio"

struct AdList {
  AdScope scope = AdScope::Default;
  std::string id;          // league id or kFriendlyCompetitionId / club id / stadium id; empty for the default list
  bool exclusive = false;  // only this list on the boards (a competition that sells every board, for example)
  std::vector<AdSpec> ads; // slot order, up to kAdSlots
  bool operator==(const AdList&) const = default;
};

class AdCatalog {
 public:
  // A missing file is an empty catalog. A damaged file is reported (false,
  // err) and leaves the catalog empty; it is only replaced when saved again.
  bool load(const std::filesystem::path& file, std::string* err);
  // Keeps the previous file as a backup.
  bool save(const std::filesystem::path& file, std::string* err) const;
  Json toJson() const;
  // Unknown keys and scopes are skipped; lists are trimmed to kAdSlots ads
  // and texts to kMaxAdText characters.
  bool fromJson(const Json& j, std::string* err);

  const AdList* find(AdScope scope, const std::string& id) const;
  // Replaces the list of (scope, id). A list without ads is removed.
  void put(AdList list);
  bool remove(AdScope scope, const std::string& id);
  const std::vector<AdList>& lists() const { return lists_; }
  bool empty() const { return lists_.empty(); }
  size_t countFor(AdScope scope) const;  // lists of a scope

 private:
  std::vector<AdList> lists_;
};

// The built-in default list: texts with the names of the match (home club,
// stadium, visitors, competition) and the game's own messages. No pictures,
// no real brands.
std::vector<AdSpec> builtinDefaultAds();

// What a match needs to pick its ads.
struct AdMatch {
  std::string competitionId;  // league id, or kFriendlyCompetitionId
  std::string homeClubId;
  std::string stadiumId;
  // names for the tokens; an ad whose text needs a missing name is skipped
  std::string homeName, awayName, stadiumName, competitionName;
  Rgb homeA{30, 60, 160}, homeB{255, 255, 255};  // club colours (AdColors::Home/Away)
  Rgb awayA{200, 40, 40}, awayB{255, 255, 255};
};

// One slot of a match: the ad with its tokens replaced and its final colours.
struct ResolvedAd {
  AdSpec ad;
  AdScope from = AdScope::Default;  // the list it came from
};

// The kAdSlots slots of a match. The competition, stadium and home club
// lists take turns (one ad of each, then the next of each...); the default
// list (the edited one, else the built-in one) fills the slots left; with
// fewer ads than slots the ads repeat in order. An exclusive list (looked for
// in the order competition, stadium, club) is shown alone.
std::vector<ResolvedAd> resolveAds(const AdCatalog& catalog, const AdMatch& match);

// One ad in a match: tokens replaced, club colours applied. False when it
// cannot be shown there (empty, or text-only needing a name the match lacks).
bool resolveAd(const AdSpec& ad, AdScope from, const AdMatch& match, ResolvedAd& out);

// Replaces the tokens by the names, in capitals as the boards show them.
// `missing` (optional) is set when a token had no name.
std::string expandAdText(std::string_view text, const AdMatch& match, bool* missing = nullptr);

// Text colour readable on `background`: `wanted` when it contrasts enough,
// else near black or near white (the rule the boards always used).
Rgb readableOn(Rgb background, Rgb wanted);

}  // namespace rsf
