#include "imports/FileDialog.hpp"

#include <cctype>
#include <cstdio>
#include <cstdlib>

#include "core/Paths.hpp"
#include "core/Strings.hpp"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commdlg.h>
#include <objbase.h>
#endif

namespace rsf {

namespace {
#if defined(_WIN32)
std::wstring widen(const std::string& s) {
  if (s.empty()) return {};
  int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
  std::wstring w(static_cast<size_t>(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
  return w;
}
#elif !defined(__EMSCRIPTEN__)
bool commandExists(const char* name) {
  std::string cmd = std::string("command -v ") + name + " >/dev/null 2>&1";
  return std::system(cmd.c_str()) == 0;
}
// Runs a command and returns its first output line (without newline).
bool runCapture(const std::string& cmd, std::string& out) {
  FILE* p = popen(cmd.c_str(), "r");
  if (!p) return false;
  char buf[4096];
  out.clear();
  while (fgets(buf, sizeof(buf), p)) out += buf;
  int status = pclose(p);
  while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
  return status == 0 && !out.empty();
}
std::string shellQuote(const std::string& s) { return "'" + str::replaceAll(s, "'", "'\\''") + "'"; }
#endif
}  // namespace

FileDialog::~FileDialog() { join(); }

void FileDialog::join() {
  if (worker_.joinable()) worker_.join();
}

bool FileDialog::supported() {
#if defined(_WIN32)
  return true;
#elif defined(__EMSCRIPTEN__)
  return false;
#else
  static int cached = -1;
  if (cached < 0) cached = (commandExists("zenity") || commandExists("kdialog")) ? 1 : 0;
  return cached == 1;
#endif
}

bool FileDialog::open(const std::string& title, const Filter& filter, void* owner) {
  if (running_ || !supported()) return false;
  join();
  running_ = true;
  finished_ = false;
  result_.reset();
  error_.clear();
  worker_ = std::thread([this, title, filter, owner]() {
    std::optional<std::filesystem::path> picked;
    std::string error;
#if defined(_WIN32)
    HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    std::wstring patterns;
    for (size_t i = 0; i < filter.extensions.size(); ++i) {
      if (i) patterns += L";";
      patterns += L"*." + widen(filter.extensions[i]);
    }
    std::wstring filterStr = widen(filter.label);
    filterStr.push_back(L'\0');
    filterStr += patterns;
    filterStr.push_back(L'\0');
    filterStr.push_back(L'\0');
    std::wstring wtitle = widen(title);
    std::vector<wchar_t> buffer(32768, L'\0');
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = static_cast<HWND>(owner);
    ofn.lpstrFilter = filterStr.c_str();
    ofn.lpstrFile = buffer.data();
    ofn.nMaxFile = static_cast<DWORD>(buffer.size());
    ofn.lpstrTitle = wtitle.c_str();
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER | OFN_HIDEREADONLY;
    if (GetOpenFileNameW(&ofn)) {
      picked = std::filesystem::path(std::wstring(buffer.data()));
    } else if (DWORD code = CommDlgExtendedError(); code != 0) {
      error = "Falha ao abrir a janela de seleção (código " + std::to_string(code) + ").";
    }
    if (SUCCEEDED(co)) CoUninitialize();
#elif !defined(__EMSCRIPTEN__)
    (void)owner;
    std::string patterns;
    for (const auto& e : filter.extensions) patterns += " *." + e + " *." + str::lowerAscii(e) + "";
    std::string out, cmd;
    if (commandExists("zenity")) {
      std::string up;
      for (const auto& e : filter.extensions) {
        std::string u = e;
        for (auto& ch : u) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        up += " *." + e + " *." + u;
      }
      cmd = "zenity --file-selection --title=" + shellQuote(title) + " --file-filter=" + shellQuote(filter.label + " |" + up) +
            " 2>/dev/null";
    } else {
      cmd = "kdialog --getopenfilename . " + shellQuote(str::trim(patterns) + " |" + filter.label) + " --title " +
            shellQuote(title) + " 2>/dev/null";
    }
    if (runCapture(cmd, out)) picked = pathFromUtf8(out);
#else
    (void)owner;
    (void)title;
    (void)filter;
    error = "Seleção de arquivos indisponível nesta plataforma.";
#endif
    {
      std::lock_guard<std::mutex> lock(mutex_);
      result_ = picked;
      error_ = error;
    }
    finished_ = true;
    running_ = false;
  });
  return true;
}

bool FileDialog::poll(std::optional<std::filesystem::path>& result, std::string* error) {
  if (!finished_) return false;
  finished_ = false;
  join();
  std::lock_guard<std::mutex> lock(mutex_);
  result = result_;
  if (error) *error = error_;
  return true;
}

}  // namespace rsf
