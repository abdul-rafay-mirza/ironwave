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
gh workflow run android-native.yml --ref android-native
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
- `res/` — theme + app name; launcher mipmaps are taken from `packaging/android/res/mipmap-*`
- `native_app_glue/` — vendored AOSP `android_native_app_glue.c/.h` (Apache-2.0),
  used only if the NDK no longer ships `sources/android/native_app_glue`
- `emu_smoke_test.sh` — emulator install/launch/tap/screenshot/logcat check
- `../build_android_native.sh` — builds raylib 6.2 (SHA-256 verified tarball),
  compiles/links `libironwave.so` per ABI, stages APK assets, packages with
  `aapt2`, aligns with `zipalign`, signs with `apksigner`

APK asset layout: project `assets/` is staged under APK `assets/assets/...`
because raylib opens `assets/logo.png` via `AAssetManager_open(am, "assets/logo.png")`,
which resolves to APK entry `assets/assets/logo.png`.

## Android-specific game changes (`src/main.c`)

All guarded by `#if defined(PLATFORM_ANDROID)`; desktop and web builds unchanged.

- `ResolveAssetPath()` returns project-relative asset paths directly (assets are
  read through raylib's `--wrap=fopen` / `AAssetManager` hook).
- `InitSavePath()` uses `GetAndroidApp()->activity->internalDataPath/ironwave.sav`.
- Input wrappers (`InputMouseDown/Pressed/Released`) combine desktop mouse with a
  viewport-filtered synthetic mouse on Android (rail touches never click the UI).
- Native touch layer: left rail virtual joystick (0.16 deadzone), right rail 2x2
  action pad (SWAP / GUN / DASH / PAUSE) firing one-frame pulses into the existing
  gameplay touch mode (auto-aim + auto-fire in range), multi-touch by pointer ID.
- Dedicated rails (`rail = min(sw*0.145, sh*0.25)`, clamped) frame a centred
  16:9 canvas so on-screen controls never cover the HUD/minimap. Rails/controls
  are drawn in window space after the game canvas; controls appear only while
  `ST_PLAYING`. Menus/upgrade/pause/game-over accept taps across the canvas.
