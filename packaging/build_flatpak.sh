#!/usr/bin/env bash
# Build the IRONWAVE Flatpak bundle reproducibly.
#
#   packaging/build_flatpak.sh
#
# Output:
#   dist/IRONWAVE-x86_64.flatpak
#
# Requirements: flatpak, flatpak-builder, and the org.kde.Platform//6.11 +
# org.kde.Sdk//6.11 runtime/SDK (auto-installed user-level from Flathub if
# missing). raylib 6.2 sources are vendored at packaging/vendor/raylib-6.2.tar.gz.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

APP_ID="io.github.ironwave.IRONWAVE"
RUNTIME="${RUNTIME:-org.kde.Platform}"
SDK="${SDK:-org.kde.Sdk}"
RUNTIME_VERSION="${RUNTIME_VERSION:-6.11}"
MANIFEST="packaging/flatpak/${APP_ID}.yml"
BUILD_DIR="packaging/flatpak/.builddir"
STATE_DIR="packaging/flatpak/.flatpak-builder"
REPO_DIR="packaging/flatpak/.repo"
DIST="$ROOT/dist"
OUT="$DIST/IRONWAVE-x86_64.flatpak"
RUNTIME_REPO="https://flathub.org/repo/flathub.flatpakrepo"

command -v flatpak >/dev/null || { echo "ERROR: flatpak not installed" >&2; exit 1; }
command -v flatpak-builder >/dev/null || { echo "ERROR: flatpak-builder not installed" >&2; exit 1; }

# --- 1. Ensure runtime + SDK are available --------------------------------
have_ref() {
    flatpak info "$1" >/dev/null 2>&1
}
if ! have_ref "${RUNTIME}//${RUNTIME_VERSION}" || ! have_ref "${SDK}//${RUNTIME_VERSION}"; then
    echo "==> Installing ${RUNTIME}//${RUNTIME_VERSION} and ${SDK}//${RUNTIME_VERSION} (user, from Flathub)"
    flatpak install --user -y --noninteractive flathub \
        "${RUNTIME}//${RUNTIME_VERSION}" "${SDK}//${RUNTIME_VERSION}"
fi
echo "==> Runtime: ${RUNTIME}//${RUNTIME_VERSION}   SDK: ${SDK}//${RUNTIME_VERSION}"

# --- 2. Build into a local repo -------------------------------------------
# raylib is vendored in the manifest (local archive path), so the build itself
# needs no network access.
rm -rf "$REPO_DIR"
mkdir -p "$REPO_DIR" "$DIST"
FLATPAK_BUILDER_OPTS=(
    --force-clean
    --repo="$REPO_DIR"
    --state-dir="$STATE_DIR"
    --user
)
# rofiles-fuse is optional; disable if unavailable so builds work in containers.
if ! command -v rofiles-fuse >/dev/null 2>&1; then
    FLATPAK_BUILDER_OPTS+=(--disable-rofiles-fuse)
fi
echo "==> Running flatpak-builder"
flatpak-builder "${FLATPAK_BUILDER_OPTS[@]}" "$BUILD_DIR" "$MANIFEST"

# --- 3. Export single-file bundle -----------------------------------------
echo "==> Exporting bundle to $OUT"
rm -f "$OUT"
flatpak build-bundle \
    --runtime-repo="$RUNTIME_REPO" \
    --arch=x86_64 \
    "$REPO_DIR" "$OUT" "$APP_ID"

echo "==> Flatpak bundle built:"
ls -la "$OUT"
sha256sum "$OUT"
