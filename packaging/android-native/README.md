# IRONWAVE — Native Android APK (C + raylib 6.2 + NDK NativeActivity)

True native Android port: `src/main.c` + raylib 6.2 built with the NDK for
**arm64-v8a** and **x86_64**, packaged as a `NativeActivity` with **no Java
code** (`android:hasCode="false"`), **no WebView**, and **no INTERNET
permission**. Fully offline.

- Package: `io.github.ironwave.native` — label `IRONWAVE`
- Version: `1.0.0` (versionCode `1`) — minSdk `24`, targetSdk `35`
- Orientation: `sensorLandscape`, fullscreen, touch controls
- Output: `dist/IRONWAVE-android-native.apk` (+ `.sha256`)

## Build (CI only — no SDK/NDK needed on the dev laptop)

GitHub Actions workflow: `.github/workflows/android-native.yml`

```
gh workflow run android-native.yml --ref main
gh run watch
gh run download <run-id> -n IRONWAVE-android-native-apk -D android-native-artifact
```

Optional emulator smoke-test artifact (non-blocking job):
`IRONWAVE-android-native-emulator` with `emulator-out/title.png`,
`gameplay.png`, `moving.png`, `gameplay2.png`, and logcat dumps.

The workflow uses the runner's preinstalled Android SDK/NDK
(`$ANDROID_HOME`, `$ANDROID_NDK_LATEST_HOME`, newest `$ANDROID_HOME/ndk/*`),
and only invokes `sdkmanager` if platform 35 / build-tools are missing.

To run the same packaging script locally on a machine that already has an
Android SDK + NDK:

```
./packaging/build_android_native.sh
```

## Layout

- `AndroidManifest.xml` — NativeActivity manifest (`android.app.lib_name=ironwave`)
- `res/` — theme + app name + launcher mipmaps (`mipmap-*`, generated from `assets/icon.png`)
- `native_app_glue/` — vendored AOSP `android_native_app_glue.c/.h` (Apache-2.0),
  used only if the NDK no longer ships `sources/android/native_app_glue`
- `emu_smoke_test.sh` — emulator install/launch/tap/screenshot/logcat check
- `../build_android_native.sh` — builds raylib 6.2 (SHA-256 verified tarball),
  compiles/links `libironwave.so` per ABI, stages APK assets, packages with
  `aapt2`, aligns with `zipalign`, signs with `apksigner`

APK asset layout: project `assets/` is staged under APK `assets/assets/...`
because raylib opens `assets/logo.png` via `AAssetManager_open(am, "assets/logo.png")`,
which resolves to APK entry `assets/assets/logo.png`.

## Settings & aim modes (Android + native desktop)

- **Settings screen** (`ST_SETTINGS`, 640x360 pixel UI centred via `uiOffX`),
  reachable from the native title **SETTINGS** button and the pause overlay
  **SETTINGS** button. Title stack is START RUN / HOW TO PLAY / SETTINGS / QUIT
  (Android and native desktop; web keeps its own 3-button C title + HTML
  settings); pause stack is RESUME / SETTINGS / RESTART / QUIT (Android hides
  the desktop-only FULLSCREEN [F11] button; native desktop keeps it clickable
  top-right). Back / Esc returns to the originating title or pause screen; music
  keeps playing on title and stays paused from pause; M mute and F11 /
  Shift+Enter fullscreen hotkeys keep working on every screen.
- **AIMING** section offers two selectable cards (ACTIVE indicator + highlight):
  - `AUTOMATIC AIM`: Android default — joystick moves; the game aims and fires
    at the nearest enemy within 330px. Native desktop — WASD moves; the game
    aims and fires at the nearest enemy in range (mouse crosshair hidden, subtle
    amber target ring around the locked enemy, first-run hint shows AUTO-AIM).
  - `MANUAL AIM`: Android — **dual joysticks**: left MOVE joystick (unchanged)
    + right-side cyan **AIM joystick** directly above the action pad; push the right stick to aim and fire
    continuously, release/centre to stop firing and keep last aim angle. Native
    desktop default — mouse aims, hold left click to fire (crosshair shown).
- **Android dual-stick layout** (`AndroidComputeControls`, window coords relative
  to the game viewport): MOVE stick centre `(16% W, 69% H)` r=`11.5% H`; AIM
  stick on the right side **directly above the 2x2 action pad** (centred over
  the pad, x = right edge - half pad width, y=`28.5% H`) r=`10% H` (cyan
  ring/nub, "AIM" label above, between score panel and action pad). Verified no
  intersection of stick base/hit-zone bounding boxes
  with health/wave/score panels, weapons panel, minimap, top hint strip, action
  pad buttons or the other stick across 2340x1080, 2400x1080, 1920x1080,
  2560x1600 and 2048x1536. AIM stick is drawn and hit-tested only in Manual
  mode inside `ST_PLAYING`; Automatic mode shows only MOVE + action pad.
- **Android manual input**: a new touch inside the MOVE stick zone controls
  movement, inside the AIM stick zone (manual only) controls aim/fire, on an
  action button triggers that button; touches anywhere else do nothing during
  gameplay (the old "aim finger anywhere on arena" mechanic is removed).
  Multi-touch by pointer ID supports move + aim + buttons simultaneously. AIM
  stick deflection (>0.16 deadzone) aims along its normalized direction
  (`aimTarget = player.pos + dir*100`) and fires; released/centred stops fire.
  While deflected, a dashed amber line and cyan reticle ring are drawn along the
  aim direction (~108 virtual px from the player). HUD hint strip switches:
  auto `JOYSTICK MOVE // AUTO-AIM FIRE // DASH // GUN // SWAP`, manual
  `L STICK MOVE // R STICK AIM+FIRE // DASH // GUN // SWAP`.
- **Persistence**: toggling writes `ironwave_aim.cfg` (`auto` / `manual`):
  - Android: `internalDataPath/ironwave_aim.cfg` next to `ironwave.sav`;
    default automatic.
  - Native desktop (Linux/Windows/Flatpak): `<save dir>/ironwave_aim.cfg` next
    to `ironwave.sav` (e.g. `~/.local/share/ironwave/ironwave_aim.cfg`,
    `$XDG_DATA_HOME/ironwave/ironwave_aim.cfg`,
    `%APPDATA%/IRONWAVE/ironwave_aim.cfg`, fallback `./ironwave_aim.cfg`);
    default manual so existing mouse+keyboard behavior is preserved.
  `SaveData`/`SAVE_MAGIC` and web localStorage are unchanged. Logs:
  `IRONWAVE: aim mode default auto/manual/automatic`,
  `aim mode loaded -> ...`, `aim mode saved -> ...` (Android keeps the
  `auto`/`manual` log tokens checked by the smoke test).
- **Emulator smoke test**: title -> Settings -> Manual (new description) -> Back
  -> force-stop / relaunch (verifies `aim mode loaded -> manual`) -> start run
  (manual) -> `manual-idle.png` dual sticks -> push right AIM joystick toward a
  detected enemy direction -> `manual-aiming.png` (nub deflected, line/reticle,
  bullets/damage/score) -> release `manual-after-release.png` (reticle gone,
  firing stopped) -> pause II -> pause Settings -> Automatic -> Back -> Resume
  -> `auto-play.png` (auto-aim/fire, no AIM stick). Geometry overlap check runs
  in-script (exits non-zero on any intersection). Settings screenshots:
  `settings-auto.png`, `settings-manual.png`, `pause-settings.png`,
  `pause-settings-auto.png`.

## Android-specific game changes (`src/main.c`)

All guarded by `#if defined(PLATFORM_ANDROID)`; desktop and web builds unchanged.

- **Edge-to-edge fullscreen**: `InitWindow(0, 0, "IRONWAVE")` on Android uses the
  native display resolution instead of a letterboxed 1280x720 surface. Logic runs
  on an adaptive logical canvas `viewW x 360`, where
  `viewW = clamp(round(360 * screenW / screenH), 640, 1000)` (780 for 2340x1080,
  800 for 2400x1080, 640 for 16:9), rendered to a matching `RenderTexture2D` and
  scaled uniformly to fill the window with no 16:9 pillarboxing or side rails.
  Camera, world culling, HUD panels, minimap, crosshair, wave banner, boss
  indicator and touch/mouse mapping all use `viewW`; top-center HUD panels are
  centred at `viewW/2` and right HUD/minimap stay anchored to `viewW - 10`.
  The render target is recreated if the screen aspect changes.
- **Menus / overlays**: keep their 640x360 layout; on the wider Android canvas
  they are centred with a 2D camera offset `uiOffX = (viewW - 640) / 2` (input
  applies the same offset), while backdrops/veil bands span the full `viewW`.
  Title, how-to, upgrade cards, pause and game-over screens fill the whole
  display edge-to-edge (a single wide target, no second render target).
- **Touch controls overlaid on the game** (no reserved columns; controls only
  drawn during `ST_PLAYING`), in native window coordinates:
  - Joystick bottom-left: centre `(16% W, 69% H)`, radius `11.5% H` — spans
    ~57.5%–80.5% height, clearing the weapons panel (starts 86.1%).
  - 2x2 action pad (SWAP / GUN / DASH amber / II pause): buttons `17.5% H`,
    gap `2% H`, right edge `97.5% W`, bottom edge `78% H` — starts at ~41% height
    and clears both the score panel (ends ~13%) and the minimap (starts 82.8%).
  - Translucent dark fills + amber/cyan/cream outlines, raylib default font.
  - Only touches starting inside the joystick base zone (`1.15 * radius`) drive
    movement (0.16 deadzone, multi-touch by pointer ID); buttons hit-test their
    drawn rects + 3% padding and fire one-frame DASH/GUN/SWAP/PAUSE pulses into
    the existing auto-aim touch mode. Touches elsewhere during gameplay are
    ignored. Menus/overlays use a synthetic mouse mapped through the viewport.
- **Hint strip**: on Android centred just below the wave panel (y=56, width
  360 when `viewW >= 760`, else 320), clear of all overlay controls, HUD panels
  and the system gesture area; desktop/web keep the original bottom-centre strip.
- `ResolveAssetPath()` returns project-relative asset paths directly (assets are
  read through raylib's `--wrap=fopen` / `AAssetManager` hook).
- `InitSavePath()` uses `GetAndroidApp()->activity->internalDataPath/ironwave.sav`.
- `InputMouseDown/Pressed/Released` combine desktop mouse with the Android
  synthetic touch-mouse for canvas UI/aim/fire.

Caveat: displays narrower than 16:9 (e.g. 4:3 tablets) clamp `viewW` to 640 and
keep uniform aspect (small letterbox bars) so the 640-wide HUD panels never
overlap; 16:9 and all wider phone aspects (18:9–21:9+) fill the display.
