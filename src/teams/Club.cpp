#include "teams/Club.hpp"

#include <algorithm>

namespace rsf {

const Kit* Club::kitByType(KitType t) const {
  for (const auto& k : kits)
    if (k.type == t) return &k;
  return nullptr;
}

const Kit* Club::kitById(const std::string& kid) const {
  for (const auto& k : kits)
    if (k.id == kid) return &k;
  return nullptr;
}

const Kit& Club::homeKit() const {
  if (const Kit* k = kitByType(KitType::Home)) return *k;
  if (!kits.empty()) return kits.front();
  static Kit fallback;
  return fallback;
}

std::vector<const Kit*> Club::outfieldKits() const {
  std::vector<const Kit*> out;
  for (const auto& k : kits)
    if (k.type != KitType::Goalkeeper) out.push_back(&k);
  return out;
}

const Kit* Club::goalkeeperKit() const { return kitByType(KitType::Goalkeeper); }

std::vector<const Kit*> Club::goalkeeperKits() const {
  std::vector<const Kit*> out;
  for (const auto& k : kits)
    if (k.type == KitType::Goalkeeper) out.push_back(&k);
  return out;
}

namespace {
const char* kKnown[] = {"schemaVersion", "id", "name", "fullName", "shortName", "country", "city", "region",
                        "leagueId", "colors", "crest", "crestImage", "kits", "stadiumId", "info", "media",
                        "source", "custom", "matchday"};
bool known(const std::string& k) {
  for (const char* x : kKnown)
    if (k == x) return true;
  return false;
}
}  // namespace

bool ClubMatchday::isDefault() const {
  ClubMatchday d;
  return crowd.clubShare == d.crowd.clubShare && crowd.customColors == d.crowd.customColors && crowd.flags == d.crowd.flags &&
         banners.empty() && flagPattern == d.flagPattern;
}

const char* flagPatternLabel(int p) {
  static const char* k[] = {"Faixas verticais", "Faixas horizontais", "Diagonal", "Quartos", "Cruz"};
  return k[std::clamp(p, 0, kFlagPatternCount - 1)];
}

void ensureDefaultKits(Club& c) {
  if (!c.kitByType(KitType::Home)) {
    Kit k;
    k.id = "home";
    k.name = "Principal";
    k.type = KitType::Home;
    k.primary = c.primary;
    k.secondary = c.secondary;
    k.tertiary = c.secondary;
    k.shorts = c.primary.isLight() ? c.secondary : Rgb{255, 255, 255};
    k.socks = c.primary;
    c.kits.insert(c.kits.begin(), k);
  }
  if (!c.kitByType(KitType::Away)) {
    Kit k;
    k.id = "away";
    k.name = "Reserva";
    k.type = KitType::Away;
    k.primary = c.primary.isLight() ? c.secondary : Rgb{255, 255, 255};
    k.secondary = c.primary;
    k.tertiary = c.primary;
    k.shorts = k.primary;
    k.socks = k.primary;
    c.kits.push_back(k);
  }
  if (!c.kitByType(KitType::Goalkeeper)) {
    Kit k;
    k.id = "gk";
    k.name = "Goleiro";
    k.type = KitType::Goalkeeper;
    k.primary = Rgb{0x1F, 0xAA, 0x59};
    if (colorDistance(k.primary, c.primary) < 150) k.primary = Rgb{0xF2, 0xC2, 0x00};
    k.secondary = Rgb{255, 255, 255};
    k.tertiary = k.secondary;
    k.shorts = k.primary;
    k.socks = k.primary;
    c.kits.push_back(k);
  }
  if (c.goalkeeperKits().size() < 2) {
    // Secondary goalkeeper kit, worn when the primary one is too close to the
    // kits on the pitch: the first usual goalkeeper colour (black and grey
    // last: many outfield kits and the referees wear them) well apart from the
    // club's own kits and its primary goalkeeper kit, else the farthest one.
    static const Rgb kCandidates[] = {{0x1F, 0xAA, 0x59}, {0xF2, 0xC2, 0x00}, {0xF2, 0x6B, 0x1D}, {0x19, 0xB5, 0xC8},
                                      {0x6A, 0x3F, 0xB5}, {0xE2, 0x4F, 0x9A}, {0x8A, 0x93, 0xA0}, {0x22, 0x22, 0x26}};
    Rgb best = kCandidates[0];
    float bestD = -1.0f;
    for (Rgb cand : kCandidates) {
      float d = colorDistance(cand, c.primary);
      for (const Kit& k : c.kits) d = std::min({d, colorDistance(cand, k.dominant()), colorDistance(cand, k.primary)});
      if (d >= 170.0f) {
        best = cand;
        break;
      }
      if (d > bestD) {
        bestD = d;
        best = cand;
      }
    }
    Kit k;
    int n = 2;
    while (c.kitById("gk" + std::to_string(n))) ++n;
    k.id = "gk" + std::to_string(n);
    k.name = "Goleiro 2";
    k.type = KitType::Goalkeeper;
    k.primary = best;
    k.secondary = best.isLight() ? Rgb{24, 24, 28} : Rgb{255, 255, 255};
    k.tertiary = k.secondary;
    k.shorts = best;
    k.socks = best;
    c.kits.push_back(k);
  }
}

bool clubFromJson(const Json& j, Club& c, std::string* err) {
  if (!j.is_object()) {
    if (err) *err = "clube inválido";
    return false;
  }
  c = Club{};
  c.id = jstr(j, "id");
  c.name = jstr(j, "name");
  if (c.id.empty() || c.name.empty()) {
    if (err) *err = "clube sem id ou nome";
    return false;
  }
  c.fullName = jstr(j, "fullName", c.name);
  c.shortName = jstr(j, "shortName");
  c.country = jstr(j, "country", "ZZZ");
  c.city = jstr(j, "city");
  c.region = jstr(j, "region");
  c.leagueId = jstr(j, "leagueId");
  if (const Json* col = jobj(j, "colors")) {
    c.primary = Rgb::hex(jstr(*col, "primary"), c.primary);
    c.secondary = Rgb::hex(jstr(*col, "secondary"), c.secondary);
  }
  CrestSpec fb;
  fb.primary = c.primary;
  fb.secondary = c.secondary;
  fb.text = c.shortName;
  c.crest = crestFromJson(j.contains("crest") ? j["crest"] : Json(), fb);
  c.crestImage = jstr(j, "crestImage");
  if (const Json* kits = jarr(j, "kits")) {
    for (const auto& kj : *kits) {
      Kit k;
      if (kitFromJson(kj, k)) c.kits.push_back(k);
    }
  }
  ensureDefaultKits(c);
  c.stadiumId = jstr(j, "stadiumId");
  if (const Json* info = jobj(j, "info")) {
    c.info.founded = jint(*info, "founded", 0);
    if (const Json* n = jarr(*info, "nicknames"))
      for (const auto& x : *n)
        if (x.is_string()) c.info.nicknames.push_back(x.get<std::string>());
    c.info.headCoach = jstr(*info, "headCoach");
    c.info.president = jstr(*info, "president");
    c.info.notes = jstr(*info, "notes");
  }
  if (const Json* media = jobj(j, "media")) {
    c.audio.anthem = jstr(*media, "anthem");
    c.audio.chant = jstr(*media, "chant");
    c.audio.goal = jstr(*media, "goal");
  }
  if (const Json* md = jobj(j, "matchday")) {
    if (const Json* cr = jobj(*md, "crowd")) {
      c.matchday.crowd.clubShare = std::clamp(static_cast<float>(jnum(*cr, "clubShare", 0.7)), 0.0f, 1.0f);
      c.matchday.crowd.customColors = jbool(*cr, "customColors", false);
      c.matchday.crowd.colorA = Rgb::hex(jstr(*cr, "colorA"), c.primary);
      c.matchday.crowd.colorB = Rgb::hex(jstr(*cr, "colorB"), c.secondary);
      c.matchday.crowd.flags = std::clamp(static_cast<float>(jnum(*cr, "flags", 0.035)), 0.0f, 0.2f);
    }
    if (const Json* bs = jarr(*md, "banners"))
      for (const auto& b : *bs) {
        if (!b.is_object() || c.matchday.banners.size() >= 12) continue;
        BannerSpec spec;
        spec.text = jstr(b, "text");
        spec.background = Rgb::hex(jstr(b, "background"), c.primary);
        spec.color = Rgb::hex(jstr(b, "color"), c.secondary);
        spec.image = jstr(b, "image");  // absent in older saves: text only
        if (!spec.text.empty() || !spec.image.empty()) c.matchday.banners.push_back(spec);
      }
    c.matchday.flagPattern = std::clamp(jint(*md, "flagPattern", 0), 0, kFlagPatternCount - 1);
  }
  c.source = jstr(j, "source");
  c.custom = jbool(j, "custom", false);
  for (auto it = j.begin(); it != j.end(); ++it)
    if (!known(it.key())) c.extra[it.key()] = *it;
  return true;
}

Json clubToJson(const Club& c) {
  Json j = Json::object();
  j["schemaVersion"] = 1;
  j["id"] = c.id;
  j["name"] = c.name;
  j["fullName"] = c.fullName;
  j["shortName"] = c.shortName;
  j["country"] = c.country;
  j["city"] = c.city;
  j["region"] = c.region;
  j["leagueId"] = c.leagueId;
  j["colors"] = Json{{"primary", c.primary.toHex()}, {"secondary", c.secondary.toHex()}};
  j["crest"] = crestToJson(c.crest);
  j["crestImage"] = nullableString(c.crestImage);
  Json kits = Json::array();
  for (const auto& k : c.kits) kits.push_back(kitToJson(k));
  j["kits"] = kits;
  j["stadiumId"] = c.stadiumId;
  Json info = Json::object();
  info["founded"] = c.info.founded > 0 ? Json(c.info.founded) : Json(nullptr);
  info["nicknames"] = c.info.nicknames;
  info["headCoach"] = nullableString(c.info.headCoach);
  info["president"] = nullableString(c.info.president);
  if (!c.info.notes.empty()) info["notes"] = c.info.notes;
  j["info"] = info;
  j["media"] = Json{{"anthem", nullableString(c.audio.anthem)},
                    {"chant", nullableString(c.audio.chant)},
                    {"goal", nullableString(c.audio.goal)}};
  if (!c.matchday.isDefault()) {
    Json banners = Json::array();
    for (const auto& b : c.matchday.banners) {
      Json jb{{"text", b.text}, {"background", b.background.toHex()}, {"color", b.color.toHex()}};
      if (!b.image.empty()) jb["image"] = b.image;  // only when set: text banners keep the old format
      banners.push_back(jb);
    }
    j["matchday"] = Json{{"crowd",
                          {{"clubShare", c.matchday.crowd.clubShare},
                           {"customColors", c.matchday.crowd.customColors},
                           {"colorA", c.matchday.crowd.colorA.toHex()},
                           {"colorB", c.matchday.crowd.colorB.toHex()},
                           {"flags", c.matchday.crowd.flags}}},
                         {"banners", banners},
                         {"flagPattern", c.matchday.flagPattern}};
  }
  j["source"] = c.source;
  if (c.custom) j["custom"] = true;
  for (auto it = c.extra.begin(); it != c.extra.end(); ++it)
    if (!j.contains(it.key())) j[it.key()] = *it;
  return j;
}

}  // namespace rsf
