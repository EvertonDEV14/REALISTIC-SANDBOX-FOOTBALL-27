#pragma once
#include <string>

// Basic facts about the computer used by the automatic graphics
// recommendation and the diagnostics overlay. Implemented without raylib so
// platform headers (windows.h) never clash with raylib names.
namespace rsf::sysinfo {

int cpuThreads();          // logical processors (>= 1)
long long totalRamMB();    // 0 when unknown
std::string osName();      // "Windows", "Linux", "macOS", "Web"

}  // namespace rsf::sysinfo
