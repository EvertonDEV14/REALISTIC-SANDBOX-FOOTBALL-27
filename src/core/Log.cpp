#include "core/Log.hpp"

#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <mutex>

#include "raylib.h"

namespace rsf::log {
namespace {
std::mutex gMutex;
std::ofstream gFile;
bool gOpen = false;

std::string vformat(const char* fmt, va_list args) {
  va_list copy;
  va_copy(copy, args);
  char stackBuf[512];
  int n = std::vsnprintf(stackBuf, sizeof(stackBuf), fmt, copy);
  va_end(copy);
  if (n < 0) return {};
  if (n < static_cast<int>(sizeof(stackBuf))) return std::string(stackBuf, static_cast<size_t>(n));
  std::string out(static_cast<size_t>(n) + 1, '\0');
  std::vsnprintf(out.data(), out.size(), fmt, args);
  out.resize(static_cast<size_t>(n));
  return out;
}

const char* levelName(Level l) {
  switch (l) {
    case Level::Debug: return "DEBUG";
    case Level::Info: return "INFO";
    case Level::Warning: return "AVISO";
    case Level::Error: return "ERRO";
  }
  return "?";
}

void raylibCallback(int logLevel, const char* text, va_list args) {
  Level l = Level::Info;
  if (logLevel <= LOG_DEBUG) l = Level::Debug;
  else if (logLevel == LOG_WARNING) l = Level::Warning;
  else if (logLevel >= LOG_ERROR) l = Level::Error;
  write(l, "[raylib] " + vformat(text, args));
}
}  // namespace

void init(const std::filesystem::path& logFile) {
  std::lock_guard<std::mutex> lock(gMutex);
  if (gOpen) return;
  std::error_code ec;
  std::filesystem::create_directories(logFile.parent_path(), ec);
  // Keep the previous session's log for diagnostics
  if (std::filesystem::exists(logFile, ec)) {
    std::filesystem::path prev = logFile;
    prev.replace_extension(".prev.log");
    std::filesystem::copy_file(logFile, prev, std::filesystem::copy_options::overwrite_existing, ec);
  }
  gFile.open(logFile, std::ios::out | std::ios::trunc);
  gOpen = gFile.is_open();
}

void shutdown() {
  std::lock_guard<std::mutex> lock(gMutex);
  if (gOpen) gFile.close();
  gOpen = false;
}

void write(Level level, const std::string& message) {
  std::lock_guard<std::mutex> lock(gMutex);
  std::time_t t = std::time(nullptr);
  char ts[32];
  std::strftime(ts, sizeof(ts), "%H:%M:%S", std::localtime(&t));
  std::string line = std::string(ts) + " [" + levelName(level) + "] " + message;
  if (level >= Level::Info) std::fprintf(level >= Level::Warning ? stderr : stdout, "%s\n", line.c_str());
  if (gOpen) {
    gFile << line << '\n';
    if (level >= Level::Warning) gFile.flush();
  }
}

std::string format(const char* fmt, ...) {
  va_list a;
  va_start(a, fmt);
  std::string s = vformat(fmt, a);
  va_end(a);
  return s;
}

#define RSF_LOG_IMPL(name, lvl)          \
  void name(const char* fmt, ...) {      \
    va_list a;                           \
    va_start(a, fmt);                    \
    std::string s = vformat(fmt, a);     \
    va_end(a);                           \
    write(lvl, s);                       \
  }
RSF_LOG_IMPL(debug, Level::Debug)
RSF_LOG_IMPL(info, Level::Info)
RSF_LOG_IMPL(warn, Level::Warning)
RSF_LOG_IMPL(error, Level::Error)
#undef RSF_LOG_IMPL

void hookRaylib() { SetTraceLogCallback(raylibCallback); }

}  // namespace rsf::log
