#!/usr/bin/env bash
# Build the IRONWAVE Android APK (offline fullscreen WebView app with the complete
# web build bundled inside assets/web and served from a loopback asset server).
#
#   packaging/build_android.sh [--skip-sdk]
#
# Output:
#   dist/IRONWAVE-android.apk
#   dist/IRONWAVE-android.apk.sha256
#
# The bundled web build is taken from web/build/ (built by ./web/build.sh with
# Emscripten). If web/build/index.html is missing and emcc is on PATH, the script
# runs ./web/build.sh automatically; otherwise build the web version first.
#
# Uses ONLY tools from an already-installed Android SDK (never downloads the SDK):
#   aapt2, d8, zipalign, apksigner   +   JDK javac, keytool, jar/python3
#
# SDK discovery order:
#   $ANDROID_HOME, $ANDROID_SDK_ROOT, /usr/local/lib/android/sdk (GitHub runners),
#   $HOME/Android/Sdk, /opt/android-sdk, /usr/lib/android-sdk
# Auto-selects the newest installed build-tools/* and prefers platforms/android-35,
# then android-34, then the newest platform present.
#
# Signing:
#   packaging/android/keystore/ironwave-sideload.keystore (self-signed sideload key,
#   gitignored, generated on first build). In CI you can supply a persistent keystore
#   via IRONWAVE_KEYSTORE_BASE64 (base64 of the .keystore file); password comes from
#   IRONWAVE_KEYSTORE_PASS (default: ironwave-sideload), alias from IRONWAVE_KEY_ALIAS
#   (default: ironwave).
#
# Launcher icons:
#   Regenerated from assets/icon.png with Pillow when `python3 -c "import PIL"` works;
#   otherwise the pre-generated PNGs committed under packaging/android/res/mipmap-* are
#   used. Run this script locally once to refresh the committed icons after changing
#   assets/icon.png.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

APP_DIR="$ROOT/packaging/android"
SRC_DIR="$APP_DIR/java"
RES_DIR="$APP_DIR/res"
MANIFEST="$APP_DIR/AndroidManifest.xml"
BUILD_DIR="$APP_DIR/.build"
DIST_DIR="$ROOT/dist"
OUT_APK="$DIST_DIR/IRONWAVE-android.apk"
OUT_SHA="$DIST_DIR/IRONWAVE-android.apk.sha256"
ICON_SRC="$ROOT/assets/icon.png"

APP_ID="io.github.ironwave.app"
KEYSTORE_DIR="$APP_DIR/keystore"
KEYSTORE="$KEYSTORE_DIR/ironwave-sideload.keystore"
KEY_ALIAS="${IRONWAVE_KEY_ALIAS:-ironwave}"
KEY_PASS="${IRONWAVE_KEYSTORE_PASS:-ironwave-sideload}"
MIN_SDK=24

for arg in "$@"; do
    case "$arg" in
        --skip-sdk) : ;;  # accepted for compatibility; the SDK is never downloaded anyway
        -h|--help)
            sed -n '2,32p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'
            exit 0
            ;;
        *)
            echo "ERROR: unknown argument: $arg (try --help)" >&2
            exit 2
            ;;
    esac
done

log() { echo "==> $*"; }
die() { echo "ERROR: $*" >&2; exit 1; }

for tool in javac keytool java python3; do
    command -v "$tool" >/dev/null 2>&1 || die "'$tool' not found on PATH (install a JDK 17+ and python3)"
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
if [ -z "$SDK" ]; then
    die "No Android SDK found. Set ANDROID_HOME/ANDROID_SDK_ROOT to an installed SDK (with build-tools and platforms). This script does NOT download the SDK - use .github/workflows/android.yml or install the SDK yourself."
fi
log "Android SDK: $SDK"

# Newest installed build-tools (version sort, descending) that has every tool we need.
BUILD_TOOLS=""
while IFS= read -r d; do
    [ -n "$d" ] || continue
    if [ -x "$d/aapt2" ] && [ -x "$d/d8" ] && [ -x "$d/zipalign" ] && [ -x "$d/apksigner" ]; then
        BUILD_TOOLS="$d"
        break
    fi
done < <(find "$SDK/build-tools" -mindepth 1 -maxdepth 1 -type d 2>/dev/null | sort -V -r)
[ -n "$BUILD_TOOLS" ] || die "No usable build-tools in $SDK/build-tools (need aapt2, d8, zipalign, apksigner)"
BUILD_TOOLS_VER="$(basename "$BUILD_TOOLS")"
log "Build-tools: $BUILD_TOOLS_VER ($BUILD_TOOLS)"

# Platform: prefer android-35, then android-34, then the newest platform with android.jar.
ANDROID_JAR=""
PLATFORM=""
for pref in 35 34; do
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
[ -n "$ANDROID_JAR" ] || die "No platform (android.jar) found under $SDK/platforms; install e.g. platforms;android-35"
PLATFORM_API="${PLATFORM#android-}"
log "Platform: $PLATFORM ($ANDROID_JAR)"
if [ "$PLATFORM_API" -lt 35 ] 2>/dev/null; then
    echo "WARNING: manifest targets SDK 35 but compiling against $PLATFORM; install platforms;android-35 for an exact match." >&2
fi

log "javac: $(javac -version 2>&1)"

# --- 2. Prepare build workspace --------------------------------------------
rm -rf "$BUILD_DIR"
mkdir -p "$BUILD_DIR/res" "$BUILD_DIR/gen" "$BUILD_DIR/classes" "$BUILD_DIR/dex" "$DIST_DIR"
cp -R "$RES_DIR"/. "$BUILD_DIR/res/"

# --- 3. Launcher icons (mipmap densities 48/72/96/144/192 + adaptive foreground)
if python3 -c "import PIL" >/dev/null 2>&1; then
    log "Generating launcher icons from assets/icon.png with Pillow"
    python3 - "$ICON_SRC" "$BUILD_DIR/res" <<'PY'
import os
import sys
from PIL import Image, ImageDraw

src, out = sys.argv[1], sys.argv[2]
im = Image.open(src).convert("RGBA")
densities = {"mdpi": 48, "hdpi": 72, "xhdpi": 96, "xxhdpi": 144, "xxxhdpi": 192}
for name, size in densities.items():
    d = os.path.join(out, "mipmap-" + name)
    os.makedirs(d, exist_ok=True)
    sq = im.resize((size, size), Image.LANCZOS)
    sq.save(os.path.join(d, "ic_launcher.png"), optimize=True)

    # Circular round icon
    rnd = sq.copy()
    mask = Image.new("L", (size * 4, size * 4), 0)
    ImageDraw.Draw(mask).ellipse((0, 0, size * 4 - 1, size * 4 - 1), fill=255)
    mask = mask.resize((size, size), Image.LANCZOS)
    rnd.putalpha(mask)
    rnd.save(os.path.join(d, "ic_launcher_round.png"), optimize=True)

    # Adaptive icon foreground: 108dp canvas, artwork inside the 66dp safe zone
    fg = int(round(size * 108 / 48))
    inner = int(round(fg * 0.60))
    canvas = Image.new("RGBA", (fg, fg), (0, 0, 0, 0))
    art = im.resize((inner, inner), Image.LANCZOS)
    pos = (fg - inner) // 2
    canvas.alpha_composite(art, (pos, pos))
    canvas.save(os.path.join(d, "ic_launcher_foreground.png"), optimize=True)
PY
else
    if [ ! -f "$BUILD_DIR/res/mipmap-xxxhdpi/ic_launcher.png" ]; then
        die "Pillow is unavailable and no pre-generated mipmaps exist under packaging/android/res/mipmap-*"
    fi
    log "Pillow unavailable - using pre-generated mipmaps committed under packaging/android/res"
fi

# --- 4. Signing keystore (self-signed sideload key; generated if missing) ---
mkdir -p "$KEYSTORE_DIR"
if [ -n "${IRONWAVE_KEYSTORE_BASE64:-}" ]; then
    log "Decoding keystore from IRONWAVE_KEYSTORE_BASE64"
    printf '%s' "$IRONWAVE_KEYSTORE_BASE64" | tr -d '\r\n ' | base64 -d > "$KEYSTORE.tmp"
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
        -dname "CN=IRONWAVE Sideload, OU=IRONWAVE, O=IRONWAVE, L=Local, ST=Local, C=US" >/dev/null
    chmod 600 "$KEYSTORE"
fi

# --- 4b. Stage the bundled web build into APK assets -----------------------
APP_ASSETS="$APP_DIR/assets"
WEB_STAGE="$APP_ASSETS/web"
if [ ! -f "$ROOT/web/build/index.html" ] || [ ! -f "$ROOT/web/build/index.wasm" ] || [ ! -f "$ROOT/web/build/index.data" ]; then
    if command -v emcc >/dev/null 2>&1; then
        log "web/build missing — running web/build.sh"
        "$ROOT/web/build.sh"
    else
        die "Missing web/build/index.{html,js,wasm,data}. Run ./web/build.sh (Emscripten) before building the APK."
    fi
fi
log "Staging bundled web build into APK assets/web"
rm -rf "$WEB_STAGE"
mkdir -p "$WEB_STAGE"
cp -R "$ROOT/web/build/." "$WEB_STAGE/"
# touch.css is linked by index.html; make sure it is present even if the build output predates it.
[ -f "$WEB_STAGE/touch.css" ] || cp "$ROOT/web/touch.css" "$WEB_STAGE/touch.css"
[ -f "$WEB_STAGE/index.html" ] || die "web/build/index.html missing after staging"
du -sh "$WEB_STAGE"

# --- 5. Compile + link resources -------------------------------------------
log "aapt2 compile"
"$BUILD_TOOLS/aapt2" compile --dir "$BUILD_DIR/res" -o "$BUILD_DIR/res.zip"

log "aapt2 link"
"$BUILD_TOOLS/aapt2" link \
    -o "$BUILD_DIR/base.apk" \
    -I "$ANDROID_JAR" \
    --manifest "$MANIFEST" \
    -A "$APP_ASSETS" \
    -R "$BUILD_DIR/res.zip" \
    --java "$BUILD_DIR/gen" \
    --min-sdk-version "$MIN_SDK" \
    --target-sdk-version 35 \
    --version-code 1 \
    --version-name 1.0.0 \
    --auto-add-overlay

# --- 6. Compile Java + dex --------------------------------------------------
log "javac"
mapfile -t JAVA_SOURCES < <(find "$SRC_DIR/java" "$BUILD_DIR/gen" -name '*.java' -print | sort)
[ "${#JAVA_SOURCES[@]}" -gt 0 ] || die "No Java sources found"
javac --release 11 -encoding UTF-8 -Xlint:-options \
    -cp "$ANDROID_JAR" -d "$BUILD_DIR/classes" "${JAVA_SOURCES[@]}"

mapfile -t CLASS_FILES < <(find "$BUILD_DIR/classes" -name '*.class' -print | sort)
log "d8 (${#CLASS_FILES[@]} class files)"
"$BUILD_TOOLS/d8" --release --min-api "$MIN_SDK" --lib "$ANDROID_JAR" \
    --output "$BUILD_DIR/dex" "${CLASS_FILES[@]}"
[ -f "$BUILD_DIR/dex/classes.dex" ] || die "d8 did not produce classes.dex"

# --- 7. Package, align, sign ------------------------------------------------
log "Packaging classes.dex"
cp "$BUILD_DIR/base.apk" "$BUILD_DIR/unaligned.apk"
python3 - "$BUILD_DIR/unaligned.apk" "$BUILD_DIR/dex/classes.dex" <<'PY'
import sys
import zipfile

apk, dex = sys.argv[1], sys.argv[2]
with zipfile.ZipFile(apk, "a", compression=zipfile.ZIP_DEFLATED) as z:
    names = set(z.namelist())
    assert "classes.dex" not in names, "base.apk already contains classes.dex"
    z.write(dex, "classes.dex")
PY

log "zipalign"
"$BUILD_TOOLS/zipalign" -f -p 4 "$BUILD_DIR/unaligned.apk" "$BUILD_DIR/aligned.apk"

log "apksigner sign"
rm -f "$OUT_APK" "$OUT_SHA"
"$BUILD_TOOLS/apksigner" sign \
    --ks "$KEYSTORE" --ks-key-alias "$KEY_ALIAS" \
    --ks-pass "pass:$KEY_PASS" --key-pass "pass:$KEY_PASS" \
    --min-sdk-version "$MIN_SDK" \
    --v1-signing-enabled true --v2-signing-enabled true --v3-signing-enabled true \
    --out "$OUT_APK" "$BUILD_DIR/aligned.apk"

# --- 8. Verify + report ------------------------------------------------------
log "apksigner verify"
"$BUILD_TOOLS/apksigner" verify --verbose --print-certs "$OUT_APK"
log "zipalign check"
"$BUILD_TOOLS/zipalign" -c 4 "$OUT_APK"

(cd "$DIST_DIR" && sha256sum "$(basename "$OUT_APK")" > "$(basename "$OUT_SHA")")
SIZE_BYTES="$(stat -c %s "$OUT_APK" 2>/dev/null || stat -f %z "$OUT_APK")"
SIZE_HUMAN="$(du -h "$OUT_APK" | cut -f1 | tr -d ' ')"
echo
echo "Built:  $OUT_APK"
echo "Size:   $SIZE_BYTES bytes ($SIZE_HUMAN)"
echo "SHA256: $(cut -d' ' -f1 "$OUT_SHA")"
echo "App:    $APP_ID  versionName=1.0.0  versionCode=1  minSdk=$MIN_SDK  targetSdk=35"
