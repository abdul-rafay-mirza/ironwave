#!/usr/bin/env bash
# Build the IRONWAVE native Android APK (C + raylib 6.2 + NDK NativeActivity).
#
#   packaging/build_android_native.sh
#
# Output:
#   dist/IRONWAVE-android-native.apk
#   dist/IRONWAVE-android-native.apk.sha256
#
# Requirements (all preinstalled on GitHub-hosted ubuntu-latest / CI):
#   - Android SDK with build-tools (aapt2, zipalign, apksigner) and platform android-35
#   - Android NDK (r23+ LLVM toolchain; native_app_glue is vendored as a fallback)
#   - make, curl, tar, python3, sha256sum, keytool/java (JDK 17+)
#   - raylib 6.2 source tarball (packaging/vendor/... if present, otherwise downloaded
#     and SHA-256 verified). Set IRONWAVE_RAYLIB_TARBALL to reuse a local tarball.
#
# No Android SDK/NDK is downloaded by this script. In GitHub Actions the workflow
# .github/workflows/android-native.yml installs platform/build-tools via sdkmanager
# when missing, then runs this script.
#
# Signing: self-signed sideload key generated on first run under
# packaging/android-native/keystore/ (gitignored), or supply a persistent keystore
# via IRONWAVE_ANDROID_KEYSTORE_BASE64 / IRONWAVE_ANDROID_KEYSTORE_PASS /
# IRONWAVE_ANDROID_KEY_ALIAS (same secrets as the WebView Android workflow).
#
# ABIs: arm64-v8a (real phones) and x86_64 (CI emulator).
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

APP_DIR="$ROOT/packaging/android-native"
BUILD_DIR="$APP_DIR/.build"
DIST_DIR="$ROOT/dist"
OUT_APK="$DIST_DIR/IRONWAVE-android-native.apk"
OUT_SHA="$OUT_APK.sha256"

APP_ID="io.github.ironwave.native"
APP_LABEL="IRONWAVE"
MIN_SDK=24
TARGET_SDK=35
ANDROID_API="$MIN_SDK"
ABIS=("arm64-v8a" "x86_64")

RAYLIB_VERSION="6.2"
RAYLIB_SHA256="df7a13129b1bec9e73a6962efff170beba310ee6eab8f94cd000b7316b4db5ee"
RAYLIB_URL="https://github.com/raysan5/raylib/archive/refs/tags/${RAYLIB_VERSION}.tar.gz"

KEYSTORE_DIR="$APP_DIR/keystore"
KEYSTORE="$KEYSTORE_DIR/ironwave-sideload.keystore"
KEY_ALIAS="${IRONWAVE_ANDROID_KEY_ALIAS:-${IRONWAVE_KEY_ALIAS:-ironwave}}"
KEY_PASS="${IRONWAVE_ANDROID_KEYSTORE_PASS:-${IRONWAVE_KEYSTORE_PASS:-ironwave-sideload}}"

log() { echo "==> $*"; }
die() { echo "ERROR: $*" >&2; exit 1; }

for arg in "$@"; do
    case "$arg" in
        -h|--help)
            sed -n '2,35p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'
            exit 0
            ;;
        *)
            die "unknown argument: $arg (try --help)"
            ;;
    esac
done

for tool in make curl tar python3 sha256sum keytool java; do
    command -v "$tool" >/dev/null 2>&1 || die "'$tool' not found on PATH"
done

# --- 1. Locate an existing Android SDK (no downloads) ----------------------
SDK=""
SDK_CANDIDATES=()
[ -n "${ANDROID_HOME:-}" ] && SDK_CANDIDATES+=("$ANDROID_HOME")
[ -n "${ANDROID_SDK_ROOT:-}" ] && SDK_CANDIDATES+=("$ANDROID_SDK_ROOT")
SDK_CANDIDATES+=(
    "/usr/local/lib/android/sdk"
    "$HOME/Android/Sdk"
    "/opt/android-sdk"
    "/usr/lib/android-sdk"
    "/opt/android"
)
for cand in "${SDK_CANDIDATES[@]}"; do
    if [ -d "$cand/build-tools" ] && [ -d "$cand/platforms" ]; then
        SDK="$cand"
        break
    fi
done
[ -n "$SDK" ] || die "No Android SDK found (need build-tools + platforms). Set ANDROID_HOME/ANDROID_SDK_ROOT. This script does not download the SDK."
log "Android SDK: $SDK"

BUILD_TOOLS=""
while IFS= read -r d; do
    [ -n "$d" ] || continue
    if [ -x "$d/aapt2" ] && [ -x "$d/zipalign" ] && [ -x "$d/apksigner" ]; then
        BUILD_TOOLS="$d"
        break
    fi
done < <(find "$SDK/build-tools" -mindepth 1 -maxdepth 1 -type d 2>/dev/null | sort -V -r)
[ -n "$BUILD_TOOLS" ] || die "No usable build-tools in $SDK/build-tools (need aapt2, zipalign, apksigner)"
log "Build-tools: $(basename "$BUILD_TOOLS") ($BUILD_TOOLS)"

ANDROID_JAR=""
PLATFORM=""
for pref in 35 36 34; do
    if [ -f "$SDK/platforms/android-$pref/android.jar" ]; then
        ANDROID_JAR="$SDK/platforms/android-$pref/android.jar"
        PLATFORM="android-$pref"
        break
    fi
done
if [ -z "$ANDROID_JAR" ]; then
    while IFS= read -r d; do
        [ -n "$d" ] || continue
        if [ -f "$d/android.jar" ]; then
            ANDROID_JAR="$d/android.jar"
            PLATFORM="$(basename "$d")"
            break
        fi
    done < <(find "$SDK/platforms" -mindepth 1 -maxdepth 1 -type d 2>/dev/null | sort -V -r)
fi
[ -n "$ANDROID_JAR" ] || die "No Android platform (android.jar) found under $SDK/platforms; install e.g. platforms;android-35"
PLATFORM_API="${PLATFORM#android-}"
log "Platform: $PLATFORM ($ANDROID_JAR)"
if [ "$PLATFORM_API" -lt "$TARGET_SDK" ] 2>/dev/null; then
    die "Manifest targets SDK $TARGET_SDK but the newest platform is $PLATFORM; install platforms;android-$TARGET_SDK"
fi

# --- 2. Locate an existing Android NDK (no downloads) ----------------------
NDK=""
NDK_CANDIDATES=()
[ -n "${ANDROID_NDK:-}" ] && NDK_CANDIDATES+=("$ANDROID_NDK")
[ -n "${ANDROID_NDK_LATEST_HOME:-}" ] && NDK_CANDIDATES+=("$ANDROID_NDK_LATEST_HOME")
[ -n "${ANDROID_NDK_HOME:-}" ] && NDK_CANDIDATES+=("$ANDROID_NDK_HOME")
if [ -d "$SDK/ndk" ]; then
    while IFS= read -r d; do
        [ -n "$d" ] && NDK_CANDIDATES+=("$d")
    done < <(find "$SDK/ndk" -mindepth 1 -maxdepth 1 -type d 2>/dev/null | sort -V -r)
fi
for cand in "/usr/local/lib/android/sdk/ndk"/* "$HOME/Android/Sdk/ndk"/* /opt/android-ndk*; do
    [ -d "$cand" ] && NDK_CANDIDATES+=("$cand")
done
for cand in "${NDK_CANDIDATES[@]}"; do
    [ -n "$cand" ] || continue
    if [ -x "$cand/toolchains/llvm/prebuilt/linux-x86_64/bin/clang" ]; then
        NDK="$cand"
        break
    fi
done
[ -n "$NDK" ] || die "No Android NDK (LLVM toolchain) found. Set ANDROID_NDK or install one under \$ANDROID_HOME/ndk."
TOOLCHAIN="$NDK/toolchains/llvm/prebuilt/linux-x86_64"
log "Android NDK: $NDK"

# --- 3. Prepare build workspace + bundled android_native_app_glue ----------
rm -rf "$BUILD_DIR"
mkdir -p "$BUILD_DIR" "$DIST_DIR"

GLUE_SRC="$NDK/sources/android/native_app_glue"
if [ -f "$GLUE_SRC/android_native_app_glue.c" ] && [ -f "$GLUE_SRC/android_native_app_glue.h" ]; then
    log "Using NDK native_app_glue: $GLUE_SRC"
else
    GLUE_SRC="$APP_DIR/native_app_glue"
    log "NDK native_app_glue missing; using vendored AOSP glue: $GLUE_SRC"
fi
GLUE_DIR="$BUILD_DIR/native_app_glue"
mkdir -p "$GLUE_DIR"
cp "$GLUE_SRC/android_native_app_glue.c" "$GLUE_SRC/android_native_app_glue.h" "$GLUE_DIR/"
[ -f "$GLUE_DIR/android_native_app_glue.c" ] || die "android_native_app_glue.c not found"

# --- 4. Fetch raylib source tarball (SHA-256 verified) ---------------------
log "Preparing raylib $RAYLIB_VERSION source"
RAYLIB_TARBALL="$BUILD_DIR/raylib-${RAYLIB_VERSION}.tar.gz"
if [ -n "${IRONWAVE_RAYLIB_TARBALL:-}" ] && [ -f "$IRONWAVE_RAYLIB_TARBALL" ]; then
    cp "$IRONWAVE_RAYLIB_TARBALL" "$RAYLIB_TARBALL"
elif [ -f "$ROOT/packaging/vendor/raylib-${RAYLIB_VERSION}.tar.gz" ]; then
    cp "$ROOT/packaging/vendor/raylib-${RAYLIB_VERSION}.tar.gz" "$RAYLIB_TARBALL"
else
    curl -fsSL --retry 5 --retry-delay 5 -o "$RAYLIB_TARBALL" "$RAYLIB_URL" \
        || die "Failed to download raylib $RAYLIB_VERSION from $RAYLIB_URL"
fi
echo "${RAYLIB_SHA256}  ${RAYLIB_TARBALL}" | sha256sum -c - >/dev/null \
    || die "raylib tarball SHA-256 mismatch (expected ${RAYLIB_SHA256})"
tar xzf "$RAYLIB_TARBALL" -C "$BUILD_DIR"
RAYLIB_DIR="$BUILD_DIR/raylib-${RAYLIB_VERSION}"
[ -f "$RAYLIB_DIR/src/Makefile" ] || die "raylib source tree missing after extraction"
log "raylib source: $RAYLIB_DIR"

# --- 5. Stage APK assets under assets/assets/... ---------------------------
# raylib resolves project-relative paths like "assets/logo.png" through
# AAssetManager_open(assetManager, "assets/logo.png"), which maps to the APK
# entry assets/assets/logo.png. So the APK assets root contains an "assets/" dir.
ASSETS_ROOT="$BUILD_DIR/assets_root"
mkdir -p "$ASSETS_ROOT/assets/audio" "$ASSETS_ROOT/assets/sprites"
cp "$ROOT"/assets/audio/*.wav "$ASSETS_ROOT/assets/audio/"
cp "$ROOT"/assets/sprites/*.png "$ASSETS_ROOT/assets/sprites/"
for f in logo.png icon.png logo_emblem.png; do
    [ -f "$ROOT/assets/$f" ] || die "missing required asset assets/$f"
    cp "$ROOT/assets/$f" "$ASSETS_ROOT/assets/$f"
done
log "Staged $(find "$ASSETS_ROOT/assets" -type f | wc -l) asset files ($(du -sh "$ASSETS_ROOT/assets" | cut -f1))"

# --- 6. Build raylib + game shared library for each ABI --------------------
for abi in "${ABIS[@]}"; do
    case "$abi" in
        arm64-v8a)  ARCH="arm64";  TRIPLE="aarch64-linux-android" ;;
        x86_64)     ARCH="x86_64"; TRIPLE="x86_64-linux-android" ;;
        *) die "unsupported ABI $abi" ;;
    esac
    CC="$TOOLCHAIN/bin/${TRIPLE}${ANDROID_API}-clang"
    [ -x "$CC" ] || die "Compiler not found: $CC"
    log "Building raylib static lib ($abi, ANDROID_ARCH=$ARCH, API $ANDROID_API)"
    rm -f "$RAYLIB_DIR/src/"*.o "$RAYLIB_DIR/src/libraylib.a"
    make -C "$RAYLIB_DIR/src" -j"$(nproc)" \
        PLATFORM=PLATFORM_ANDROID \
        ANDROID_ARCH="$ARCH" \
        ANDROID_API_VERSION="$ANDROID_API" \
        ANDROID_NDK="$NDK" \
        NATIVE_APP_GLUE="$GLUE_DIR" \
        RAYLIB_LIBTYPE=STATIC \
        RAYLIB_BUILD_MODE=RELEASE \
        >"$BUILD_DIR/raylib-${abi}.log" 2>&1 \
        || { cat "$BUILD_DIR/raylib-${abi}.log" >&2; die "raylib build failed for $abi"; }
    [ -f "$RAYLIB_DIR/src/libraylib.a" ] || die "libraylib.a missing after build ($abi)"
    grep -E "warning:|error:" "$BUILD_DIR/raylib-${abi}.log" | head -n 20 || true

    log "Compiling src/main.c ($abi)"
    "$CC" -std=c11 -O2 -Wall -Wextra -Wno-unused-function \
        -DPLATFORM_ANDROID \
        -I"$RAYLIB_DIR/src" -I"$ROOT/src" -I"$GLUE_DIR" \
        -ffunction-sections -funwind-tables -fstack-protector-strong -fPIC \
        -c "$ROOT/src/main.c" -o "$BUILD_DIR/main-${abi}.o"

    log "Linking libironwave.so ($abi)"
    mkdir -p "$BUILD_DIR/lib/$abi"
    "$CC" -shared -o "$BUILD_DIR/lib/$abi/libironwave.so" \
        "$BUILD_DIR/main-${abi}.o" \
        "$RAYLIB_DIR/src/libraylib.a" \
        -Wl,-soname,libironwave.so \
        -Wl,--wrap=fopen \
        -u ANativeActivity_onCreate \
        -Wl,--exclude-libs,libatomic.a \
        -Wl,--build-id \
        -Wl,-z,noexecstack -Wl,-z,relro -Wl,-z,now \
        -llog -landroid -lEGL -lGLESv2 -lOpenSLES -lc -lm

    SO="$BUILD_DIR/lib/$abi/libironwave.so"
    [ -f "$SO" ] || die "libironwave.so missing for $abi"
    READELF="$TOOLCHAIN/bin/llvm-readelf"
    NM="$TOOLCHAIN/bin/llvm-nm"
    if [ -x "$READELF" ]; then
        "$READELF" -d "$SO" > "$BUILD_DIR/readelf-dyn-${abi}.txt"
        if grep -q 'TEXTREL' "$BUILD_DIR/readelf-dyn-${abi}.txt"; then
            die "libironwave.so ($abi) has TEXTREL relocations"
        fi
        "$READELF" -h "$SO" | grep -E 'Machine|Class' || true
        grep -E 'NEEDED|SONAME' "$BUILD_DIR/readelf-dyn-${abi}.txt" || true
    fi
    if [ -x "$NM" ]; then
        "$NM" -D "$SO" > "$BUILD_DIR/nm-dyn-${abi}.txt"
        grep -q 'ANativeActivity_onCreate' "$BUILD_DIR/nm-dyn-${abi}.txt" || die "ANativeActivity_onCreate missing from $abi .so"
        "$NM" "$SO" > "$BUILD_DIR/nm-all-${abi}.txt"
        grep -q '__wrap_fopen' "$BUILD_DIR/nm-all-${abi}.txt" || die "__wrap_fopen missing from $abi .so"
    fi
    log "Built $SO ($(stat -c %s "$SO") bytes)"
done

# --- 7. Launcher icons + resources -----------------------------------------
RES_BUILD="$BUILD_DIR/res"
mkdir -p "$RES_BUILD"
cp -R "$APP_DIR/res/." "$RES_BUILD/"
for d in "$ROOT"/packaging/android-native/res/mipmap-*; do
    [ -d "$d" ] || continue
    cp -R "$d" "$RES_BUILD/"
done
[ -f "$RES_BUILD/mipmap-xxxhdpi/ic_launcher.png" ] || die "launcher mipmap icons missing"

log "aapt2 compile"
"$BUILD_TOOLS/aapt2" compile --dir "$RES_BUILD" -o "$BUILD_DIR/res.zip"

log "aapt2 link"
"$BUILD_TOOLS/aapt2" link \
    -o "$BUILD_DIR/base.apk" \
    -I "$ANDROID_JAR" \
    --manifest "$APP_DIR/AndroidManifest.xml" \
    -A "$ASSETS_ROOT" \
    -R "$BUILD_DIR/res.zip" \
    --min-sdk-version "$MIN_SDK" \
    --target-sdk-version "$TARGET_SDK" \
    --version-code 1 \
    --version-name 1.0.0 \
    --auto-add-overlay

# --- 8. Package native libraries into the APK ------------------------------
log "Adding native libraries (arm64-v8a, x86_64)"
cp "$BUILD_DIR/base.apk" "$BUILD_DIR/unaligned.apk"
python3 - "$BUILD_DIR/unaligned.apk" "$BUILD_DIR/lib" <<'PY'
import os
import sys
import zipfile

apk, libroot = sys.argv[1], sys.argv[2]
with zipfile.ZipFile(apk, "a") as z:
    names = set(z.namelist())
    assert "classes.dex" not in names, "hasCode=false APK should not contain classes.dex"
    for abi in ("arm64-v8a", "x86_64"):
        rel = "lib/%s/libironwave.so" % abi
        path = os.path.join(libroot, abi, "libironwave.so")
        assert rel not in names, "duplicate entry " + rel
        zi = zipfile.ZipInfo.from_file(path, rel)
        zi.compress_type = zipfile.ZIP_STORED  # uncompressed; zipalign -p page-aligns .so
        zi.external_attr = 0o100644 << 16
        with open(path, "rb") as f:
            z.writestr(zi, f.read())
PY

# --- 9. Align + sign --------------------------------------------------------
log "zipalign"
"$BUILD_TOOLS/zipalign" -f -p 4 "$BUILD_DIR/unaligned.apk" "$BUILD_DIR/aligned.apk"

mkdir -p "$KEYSTORE_DIR"
if [ -n "${IRONWAVE_ANDROID_KEYSTORE_BASE64:-}" ]; then
    log "Decoding keystore from IRONWAVE_ANDROID_KEYSTORE_BASE64"
    printf '%s' "$IRONWAVE_ANDROID_KEYSTORE_BASE64" | tr -d '\r\n ' | base64 -d > "$KEYSTORE.tmp"
    chmod 600 "$KEYSTORE.tmp"
    mv -f "$KEYSTORE.tmp" "$KEYSTORE"
fi
if [ ! -f "$KEYSTORE" ]; then
    log "Generating self-signed sideload keystore: $KEYSTORE"
    rm -f "$KEYSTORE"
    keytool -genkeypair -noprompt \
        -keystore "$KEYSTORE" -storetype PKCS12 \
        -alias "$KEY_ALIAS" -keyalg RSA -keysize 4096 -validity 10000 \
        -storepass "$KEY_PASS" -keypass "$KEY_PASS" \
        -dname "CN=IRONWAVE Native Sideload, OU=IRONWAVE, O=IRONWAVE, L=Local, ST=Local, C=US" >/dev/null
    chmod 600 "$KEYSTORE"
fi

log "apksigner sign"
rm -f "$OUT_APK" "$OUT_SHA"
"$BUILD_TOOLS/apksigner" sign \
    --ks "$KEYSTORE" --ks-key-alias "$KEY_ALIAS" \
    --ks-pass "pass:$KEY_PASS" --key-pass "pass:$KEY_PASS" \
    --min-sdk-version "$MIN_SDK" \
    --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
    --out "$OUT_APK" "$BUILD_DIR/aligned.apk"

# --- 10. Verify + report ----------------------------------------------------
log "apksigner verify"
"$BUILD_TOOLS/apksigner" verify --verbose --print-certs "$OUT_APK"
log "zipalign check"
"$BUILD_TOOLS/zipalign" -c -p 4 "$OUT_APK"
"$BUILD_TOOLS/zipalign" -c 4 "$OUT_APK"

(cd "$DIST_DIR" && sha256sum "$(basename "$OUT_APK")" > "$(basename "$OUT_SHA")")
SIZE_BYTES="$(stat -c %s "$OUT_APK" 2>/dev/null || stat -f %z "$OUT_APK")"
SIZE_HUMAN="$(du -h "$OUT_APK" | cut -f1 | tr -d ' ')"
echo
echo "Built:  $OUT_APK"
echo "Size:   $SIZE_BYTES bytes ($SIZE_HUMAN)"
echo "SHA256: $(cut -d' ' -f1 "$OUT_SHA")"
echo "App:    $APP_ID  label=$APP_LABEL  versionName=1.0.0  versionCode=1  minSdk=$MIN_SDK  targetSdk=$TARGET_SDK"
echo "ABIs:   ${ABIS[*]}"
