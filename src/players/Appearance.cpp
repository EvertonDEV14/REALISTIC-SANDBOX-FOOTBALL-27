#include "players/Appearance.hpp"

#include <algorithm>

namespace rsf {

namespace {
const char* kHairKeys[] = {"bald", "buzz", "short", "medium", "long", "afro", "curly", "mohawk", "ponytail", "bun"};
const char* kHairLabels[] = {"Careca", "Raspado", "Curto", "Médio", "Longo", "Black power", "Cacheado", "Moicano", "Rabo de cavalo", "Coque"};
const char* kBeardKeys[] = {"none", "stubble", "goatee", "short", "full", "moustache"};
const char* kBeardLabels[] = {"Sem barba", "Por fazer", "Cavanhaque", "Curta", "Cheia", "Bigode"};
const char* kFaceModeKeys[] = {"generated", "photo", "ai"};

const Rgb kSkins[kSkinToneCount] = {{246, 220, 200}, {236, 200, 172}, {226, 184, 150}, {210, 164, 128}, {190, 142, 106},
                                    {168, 120, 86},  {146, 100, 70},  {122, 82, 56},   {98, 64, 44},    {74, 50, 36}};
const Rgb kHairs[kHairPaletteCount] = {{18, 14, 12},  {40, 28, 20},   {66, 44, 28},   {98, 66, 40},  {140, 98, 58},
                                       {186, 146, 92}, {222, 196, 138}, {150, 64, 36}, {120, 120, 120}, {220, 220, 216}};

uint32_t hashStr(const std::string& s) {
  uint32_t h = 2166136261u;
  for (unsigned char c : s) h = (h ^ c) * 16777619u;
  return h;
}
uint32_t mixHash(uint32_t x) {
  x ^= x >> 16;
  x *= 0x7feb352dU;
  x ^= x >> 15;
  x *= 0x846ca68bU;
  x ^= x >> 16;
  return x;
}

const char kB64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
}  // namespace

const char* hairStyleKey(HairStyle h) { return kHairKeys[static_cast<int>(h)]; }
const char* hairStyleLabel(HairStyle h) { return kHairLabels[static_cast<int>(h)]; }
HairStyle hairStyleFromKey(std::string_view k, HairStyle fb) {
  for (int i = 0; i < kHairStyleCount; ++i)
    if (k == kHairKeys[i]) return static_cast<HairStyle>(i);
  return fb;
}
const char* beardStyleKey(BeardStyle b) { return kBeardKeys[static_cast<int>(b)]; }
const char* beardStyleLabel(BeardStyle b) { return kBeardLabels[static_cast<int>(b)]; }
BeardStyle beardStyleFromKey(std::string_view k, BeardStyle fb) {
  for (int i = 0; i < kBeardStyleCount; ++i)
    if (k == kBeardKeys[i]) return static_cast<BeardStyle>(i);
  return fb;
}
const char* faceModeKey(FaceMode m) { return kFaceModeKeys[static_cast<int>(m)]; }
FaceMode faceModeFromKey(std::string_view k) {
  for (int i = 0; i < 3; ++i)
    if (k == kFaceModeKeys[i]) return static_cast<FaceMode>(i);
  return FaceMode::Generated;
}

Rgb skinTone(int i) { return kSkins[std::clamp(i, 0, kSkinToneCount - 1)]; }
Rgb hairPalette(int i) { return kHairs[std::clamp(i, 0, kHairPaletteCount - 1)]; }

Appearance generatedAppearance(const std::string& id) {
  uint32_t h = hashStr(id);
  auto pick = [&](int salt, int n) { return static_cast<int>(mixHash(h + static_cast<uint32_t>(salt) * 0x9E3779B9u) % static_cast<uint32_t>(n)); };
  Appearance a;
  a.skin = pick(1, kSkinToneCount);
  // Hair styles weighted towards common short cuts.
  static const HairStyle kStyles[] = {HairStyle::Short, HairStyle::Short,  HairStyle::Buzz,  HairStyle::Medium, HairStyle::Short,
                                      HairStyle::Curly, HairStyle::Bald,   HairStyle::Long,  HairStyle::Afro,   HairStyle::Buzz,
                                      HairStyle::Medium, HairStyle::Mohawk, HairStyle::Bun, HairStyle::Ponytail};
  a.hair = kStyles[pick(2, static_cast<int>(sizeof kStyles / sizeof kStyles[0]))];
  // Darker hair is more common overall; lighter shades appear now and then.
  int hc = pick(3, 20);
  a.hairColor = hc < 7 ? kHairs[0] : hc < 12 ? kHairs[1] : hc < 15 ? kHairs[2] : hc < 17 ? kHairs[3] : hc < 19 ? kHairs[5] : kHairs[7];
  static const BeardStyle kBeards[] = {BeardStyle::None, BeardStyle::None, BeardStyle::None, BeardStyle::Stubble, BeardStyle::Stubble,
                                       BeardStyle::Short, BeardStyle::Goatee, BeardStyle::Full, BeardStyle::Moustache};
  a.beard = kBeards[pick(4, static_cast<int>(sizeof kBeards / sizeof kBeards[0]))];
  a.beardColor = a.hairColor;
  a.faceShape = pick(5, 4);
  a.eyes = pick(6, 4);
  a.brows = pick(7, 4);
  a.nose = pick(8, 3);
  a.mouth = pick(9, 4);
  static const Rgb kEyes[] = {{70, 50, 35}, {50, 35, 25}, {90, 110, 60}, {70, 110, 160}, {110, 80, 50}};
  a.eyeColor = kEyes[pick(10, 5)];
  a.build = 0.92f + 0.16f * static_cast<float>(pick(11, 100)) / 100.0f;
  static const Rgb kBoots[] = {{25, 25, 30}, {245, 245, 245}, {230, 60, 40}, {40, 110, 230}, {250, 200, 30}, {60, 200, 120}, {240, 90, 170}};
  a.bootColor = kBoots[pick(12, 7)];
  static const Rgb kGloves[] = {{240, 240, 240}, {30, 30, 34}, {240, 200, 30}, {60, 170, 80}};
  a.gloveColor = kGloves[pick(13, 4)];
  return a;
}

std::string encodeMask(const std::vector<uint8_t>& m) {
  std::string out;
  out.reserve((m.size() + 2) / 3 * 4);
  for (size_t i = 0; i < m.size(); i += 3) {
    uint32_t v = static_cast<uint32_t>(m[i]) << 16;
    if (i + 1 < m.size()) v |= static_cast<uint32_t>(m[i + 1]) << 8;
    if (i + 2 < m.size()) v |= m[i + 2];
    out.push_back(kB64[(v >> 18) & 63]);
    out.push_back(kB64[(v >> 12) & 63]);
    out.push_back(i + 1 < m.size() ? kB64[(v >> 6) & 63] : '=');
    out.push_back(i + 2 < m.size() ? kB64[v & 63] : '=');
  }
  return out;
}

std::vector<uint8_t> decodeMask(const std::string& s, size_t expected) {
  auto val = [](char c) -> int {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
  };
  std::vector<uint8_t> out;
  out.reserve(expected);
  uint32_t buf = 0;
  int bits = 0;
  for (char c : s) {
    int v = val(c);
    if (v < 0) continue;
    buf = (buf << 6) | static_cast<uint32_t>(v);
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      out.push_back(static_cast<uint8_t>((buf >> bits) & 0xFF));
    }
  }
  if (out.size() != expected) return {};
  return out;
}

Json appearanceToJson(const Appearance& a) {
  Json j = Json::object();
  j["skin"] = a.skin;
  j["hair"] = hairStyleKey(a.hair);
  j["hairColor"] = a.hairColor.toHex();
  j["beard"] = beardStyleKey(a.beard);
  j["beardColor"] = a.beardColor.toHex();
  j["faceShape"] = a.faceShape;
  j["eyes"] = a.eyes;
  j["eyeColor"] = a.eyeColor.toHex();
  j["brows"] = a.brows;
  j["nose"] = a.nose;
  j["mouth"] = a.mouth;
  j["build"] = a.build;
  j["bootColor"] = a.bootColor.toHex();
  j["bootModel"] = nullableString(a.bootModel);
  j["gloveColor"] = a.gloveColor.toHex();
  j["faceMode"] = faceModeKey(a.faceMode);
  if (!a.face.file.empty())
    j["faceImage"] = Json{{"file", a.face.file},       {"scale", a.face.scale},     {"offsetX", a.face.offsetX},
                          {"offsetY", a.face.offsetY}, {"aspect", a.face.aspect},   {"opacity", a.face.opacity},
                          {"source", a.face.source}};
  if (!a.hairLayers.empty()) {
    Json layers = Json::array();
    for (const auto& l : a.hairLayers)
      layers.push_back(Json{{"name", l.name},
                            {"color", l.color.toHex()},
                            {"opacity", l.opacity},
                            {"visible", l.visible},
                            {"mask", encodeMask(l.mask)}});
    j["hairLayers"] = layers;
  }
  return j;
}

Appearance appearanceFromJson(const Json& j, const std::string& playerId) {
  Appearance a = generatedAppearance(playerId);
  if (!j.is_object()) return a;
  a.custom = true;
  a.skin = std::clamp(jint(j, "skin", a.skin), 0, kSkinToneCount - 1);
  a.hair = hairStyleFromKey(jstr(j, "hair"), a.hair);
  a.hairColor = Rgb::hex(jstr(j, "hairColor"), a.hairColor);
  a.beard = beardStyleFromKey(jstr(j, "beard"), a.beard);
  a.beardColor = Rgb::hex(jstr(j, "beardColor"), a.beardColor);
  a.faceShape = std::clamp(jint(j, "faceShape", a.faceShape), 0, 3);
  a.eyes = std::clamp(jint(j, "eyes", a.eyes), 0, 3);
  a.eyeColor = Rgb::hex(jstr(j, "eyeColor"), a.eyeColor);
  a.brows = std::clamp(jint(j, "brows", a.brows), 0, 3);
  a.nose = std::clamp(jint(j, "nose", a.nose), 0, 2);
  a.mouth = std::clamp(jint(j, "mouth", a.mouth), 0, 3);
  a.build = std::clamp(static_cast<float>(jnum(j, "build", a.build)), 0.85f, 1.18f);
  a.bootColor = Rgb::hex(jstr(j, "bootColor"), a.bootColor);
  a.bootModel = jstr(j, "bootModel");
  a.gloveColor = Rgb::hex(jstr(j, "gloveColor"), a.gloveColor);
  a.faceMode = faceModeFromKey(jstr(j, "faceMode", "generated"));
  if (const Json* f = jobj(j, "faceImage")) {
    a.face.file = jstr(*f, "file");
    a.face.scale = std::clamp(static_cast<float>(jnum(*f, "scale", 1.0)), 0.4f, 2.5f);
    a.face.offsetX = std::clamp(static_cast<float>(jnum(*f, "offsetX", 0.0)), -0.5f, 0.5f);
    a.face.offsetY = std::clamp(static_cast<float>(jnum(*f, "offsetY", 0.0)), -0.5f, 0.5f);
    a.face.aspect = std::clamp(static_cast<float>(jnum(*f, "aspect", 1.0)), 0.5f, 1.8f);
    a.face.opacity = std::clamp(static_cast<float>(jnum(*f, "opacity", 1.0)), 0.0f, 1.0f);
    a.face.source = jstr(*f, "source", "import");
  }
  if (a.faceMode != FaceMode::Generated && a.face.file.empty()) a.faceMode = FaceMode::Generated;
  if (const Json* layers = jarr(j, "hairLayers")) {
    for (const auto& lj : *layers) {
      if (!lj.is_object() || a.hairLayers.size() >= 8) continue;
      HairLayer l;
      l.name = jstr(lj, "name", "Camada");
      l.color = Rgb::hex(jstr(lj, "color"), a.hairColor);
      l.opacity = std::clamp(static_cast<float>(jnum(lj, "opacity", 1.0)), 0.0f, 1.0f);
      l.visible = jbool(lj, "visible", true);
      l.mask = decodeMask(jstr(lj, "mask"), static_cast<size_t>(kHairMaskW) * kHairMaskH);
      if (l.mask.empty()) l.mask.assign(static_cast<size_t>(kHairMaskW) * kHairMaskH, 0);
      a.hairLayers.push_back(std::move(l));
    }
  }
  return a;
}

}  // namespace rsf
