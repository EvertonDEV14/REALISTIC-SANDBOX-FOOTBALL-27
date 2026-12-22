#pragma once
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rsf {

namespace fs = std::filesystem;

// Converts between UTF-8 strings and filesystem paths (wide on Windows).
fs::path pathFromUtf8(std::string_view utf8);
std::string pathToUtf8(const fs::path& p);

#ifdef _WIN32
// UTF-16 text from Windows APIs as UTF-8.
std::string utf8FromWide(std::wstring_view wide);
#endif

// Program arguments as UTF-8. On Windows main() receives them in the ANSI code
// page (a folder named "João" would not survive), so they are read
// again from the wide command line.
std::vector<std::string> commandLineUtf8(int argc, char** argv);

// Reads a whole file through the filesystem API (Unicode-safe on Windows).
bool readFileBytes(const fs::path& p, std::vector<unsigned char>& out, std::string* err = nullptr);
bool readFileText(const fs::path& p, std::string& out, std::string* err = nullptr);
bool writeFileBytes(const fs::path& p, const void* data, size_t size, std::string* err = nullptr);

struct AppPaths {
  fs::path root;   // contains data/, assets/, config/
  fs::path saves;  // writable user data (settings, overrides, media, careers, logs)

  fs::path data() const { return root / "data"; }
  fs::path assets() const { return root / "assets"; }
  fs::path config() const { return root / "config"; }
  fs::path careers() const { return saves / "careers"; }
  fs::path tournaments() const { return saves / "tournaments"; }
  fs::path scenarios() const { return saves / "scenarios"; }
  fs::path media() const { return saves / "media"; }
  fs::path logs() const { return saves / "logs"; }
  fs::path universeOverrides(const std::string& universeId) const { return saves / "universes" / universeId; }

  // Resolves a path stored in JSON (relative to saves/ for user media,
  // relative to root otherwise). Absolute paths are returned unchanged.
  fs::path resolveSavesRelative(const std::string& stored) const;
  // Makes a path relative to saves/ for storage (forward slashes).
  std::string toSavesRelative(const fs::path& p) const;
};

// Finds the resource root: the first of [explicit, exe dir and its parents,
// current dir and its parents] containing data/universes/default/universe.json.
// The saves folder is <root>/saves when writable, otherwise a per-user folder.
std::optional<AppPaths> resolveAppPaths(const char* argv0,
                                        const std::optional<fs::path>& explicitRoot,
                                        const std::optional<fs::path>& explicitSaves,
                                        std::string* err);

fs::path executableDirectory(const char* argv0);
bool isDirectoryWritable(const fs::path& dir);

}  // namespace rsf
