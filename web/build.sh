#!/usr/bin/env bash
# Build the WebAssembly port of IRONWAVE into web/build/.
# Usage: ./web/build.sh   (requires emcc on PATH; web/vendor has a prebuilt raylib web lib)
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"
command -v emcc >/dev/null || { echo "ERROR: emcc (Emscripten) not found on PATH" >&2; exit 1; }
[ -f web/vendor/libraylib.web.a ] || { echo "ERROR: missing web/vendor/libraylib.web.a" >&2; exit 1; }
mkdir -p web/build
cp -f assets/logo.png web/build/logo.png
cp -f assets/icon.png web/build/icon.png
cp -f web/touch.css web/build/touch.css
echo "==> emcc building web/build/index.html"
emcc -std=c11 -O2 -Wall -Wno-unused-function \
  -DPLATFORM_WEB -sUSE_GLFW=3 \
  -Iweb/vendor -Isrc \
  --shell-file web/shell.html \
  src/main.c web/vendor/libraylib.web.a \
  -o web/build/index.html \
  --preload-file assets@assets \
  -sALLOW_MEMORY_GROWTH=1 -sFORCE_FILESYSTEM=1 -sSTACK_SIZE=1048576
echo "==> Web build ready:"
ls -lh web/build/
