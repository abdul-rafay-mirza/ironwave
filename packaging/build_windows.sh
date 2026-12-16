#!/usr/bin/env bash
# Cross-build IRONWAVE for Windows x86_64 (MinGW-w64) and package the ZIP.
#
#   packaging/build_windows.sh
#
# Outputs:
#   dist/IRONWAVE-windows-x86_64.zip          (IRONWAVE/IRONWAVE.exe + assets + README.txt)
#   dist/windows-debug/IRONWAVE-console.exe   (console-subsystem build for logs/Wine testing)
#
# Requirements: x86_64-w64-mingw32-gcc, x86_64-w64-mingw32-ar,
#               x86_64-w64-mingw32-windres, make, cmake (fallback), python3.
# raylib 6.2 sources are vendored at packaging/vendor/raylib-6.2.tar.gz.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

RAYLIB_TAG="6.2"
RAYLIB_TGZ="$ROOT/packaging/vendor/raylib-${RAYLIB_TAG}.tar.gz"
RAYLIB_SHA256="df7a13129b1bec9e73a6962efff170beba310ee6eab8f94cd000b7316b4db5ee"
RAYLIB_URL="https://github.com/raysan5/raylib/archive/refs/tags/${RAYLIB_TAG}.tar.gz"

BUILD="$ROOT/packaging/windows/.build"
RAYLIB_SRC="$BUILD/raylib-${RAYLIB_TAG}"
DIST="$ROOT/dist"
PKG="$BUILD/pkg/IRONWAVE"

CC="${CC_WIN:-x86_64-w64-mingw32-gcc}"
AR="${AR_WIN:-x86_64-w64-mingw32-ar}"
RANLIB="${RANLIB_WIN:-x86_64-w64-mingw32-ranlib}"
WINDRES="${WINDRES_WIN:-x86_64-w64-mingw32-windres}"
OBJDUMP="${OBJDUMP_WIN:-x86_64-w64-mingw32-objdump}"
JOBS="$(nproc 2>/dev/null || echo 4)"

for tool in "$CC" "$AR" "$RANLIB" "$WINDRES" "$OBJDUMP"; do
    command -v "$tool" >/dev/null || { echo "ERROR: missing tool $tool" >&2; exit 1; }
done

# --- 1. Fetch / verify raylib source tarball --------------------------------
if [ ! -f "$RAYLIB_TGZ" ]; then
    echo "==> Downloading raylib ${RAYLIB_TAG} source"
    mkdir -p "$(dirname "$RAYLIB_TGZ")"
    curl -fSL --retry 3 -o "$RAYLIB_TGZ.part" "$RAYLIB_URL"
    mv "$RAYLIB_TGZ.part" "$RAYLIB_TGZ"
fi
echo "${RAYLIB_SHA256}  ${RAYLIB_TGZ}" | sha256sum -c - >/dev/null

# --- 2. Build raylib static library for Windows x86_64 ----------------------
mkdir -p "$BUILD"
rm -rf "$RAYLIB_SRC" "$BUILD/raylib-win-src"
if [ ! -f "$RAYLIB_SRC/src/libraylib.a" ]; then
    echo "==> Extracting raylib ${RAYLIB_TAG}"
    tar xzf "$RAYLIB_TGZ" -C "$BUILD"
    echo "==> Cross-compiling raylib static library (MinGW-w64)"
    # raylib's src/Makefile supports cross builds via OS=Windows_NT + toolchain vars.
    make -C "$RAYLIB_SRC/src" -j"$JOBS" \
        PLATFORM=PLATFORM_DESKTOP \
        RAYLIB_LIBTYPE=STATIC \
        RAYLIB_BUILD_MODE=RELEASE \
        OS=Windows_NT \
        CC="$CC" AR="$AR" RANLIB="$RANLIB" \
        CUSTOM_CFLAGS="-O2 -Wall" \
        >"$BUILD/raylib-build.log" 2>&1 || {
            echo "raylib make build failed; retrying with CMake toolchain" >&2
            tail -30 "$BUILD/raylib-build.log" >&2
            cat > "$BUILD/mingw-toolchain.cmake" <<EOF
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_C_COMPILER $CC)
set(CMAKE_AR $AR CACHE FILEPATH "" FORCE)
set(CMAKE_RANLIB $RANLIB CACHE FILEPATH "" FORCE)
set(CMAKE_RC_COMPILER $WINDRES)
set(CMAKE_FIND_ROOT_PATH /usr/x86_64-w64-mingw32)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
EOF
            rm -rf "$BUILD/raylib-cmake"
            cmake -S "$RAYLIB_SRC" -B "$BUILD/raylib-cmake" \
                -DCMAKE_TOOLCHAIN_FILE="$BUILD/mingw-toolchain.cmake" \
                -DCMAKE_BUILD_TYPE=Release \
                -DBUILD_EXAMPLES=OFF -DBUILD_SHARED_LIBS=OFF \
                -DCMAKE_INSTALL_PREFIX="$BUILD/raylib-win"
            cmake --build "$BUILD/raylib-cmake" -j"$JOBS"
            cmake --install "$BUILD/raylib-cmake"
        }
fi
RAYLIB_LIB="$RAYLIB_SRC/src/libraylib.a"
RAYLIB_INC="$RAYLIB_SRC/src"
if [ ! -f "$RAYLIB_LIB" ]; then
    # Fallback layout from cmake install
    RAYLIB_LIB="$BUILD/raylib-win/lib/libraylib.a"
    RAYLIB_INC="$BUILD/raylib-win/include"
fi
[ -f "$RAYLIB_LIB" ] || { echo "ERROR: libraylib.a was not produced" >&2; exit 1; }
echo "==> raylib static lib: $RAYLIB_LIB ($(stat -c%s "$RAYLIB_LIB") bytes)"

# --- 3. Compile resources (icon + manifest + version info) ------------------
echo "==> Compiling Windows resources"
( cd "$ROOT/packaging/windows" && "$WINDRES" -O coff -o "$BUILD/ironwave.res" ironwave.rc )

# The vendored raylib Makefile puts the lib in src/; CMake fallback uses lib/.
LIBDIR="$(dirname "$RAYLIB_LIB")"

CFLAGS_COMMON=(-std=c11 -O2 -Wall -Wextra -Wno-unused-function
               -Isrc -I"$RAYLIB_INC" -I"$RAYLIB_INC/external")
# raylib.h/raymath.h are in src/ (or include/), font.h is in src/.
RAYLIB_LIBS=(-L"$LIBDIR" -lraylib -lopengl32 -lgdi32 -lwinmm -luser32 -lshell32 -lole32
             -static -static-libgcc)

# --- 4. Build GUI executable ------------------------------------------------
echo "==> Compiling IRONWAVE.exe (GUI subsystem, static runtime)"
"$CC" "${CFLAGS_COMMON[@]}" -mwindows src/main.c "$BUILD/ironwave.res" \
    -o "$BUILD/IRONWAVE.exe" "${RAYLIB_LIBS[@]}"

# --- 5. Build console debug executable (for logs under Wine/CI) -------------
echo "==> Compiling IRONWAVE-console.exe (console subsystem, logging)"
mkdir -p "$DIST/windows-debug"
"$CC" "${CFLAGS_COMMON[@]}" src/main.c "$BUILD/ironwave.res" \
    -o "$DIST/windows-debug/IRONWAVE-console.exe" "${RAYLIB_LIBS[@]}"

# --- 6. Sanity check imports -------------------------------------------------
echo "==> Checking DLL imports of IRONWAVE.exe"
"$OBJDUMP" -p "$BUILD/IRONWAVE.exe" > "$BUILD/objdump.txt"
awk '/DLL Name:/{print $3}' "$BUILD/objdump.txt" | sort -u > "$BUILD/imports.txt"
cat "$BUILD/imports.txt"
if grep -qiE 'libgcc|libwinpthread|libstdc\+\+|raylib\.dll' "$BUILD/imports.txt"; then
    echo "ERROR: IRONWAVE.exe depends on non-system MinGW DLLs" >&2; exit 1
fi
if grep -qiE '^lib' "$BUILD/imports.txt"; then
    echo "ERROR: IRONWAVE.exe has unexpected non-Windows DLL imports" >&2; exit 1
fi
if ! grep -q 'Subsystem[[:space:]]*00000002' "$BUILD/objdump.txt"; then
    echo "ERROR: IRONWAVE.exe is not a GUI-subsystem binary" >&2; exit 1
fi

# --- 7. Stage package folder ------------------------------------------------
echo "==> Staging package"
rm -rf "$PKG"
mkdir -p "$PKG/assets"
install -m 755 "$BUILD/IRONWAVE.exe" "$PKG/IRONWAVE.exe"
install -m 644 "$ROOT/packaging/windows/README.txt" "$PKG/README.txt"
if [ -f "$ROOT/LICENSE" ]; then
    install -m 644 "$ROOT/LICENSE" "$PKG/LICENSE.txt"
fi
cp -r "$ROOT/assets/." "$PKG/assets/"
# Drop generator manifests from the shipped assets (not needed at runtime).
rm -f "$PKG/assets/audio/manifest.txt" "$PKG/assets/sprites/manifest.txt"
find "$PKG" -name '.DS_Store' -delete

# --- 8. Create deterministic ZIP --------------------------------------------
echo "==> Creating dist/IRONWAVE-windows-x86_64.zip"
mkdir -p "$DIST"
python3 - "$BUILD/pkg" "$DIST/IRONWAVE-windows-x86_64.zip" <<'PYEOF'
import os, sys, zipfile

src_root, out_zip = sys.argv[1], sys.argv[2]
FIXED_TIME = (2026, 12, 16, 0, 0, 0)
entries = []
for dirpath, dirnames, filenames in os.walk(src_root):
    dirnames.sort()
    for fn in sorted(filenames):
        full = os.path.join(dirpath, fn)
        arc = os.path.relpath(full, src_root).replace(os.sep, "/")
        entries.append((arc, full))
entries.sort()
with zipfile.ZipFile(out_zip, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as zf:
    for arc, full in entries:
        zi = zipfile.ZipInfo(arc, date_time=FIXED_TIME)
        zi.compress_type = zipfile.ZIP_DEFLATED
        mode = 0o755 if arc.endswith(".exe") else 0o644
        zi.external_attr = (0o100000 | mode) << 16
        zi.create_system = 3
        with open(full, "rb") as f:
            zf.writestr(zi, f.read(), compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)
print(f"wrote {out_zip} with {len(entries)} files")
PYEOF

# --- 9. Verify zip structure -------------------------------------------------
python3 - "$DIST/IRONWAVE-windows-x86_64.zip" <<'PYEOF'
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
names = set(z.namelist())
required = [
    "IRONWAVE/IRONWAVE.exe",
    "IRONWAVE/README.txt",
    "IRONWAVE/assets/icon.png",
    "IRONWAVE/assets/logo.png",
    "IRONWAVE/assets/sprites/player.png",
    "IRONWAVE/assets/audio/music_menu.wav",
]
for r in required:
    assert r in names, f"missing {r} in zip"
wavs = [n for n in names if n.startswith("IRONWAVE/assets/audio/") and n.endswith(".wav")]
pngs = [n for n in names if n.startswith("IRONWAVE/assets/sprites/") and n.endswith(".png")]
assert len(wavs) == 26, f"expected 26 wavs, found {len(wavs)}"
assert len(pngs) == 15, f"expected 15 sprite pngs, found {len(pngs)}"
assert z.testzip() is None, "zip CRC error"
print(f"zip sanity OK: {len(wavs)} wavs, {len(pngs)} sprites, {len(names)} entries")
PYEOF

echo "==> Windows build complete:"
ls -la "$DIST/IRONWAVE-windows-x86_64.zip" "$DIST/windows-debug/IRONWAVE-console.exe"
sha256sum "$DIST/IRONWAVE-windows-x86_64.zip"
