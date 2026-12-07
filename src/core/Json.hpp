#pragma once
#include <filesystem>
#include <string>

#include "nlohmann/json.hpp"

namespace rsf {

using Json = nlohmann::json;

// Parses a JSON file. On failure `err` receives a readable message
// (including the parse position) and false is returned.
bool loadJsonFile(const std::filesystem::path& path, Json& out, std::string* err);

// Writes JSON atomically: data goes to "<file>.tmp" first and then replaces
// the destination, so a crash never leaves a truncated file. When
// `keepBackup` is set the previous version is kept as "<file>.bak".
bool saveJsonFile(const std::filesystem::path& path, const Json& value, std::string* err, bool keepBackup = false);

// Type-safe getters that never throw.
std::string jstr(const Json& j, const char* key, const std::string& def = {});
int jint(const Json& j, const char* key, int def = 0);
double jnum(const Json& j, const char* key, double def = 0.0);
bool jbool(const Json& j, const char* key, bool def = false);
const Json* jobj(const Json& j, const char* key);  // object or nullptr
const Json* jarr(const Json& j, const char* key);  // array or nullptr
// Null for empty strings, string otherwise (used for optional paths).
Json nullableString(const std::string& s);

}  // namespace rsf
