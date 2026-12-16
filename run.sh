#!/usr/bin/env bash
# Launch IRONWAVE from the project root so relative assets are always found
# (the game also resolves assets relative to the executable as a fallback).
set -euo pipefail
DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$DIR"
if [ -x "./build/ironwave" ]; then
    exec ./build/ironwave "$@"
elif [ -x "./ironwave" ]; then
    exec ./ironwave "$@"
else
    echo "IRONWAVE binary not found. Build it first:" >&2
    echo "  gcc -std=c11 -O2 \$(pkg-config --cflags raylib) src/main.c -o build/ironwave \$(pkg-config --libs raylib) -lm" >&2
    exit 1
fi
