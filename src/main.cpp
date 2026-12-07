// Temporary entry point (replaced by the application shell).
#include "core/Version.hpp"
#include "raylib.h"

int main() {
  InitWindow(1280, 720, rsf::kGameName);
  SetTargetFPS(60);
  while (!WindowShouldClose()) {
    BeginDrawing();
    ClearBackground(BLACK);
    EndDrawing();
  }
  CloseWindow();
  return 0;
}
