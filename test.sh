#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"

CXX="${CXX:-g++}"
FLAGS=(
  -std=c++20 -O2 -Isrc
  -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -DNOMINMAX -DWIN32_LEAN_AND_MEAN
)

if ! command -v "$CXX" >/dev/null 2>&1; then
  echo "[test] C++ compiler not found: $CXX" >&2
  exit 1
fi

mkdir -p build/tests

echo "[test] Building deterministic display-layout tests..."
"$CXX" "${FLAGS[@]}" tests/display_layout_test.cpp src/display_layout.cpp \
  -o build/tests/display_layout_test.exe
echo "[test] Running deterministic display-layout tests..."
./build/tests/display_layout_test.exe

if [[ "${ZANBAR_SKIP_LIVE_DISPLAY:-0}" == "1" ]]; then
  echo "[test] Live display test skipped (ZANBAR_SKIP_LIVE_DISPLAY=1)."
  exit 0
fi

echo "[test] Building ZanBar for the live display test..."
./build.sh

echo "[test] Building live display test..."
"$CXX" "${FLAGS[@]}" -municode tests/live_display_test.cpp src/display_layout.cpp \
  -o build/tests/live_display_test.exe -luser32 -lshcore -ladvapi32

echo "[test] Running live display test..."
./build/tests/live_display_test.exe dist/ZanBar.exe
