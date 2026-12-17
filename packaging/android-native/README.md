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

## Settings & aim modes (Android only)

- **Settings screen** (`ST_SETTINGS`, 640x360 pixel UI centred via `uiOffX`),
  reachable from the Android title **SETTINGS** button and the pause overlay
  **SETTINGS** button. Title stack is START RUN / HOW TO PLAY / SETTINGS / QUIT;
  pause stack is RESUME / SETTINGS / RESTART / QUIT (the desktop-only FULLSCREEN
  button is hidden on Android pause). Back / Esc returns to the originating
  title or pause screen; music keeps playing on title and stays paused from pause.
- **AIMING** section offers two selectable cards (large tap targets, ACTIVE
  indicator + highlighted border):
  - `AUTOMATIC AIM` (default): joystick moves; the game aims and fires at the
    nearest enemy within range.
  - `MANUAL AIM`: hold or drag anywhere on the battlefield outside the overlay
    controls to aim from the player toward that finger's world position and fire
    continuously; lifting the finger stops firing and keeps the last aim angle.
    Joystick, DASH/GUN/SWAP/II buttons and multi-touch keep working. A dashed
    amber aim line from the player and a cyan reticle ring at the finger are
    drawn while aiming; the HUD hint strip text switches per mode.
- **Persistence**: toggling writes `ironwave_aim.cfg` (`auto` / `manual`) in the
  app's `internalDataPath` next to `ironwave.sav`; loaded at startup after
  `InitSavePath()`. `SaveData`/`SAVE_MAGIC` are unchanged. Logs:
  `IRONWAVE: aim mode default auto`, `aim mode loaded -> manual/auto`,
  `aim mode saved -> manual/auto`.
- **Input**: while playing, a new touch starts the joystick if inside its base
  zone, otherwise hits an action button, otherwise (manual mode only) becomes
  the single aim finger; touches elsewhere in auto mode are ignored. State
  changes clear the aim finger. Synthetic-mouse mapping is unchanged for UI.
- **Emulator smoke test**: title -> Settings -> Manual -> Back -> force-stop /
  relaunch (verifies `aim mode loaded -> manual`) -> start run (manual) -> held
  aim touch at a detected enemy (falls back to the open right-centre firing
  line; `manual-play.png` shows reticle + line + bullets, `manual-after.png`
  after lifting) -> pause II -> pause Settings ->
  Automatic -> Back -> Resume -> `auto-play.png` (auto mode firing/score).
  Settings screenshots: `settings-auto.png`, `settings-manual.png`,
  `pause-settings.png`, `pause-settings-auto.png`.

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
