#include "ads/AdCatalog.hpp"

#include <algorithm>
#include <array>
#include <system_error>

#include "core/Strings.hpp"
#include "core/Utf8.hpp"

namespace rsf {

namespace {

constexpr Rgb kDark{18, 22, 30}, kLight{240, 240, 240}, kInk{20, 24, 34};

// First kMaxAdText characters of a text (whole UTF-8 characters).
std::string clipText(const std::string& s) {
  std::u32string cps = utf8::decode(s);
  if (cps.size() > static_cast<size_t>(kMaxAdText)) cps.resize(static_cast<size_t>(kMaxAdText));
  return utf8::encode(cps);
}

struct Token {
  const char* key;
  std::string AdMatch::*name;
};
const std::array<Token, 6> kTokens{{
    {"{casa}", &AdMatch::homeName},
    {"{visitante}", &AdMatch::awayName},
    {"{estadio}", &AdMatch::stadiumName},
    {"{estádio}", &AdMatch::stadiumName},
    {"{competicao}", &AdMatch::competitionName},
    {"{competição}", &AdMatch::competitionName},
}};

}  // namespace

const char* adFitKey(AdFit f) { return f == AdFit::Cover ? "cover" : "contain"; }
AdFit adFitFromKey(std::string_view key) { return key == "cover" ? AdFit::Cover : AdFit::Contain; }
const char* adFitLabel(AdFit f) { return f == AdFit::Cover ? "Preencher a placa" : "Imagem inteira"; }

const char* adColorsKey(AdColors c) {
  switch (c) {
    case AdColors::Home: return "home";
    case AdColors::Away: return "away";
    default: return "custom";
  }
}
AdColors adColorsFromKey(std::string_view key) {
  if (key == "home") return AdColors::Home;
  if (key == "away") return AdColors::Away;
  return AdColors::Custom;
}
const char* adColorsLabel(AdColors c) {
  switch (c) {
    case AdColors::Home: return "Do mandante";
    case AdColors::Away: return "Do visitante";
    default: return "Próprias";
  }
}

bool AdSpec::empty() const { return image.empty() && str::trim(text).empty(); }

Json adToJson(const AdSpec& a) {
  Json j{{"text", a.text}, {"background", a.background.toHex()}, {"color", a.color.toHex()}, {"colors", adColorsKey(a.colors)},
         {"fit", adFitKey(a.fit)}};
  j["image"] = nullableString(a.image);
  return j;
}

AdSpec adFromJson(const Json& j) {
  AdSpec a;
  if (!j.is_object()) return a;
  a.text = clipText(jstr(j, "text"));
  a.image = jstr(j, "image");
  a.background = Rgb::hex(jstr(j, "background"), kDark);
  a.color = Rgb::hex(jstr(j, "color"), kLight);
  a.colors = adColorsFromKey(jstr(j, "colors"));
  a.fit = adFitFromKey(jstr(j, "fit"));
  return a;
}

const char* adScopeKey(AdScope s) {
  switch (s) {
    case AdScope::Competition: return "competition";
    case AdScope::Club: return "club";
    case AdScope::Stadium: return "stadium";
    default: return "default";
  }
}
std::optional<AdScope> adScopeFromKey(std::string_view key) {
  for (AdScope s : {AdScope::Default, AdScope::Competition, AdScope::Club, AdScope::Stadium})
    if (key == adScopeKey(s)) return s;
  return std::nullopt;
}
const char* adScopeLabel(AdScope s) {
  switch (s) {
    case AdScope::Competition: return "Competição";
    case AdScope::Club: return "Clube";
    case AdScope::Stadium: return "Estádio";
    default: return "Padrão";
  }
}

// ---------------------------------------------------------------------------
// Catalog
// ---------------------------------------------------------------------------
bool AdCatalog::load(const std::filesystem::path& file, std::string* err) {
  lists_.clear();
  std::error_code ec;
  if (!std::filesystem::exists(file, ec)) return true;
  Json j;
  if (!loadJsonFile(file, j, err)) return false;
  if (!fromJson(j, err)) {
    lists_.clear();
    return false;
  }
  return true;
}

bool AdCatalog::save(const std::filesystem::path& file, std::string* err) const {
  std::error_code ec;
  std::filesystem::create_directories(file.parent_path(), ec);
  return saveJsonFile(file, toJson(), err, true);
}

Json AdCatalog::toJson() const {
  Json lists = Json::array();
  for (const AdList& l : lists_) {
    Json ads = Json::array();
    for (const AdSpec& a : l.ads) ads.push_back(adToJson(a));
    Json jl{{"scope", adScopeKey(l.scope)}, {"exclusive", l.exclusive}, {"ads", ads}};
    if (l.scope != AdScope::Default) jl["id"] = l.id;
    lists.push_back(jl);
  }
  return Json{{"version", kAdCatalogVersion}, {"lists", lists}};
}

bool AdCatalog::fromJson(const Json& j, std::string* err) {
  lists_.clear();
  if (!j.is_object()) {
    if (err) *err = "ads.json: o arquivo não contém um objeto JSON.";
    return false;
  }
  const Json* lists = jarr(j, "lists");
  if (!lists) return true;  // nothing saved yet
  for (const Json& jl : *lists) {
    if (!jl.is_object()) continue;
    auto scope = adScopeFromKey(jstr(jl, "scope"));
    if (!scope) continue;  // a scope from a newer version: kept out, never guessed
    AdList l;
    l.scope = *scope;
    l.id = l.scope == AdScope::Default ? std::string() : jstr(jl, "id");
    if (l.scope != AdScope::Default && l.id.empty()) continue;
    l.exclusive = jbool(jl, "exclusive", false);
    if (const Json* ads = jarr(jl, "ads"))
      for (const Json& ja : *ads) {
        if (static_cast<int>(l.ads.size()) >= kAdSlots) break;
        AdSpec a = adFromJson(ja);
        if (!a.empty()) l.ads.push_back(a);
      }
    put(std::move(l));
  }
  return true;
}

const AdList* AdCatalog::find(AdScope scope, const std::string& id) const {
  std::string key = scope == AdScope::Default ? std::string() : id;
  for (const AdList& l : lists_)
    if (l.scope == scope && l.id == key) return &l;
  return nullptr;
}

void AdCatalog::put(AdList list) {
  if (list.scope == AdScope::Default) list.id.clear();
  list.ads.erase(std::remove_if(list.ads.begin(), list.ads.end(), [](const AdSpec& a) { return a.empty(); }), list.ads.end());
  if (static_cast<int>(list.ads.size()) > kAdSlots) list.ads.resize(static_cast<size_t>(kAdSlots));
  for (AdSpec& a : list.ads) a.text = clipText(a.text);
  auto it = std::find_if(lists_.begin(), lists_.end(), [&](const AdList& l) { return l.scope == list.scope && l.id == list.id; });
  if (list.ads.empty()) {
    if (it != lists_.end()) lists_.erase(it);
    return;
  }
  if (it != lists_.end()) *it = std::move(list);
  else lists_.push_back(std::move(list));
}

bool AdCatalog::remove(AdScope scope, const std::string& id) {
  std::string key = scope == AdScope::Default ? std::string() : id;
  auto it = std::find_if(lists_.begin(), lists_.end(), [&](const AdList& l) { return l.scope == scope && l.id == key; });
  if (it == lists_.end()) return false;
  lists_.erase(it);
  return true;
}

size_t AdCatalog::countFor(AdScope scope) const {
  return static_cast<size_t>(std::count_if(lists_.begin(), lists_.end(), [&](const AdList& l) { return l.scope == scope; }));
}

// ---------------------------------------------------------------------------
// Default list and resolution
// ---------------------------------------------------------------------------
std::vector<AdSpec> builtinDefaultAds() {
  // The 8 messages the boards showed before ads could be edited, in the same
  // order (the visitors' name now in the visitors' colours).
  auto text = [](const char* t, AdColors colors, Rgb bg = kDark, Rgb fg = kLight) {
    AdSpec a;
    a.text = t;
    a.colors = colors;
    a.background = bg;
    a.color = fg;
    return a;
  };
  return {text("{casa}", AdColors::Home),
          text("REALISTIC SANDBOX FOOTBALL 27", AdColors::Custom),
          text("{estadio}", AdColors::Away),
          text("FAIR PLAY", AdColors::Custom, kLight, kInk),
          text("{visitante}", AdColors::Away),
          text("{competicao}", AdColors::Custom),
          text("RESPEITO", AdColors::Home),
          text("RSF27", AdColors::Custom, kLight, kInk)};
}

Rgb readableOn(Rgb background, Rgb wanted) {
  if (colorDistance(background, wanted) >= 120.0f) return wanted;
  return static_cast<int>(background.r) + background.g + background.b > 380 ? Rgb{20, 20, 24} : Rgb{250, 250, 250};
}

std::string expandAdText(std::string_view text, const AdMatch& m, bool* missing) {
  std::string out(text);
  for (const Token& t : kTokens) {
    std::string key = t.key;
    for (size_t pos = out.find(key); pos != std::string::npos; pos = out.find(key, pos)) {
      const std::string& name = m.*(t.name);
      if (str::trim(name).empty() && missing) *missing = true;
      std::string up = utf8::upper(str::trim(name));
      out.replace(pos, key.size(), up);
      pos += up.size();
    }
  }
  return out;
}

bool resolveAd(const AdSpec& a, AdScope from, const AdMatch& m, ResolvedAd& out) {
  bool missing = false;
  out.ad = a;
  out.from = from;
  out.ad.text = expandAdText(a.text, m, &missing);
  if (missing && a.image.empty()) return false;
  if (out.ad.empty()) return false;
  if (a.colors == AdColors::Home) {
    out.ad.background = m.homeA;
    out.ad.color = readableOn(m.homeA, m.homeB);
  } else if (a.colors == AdColors::Away) {
    out.ad.background = m.awayA;
    out.ad.color = readableOn(m.awayA, m.awayB);
  }
  return true;
}

std::vector<ResolvedAd> resolveAds(const AdCatalog& catalog, const AdMatch& m) {  auto listOf = [&](AdScope scope, const std::string& id) -> const AdList* {
    if (scope != AdScope::Default && id.empty()) return nullptr;
    const AdList* l = catalog.find(scope, id);
    return l && !l->ads.empty() ? l : nullptr;
  };
  const AdList* competition = listOf(AdScope::Competition, m.competitionId);
  const AdList* stadium = listOf(AdScope::Stadium, m.stadiumId);
  const AdList* club = listOf(AdScope::Club, m.homeClubId);

  std::vector<ResolvedAd> pool;
  auto take = [&](const AdSpec& a, AdScope from) {
    ResolvedAd r;
    if (resolveAd(a, from, m, r)) pool.push_back(std::move(r));
  };
  const AdList* exclusive = nullptr;
  for (const AdList* l : {competition, stadium, club})
    if (l && l->exclusive) {
      exclusive = l;
      break;
    }
  if (exclusive) {
    for (const AdSpec& a : exclusive->ads) take(a, exclusive->scope);
  } else {
    // the competition, stadium and club lists take turns
    std::array<const AdList*, 3> turn{competition, stadium, club};
    for (size_t k = 0; static_cast<int>(pool.size()) < kAdSlots; ++k) {
      bool any = false;
      for (const AdList* l : turn)
        if (l && k < l->ads.size()) {
          any = true;
          if (static_cast<int>(pool.size()) < kAdSlots) take(l->ads[k], l->scope);
        }
      if (!any) break;
    }
    // the default list fills the slots left
    if (static_cast<int>(pool.size()) < kAdSlots) {
      const AdList* edited = listOf(AdScope::Default, {});
      std::vector<AdSpec> defaults = edited ? edited->ads : builtinDefaultAds();
      for (const AdSpec& a : defaults) {
        if (static_cast<int>(pool.size()) >= kAdSlots) break;
        take(a, AdScope::Default);
      }
    }
  }
  if (pool.empty())  // nothing could be shown (an edited list of tokens for a match without names...)
    for (const AdSpec& a : builtinDefaultAds()) take(a, AdScope::Default);
  if (pool.empty()) {
    ResolvedAd r;
    r.ad.text = "REALISTIC SANDBOX FOOTBALL 27";
    pool.push_back(r);
  }
  std::vector<ResolvedAd> slots;
  slots.reserve(static_cast<size_t>(kAdSlots));
  for (int i = 0; i < kAdSlots; ++i) slots.push_back(pool[static_cast<size_t>(i) % pool.size()]);
  return slots;
}

}  // namespace rsf
