#include "equipment/Equipment.hpp"

#include <algorithm>

#include "core/Log.hpp"
#include "core/Random.hpp"
#include "core/Version.hpp"
#include "storage/Migrations.hpp"

namespace rsf {

namespace fs = std::filesystem;

namespace {
struct PatternInfo {
  const char* key;
  const char* label;
};
const PatternInfo kPatterns[kBallPatternCount] = {
    {"swoosh", "Faixas curvas"},
    {"classic", "Clássica (gomos)"},
    {"stripes", "Listras"},
    {"plain", "Lisa"},
};

Json rgbJson(Rgb c) { return c.toHex(); }
Rgb rgbFrom(const Json& j, const char* key, Rgb def) { return Rgb::hex(jstr(j, key), def); }
}  // namespace

const char* ballPatternKey(BallPattern p) { return kPatterns[static_cast<int>(p)].key; }
const char* ballPatternLabel(BallPattern p) { return kPatterns[static_cast<int>(p)].label; }
BallPattern ballPatternFromKey(std::string_view k) {
  for (int i = 0; i < kBallPatternCount; ++i)
    if (k == kPatterns[i].key) return static_cast<BallPattern>(i);
  return BallPattern::Swoosh;
}

Json ballToJson(const BallDesign& b) {
  return Json{{"id", b.id},
              {"name", b.name},
              {"pattern", ballPatternKey(b.pattern)},
              {"primary", rgbJson(b.primary)},
              {"secondary", rgbJson(b.secondary)},
              {"accent", rgbJson(b.accent)},
              {"texture", nullableString(b.texture)},
              {"model", nullableString(b.model)}};
}

bool ballFromJson(const Json& j, BallDesign& out) {
  if (!j.is_object()) return false;
  BallDesign b;
  b.id = jstr(j, "id");
  if (b.id.empty()) return false;
  b.name = jstr(j, "name", "Bola");
  b.pattern = ballPatternFromKey(jstr(j, "pattern"));
  b.primary = rgbFrom(j, "primary", b.primary);
  b.secondary = rgbFrom(j, "secondary", b.secondary);
  b.accent = rgbFrom(j, "accent", b.accent);
  b.texture = jstr(j, "texture");
  b.model = jstr(j, "model");
  out = std::move(b);
  return true;
}

Json bootsToJson(const BootDesign& b) {
  return Json{{"id", b.id},       {"name", b.name},         {"color", rgbJson(b.color)}, {"model", nullableString(b.model)},
              {"yaw", b.yaw},     {"zUp", b.zUp},           {"leftFoot", b.leftFoot},    {"scale", b.scale},
              {"lift", b.lift},   {"tint", b.tint}};
}

bool bootsFromJson(const Json& j, BootDesign& out) {
  if (!j.is_object()) return false;
  BootDesign b;
  b.id = jstr(j, "id");
  if (b.id.empty()) return false;
  b.name = jstr(j, "name", "Chuteira");
  b.color = rgbFrom(j, "color", b.color);
  b.model = jstr(j, "model");
  int yaw = jint(j, "yaw", 0);
  b.yaw = ((yaw % 360) + 360) % 360 / 90 * 90;
  b.zUp = jbool(j, "zUp", false);
  b.leftFoot = jbool(j, "leftFoot", false);
  b.scale = std::clamp(static_cast<float>(jnum(j, "scale", 1.0)), 0.7f, 1.3f);
  b.lift = std::clamp(static_cast<float>(jnum(j, "lift", 0.0)), -0.03f, 0.03f);
  b.tint = jbool(j, "tint", false);
  out = std::move(b);
  return true;
}

bool EquipmentLibrary::load(const AppPaths& paths, std::string* warning) {
  paths_ = paths;
  balls_.clear();
  boots_.clear();
  matchBall_.clear();
  defaultBoots_.clear();
  readOnly_ = false;
  fs::path file = paths.saves / "equipment.json";
  std::error_code ec;
  if (!fs::exists(file, ec)) return true;
  Json j;
  std::string err;
  if (!loadJsonFile(file, j, &err)) {
    backupBrokenFile(file);
    if (warning) *warning = "Arquivo de equipamentos ilegível; uma cópia foi preservada. " + err;
    return false;
  }
  int fromVersion = jint(j, "schemaVersion", 0);
  MigrationResult mr = migrateEquipment(j);
  if (mr == MigrationResult::Invalid) {
    if (warning) *warning = "Arquivo de equipamentos inválido.";
    return false;
  }
  if (mr == MigrationResult::Migrated) backupBeforeMigration(file, fromVersion);
  readOnly_ = mr == MigrationResult::TooNew;
  if (const Json* a = jarr(j, "balls"))
    for (const Json& e : *a) {
      BallDesign b;
      if (ballFromJson(e, b) && !ball(b.id)) balls_.push_back(std::move(b));
    }
  if (const Json* a = jarr(j, "boots"))
    for (const Json& e : *a) {
      BootDesign b;
      if (bootsFromJson(e, b) && !boot(b.id)) boots_.push_back(std::move(b));
    }
  matchBall_ = jstr(j, "matchBall");
  if (!matchBall_.empty() && !ball(matchBall_)) matchBall_.clear();
  defaultBoots_ = jstr(j, "defaultBoots");
  if (!defaultBoots_.empty() && !boot(defaultBoots_)) defaultBoots_.clear();
  if (readOnly_ && warning) *warning = "Os equipamentos foram gravados por uma versão mais nova do jogo; eles serão lidos, mas não alterados.";
  if (mr == MigrationResult::Migrated) save(nullptr);
  return true;
}

bool EquipmentLibrary::save(std::string* err) const {
  if (readOnly_) {
    if (err) *err = "Os equipamentos foram gravados por uma versão mais nova do jogo e não podem ser alterados por esta.";
    return false;
  }
  Json balls = Json::array(), boots = Json::array();
  for (const BallDesign& b : balls_) balls.push_back(ballToJson(b));
  for (const BootDesign& b : boots_) boots.push_back(bootsToJson(b));
  Json j{{"schemaVersion", kEquipmentSchemaVersion},
         {"balls", balls},
         {"boots", boots},
         {"matchBall", matchBall_},
         {"defaultBoots", defaultBoots_}};
  return saveJsonFile(paths_.saves / "equipment.json", j, err, true);
}

const BallDesign* EquipmentLibrary::ball(const std::string& id) const {
  for (const BallDesign& b : balls_)
    if (b.id == id) return &b;
  return nullptr;
}

const BootDesign* EquipmentLibrary::boot(const std::string& id) const {
  for (const BootDesign& b : boots_)
    if (b.id == id) return &b;
  return nullptr;
}

std::string EquipmentLibrary::putBall(BallDesign b, std::string* err) {
  auto old = balls_;
  if (b.name.empty()) b.name = "Bola";
  if (b.id.empty()) b.id = makeUniqueId("ball");
  auto it = std::find_if(balls_.begin(), balls_.end(), [&](const BallDesign& x) { return x.id == b.id; });
  if (it != balls_.end()) *it = b;
  else balls_.push_back(b);
  if (!save(err)) {
    balls_ = std::move(old);
    return {};
  }
  return b.id;
}

std::string EquipmentLibrary::putBoots(BootDesign b, std::string* err) {
  auto old = boots_;
  if (b.name.empty()) b.name = "Chuteira";
  if (b.id.empty()) b.id = makeUniqueId("boots");
  auto it = std::find_if(boots_.begin(), boots_.end(), [&](const BootDesign& x) { return x.id == b.id; });
  if (it != boots_.end()) *it = b;
  else boots_.push_back(b);
  if (!save(err)) {
    boots_ = std::move(old);
    return {};
  }
  return b.id;
}

bool EquipmentLibrary::removeBall(const std::string& id, std::string* err) {
  auto old = balls_;
  std::string oldMatch = matchBall_;
  balls_.erase(std::remove_if(balls_.begin(), balls_.end(), [&](const BallDesign& b) { return b.id == id; }), balls_.end());
  if (matchBall_ == id) matchBall_.clear();
  if (!save(err)) {
    balls_ = std::move(old);
    matchBall_ = oldMatch;
    return false;
  }
  return true;
}

bool EquipmentLibrary::removeBoots(const std::string& id, std::string* err) {
  auto old = boots_;
  std::string oldDefault = defaultBoots_;
  boots_.erase(std::remove_if(boots_.begin(), boots_.end(), [&](const BootDesign& b) { return b.id == id; }), boots_.end());
  if (defaultBoots_ == id) defaultBoots_.clear();
  if (!save(err)) {
    boots_ = std::move(old);
    defaultBoots_ = oldDefault;
    return false;
  }
  return true;
}

bool EquipmentLibrary::setMatchBall(const std::string& id, std::string* err) {
  if (!id.empty() && !ball(id)) {
    if (err) *err = "Bola não encontrada.";
    return false;
  }
  std::string old = matchBall_;
  matchBall_ = id;
  if (!save(err)) {
    matchBall_ = old;
    return false;
  }
  return true;
}

bool EquipmentLibrary::setDefaultBoots(const std::string& id, std::string* err) {
  if (!id.empty() && !boot(id)) {
    if (err) *err = "Chuteira não encontrada.";
    return false;
  }
  std::string old = defaultBoots_;
  defaultBoots_ = id;
  if (!save(err)) {
    defaultBoots_ = old;
    return false;
  }
  return true;
}

bool EquipmentLibrary::uses(const std::string& relativeFile) const {
  if (relativeFile.empty()) return false;
  for (const BallDesign& b : balls_)
    if (b.texture == relativeFile || b.model == relativeFile) return true;
  for (const BootDesign& b : boots_)
    if (b.model == relativeFile) return true;
  return false;
}

}  // namespace rsf
