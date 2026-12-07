#pragma once
// Versioning of the game and of every persisted file format.
// Bump a *SchemaVersion when a file layout changes and add a migration in
// storage/Migrations.cpp so older files keep loading.

#ifndef RSF_VERSION
#define RSF_VERSION "0.1.0"
#endif

namespace rsf {

inline constexpr const char* kGameName = "REALISTIC SANDBOX FOOTBALL 27";
inline constexpr const char* kGameShortName = "RSF27";
inline constexpr const char* kGameVersion = RSF_VERSION;
inline constexpr const char* kStageLabel = "Etapa 1 — Fundamentos";

inline constexpr int kDataSchemaVersion = 1;      // data/*.json and user overrides
inline constexpr int kSettingsSchemaVersion = 1;  // saves/settings.json
inline constexpr int kCareerSaveVersion = 1;      // saves/careers/*.json
inline constexpr int kMediaSchemaVersion = 1;     // saves/media/*.json

}  // namespace rsf
