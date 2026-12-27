#include <chrono>
#include <cstdio>
#include <cstring>
#include <random>

#include "TestFramework.hpp"
#include "core/Log.hpp"
#include "core/Paths.hpp"
#include "raylib.h"
#include "render/Figure.hpp"
#include "render/Motion.hpp"

namespace rsftest {
std::filesystem::path tempDir(const std::string& name) {
  static std::random_device rd;
  auto dir = std::filesystem::temp_directory_path() / ("rsf27-test-" + name + "-" + std::to_string(rd()));
  std::filesystem::remove_all(dir);
  std::filesystem::create_directories(dir);
  return dir;
}
}  // namespace rsftest

// rsf_tests [--root <pasta>] [--parte k/n] [--tempos] [trecho do nome]
//   --parte k/n  only the k-th of every n tests (1..n): the whole suite in n
//                processes at once
//   --tempos     how long each test took
int main(int argc, char** argv) {
  const std::vector<std::string> args = rsf::commandLineUtf8(argc, argv);
  const char* filter = nullptr;
  int part = 1, parts = 1, matching = 0;
  bool times = false;
  for (size_t i = 1; i < args.size(); ++i) {
    if (args[i] == "--root" && i + 1 < args.size()) {
      rsftest::root() = rsf::pathFromUtf8(args[++i]);
    } else if (args[i] == "--parte" && i + 1 < args.size()) {
      if (std::sscanf(args[++i].c_str(), "%d/%d", &part, &parts) != 2 || parts < 1 || part < 1 || part > parts) {
        std::printf("--parte espera k/n, com k de 1 a n (recebido: %s)\n", args[i].c_str());
        return 2;
      }
    } else if (args[i] == "--tempos") {
      times = true;
    } else {
      filter = args[i].c_str();
    }
  }
  SetTraceLogLevel(LOG_WARNING);
  rsf::render::figure::setAssetFolder(rsf::pathToUtf8(rsftest::root() / "assets" / "models"));
  rsf::render::motion::setAssetFolder(rsf::pathToUtf8(rsftest::root() / "assets" / "models"));
  int failedCases = 0, ran = 0;
  for (const auto& t : rsftest::registry()) {
    if (filter && !std::strstr(t.name, filter)) continue;
    if (matching++ % parts != part - 1) continue;
    ++ran;
    int before = rsftest::failures();
    const auto began = std::chrono::steady_clock::now();
    std::printf("[ TESTE ] %s\n", t.name);
    try {
      t.fn();
    } catch (const rsftest::Failure& f) {
      std::printf("    ABORTADO: %s\n", f.message.c_str());
    } catch (const std::exception& e) {
      ++rsftest::failures();
      std::printf("    EXCEÇÃO: %s\n", e.what());
    }
    if (times) std::printf("    [%.1f s]\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count());
    if (rsftest::failures() != before) ++failedCases;
  }
  std::printf("\n%d testes, %d verificações, %d falhas em %d testes\n", ran, rsftest::checks(), rsftest::failures(),
              failedCases);
  return rsftest::failures() == 0 ? 0 : 1;
}
