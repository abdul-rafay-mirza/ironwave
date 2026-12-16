# IRONWAVE Android APK (`packaging/android/`)

A real, installable Android app for IRONWAVE: a thin, fullscreen, landscape-locked
**WebView wrapper** around the hosted mobile web build of the game:

> **Game URL:** <https://abdul-rafay-mirza.github.io/ironwave/play/>

## What this is (and what it is not)

- **Online WebView app.** The APK contains *no* native game code, no raylib, no
  NDK libraries and no bundled game assets. On launch it opens the live GitHub
  Pages build in a hardware-accelerated Android WebView. **It requires an internet
  connection on first load** (and whenever the page/assets are not already cached
  by the WebView).
- **Mirrors the live web build.** Whatever is deployed at
  `https://abdul-rafay-mirza.github.io/ironwave/play/` is what the app runs —
  including its touch joystick, auto-aim/auto-fire, DASH/GUN/SWAP/PAUSE buttons,
  audio-unlock-on-tap and responsive HUD/touch rails. Updating the web build
  updates the game inside the app without shipping a new APK.
- **Touch-first, landscape-only.** The activity is locked to
  `sensorLandscape`; portrait is not supported by the wrapper.
- **No offline mode.** If the page cannot be reached (no network, DNS failure,
  HTTP error, TLS error), a styled dark `SIGNAL LOST` overlay is shown with a
  **TAP TO RETRY** button that reloads the game URL in the WebView.
- **Not a Play Store submission** — see [Signing](#signing).

### App configuration

| Item | Value |
|---|---|
| Package id | `io.github.ironwave.app` |
| App label | `IRONWAVE` |
| Version | `versionName 1.0.0` / `versionCode 1` |
| SDK | `minSdk 24` (Android 7.0), `targetSdk 35` (Android 15) |
| Permissions | `INTERNET` only |
| Orientation | `sensorLandscape`, `configChanges` for orientation/screenSize/keyboardHidden/screenLayout/smallestScreenSize/density/uiMode |
| Cleartext | `usesCleartextTraffic="false"` (HTTPS only, `MIXED_CONTENT_NEVER_ALLOW`) |
| Theme | `Theme.Ironwave` — fullscreen, no action bar, dark `#0f0d16` launch/background color, splash background `#0f0d16`, display-cutout `shortEdges` |
| Back handling | Back steps back in WebView history if possible, otherwise finishes the activity; `enableOnBackInvokedCallback="false"` keeps legacy back dispatch on Android 13–15 |
| Immersive mode | Sticky immersive fullscreen (status + navigation bars hidden, swipe to reveal), re-applied on focus/resume/rotation; edge-to-edge on Android 15 |
| Screen | Kept on (`FLAG_KEEP_SCREEN_ON`); media volume keys control game audio |
| WebView | JavaScript, DOM storage (`localStorage` saves), database, media playback without user gesture, hardware acceleration + hardware layer, no zoom, no file/content access, dark `#0f0d16` background, no mixed content |
| External links | Any HTTPS link outside `https://abdul-rafay-mirza.github.io/ironwave/…` (e.g. SOURCE / DOWNLOAD) opens in the system browser. `http:`, `intent:`, `file:`, `javascript:` and other schemes are blocked. Sub-frames may only load the game origin. |
| Launcher icon | Generated from `assets/icon.png` (mipmaps 48/72/96/144/192 px + round + adaptive foreground 108dp) |
| Lifecycle | `onPause` pauses WebView + timers, `onResume` resumes them and re-enters immersive mode, `onDestroy` detaches and destroys the WebView; renderer crash recreates the activity |

### Project layout

```
packaging/android/
  AndroidManifest.xml                     manifest (plain platform APIs, no AndroidX)
  java/io/github/ironwave/app/MainActivity.java   the whole app (~520 lines)
  res/values/{strings,colors,styles}.xml  label, palette, fullscreen dark theme
  res/mipmap-anydpi-v26/ic_launcher*.xml  adaptive icon definitions (API 26+)
  res/mipmap-{m,h,xh,xxh,xxxh}dpi/*.png   pre-generated launcher icons (fallback)
  .gitignore                              ignores .build/ and keystore/
  README.md                               this file
```

There are **no Gradle files and no AndroidX dependencies**. The app uses only
`android.*` platform APIs so it can be built with the raw SDK command-line tools
(`aapt2`, `javac`, `d8`, `zipalign`, `apksigner`).

## Building

### Option A — GitHub Actions (recommended; no local Android SDK needed)

Workflow: `.github/workflows/android.yml` (**"Android APK"**).

- **Manual run:** `gh workflow run android.yml` (or Actions → *Android APK* → *Run workflow*).
- **Automatic:** runs on pushes to `main` that touch `packaging/android/**`,
  `packaging/build_android.sh`, `.github/workflows/android.yml` or `assets/icon.png`.
- **What it does:** checks out the repo, sets up Temurin JDK 17, ensures the Android
  SDK on the runner has `platforms;android-35` + `build-tools;35.0.0`
  (`android-actions/setup-android@v3` + `sdkmanager`), runs
  `packaging/build_android.sh`, then verifies the APK with
  `apksigner verify --verbose --print-certs`, `zipalign -c -v 4`,
  `aapt2 dump badging` and `sha256sum`.
- **Artifact:** `IRONWAVE-android-apk`, containing `IRONWAVE-android.apk` and
  `IRONWAVE-android.apk.sha256` (30-day retention). Download with
  `gh run download -n IRONWAVE-android-apk` (the files land under `dist/` inside
  the download directory).
- The workflow only builds and uploads an artifact; it does **not** create or
  modify a GitHub Release and has read-only `contents` permission. Attaching the
  APK to a release is done by the release process.

### Option B — Locally, with an existing Android SDK

Requirements:

- JDK 17+ (`javac`, `keytool`, `java` on `PATH`)
- Python 3 (`python3`); optionally Pillow to regenerate icons from `assets/icon.png`
  (otherwise the committed mipmaps are used)
- An **already installed** Android SDK with:
  - `build-tools` (34+ recommended; 35.0.0 used by CI) containing `aapt2`, `d8`, `zipalign`, `apksigner`
  - `platforms/android-35` (preferred; `android-34` or the newest installed platform also works)

The build script **does not download the SDK**. It looks for it in
`$ANDROID_HOME`, `$ANDROID_SDK_ROOT`, `/usr/local/lib/android/sdk`,
`$HOME/Android/Sdk`, `/opt/android-sdk`, `/usr/lib/android-sdk`, `/opt/android`,
picks the newest installed `build-tools/*`, and prefers `platforms/android-35`
then `android-34` then the newest platform.

```bash
./packaging/build_android.sh
# -> dist/IRONWAVE-android.apk
# -> dist/IRONWAVE-android.apk.sha256
```

`--skip-sdk` is accepted as a no-op for compatibility. Intermediates go to
`packaging/android/.build/` (delete at will; both `.build/` and `keystore/` are
gitignored).

What the script does, step by step:

1. Copies `res/` to `.build/res/` and, if Pillow is importable, regenerates all
   launcher mipmaps (48/72/96/144/192 px), round icons and adaptive-icon
   foregrounds (108dp canvas) from `assets/icon.png`.
2. Ensures a signing keystore exists (see below).
3. `aapt2 compile --dir .build/res -o .build/res.zip`
4. `aapt2 link -I <android.jar> --manifest AndroidManifest.xml -R .build/res.zip --java .build/gen ...`
5. `javac --release 11 -cp <android.jar>` over `java/` + generated `R.java`
6. `d8 --release --min-api 24 --lib <android.jar> --output .build/dex` → `classes.dex`
7. Appends `classes.dex` to the linked APK with Python's `zipfile`
8. `zipalign -f -p 4`
9. `apksigner sign` (v1 + v2 + v3 enabled)
10. Prints `apksigner verify --verbose --print-certs` and `zipalign -c 4`, writes
    `dist/IRONWAVE-android.apk.sha256` (`sha256sum` format) and reports size/hash.

## Signing

- The APK is signed with a **self-signed sideload key**, *not* a Google Play
  Store / Play App Signing key. It is fine for direct installs (sideloading,
  `adb install`, GitHub Releases) but cannot be uploaded to Google Play as-is.
- Local builds: the key lives at
  `packaging/android/keystore/ironwave-sideload.keystore` (PKCS12, RSA 4096,
  alias `ironwave`, 10,000-day validity, default password `ironwave-sideload`).
  It is generated with `keytool` on first build and **reused** on later builds as
  long as the file exists, so APK updates install over the previous version.
  The folder is gitignored — **never commit the private key**.
- CI builds: the runner generates a fresh ephemeral keystore on every run unless
  a persistent one is provided through repository secrets:
  - `IRONWAVE_ANDROID_KEYSTORE_BASE64` — base64 of the `.keystore` file
    (`base64 -w0 packaging/android/keystore/ironwave-sideload.keystore | gh secret set IRONWAVE_ANDROID_KEYSTORE_BASE64`)
  - `IRONWAVE_ANDROID_KEYSTORE_PASS` — keystore/key password (defaults to
    `ironwave-sideload` if unset)
  - `IRONWAVE_KEY_ALIAS` env var on the build (default `ironwave`) if you use a
    different alias.
- **Caveat:** without those secrets, each CI run signs with a different
  certificate. Android refuses to update an installed app whose signing
  certificate changed, so users must uninstall the old build before installing a
  new CI-signed APK, and the certificate fingerprint reported by
  `apksigner verify --print-certs` changes per run. Configure the secrets (or
  build locally with the persisted keystore) for a stable, upgradeable signing
  identity.

## Installing

```bash
adb install -r dist/IRONWAVE-android.apk
adb shell am start -n io.github.ironwave.app/.MainActivity
# or sideload the APK manually on the device (allow "Install unknown apps")
```

The first launch needs internet access so the WebView can load the hosted game.
On Android 7–9 the device's **Android System WebView** should be reasonably
current for WebGL/WebAssembly performance; Android 10+ uses the updatable
WebView/Chrome component.

## Verification

Local static checks performed when this source was written (no Android SDK was
installed on the authoring machine):

- `bash -n packaging/build_android.sh` passes.
- Launcher icons generated from `assets/icon.png` with Pillow: `mipmap-mdpi`
  48×48, `hdpi` 72×72, `xhdpi` 96×96, `xxhdpi` 144×144, `xxxhdpi` 192×192, plus
  round icons and 108/162/216/324/432 px adaptive foregrounds.
- `MainActivity.java` parses cleanly with `javac` (only the expected
  "package android.* does not exist" errors without an SDK on the classpath).
- Workflow YAML validated with `python3 -c 'import yaml; ...'`.

Not yet run on the authoring machine (intentionally, per project constraints to
avoid large local SDK/emulator downloads): compiling the APK with `aapt2`/`d8`,
installing it on a device/emulator, and runtime UI/touch testing. The
`.github/workflows/android.yml` build step performs the compile, signing,
alignment and badging verification on GitHub's runner; check its log for
`apksigner verify` (v2/v3 true), `zipalign -c -v 4` (`Verification succesful`),
and `aapt2 dump badging` (`package: name='io.github.ironwave.app'`,
`application-label:'IRONWAVE'`, `sdkVersion:'24'`, `targetSdkVersion:'35'`,
`uses-permission: name='android.permission.INTERNET'`,
`launchable-activity: name='io.github.ironwave.app.MainActivity'`).

Runtime QA to do once an APK artifact is available (device or emulator):

1. Launch the app: dark `#0f0d16` splash → game title/menu renders, no status
   or navigation bars, landscape only.
2. Tap **START RUN**: touch joystick + DASH/GUN/SWAP/PAUSE controls appear and
   the HUD/rails do not overlap; audio starts after the first tap.
3. Press Home and return: game resumes, immersive mode is restored.
4. Tap a SOURCE/DOWNLOAD link (if present in the page): opens in the system
   browser, not inside the game WebView.
5. Enable airplane mode and relaunch (or use "Reload" after clearing cache):
   `SIGNAL LOST` overlay appears; re-enable network and tap **TAP TO RETRY** →
   the game reloads.
6. Back button: navigates WebView history if any, otherwise exits.

## Rebuilding after changes

```bash
# Web build changed: nothing to do - the app always loads the live URL.
#
# Icon changed (assets/icon.png): the build script regenerates icons into
# packaging/android/.build/res when Pillow is available. Refresh the committed
# fallback mipmaps (needed only if you want the repo copies to match):
./packaging/build_android.sh            # locally, with an Android SDK + Pillow
cp -R packaging/android/.build/res/mipmap-* packaging/android/res/
#
# Android wrapper changed: edit packaging/android/**, then push to main
# (workflow auto-runs) or trigger manually:
gh workflow run android.yml
gh run watch
gh run download -n IRONWAVE-android-apk
```

If you bump the version, update `versionCode`/`versionName` in
`AndroidManifest.xml` (and the matching `--version-code`/`--version-name` flags in
`packaging/build_android.sh`), then rebuild.
