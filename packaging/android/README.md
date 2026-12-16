# IRONWAVE for Android

A fullscreen, landscape-locked Android app that bundles the complete WebAssembly/web build
of IRONWAVE inside the APK and plays it offline.

- **Package:** `io.github.ironwave.app`
- **Label:** IRONWAVE
- **Version:** 1.0.0 (versionCode 1)
- **SDK:** minSdk 24 (Android 7.0), targetSdk 35
- **Permissions:** `INTERNET` only (used for the loopback `127.0.0.1` asset server; no
  external network access is needed to play)
- **Display:** `sensorLandscape`, immersive fullscreen, screen kept on, dark `#0f0d16` launch
  background

## How it works

1. `packaging/build_android.sh` stages `web/build/` (index.html, index.js, index.wasm,
   index.data, touch.css, logo.png, icon.png, …) into `packaging/android/assets/web/`.
2. `AssetServer.java` is a tiny loopback-only HTTP server (`127.0.0.1`, random port) that
   serves those APK assets to the WebView. Serving over localhost (instead of `file://`)
   lets WebAssembly, `fetch()` of `index.data`, WebAudio, and `localStorage` saves work
   normally.
3. `MainActivity.java` hosts a hardware-accelerated WebView configured for JavaScript, DOM
   storage, autoplay audio and no zoom, with immersive fullscreen, back-button handling,
   renderer-crash recovery, and a retry overlay if bundled assets fail to load. External
   HTTPS links (source/desktop downloads) open in the system browser; everything else is
   blocked.
4. The bundled page is the same responsive mobile layout as
   <https://abdul-rafay-mirza.github.io/ironwave/play/>: joystick in a left MOVE rail,
   DASH / GUN / SWAP / pause in a right ACTIONS rail (outside the game canvas so the HUD,
   minimap and hint strip stay visible), auto-aim firing, and tap-to-pick upgrade cards.

It uses **Android's built-in WebView** as the renderer rather than a native NDK/raylib
port, so the mobile game stays identical to the tested web build and the APK build needs no
local Android SDK or NDK. All game files are inside the APK, so no website or internet
connection is required to play.

## Building

### GitHub Actions (recommended)

`.github/workflows/android.yml` builds the APK on GitHub-hosted `ubuntu-latest` using the
runner's Android SDK and Emscripten:

```bash
# Actions → "Android APK" → Run workflow, or:
gh workflow run android.yml
gh run watch
gh run download -n IRONWAVE-android-apk -D /tmp/iw-android
# /tmp/iw-android/IRONWAVE-android.apk (+ .sha256)
```

The workflow runs `./web/build.sh`, then `./packaging/build_android.sh`, verifies the
signature/alignment/badging and that `assets/web/index.data` + `index.wasm` are inside the
APK, and uploads the artifact.

### Locally (requires an installed Android SDK)

`packaging/build_android.sh` never downloads an SDK. It discovers `ANDROID_HOME` /
`ANDROID_SDK_ROOT` (defaults include `/usr/local/lib/android/sdk`, `$HOME/Android/Sdk`),
uses the newest installed `build-tools` (needs `aapt2`, `d8`, `zipalign`, `apksigner`) and
prefers platform `android-35` (falling back to 34/newest). It needs JDK 11+ (`javac`,
`keytool`, `jar`) and a built web bundle in `web/build/` (run `./web/build.sh` first, or
have `emcc` on PATH so the script can build it).

```bash
./web/build.sh                 # build the bundled game (Emscripten)
./packaging/build_android.sh   # -> dist/IRONWAVE-android.apk + .sha256
```

## Signing

Local builds generate a persistent self-signed sideload keystore at
`packaging/android/keystore/ironwave-sideload.keystore` (gitignored). CI generates an
ephemeral key per run unless repository secrets are configured:

- `IRONWAVE_ANDROID_KEYSTORE_BASE64` — base64-encoded `.keystore` file
- `IRONWAVE_ANDROID_KEYSTORE_PASS` — store/key password (default `ironwave-sideload`)
- optional `IRONWAVE_KEY_ALIAS` (default `ironwave`)

The APK is **not** Play Store-signed; Android may show a Play Protect / unknown-sources
warning when sideloading. Different CI keys mean a newer build may require uninstalling
the previous one unless a persistent keystore secret is configured.

## Installing

1. Download `IRONWAVE-android.apk` from the GitHub release.
2. Tap it on the phone, allow **Install unknown apps** for the browser/file manager if
   prompted, and install.
3. Launch **IRONWAVE**. Rotate to landscape; use the left joystick to move, the game
   auto-aims and fires, and the buttons are SWAP, GUN (take a crate nearby), DASH and II
   (pause).

## Source layout

```
packaging/android/
├── AndroidManifest.xml
├── java/io/github/ironwave/app/MainActivity.java   # fullscreen WebView host + retry overlay
├── java/io/github/ironwave/app/AssetServer.java    # loopback static server for assets/web
├── res/values/{strings,colors,styles}.xml
├── res/xml/network_security_config.xml             # cleartext only for 127.0.0.1
├── res/mipmap-*/                                   # launcher icons generated from assets/icon.png
└── .gitignore                                      # ignores .build/, keystore/, assets/
```

`assets/` is staged by the build script from `web/build/` and is not committed.
