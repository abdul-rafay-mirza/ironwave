#!/usr/bin/env bash
# Build the IRONWAVE Arch Linux package (.pkg.tar.zst) reproducibly.
#
#   packaging/build_arch.sh
#
# Output:
#   dist/ironwave-1.0.0-1-x86_64.pkg.tar.zst
#
# Requirements: makepkg (pacman), base-devel (gcc, make, binutils), bsdtar,
# python3. raylib 6.2 is built statically from packaging/vendor/raylib-6.2.tar.gz,
# so the package does NOT depend on the host's system raylib.
# makepkg is run in a temporary directory outside the repo; nothing is installed
# system-wide.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

PKGNAME=ironwave
PKGVER=1.0.0
PKGREL=1
ARCH=x86_64
RAYLIB_TGZ="$ROOT/packaging/vendor/raylib-6.2.tar.gz"
PKGBUILD_SRC="$ROOT/packaging/arch/PKGBUILD"
DESKTOP_SRC="$ROOT/packaging/arch/ironwave.desktop"
DIST="$ROOT/dist"
OUT_NAME="${PKGNAME}-${PKGVER}-${PKGREL}-${ARCH}.pkg.tar.zst"

command -v makepkg >/dev/null || { echo "ERROR: makepkg not found (pacman)" >&2; exit 1; }
[ -f "$RAYLIB_TGZ" ] || { echo "ERROR: missing $RAYLIB_TGZ" >&2; exit 1; }
[ -f "$ROOT/src/main.c" ] || { echo "ERROR: missing game source $ROOT/src/main.c" >&2; exit 1; }

WORK="$(mktemp -d /tmp/ironwave-arch-build.XXXXXX)"
trap 'rm -rf "$WORK"' EXIT

# --- 1. Create a deterministic source tarball from the current repo --------
SRC_TGZ="$WORK/ironwave-${PKGVER}.tar.gz"
echo "==> Creating source snapshot $SRC_TGZ"
python3 - "$ROOT" "$SRC_TGZ" "$PKGVER" <<'PYEOF'
import gzip, io, os, sys, tarfile

root, out_path, pkgver = sys.argv[1], sys.argv[2], sys.argv[3]
prefix = f"ironwave-{pkgver}"
FIXED_MTIME = 1765843200  # 2026-12-16 00:00:00 UTC

# Files/directories included in the source snapshot.
files = []
for rel in ("src/main.c", "src/font.h", "README.md", "LICENSE",
            "THIRD_PARTY_NOTICES.md"):
    p = os.path.join(root, rel)
    if os.path.isfile(p):
        files.append((rel, p))
# assets/ (audio, sprites, icons, logos)
for dirpath, dirnames, filenames in os.walk(os.path.join(root, "assets")):
    dirnames.sort()
    for fn in sorted(filenames):
        full = os.path.join(dirpath, fn)
        rel = os.path.relpath(full, root).replace(os.sep, "/")
        files.append((rel, full))
# desktop file for the Arch package
files.append(("packaging/arch/ironwave.desktop",
              os.path.join(root, "packaging/arch/ironwave.desktop")))
files.sort()

raw = io.BytesIO()
with tarfile.open(fileobj=raw, mode="w", format=tarfile.USTAR_FORMAT) as tf:
    seen_dirs = set()
    def add_dir(name):
        parts = name.split("/")
        for i in range(1, len(parts) + 1):
            d = "/".join(parts[:i])
            if d in seen_dirs:
                continue
            seen_dirs.add(d)
            ti = tarfile.TarInfo(d)
            ti.type = tarfile.DIRTYPE
            ti.mode = 0o755
            ti.mtime = FIXED_MTIME
            ti.uid = ti.gid = 0
            ti.uname = ti.gname = "root"
            tf.addfile(ti)
    for rel, full in files:
        arc = f"{prefix}/{rel}"
        add_dir(os.path.dirname(arc))
        with open(full, "rb") as f:
            data = f.read()
        ti = tarfile.TarInfo(arc)
        ti.size = len(data)
        ti.mode = 0o755 if rel.endswith(".sh") else 0o644
        ti.mtime = FIXED_MTIME
        ti.uid = ti.gid = 0
        ti.uname = ti.gname = "root"
        tf.addfile(ti, io.BytesIO(data))
    add_dir(prefix)

with open(out_path, "wb") as f:
    with gzip.GzipFile(filename="", mode="wb", fileobj=f, mtime=0) as gz:
        gz.write(raw.getvalue())
PYEOF

# --- 2. Stage PKGBUILD + sources in the temp dir ---------------------------
cp "$PKGBUILD_SRC" "$WORK/PKGBUILD"
cp "$RAYLIB_TGZ" "$WORK/raylib-6.2.tar.gz"
SRC_SHA="$(sha256sum "$SRC_TGZ" | awk '{print $1}')"
python3 - "$WORK/PKGBUILD" "$SRC_SHA" <<'PYEOF'
import sys
path, sha = sys.argv[1], sys.argv[2]
s = open(path).read()
assert "'SKIP'" in s, "PKGBUILD is missing the SKIP placeholder for the source tarball"
s = s.replace("'SKIP'", f"'{sha}'", 1)
open(path, "w").write(s)
PYEOF

# --- 3. Run makepkg in the temp dir ----------------------------------------
echo "==> Running makepkg"
( cd "$WORK" && PKGEXT=".pkg.tar.zst" makepkg -f --noconfirm --noprogressbar >"$WORK/makepkg.log" 2>&1 ) || {
    echo "makepkg failed:" >&2
    tail -40 "$WORK/makepkg.log" >&2
    exit 1
}
BUILT_PKG="$(ls "$WORK"/${PKGNAME}-${PKGVER}-${PKGREL}-${ARCH}.pkg.tar.* 2>/dev/null | head -1)"
[ -n "$BUILT_PKG" ] || { echo "ERROR: package was not produced" >&2; tail -30 "$WORK/makepkg.log" >&2; exit 1; }

# --- 4. Copy to dist/ and verify contents ----------------------------------
mkdir -p "$DIST"
cp "$BUILT_PKG" "$DIST/$OUT_NAME"
echo "==> Verifying package contents"
pacman -Qlp "$DIST/$OUT_NAME" > "$WORK/pkglist.txt"
for req in \
    usr/bin/ironwave \
    usr/share/ironwave/assets/icon.png \
    usr/share/ironwave/assets/logo.png \
    usr/share/ironwave/assets/sprites/player.png \
    usr/share/ironwave/assets/audio/music_menu.wav \
    usr/share/applications/ironwave.desktop \
    usr/share/icons/hicolor/256x256/apps/ironwave.png \
    usr/share/licenses/ironwave/LICENSE; do
    grep -q " /${req}$" "$WORK/pkglist.txt" || { echo "ERROR: package is missing ${req}" >&2; exit 1; }
done
WAVS="$(grep -c 'usr/share/ironwave/assets/audio/.*\.wav$' "$WORK/pkglist.txt")"
SPRITES="$(grep -c 'usr/share/ironwave/assets/sprites/.*\.png$' "$WORK/pkglist.txt")"
[ "$WAVS" -eq 26 ] || { echo "ERROR: expected 26 wavs, got $WAVS" >&2; exit 1; }
[ "$SPRITES" -eq 15 ] || { echo "ERROR: expected 15 sprites, got $SPRITES" >&2; exit 1; }
echo "package sanity OK: ${WAVS} wavs, ${SPRITES} sprites"

# Quick shared-library dependency dump for documentation/verification.
mkdir -p "$WORK/lddroot"
bsdtar -xf "$DIST/$OUT_NAME" -C "$WORK/lddroot" usr/bin/ironwave
echo "==> Dynamic dependencies of /usr/bin/ironwave:"
ldd "$WORK/lddroot/usr/bin/ironwave" | sed 's/^/    /'

echo "==> Arch package built:"
ls -la "$DIST/$OUT_NAME"
sha256sum "$DIST/$OUT_NAME"
