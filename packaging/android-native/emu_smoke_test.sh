#!/usr/bin/env bash
# Runtime smoke test for the native Android APK, run inside the CI emulator
# (reactivecircus/android-emulator-runner). Captures screenshots + logcat into
# emulator-out/ and fails if the process dies, crashes, or misses assets.
set -uo pipefail

APK="${APK_PATH:-dist/IRONWAVE-android-native.apk}"
OUT="${EMU_OUT_DIR:-emulator-out}"
APP_ID="io.github.ironwave.native"
ACTIVITY="${APP_ID}/android.app.NativeActivity"

mkdir -p "$OUT"
[ -f "$APK" ] || { echo "APK not found: $APK"; exit 1; }

# Map a virtual 1280x720 raylib-canvas point to physical display coordinates,
# mirroring raylib Android's aspect-fit touch normalization:
#   touchVirtual = raw * (1280 + offsetX) / displayW - offsetX / 2
canvas_to_phys() {
  python3 - "$1" "$2" "$3" "$4" <<'PY'
import sys
dw, dh, vx, vy = map(float, sys.argv[1:5])
sw, sh = 1280.0, 720.0
dr, sr = dw / dh, sw / sh
if dr <= sr:
    rw = sw
    rh = round(sw / dr)
    ox, oy = 0.0, rh - sh
else:
    rw = round(sh * dr)
    rh = sh
    ox, oy = rw - sw, 0.0
px = (vx + ox / 2.0) * dw / (sw + ox)
py = (vy + oy / 2.0) * dh / (sh + oy)
print(int(round(px)), int(round(py)))
PY
}

echo "==> Waiting for emulator"
adb wait-for-device
adb shell getprop sys.boot_completed | tr -d '\r'

echo "==> Installing $APK"
adb install -r "$APK" > "$OUT/install.log" 2>&1 || { cat "$OUT/install.log"; exit 1; }
cat "$OUT/install.log"

adb shell settings put global window_animation_scale 0 >/dev/null 2>&1 || true
adb shell settings put global transition_animation_scale 0 >/dev/null 2>&1 || true
adb shell settings put global animator_duration_scale 0 >/dev/null 2>&1 || true
adb logcat -c || true

echo "==> Launching $ACTIVITY"
adb shell am start -W -n "$ACTIVITY" > "$OUT/launch.log" 2>&1 || true
cat "$OUT/launch.log"

sleep 20

PID="$(adb shell pidof "$APP_ID" 2>/dev/null | tr -d '\r' | head -n 1)"
echo "pid=$PID" | tee "$OUT/pid.txt"
adb exec-out screencap -p > "$OUT/title.png" || true
ls -l "$OUT/title.png" 2>/dev/null || true

if [ -z "$PID" ]; then
  echo "==> Process not running after launch"
  adb logcat -d > "$OUT/logcat.txt" || true
  grep -i -E 'raylib|IRONWAVE|AndroidRuntime|FATAL|libc' "$OUT/logcat.txt" > "$OUT/logcat-filtered.txt" || true
  tail -n 80 "$OUT/logcat-filtered.txt"
  exit 1
fi

WM_SIZE="$(adb shell wm size | tr -d '\r' | awk -F': ' '/Physical size/ {print $2}' | tail -n 1)"
if [ -z "$WM_SIZE" ]; then WM_SIZE="1080x2340"; fi
DISP_A="${WM_SIZE%x*}"
DISP_B="${WM_SIZE#*x}"
if [ "$DISP_A" -ge "$DISP_B" ]; then DISPW="$DISP_A"; DISPH="$DISP_B"; else DISPW="$DISP_B"; DISPH="$DISP_A"; fi
echo "Physical display (landscape): ${DISPW}x${DISPH}"

# On Android the 1280x720 raylib canvas reserves 180px rails on both sides
# (AndroidComputeControls): canvas viewport = (180, 101.25) + 920x517.5.
# START RUN centre in 640x360 game coords (320, 171) -> canvas (640, 347.0625).
read -r TAP_X TAP_Y < <(canvas_to_phys "$DISPW" "$DISPH" 640 347.0625)
echo "==> Tapping START RUN at physical ($TAP_X, $TAP_Y)"
# Swipe with identical endpoints holds the press ~150ms so a 60fps frame sees it.
adb shell input swipe "$TAP_X" "$TAP_Y" "$TAP_X" "$TAP_Y" 150 || true
sleep 6
adb exec-out screencap -p > "$OUT/gameplay.png" || true

# Hold the left-rail joystick to the right for ~1.8s and capture mid-drag.
# Joystick centre (180*0.5, 720*0.54) = (90, 388.8); drag +45px along +x.
read -r JOY_X JOY_Y < <(canvas_to_phys "$DISPW" "$DISPH" 90 388.8)
read -r JOY_X2 JOY_Y2 < <(canvas_to_phys "$DISPW" "$DISPH" 135 388.8)
echo "==> Holding joystick from ($JOY_X, $JOY_Y) to ($JOY_X2, $JOY_Y2)"
adb shell input swipe "$JOY_X" "$JOY_Y" "$JOY_X2" "$JOY_Y2" 1800 >/dev/null 2>&1 &
SWIPE_PID=$!
sleep 1
adb exec-out screencap -p > "$OUT/moving.png" || true
wait "$SWIPE_PID" 2>/dev/null || true
sleep 1

# Tap the right-rail DASH button (bottom-left of the 2x2 action pad):
# border rect centre (1150.6, 399.4) in 1280x720 canvas coords.
read -r DASH_X DASH_Y < <(canvas_to_phys "$DISPW" "$DISPH" 1150.6 399.4)
echo "==> Tapping DASH at physical ($DASH_X, $DASH_Y)"
adb shell input swipe "$DASH_X" "$DASH_Y" "$DASH_X" "$DASH_Y" 150 || true
sleep 3
adb exec-out screencap -p > "$OUT/gameplay2.png" || true

PID2="$(adb shell pidof "$APP_ID" 2>/dev/null | tr -d '\r' | head -n 1)"
echo "pid after gameplay=$PID2" | tee "$OUT/pid-after.txt"
adb logcat -d > "$OUT/logcat.txt" || true
grep -i -E 'raylib|IRONWAVE|AndroidRuntime|FATAL|libc' "$OUT/logcat.txt" > "$OUT/logcat-filtered.txt" || true
tail -n 80 "$OUT/logcat-filtered.txt" || true

STATUS=0
if [ -z "$PID2" ]; then
  echo "==> Process died during gameplay"
  STATUS=1
fi
if grep -q -E 'FATAL EXCEPTION|Fatal signal|AndroidRuntime: FATAL' "$OUT/logcat.txt"; then
  echo "==> Crash signature found in logcat"
  STATUS=1
fi
if ! grep -q 'IRONWAVE: audio init' "$OUT/logcat.txt"; then
  echo "WARNING: expected 'IRONWAVE: audio init' log line not found"
fi
STARTED=0
if grep -q 'IRONWAVE: wave 1 start' "$OUT/logcat.txt"; then STARTED=1; fi
echo "gameplay_started=$STARTED" | tee "$OUT/gameplay-started.txt"
if [ "$STARTED" -ne 1 ]; then
  echo "==> START RUN tap did not start a run (see screenshots/coordinates)"
  STATUS=1
fi
if grep -q 'IRONWAVE: missing asset' "$OUT/logcat.txt"; then
  echo "==> Missing asset warning in logcat"
  STATUS=1
fi
if grep -q 'FILEIO: \[assets/[^]]*\] Failed to open' "$OUT/logcat.txt"; then
  echo "==> raylib failed to open an asset"
  STATUS=1
fi
echo "==> Smoke test finished (status=$STATUS)"
ls -la "$OUT"
exit "$STATUS"
