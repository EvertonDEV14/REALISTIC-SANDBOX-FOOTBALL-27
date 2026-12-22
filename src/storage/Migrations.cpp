#include "storage/Migrations.hpp"

#include "core/Log.hpp"
#include "core/Paths.hpp"
#include "core/Version.hpp"

namespace rsf {

namespace fs = std::filesystem;

namespace {
// Generic driver: version 0 means "file written before versioning existed".
template <class Step>
MigrationResult migrate(Json& j, const char* versionKey, int current, Step step) {
  if (!j.is_object()) return MigrationResult::Invalid;
  int v = jint(j, versionKey, 0);
  if (v > current) return MigrationResult::TooNew;
  if (v == current) return MigrationResult::UpToDate;
  while (v < current) {
    step(j, v);
    ++v;
    j[versionKey] = v;
  }
  return MigrationResult::Migrated;
}
}  // namespace

MigrationResult migrateSettings(Json& j) {
  return migrate(j, "schemaVersion", kSettingsSchemaVersion, [](Json& doc, int from) {
    if (from == 0) {
      // Pre-release files stored volumes at the top level.
      if (doc.contains("musicVolume") && !doc.contains("audio"))
        doc["audio"] = Json{{"music", doc["musicVolume"]}};
    }
    if (from == 1) {
      // Etapa 2: match graphics, camera, HUD, extra volumes and key bindings.
      // Every new section starts from the defaults; nothing of version 1 is
      // renamed, so the old values are kept as they were.
      if (!doc.contains("graphics")) doc["graphics"] = Json{{"quality", "auto"}};
    }
  });
}

MigrationResult migrateCareer(Json& j) {
  return migrate(j, "saveVersion", kCareerSaveVersion, [](Json& doc, int from) {
    if (from == 0) {
      if (!doc.contains("inbox")) doc["inbox"] = Json::array();
      if (!doc.contains("finances")) doc["finances"] = Json::object();
    }
    if (from == 1) {
      // Etapa 3: the season is played on the competition engine. The league
      // calendar of version 1 (nothing played: that version had no matches)
      // is kept as it was, with its dates and pairings; it becomes the
      // league competition when the career is read, and the cups are created
      // when it is opened with the game's data. The old file stays as
      // <id>.json.v1.bak.
      if (doc.contains("fixtures")) {
        doc["v1Fixtures"] = doc["fixtures"];
        doc.erase("fixtures");
      }
      doc.erase("table");  // derived from the results
      doc["needsSetup"] = true;
    }
    // 2 -> 3 (Etapa 3, item 2.7): a career may be played in a scenario of
    // the Criador de Cenários, saved in an optional "scenario" object. A
    // save of version 2 has none (the game's universe) and nothing of it is
    // renamed; the new version keeps older game versions from opening a
    // career whose leagues they do not know.
  });
}

MigrationResult migrateMediaLibrary(Json& j) {
  return migrate(j, "schemaVersion", kMediaSchemaVersion, [](Json& doc, int from) {
    if (from == 0 && !doc.contains("items")) doc["items"] = Json::array();
    // 1 -> 2: new kinds (3D models, textures) and optional model fields.
    // Existing entries keep their keys and values; bumping the version stops
    // older game versions from rewriting the file without the new items.
    if (from == 1 && !doc.contains("slots")) doc["slots"] = Json::object();
  });
}

MigrationResult migrateEquipment(Json& j) {
  return migrate(j, "schemaVersion", kEquipmentSchemaVersion, [](Json& doc, int from) {
    if (from == 0) {
      if (!doc.contains("balls")) doc["balls"] = Json::array();
      if (!doc.contains("boots")) doc["boots"] = Json::array();
    }
  });
}

bool backupBeforeMigration(const fs::path& file, int fromVersion) {
  std::error_code ec;
  fs::path bak = file;
  bak += ".v" + std::to_string(fromVersion) + ".bak";
  fs::copy_file(file, bak, fs::copy_options::overwrite_existing, ec);
  if (ec) log::warn("Falha ao criar backup de %s: %s", pathToUtf8(file).c_str(), ec.message().c_str());
  return !ec;
}

void backupBrokenFile(const fs::path& file) {
  std::error_code ec;
  fs::path bad = file;
  bad += ".corrompido";
  fs::rename(file, bad, ec);
  if (ec) {
    fs::copy_file(file, bad, fs::copy_options::overwrite_existing, ec);
  }
  log::warn("Arquivo ilegível preservado como %s", pathToUtf8(bad).c_str());
}

}  // namespace rsf
