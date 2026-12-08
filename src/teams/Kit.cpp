#include "teams/Kit.hpp"

#include <algorithm>

namespace rsf {

namespace {
const char* kTypeKeys[] = {"home", "away", "third", "goalkeeper", "alternative"};
const char* kTypeLabels[] = {"Principal", "Reserva", "Terceiro", "Goleiro", "Alternativo"};
const char* kPatternKeys[] = {"plain", "stripes", "pinstripes", "hoops", "sash", "halves", "sleeves", "chestband", "tristripes", "quarters"};
const char* kPatternLabels[] = {"Liso", "Listras verticais", "Risca de giz", "Listras horizontais", "Faixa diagonal",
                                "Metade / metade", "Mangas contrastantes", "Faixa no peito", "Três listras", "Quartos"};
}  // namespace

const char* kitTypeKey(KitType t) { return kTypeKeys[static_cast<int>(t)]; }
KitType kitTypeFromKey(std::string_view k) {
  for (int i = 0; i < 5; ++i)
    if (k == kTypeKeys[i]) return static_cast<KitType>(i);
  return KitType::Alternative;
}
const char* kitTypeLabel(KitType t) { return kTypeLabels[static_cast<int>(t)]; }
const char* kitPatternKey(KitPattern p) { return kPatternKeys[static_cast<int>(p)]; }
KitPattern kitPatternFromKey(std::string_view k) {
  for (int i = 0; i < kKitPatternCount; ++i)
    if (k == kPatternKeys[i]) return static_cast<KitPattern>(i);
  return KitPattern::Plain;
}
const char* kitPatternLabel(KitPattern p) { return kPatternLabels[static_cast<int>(p)]; }

Rgb Kit::dominant() const {
  switch (pattern) {
    case KitPattern::Stripes:
    case KitPattern::Hoops:
    case KitPattern::Halves:
    case KitPattern::Quarters: return mix(primary, secondary, 0.4f);
    default: return primary;
  }
}

Rgb Kit::accent() const { return secondary; }

Rgb Kit::effectiveNumberColor() const {
  if (!numberAuto) return numberColor;
  // Secondary color when it reads well on the shirt, otherwise black or white.
  Rgb base = dominant();
  if (colorDistance(secondary, base) > 260.0f) return secondary;
  return base.isLight() ? Rgb{20, 22, 30} : Rgb{250, 250, 250};
}

Rgb Kit::effectiveSleeves() const {
  if (!sleevesAuto) return sleeves;
  return pattern == KitPattern::Sleeves ? secondary : primary;
}

bool kitFromJson(const Json& j, Kit& k) {
  if (!j.is_object()) return false;
  k = Kit{};
  k.id = jstr(j, "id");
  k.type = kitTypeFromKey(jstr(j, "type", "alternative"));
  k.name = jstr(j, "name", kitTypeLabel(k.type));
  if (k.id.empty()) k.id = kitTypeKey(k.type);
  k.pattern = kitPatternFromKey(jstr(j, "pattern", "plain"));
  k.primary = Rgb::hex(jstr(j, "primary"), k.primary);
  k.secondary = Rgb::hex(jstr(j, "secondary"), k.secondary);
  k.tertiary = Rgb::hex(jstr(j, "tertiary"), k.secondary);
  k.shorts = Rgb::hex(jstr(j, "shorts"), k.primary);
  k.socks = Rgb::hex(jstr(j, "socks"), k.primary);
  k.image = jstr(j, "image");
  if (j.contains("numberColor") && j["numberColor"].is_string()) {
    k.numberAuto = false;
    k.numberColor = Rgb::hex(j["numberColor"].get<std::string>(), k.numberColor);
  }
  if (j.contains("sleeves") && j["sleeves"].is_string()) {
    k.sleevesAuto = false;
    k.sleeves = Rgb::hex(j["sleeves"].get<std::string>(), k.primary);
  }
  k.texture = jstr(j, "texture");
  return true;
}

Json kitToJson(const Kit& k) {
  return Json{{"id", k.id},
              {"name", k.name},
              {"type", kitTypeKey(k.type)},
              {"pattern", kitPatternKey(k.pattern)},
              {"primary", k.primary.toHex()},
              {"secondary", k.secondary.toHex()},
              {"tertiary", k.tertiary.toHex()},
              {"shorts", k.shorts.toHex()},
              {"socks", k.socks.toHex()},
              {"image", nullableString(k.image)},
              {"numberColor", k.numberAuto ? Json(nullptr) : Json(k.numberColor.toHex())},
              {"sleeves", k.sleevesAuto ? Json(nullptr) : Json(k.sleeves.toHex())},
              {"texture", nullableString(k.texture)}};
}

float kitContrast(const Kit& a, const Kit& b) {
  // Shirt dominates the silhouette; shorts and socks help a little.
  float shirt = colorDistance(a.dominant(), b.dominant());
  float shirtAlt = std::min(colorDistance(a.primary, b.primary), colorDistance(a.dominant(), b.primary));
  float shorts = colorDistance(a.shorts, b.shorts);
  float socks = colorDistance(a.socks, b.socks);
  return 0.55f * std::min(shirt, shirtAlt + 40.0f) + 0.30f * shorts + 0.15f * socks;
}

bool kitsClash(const Kit& a, const Kit& b) {
  float shirt = colorDistance(a.dominant(), b.dominant());
  return shirt < 120.0f || kitContrast(a, b) < 150.0f;
}

}  // namespace rsf
