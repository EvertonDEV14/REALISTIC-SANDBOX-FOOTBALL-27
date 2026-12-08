#pragma once
#include <filesystem>

#include "core/Json.hpp"

namespace rsf {

// Result of upgrading a persisted document to the current schema.
enum class MigrationResult {
  UpToDate,  // nothing to do
  Migrated,  // upgraded in memory (caller should save; a backup is recommended)
  TooNew,    // written by a newer game version: read what we can, never overwrite
  Invalid,   // not a valid document
};

MigrationResult migrateSettings(Json& j);
MigrationResult migrateCareer(Json& j);
MigrationResult migrateMediaLibrary(Json& j);
MigrationResult migrateEquipment(Json& j);

// Copies "<file>" to "<file>.v<version>.bak" before a migration overwrites it.
bool backupBeforeMigration(const std::filesystem::path& file, int fromVersion);
// Renames an unreadable file to "<file>.corrompido" so it is not lost.
void backupBrokenFile(const std::filesystem::path& file);

}  // namespace rsf
