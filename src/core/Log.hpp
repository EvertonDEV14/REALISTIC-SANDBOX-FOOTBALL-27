#pragma once
#include <filesystem>
#include <string>

namespace rsf::log {

enum class Level { Debug, Info, Warning, Error };

// Opens the log file (saves/logs/rsf27.log). Safe to call more than once.
void init(const std::filesystem::path& logFile);
void shutdown();
void write(Level level, const std::string& message);

// printf-style helpers
std::string format(const char* fmt, ...);
void debug(const char* fmt, ...);
void info(const char* fmt, ...);
void warn(const char* fmt, ...);
void error(const char* fmt, ...);

// Routes raylib's TraceLog output into this logger.
void hookRaylib();

}  // namespace rsf::log
