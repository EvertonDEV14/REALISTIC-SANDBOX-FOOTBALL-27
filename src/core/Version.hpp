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
inline constexpr const char* kStageLabel = "Etapa 3 — Carreira, torneios e finais";

inline constexpr int kDataSchemaVersion = 1;      // data/*.json and user overrides
inline constexpr int kSettingsSchemaVersion = 2;  // saves/settings.json (2: Etapa 2 match options)
inline constexpr int kCareerSaveVersion = 3;      // saves/careers/*.json (3: careers in a scenario)
inline constexpr int kMediaSchemaVersion = 2;     // saves/media/*.json (2: 3D models and textures)
inline constexpr int kEquipmentSchemaVersion = 1; // saves/equipment.json (balls and boots)

}  // namespace rsf
