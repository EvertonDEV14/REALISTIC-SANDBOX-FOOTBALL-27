#include <cstring>
#include <random>

#include "TestFramework.hpp"
#include "core/Log.hpp"
#include "raylib.h"

namespace rsftest {
std::filesystem::path tempDir(const std::string& name) {
  static std::random_device rd;
  auto dir = std::filesystem::temp_directory_path() / ("rsf27-test-" + name + "-" + std::to_string(rd()));
  std::filesystem::remove_all(dir);
  std::filesystem::create_directories(dir);
  return dir;
}
}  // namespace rsftest

int main(int argc, char** argv) {
  const char* filter = nullptr;
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--root") == 0 && i + 1 < argc) rsftest::root() = argv[++i];
    else filter = argv[i];
  }
  SetTraceLogLevel(LOG_WARNING);
  int failedCases = 0, ran = 0;
  for (const auto& t : rsftest::registry()) {
    if (filter && !std::strstr(t.name, filter)) continue;
    ++ran;
    int before = rsftest::failures();
    std::printf("[ TESTE ] %s\n", t.name);
    try {
      t.fn();
    } catch (const rsftest::Failure& f) {
      std::printf("    ABORTADO: %s\n", f.message.c_str());
    } catch (const std::exception& e) {
      ++rsftest::failures();
      std::printf("    EXCEÇÃO: %s\n", e.what());
    }
    if (rsftest::failures() != before) ++failedCases;
  }
  std::printf("\n%d testes, %d verificações, %d falhas em %d testes\n", ran, rsftest::checks(), rsftest::failures(),
              failedCases);
  return rsftest::failures() == 0 ? 0 : 1;
}
