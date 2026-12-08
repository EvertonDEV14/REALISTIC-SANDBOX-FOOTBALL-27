// REALISTIC SANDBOX FOOTBALL 27 - entry point.
#include <cstdio>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include "app/App.hpp"
#include "app/Tour.hpp"
#include "core/Paths.hpp"
#include "core/Version.hpp"
#include "raylib.h"

namespace {

void usage() {
  std::printf("%s %s\n\n", rsf::kGameName, rsf::kGameVersion);
  std::printf("Opções:\n");
  std::printf("  --root <pasta>             pasta com data/, assets/ e config/\n");
  std::printf("  --saves <pasta>            pasta dos dados do jogador (configurações, edições, carreiras)\n");
  std::printf("  --window <L>x<A>           tamanho da janela (ex.: 1280x720)\n");
  std::printf("  --screenshot-tour <pasta>  salva capturas das telas principais e sai\n");
  std::printf("  --version                  mostra a versão\n");
}

// Without data the game cannot run: show a readable message in a small window.
void showFatal(const std::string& message) {
  std::fprintf(stderr, "%s\n", message.c_str());
  SetTraceLogLevel(LOG_WARNING);
  InitWindow(900, 300, rsf::kGameName);
  if (!IsWindowReady()) return;
  SetTargetFPS(30);
  SetExitKey(KEY_ESCAPE);
  while (!WindowShouldClose()) {
    BeginDrawing();
    ClearBackground(Color{11, 18, 48, 255});
    DrawText("Nao foi possivel iniciar o jogo", 30, 30, 30, Color{225, 242, 92, 255});
    DrawText(message.c_str(), 30, 90, 18, RAYWHITE);
    DrawText("Pressione Esc para fechar.", 30, 250, 18, Color{150, 160, 190, 255});
    EndDrawing();
  }
  CloseWindow();
}

}  // namespace

int main(int argc, char** argv) {
  std::optional<std::filesystem::path> root, saves;
  rsf::AppOptions opts;
  const std::vector<std::string> args = rsf::commandLineUtf8(argc, argv);
  const int count = static_cast<int>(args.size());
  for (int i = 1; i < count; ++i) {
    const std::string& a = args[i];
    auto next = [&]() -> const char* { return i + 1 < count ? args[++i].c_str() : nullptr; };
    if (a == "--root") {
      if (const char* v = next()) root = rsf::pathFromUtf8(v);
    } else if (a == "--saves") {
      if (const char* v = next()) saves = rsf::pathFromUtf8(v);
    } else if (a == "--screenshot-tour") {
      if (const char* v = next()) opts.screenshotTour = rsf::pathFromUtf8(v);
    } else if (a == "--window") {
      if (const char* v = next()) {
        int w = 0, h = 0;
        if (std::sscanf(v, "%dx%d", &w, &h) == 2 && w >= 640 && h >= 360) {
          opts.forceWidth = w;
          opts.forceHeight = h;
        }
      }
    } else if (a == "--version") {
      std::printf("%s %s\n", rsf::kGameName, rsf::kGameVersion);
      return 0;
    } else if (a == "--help" || a == "-h") {
      usage();
      return 0;
    }
  }
  std::string err;
  auto paths = rsf::resolveAppPaths(argc > 0 ? argv[0] : nullptr, root, saves, &err);
  if (!paths) {
    showFatal("Dados do jogo nao encontrados: " + err);
    return 1;
  }
  rsf::App app(*paths, opts);
  if (opts.screenshotTour) app.setDriver(rsf::makeScreenshotTour(*opts.screenshotTour));
  return app.run();
}
