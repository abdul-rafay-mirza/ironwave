# IRONWAVE packaging

Reproducible cross-platform packaging for **IRONWAVE 1.0** (x86_64 only).
Everything lives here; build outputs are written to `../dist/`.

| Artifact | Path | Target |
|---|---|---|
| Flatpak single-file bundle | `dist/IRONWAVE-x86_64.flatpak` | Linux x86_64 (Flatpak, runtime `org.kde.Platform//6.11`) |
| Windows portable ZIP | `dist/IRONWAVE-windows-x86_64.zip` | Windows 10/11 x86_64 |
| Arch Linux package | `dist/ironwave-1.0.0-1-x86_64.pkg.tar.zst` | Arch Linux x86_64 |
| Windows console debug EXE | `dist/windows-debug/IRONWAVE-console.exe` | Windows/Wine log capture (not shipped in zip) |

`dist/SHA256SUMS.txt` lists sizes and SHA-256 checksums for the three distributable artifacts.

## Shared dependency: raylib 6.2

All three targets build **raylib 6.2 from the same vendored source tarball**:

```
packaging/vendor/raylib-6.2.tar.gz
sha256: df7a13129b1bec9e73a6962efff170beba310ee6eab8f94cd000b7316b4db5ee
URL:    https://github.com/raysan5/raylib/archive/refs/tags/6.2.tar.gz
```

This matches the host's system raylib 6.2.0 API and avoids relying on the
incomplete `/home/rafay/Projects/raylib` tree or on host `pkg-config` versions.
Each build script verifies the tarball SHA-256 and recreates it from the URL if
the vendored copy is absent (the Flatpak manifest references the local tarball
via `path: ../vendor/raylib-6.2.tar.gz`, so Flatpak builds need no network).

Raylib is built statically in every case:

- **Flatpak**: CMake module inside the `org.kde.Sdk//6.11` sandbox
  (`-DBUILD_SHARED_LIBS=OFF -DBUILD_EXAMPLES=OFF`, bundled GLFW X11 backend).
- **Windows**: raylib's `src/Makefile` with
  `OS=Windows_NT CC=x86_64-w64-mingw32-gcc AR=x86_64-w64-mingw32-ar`
  (CMake toolchain fallback if `make` fails).
- **Arch**: raylib's `src/Makefile` inside `build()` of the PKGBUILD, linked
  statically into `/usr/bin/ironwave`.

The game links only `-lraylib -lGL -lm -lpthread -ldl -lrt -lX11` on Linux
(plus Windows system libraries on MinGW).

## Flatpak

Files:
- `flatpak/io.github.ironwave.IRONWAVE.yml` — manifest (`app-id: io.github.ironwave.IRONWAVE`,
  `runtime: org.kde.Platform`, `runtime-version: '6.11'`, `sdk: org.kde.Sdk`, `command: ironwave`)
- `flatpak/io.github.ironwave.IRONWAVE.desktop` — installed as
  `/app/share/applications/io.github.ironwave.IRONWAVE.desktop` (`Exec=ironwave`,
  `Icon=io.github.ironwave.IRONWAVE`)
- `flatpak/io.github.ironwave.IRONWAVE.metainfo.xml` — AppStream metadata (MIT,
  launchable, provides `binary: ironwave`)
- `build_flatpak.sh` — build script

Runtime/SDK requirement: **`org.kde.Platform//6.11`** and **`org.kde.Sdk//6.11`**
(installed system-wide on this machine; `org.freedesktop.Sdk` was not installed,
so the already-present KDE 6.11 runtime/SDK was used). The script installs them
user-level from Flathub automatically if missing. The bundle is exported with
`--runtime-repo=https://flathub.org/repo/flathub.flatpakrepo`, so on another
machine the runtime is fetched from Flathub if not present.

Permissions (`finish-args`): `--share=ipc`, `--socket=x11`, `--socket=wayland`,
`--socket=pulseaudio`, `--device=dri`. No broad filesystem permissions (`/home`
etc. are not exposed).

Layout inside `/app`:
```
/app/bin/ironwave
/app/assets/{audio,sprites,icon.png,logo.png,logo_emblem.png}
/app/share/ironwave/assets/...          (same assets, system search path)
/app/share/applications/io.github.ironwave.IRONWAVE.desktop
/app/share/metainfo/io.github.ironwave.IRONWAVE.metainfo.xml
/app/share/icons/hicolor/{256x256,128x128,64x64,48x48}/apps/io.github.ironwave.IRONWAVE.png
/app/share/licenses/ironwave/LICENSE
```

Rebuild:
```bash
packaging/build_flatpak.sh     # -> dist/IRONWAVE-x86_64.flatpak
```
The script runs `flatpak-builder --force-clean --repo=... --user` into
`packaging/flatpak/.builddir` / `.repo` (safe to delete; recreated), then
`flatpak build-bundle --arch=x86_64 --runtime-repo=https://flathub.org/repo/flathub.flatpakrepo`.

Install and run:
```bash
flatpak install --user -y --noninteractive dist/IRONWAVE-x86_64.flatpak
flatpak run io.github.ironwave.IRONWAVE
```
The installed flatpak stays installed user-level on this machine and exports its
own launcher at
`~/.local/share/flatpak/exports/share/applications/io.github.ironwave.IRONWAVE.desktop`
(menu entry **IRONWAVE**, ID `io.github.ironwave.IRONWAVE`). The existing native
launcher `~/.local/share/applications/ironwave.desktop` was not modified.

Save data inside the sandbox: `FLATPAK_ID` is set by Flatpak, so the game writes
`$XDG_DATA_HOME/ironwave/ironwave.sav`, which maps to
`~/.var/app/io.github.ironwave.IRONWAVE/data/ironwave/ironwave.sav`.
`flatpak run --env=VAR=value` forwards `IRONWAVE_*` QA flags into the sandbox.

## Windows x86_64

Files:
- `windows/ironwave.rc` — icon (`IDI_ICON1`), DPI manifest (resource ID 1, type 24),
  and `VS_VERSION_INFO`
- `windows/ironwave.manifest` — system-DPI aware, Windows 10/11 compatibility
- `windows/ironwave.ico` — generated from `assets/icon.png` (16, 32, 48, 64, 128, 256 px)
- `windows/README.txt` — shipped as `IRONWAVE/README.txt` in the zip
- `build_windows.sh` — cross-build + deterministic zip script

Rebuild (needs `x86_64-w64-mingw32-gcc`, `-ar`, `-windres`, `-objdump`, `make`, `python3`):
```bash
packaging/build_windows.sh
# -> dist/IRONWAVE-windows-x86_64.zip
# -> dist/windows-debug/IRONWAVE-console.exe (console subsystem, for logs)
```

Build details: `-std=c11 -O2 -mwindows` (GUI subsystem for `IRONWAVE.exe`),
`-static -static-libgcc` so no MinGW runtime DLLs are required. The script checks
with `mingw-objdump -p` that the only imports are Windows system DLLs
(`api-ms-win-crt-*` UCRT API sets, `KERNEL32`, `USER32`, `GDI32` via GL loader,
`WINMM`, `SHELL32`; no `libgcc`/`libwinpthread`/`raylib.dll`) and that the
subsystem is Windows GUI (`00000002`).

ZIP layout:
```
IRONWAVE/IRONWAVE.exe
IRONWAVE/README.txt          (controls, fullscreen keys F11 / Shift+Enter, audio, saves, troubleshooting)
IRONWAVE/LICENSE.txt
IRONWAVE/assets/audio/*.wav  (26 WAVs)
IRONWAVE/assets/sprites/*.png (15 PNGs)
IRONWAVE/assets/icon.png, logo.png, logo_emblem.png
```
The zip uses sorted entries and fixed timestamps for reproducible output.
On Windows the game saves to `%APPDATA%\IRONWAVE\ironwave.sav`. Keep the
`assets` folder beside `IRONWAVE.exe` (double-click from the extracted folder).

## Arch Linux

Files:
- `arch/PKGBUILD` — `pkgname=ironwave`, `pkgver=1.0.0`, `pkgrel=1`, `arch=('x86_64')`,
  `license=('MIT')`, `depends=('glibc' 'libgl' 'libx11' 'alsa-lib')`,
  `makedepends=('gcc' 'make')`
- `arch/ironwave.desktop` — installed as `/usr/share/applications/ironwave.desktop`
- `build_arch.sh` — stages a deterministic source snapshot + the vendored raylib
  tarball in a temp dir outside the repo and runs `makepkg -f` there

The PKGBUILD is self-contained with respect to raylib: it builds `libraylib.a`
from the `raylib-6.2.tar.gz` source tarball with the project Makefile and links
it statically, so there is no dependency on the host's raylib package. The
`ironwave-1.0.0.tar.gz` source snapshot is generated by `build_arch.sh` from the
current repo (`src/`, `assets/`, `LICENSE`, `THIRD_PARTY_NOTICES.md`, `README.md`,
`packaging/arch/ironwave.desktop`) and its SHA-256 is substituted into the staged
PKGBUILD. To build from GitHub by hand, publish that tarball as
`ironwave-1.0.0.tar.gz` and replace the source URL / checksum in `PKGBUILD`.

Rebuild:
```bash
packaging/build_arch.sh
# -> dist/ironwave-1.0.0-1-x86_64.pkg.tar.zst
```

Package contents:
```
/usr/bin/ironwave                                         (statically linked raylib; dynamic deps: libGL, libm, libX11, libc)
/usr/share/ironwave/assets/{audio,sprites,icon.png,logo.png,logo_emblem.png}
/usr/share/applications/ironwave.desktop                  (Exec=ironwave, Icon=ironwave, StartupWMClass=IRONWAVE)
/usr/share/icons/hicolor/{256x256,128x128,64x64,48x48}/apps/ironwave.png
/usr/share/licenses/ironwave/LICENSE
/usr/share/doc/ironwave/{README.md,THIRD_PARTY_NOTICES.md}
```

`ldd` on `/usr/bin/ironwave`: `libGL.so.1`, `libm.so.6`, `libX11.so.6`,
`libc.so.6` (plus transitive `libGLdispatch`, `libGLX`, `libxcb`, `libXau`,
`libXdmcp`). `libasound` is loaded at runtime by miniaudio (ALSA), hence the
`alsa-lib` dependency. Asset lookup works because the game searches
`<exeDir>/../share/ironwave/` and `/usr/share/ironwave/`.

Install / run (not installed system-wide during packaging):
```bash
sudo pacman -U dist/ironwave-1.0.0-1-x86_64.pkg.tar.zst
ironwave        # or launch "IRONWAVE" from the application menu
```

## Verification performed

GUI tests (native X display, muted with `IRONWAVE_MUTE=1`, QA env flags):

- **Flatpak bundle** (installed with `flatpak install --user -y --noninteractive`,
  run with `flatpak run --env=IRONWAVE_MUTE=1 --env=IRONWAVE_AUTOSTART=1 io.github.ironwave.IRONWAVE`):
  window `IRONWAVE` appeared at 1280x720 on :0, screenshot showed rendered gameplay
  (HUD, sprites, arena, logo on title); log:
  `audio init deviceReady=1 sfx=23/23 music=3/3 master=1.00 musicVol=0.60 muted=0`,
  43 `resolved asset` entries (icon, logo, 15 sprites, 26 audio), 0 errors,
  1 expected warning (`IRONWAVE_MUTE=1` flag). Assets resolved to
  `/app/bin//../share/ironwave/assets/...`. `IRONWAVE_WAVE=5` +
  `IRONWAVE_BOT=1 IRONWAVE_GOD=1` forwarded through `flatpak run --env=...`:
  `flags bot=1 god=1 autostart=0 waveOverride=5`, `wave 5 start (queue=12...)`,
  `jumped to wave 5 via IRONWAVE_WAVE`; `timeout` exited with 124 and the app was
  closed with `flatpak kill`. Graceful quit via menu keys closed the window and
  exited (`Window closed successfully`), creating
  `~/.var/app/io.github.ironwave.IRONWAVE/data/ironwave/ironwave.sav` (20 bytes).
- **Windows zip under Wine 11.23**: final zip extracted with `7z` to `/tmp`,
  console build run from the `IRONWAVE` folder (`WINEDEBUG=-all IRONWAVE_MUTE=1
  IRONWAVE_AUTOSTART=1 wine IRONWAVE-console.exe`). Log:
  `audio init deviceReady=1 sfx=23/23 music=3/3 master=1.00 musicVol=0.60 muted=0`
  (Wine audio device initialized), `wave 1 start (queue=6 hp=100 score=0)`,
  no missing asset/DLL errors, no error dialogs. Window `IRONWAVE` appeared at
  1280x720 and rendered the wave HUD/sprites (screenshot verified).
  Fullscreen: after focusing the window, XTest `F11` switched to
  `fullscreen ON (1920x1080)` (geometry 0,0 1920x1080), first `Shift+Enter`
  switched `fullscreen OFF (1280x720)` (geometry 320,152 1280x720); a later
  repeated toggle was not logged in the sampled window (partial repeat test).
  Save file created at `~/.wine/drive_c/users/rafay/AppData/Roaming/IRONWAVE/ironwave.sav`
  (i.e. `%APPDATA%\IRONWAVE\ironwave.sav`). Caveat: `xdotool key --window` synthetic
  events are ignored by Wine; use `xdotool windowactivate` + XTest `xdotool key`.
  `xdotool windowclose` removed the window but left the Wine process alive; it was
  killed explicitly (`pkill`/`kill`). No test Wine/IRONWAVE processes left running.
- **Arch package**: verified with `pacman -Qip` / `pacman -Qlp` (all files present,
  26 WAVs, 15 sprites), `ldd` (see above), extracted with `bsdtar` to `/tmp/iwpkg`
  and launched from `/tmp` as `/tmp/iwpkg/usr/bin/ironwave` (muted, autostart):
  window appeared 1280x720, log showed `audio init deviceReady=1 sfx=23/23 music=3/3`,
  43 assets resolved from `/tmp/iwpkg/usr/bin//../share/ironwave/assets/...`,
  `wave 1 start`, 0 errors; process killed after verification.
- **Static/metadata checks**: `desktop-file-validate` passes on both desktop
  files; `appstreamcli validate --no-net --pedantic` passes (only a pedantic note
  that the app ID contains uppercase letters, which is required for this ID);
  Flatpak imports/exports verified via `flatpak info --show-metadata`
  (`runtime=org.kde.Platform/x86_64/6.11`, `sdk=org.kde.Sdk/x86_64/6.11`,
  `command=ironwave`, sockets `pulseaudio;wayland;x11`, devices `dri`,
  `shared=ipc`, no broad filesystem access). `flatpak-builder-lint` is not
  installed on this machine.

## Known caveats / notes

- **Upstream `ResolveAssetPath()` prefix bug (worked around, not patched in `main.c`)**:
  the new exe-relative prefixes `"/.."` and `"/../.."` lack a trailing slash, so
  they produce `/app/bin//..assets/...` instead of `/app/bin//../assets/...`.
  The Flatpak therefore installs assets both under `/app/assets` and
  `/app/share/ironwave/assets`; resolution succeeds through the
  `/app/share/ironwave/` system prefix (trailing slash present). Arch also uses
  `/usr/share/ironwave/` via the exe-relative `/../share/ironwave/` prefix
  (trailing slash present), and Windows finds assets via CWD / exe dir (`""`
  prefix). Fixing `"/.."` → `"/../"` and `"/../.."` → `"/../../"` in `main.c`
  would make `/app/bin/../assets` work too.
- An interim snapshot of `src/main.c` (23:03) had a duplicated `#else`/`#endif`
  around the `WebTouchGet` helpers and failed native/MinGW compile
  (`implicit declaration of function 'WebTouchGet'`); the lead corrected it and
  all final artifacts were built after the fix. No game source was modified by
  packaging.
- Final artifacts (built 2026-12-16 23:22-23:23 PKT) were compiled from the latest
  `src/main.c` at that time (sha256
  `8d6377c6d4c95060d7af8d9d495ac4bc438a7a1b11bd7b93936f98276ba40d19`, mtime
  2026-12-16 23:20:40 +0500), `src/font.h`, the current `assets/` (including
  `logo.png`, `logo_emblem.png`), and `LICENSE` (MIT). If game source changes
  later, rerun all three build scripts and update `dist/SHA256SUMS.txt`.
- Runtime requirement: the Flatpak bundle does not embed `org.kde.Platform//6.11`;
  it is declared via `--runtime-repo` (Flathub). It is already installed
  system-wide on this machine.
- Windows build imports UCRT API-set DLLs (`api-ms-win-crt-*`), which are part of
  Windows 10/11; it targets Windows 10/11 x86_64 (not tested on real Windows, only
  Wine 11.23). The executable is unsigned, so SmartScreen may warn.
- raylib's Linux X11 backend is used; the Flatpak also exposes `--socket=wayland`
  (the app runs through X11/XWayland when Wayland is the session).
- Arch package `depends` were validated against the host's installed packages and
  `ldd`; `libxrandr`/`libxinerama`/`libxcursor`/`libxi` are not directly linked
  (GLFW loads X extensions at runtime).
- `packaging/windows/.build/` and the Flatpak `.builddir`/`.flatpak-builder`/`.repo`
  directories are temporary build state and may be removed; the scripts recreate them.
