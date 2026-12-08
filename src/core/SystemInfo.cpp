#include "core/SystemInfo.hpp"

#include <thread>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__EMSCRIPTEN__)
#else
#include <unistd.h>
#endif

namespace rsf::sysinfo {

int cpuThreads() {
  unsigned n = std::thread::hardware_concurrency();
  return n == 0 ? 1 : static_cast<int>(n);
}

long long totalRamMB() {
#if defined(_WIN32)
  MEMORYSTATUSEX st{};
  st.dwLength = sizeof(st);
  if (GlobalMemoryStatusEx(&st)) return static_cast<long long>(st.ullTotalPhys / (1024ull * 1024ull));
  return 0;
#elif defined(__EMSCRIPTEN__)
  return 0;
#else
  long pages = sysconf(_SC_PHYS_PAGES);
  long size = sysconf(_SC_PAGE_SIZE);
  if (pages <= 0 || size <= 0) return 0;
  return static_cast<long long>(pages) * size / (1024ll * 1024ll);
#endif
}

std::string osName() {
#if defined(_WIN32)
  return "Windows";
#elif defined(__EMSCRIPTEN__)
  return "Web";
#elif defined(__APPLE__)
  return "macOS";
#else
  return "Linux";
#endif
}

}  // namespace rsf::sysinfo
