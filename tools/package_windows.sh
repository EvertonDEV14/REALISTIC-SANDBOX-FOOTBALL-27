#!/usr/bin/env bash
# Builds the Windows x86_64 version with MinGW-w64 (cross-compilation from
# Linux) and creates the portable ZIP that players download.
#
#   tools/package_windows.sh                 # downloads raylib 5.5 with CMake
#   RAYLIB_SOURCE_DIR=/path/raylib tools/package_windows.sh
#
# Output: download/RSF27-Windows-x64.zip (override with OUT_DIR=...)
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="${BUILD_DIR:-$ROOT/build-win}"
OUT="${OUT_DIR:-$ROOT/download}"
NAME="REALISTIC SANDBOX FOOTBALL 27"

extra=()
if [ -n "${RAYLIB_SOURCE_DIR:-}" ]; then extra+=("-DRSF_RAYLIB_SOURCE_DIR=$RAYLIB_SOURCE_DIR"); fi

cmake -S "$ROOT" -B "$BUILD" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ROOT/cmake/mingw-w64-x86_64.cmake" \
  -DCMAKE_BUILD_TYPE=Release ${extra[@]+"${extra[@]}"}
cmake --build "$BUILD" -j"$(nproc 2>/dev/null || echo 4)"

STAGE_PARENT="$BUILD/package"
STAGE="$STAGE_PARENT/$NAME"
rm -rf "$STAGE_PARENT"
mkdir -p "$STAGE/saves"
cp "$BUILD/$NAME.exe" "$STAGE/"
x86_64-w64-mingw32-strip "$STAGE/$NAME.exe" 2>/dev/null || true
cp -r "$ROOT/assets" "$ROOT/data" "$ROOT/config" "$STAGE/"
rm -f "$STAGE/assets/icons/rsf27.rc.in"
cp "$ROOT/saves/README.md" "$STAGE/saves/README.md"
cp "$ROOT/README.md" "$ROOT/THIRD_PARTY_NOTICES.md" "$STAGE/"
cp "$ROOT/docs/LEIA-ME-WINDOWS.txt" "$STAGE/LEIA-ME.txt"
cp "$ROOT/docs/FACE_AI.md" "$STAGE/IA-FACIAL.md"

mkdir -p "$OUT"
ZIP="$OUT/RSF27-Windows-x64.zip"
rm -f "$ZIP"
(cd "$STAGE_PARENT" && cmake -E tar cf "$ZIP" --format=zip "$NAME")
echo "Pacote criado: $ZIP"
