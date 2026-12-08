#include "core/Paths.hpp"

#include <cstdlib>
#include <fstream>
#include <random>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace rsf {

fs::path pathFromUtf8(std::string_view utf8) {
  std::u8string u8(utf8.begin(), utf8.end());
  return fs::path(u8);
}

std::string pathToUtf8(const fs::path& p) {
  std::u8string u8 = p.u8string();
  return std::string(u8.begin(), u8.end());
}

#ifdef _WIN32
std::string utf8FromWide(std::wstring_view wide) {
  if (wide.empty()) return {};
  const int len = static_cast<int>(wide.size());
  int n = WideCharToMultiByte(CP_UTF8, 0, wide.data(), len, nullptr, 0, nullptr, nullptr);
  if (n <= 0) return {};
  std::string out(static_cast<size_t>(n), '\0');
  WideCharToMultiByte(CP_UTF8, 0, wide.data(), len, out.data(), n, nullptr, nullptr);
  return out;
}
#endif

std::vector<std::string> commandLineUtf8(int argc, char** argv) {
#ifdef _WIN32
  int n = 0;
  if (LPWSTR* wargv = CommandLineToArgvW(GetCommandLineW(), &n)) {
    std::vector<std::string> out;
    out.reserve(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) out.push_back(utf8FromWide(wargv[i]));
    LocalFree(wargv);
    return out;
  }
#endif
  std::vector<std::string> out;
  for (int i = 0; i < argc; ++i) out.emplace_back(argv[i] ? argv[i] : "");
  return out;
}

bool readFileBytes(const fs::path& p, std::vector<unsigned char>& out, std::string* err) {
  std::ifstream f(p, std::ios::binary);
  if (!f) {
    if (err) *err = "não foi possível abrir o arquivo";
    return false;
  }
  f.seekg(0, std::ios::end);
  std::streamoff size = f.tellg();
  if (size < 0) {
    if (err) *err = "falha ao ler o tamanho do arquivo";
    return false;
  }
  f.seekg(0, std::ios::beg);
  out.resize(static_cast<size_t>(size));
  if (size > 0 && !f.read(reinterpret_cast<char*>(out.data()), size)) {
    if (err) *err = "falha de leitura";
    return false;
  }
  return true;
}

bool readFileText(const fs::path& p, std::string& out, std::string* err) {
  std::vector<unsigned char> bytes;
  if (!readFileBytes(p, bytes, err)) return false;
  out.assign(bytes.begin(), bytes.end());
  // strip UTF-8 BOM
  if (out.size() >= 3 && static_cast<unsigned char>(out[0]) == 0xEF &&
      static_cast<unsigned char>(out[1]) == 0xBB && static_cast<unsigned char>(out[2]) == 0xBF)
    out.erase(0, 3);
  return true;
}

bool writeFileBytes(const fs::path& p, const void* data, size_t size, std::string* err) {
  std::error_code ec;
  if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);
  std::ofstream f(p, std::ios::binary | std::ios::trunc);
  if (!f) {
    if (err) *err = "não foi possível criar o arquivo";
    return false;
  }
  f.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
  f.flush();
  if (!f) {
    if (err) *err = "falha de escrita (disco cheio?)";
    return false;
  }
  return true;
}

fs::path AppPaths::resolveSavesRelative(const std::string& stored) const {
  fs::path p = pathFromUtf8(stored);
  if (p.is_absolute()) return p;
  return saves / p;
}

std::string AppPaths::toSavesRelative(const fs::path& p) const {
  std::error_code ec;
  fs::path rel = fs::relative(p, saves, ec);
  if (ec || rel.empty()) rel = p;
  return pathToUtf8(rel.generic_u8string());
}

fs::path executableDirectory(const char* argv0) {
#ifdef _WIN32
  (void)argv0;
  std::wstring buf(32768, L'\0');
  DWORD n = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
  if (n > 0) {
    buf.resize(n);
    return fs::path(buf).parent_path();
  }
  return fs::current_path();
#else
  std::error_code ec;
  fs::path self = fs::read_symlink("/proc/self/exe", ec);
  if (!ec && !self.empty()) return self.parent_path();
  if (argv0 && *argv0) {
    fs::path a = fs::absolute(fs::path(argv0), ec);
    if (!ec) return a.parent_path();
  }
  return fs::current_path(ec);
#endif
}

bool isDirectoryWritable(const fs::path& dir) {
  std::error_code ec;
  fs::create_directories(dir, ec);
  if (ec) return false;
  std::random_device rd;
  fs::path probe = dir / (".write_test_" + std::to_string(rd()));
  {
    std::ofstream f(probe, std::ios::binary);
    if (!f) return false;
    f << "ok";
    if (!f) return false;
  }
  fs::remove(probe, ec);
  return true;
}

static bool looksLikeRoot(const fs::path& p) {
  std::error_code ec;
  return fs::exists(p / "data" / "universes" / "default" / "universe.json", ec);
}

static fs::path perUserDataDir() {
#ifdef _WIN32
  if (const wchar_t* appData = _wgetenv(L"APPDATA")) return fs::path(appData) / L"RealisticSandboxFootball27";
  return fs::current_path() / "saves";
#else
  if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg) return fs::path(xdg) / "rsf27";
  if (const char* home = std::getenv("HOME"); home && *home) return fs::path(home) / ".local" / "share" / "rsf27";
  return fs::current_path() / "saves";
#endif
}

std::optional<AppPaths> resolveAppPaths(const char* argv0, const std::optional<fs::path>& explicitRoot,
                                        const std::optional<fs::path>& explicitSaves, std::string* err) {
  std::vector<fs::path> candidates;
  std::error_code ec;
  if (explicitRoot) candidates.push_back(fs::absolute(*explicitRoot, ec));
  fs::path exeDir = executableDirectory(argv0);
  for (fs::path p = exeDir; !p.empty(); p = p.parent_path()) {
    candidates.push_back(p);
    if (p == p.parent_path() || candidates.size() > 6) break;
  }
  fs::path cwd = fs::current_path(ec);
  for (fs::path p = cwd; !p.empty(); p = p.parent_path()) {
    candidates.push_back(p);
    if (p == p.parent_path() || candidates.size() > 12) break;
  }
  for (const auto& c : candidates) {
    if (!looksLikeRoot(c)) continue;
    AppPaths paths;
    paths.root = fs::weakly_canonical(c, ec);
    if (ec) paths.root = c;
    if (explicitSaves) {
      paths.saves = fs::absolute(*explicitSaves, ec);
    } else if (isDirectoryWritable(paths.root / "saves")) {
      paths.saves = paths.root / "saves";
    } else {
      paths.saves = perUserDataDir();
    }
    fs::create_directories(paths.saves, ec);
    return paths;
  }
  if (err) *err = "Pasta de dados não encontrada (data/universes/default/universe.json). "
                  "Execute o jogo a partir da pasta onde ele foi extraído.";
  return std::nullopt;
}

}  // namespace rsf
