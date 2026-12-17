#!/usr/bin/env bash
# Runtime smoke test for the native Android APK, run inside the CI emulator
# (reactivecircus/android-emulator-runner). Covers:
#   - fullscreen surface + edge-to-edge adaptive canvas
#   - Settings screen from title: switch Automatic -> Manual, Back, relaunch
#     (persistence via ironwave_aim.cfg), dual-stick manual aim (left MOVE +
#     right AIM joystick), pause -> Settings -> switch back to Automatic ->
#     Back -> Resume (auto-aim/fire resumes, AIM stick hidden).
# Captures screenshots + logcat into emulator-out/ and fails on regressions.
#
# Fullscreen layout (Android, src/main.c):
#   InitWindow(0, 0) -> surface = full display resolution.
#   viewW = clamp(round(360 * W / H), 640, 1000); height = 360.
#   gameViewport = uniform-aspect fit of viewW x 360 into the window.
#   Menus/overlays keep 640x360 layout centred by uiOffX = (viewW - 640) / 2.
#   Gameplay controls overlay the game (no rails):
#     joystick centre = viewport (16% W, 69% H), radius = 11.5% H
#     2x2 action pad: 17.5% H buttons, 2% H gap, right edge 97.5% W,
#                     bottom edge 78% H (clears minimap at 82.8% H)
set -uo pipefail

APK="${APK_PATH:-dist/IRONWAVE-android-native.apk}"
OUT="${EMU_OUT_DIR:-emulator-out}"
APP_ID="io.github.ironwave.native"
ACTIVITY="${APP_ID}/android.app.NativeActivity"

mkdir -p "$OUT"
[ -f "$APK" ] || { echo "APK not found: $APK"; exit 1; }

# Dismiss a system "isn't responding" dialog (e.g. Pixel Launcher ANR during
# slow emulator boot) if it is covering the game. Taps "Wait" via uiautomator.
dismiss_system_dialog() {
  local focused xml="" wx="" wy=""
  focused="$(adb shell dumpsys window 2>/dev/null | tr -d '\r' | grep -m1 'mCurrentFocus' || true)"
  case "$focused" in
    *"Not Responding"*|*"not responding"*|*"Application Error"*|*"System UI"*)
      echo "==> Dismissing system dialog: $focused"
      adb shell uiautomator dump /sdcard/ui.xml >/dev/null 2>&1 || true
      xml="$(adb shell cat /sdcard/ui.xml 2>/dev/null | tr -d '\r' || true)"
      wx="$(printf '%s' "$xml" | python3 -c '
import re, sys
xml = sys.stdin.read()
for label in ("Wait", "Close app", "OK", "Dismiss"):
    m = re.search(r"text=\"%s\"[^>]*bounds=\"\[(\d+),(\d+)\]\[(\d+),(\d+)\]\"" % re.escape(label), xml)
    if m:
        x1, y1, x2, y2 = map(int, m.groups())
        print((x1 + x2) // 2, (y1 + y2) // 2)
        break
' 2>/dev/null || true)"
      if [ -n "$wx" ]; then
        # shellcheck disable=SC2086
        set -- $wx
        adb shell input tap "$1" "$2" >/dev/null 2>&1 || true
      else
        adb shell input keyevent KEYCODE_BACK >/dev/null 2>&1 || true
      fi
      sleep 1
      ;;
  esac
}

wait_for_game() {
  for _ in $(seq 1 45); do
    if adb logcat -d 2>/dev/null | grep -q 'IRONWAVE: flags'; then return 0; fi
    sleep 1
  done
  return 1
}

tap_phys() {
  # A background Pixel Launcher ANR dialog can pop up mid-test on slow emulators
  # and swallow taps; dismiss it before each tap.
  dismiss_system_dialog
  # swipe with identical endpoints holds the press ~150ms so a 60fps frame sees it
  adb shell input swipe "$1" "$2" "$1" "$2" "${3:-150}" >/dev/null 2>&1 || true
}

log_has() { adb logcat -d 2>/dev/null | grep -q "$1"; }

echo "==> Waiting for emulator"
adb wait-for-device
for _ in $(seq 1 90); do
  BOOTED="$(adb shell getprop sys.boot_completed 2>/dev/null | tr -d '\r')"
  [ "$BOOTED" = "1" ] && break
  sleep 1
done
echo "boot_completed=$(adb shell getprop sys.boot_completed 2>/dev/null | tr -d '\r')"
# Let the launcher/system UI settle after boot before rotating or launching.
sleep 8
adb shell input keyevent 82 >/dev/null 2>&1 || true
adb shell wm dismiss-keyguard >/dev/null 2>&1 || true
dismiss_system_dialog
# Suppress system crash/ANR dialogs (Pixel Launcher can ANR during slow boot).
adb shell settings put global hide_error_dialogs 1 >/dev/null 2>&1 || true

adb shell settings put global window_animation_scale 0 >/dev/null 2>&1 || true
adb shell settings put global transition_animation_scale 0 >/dev/null 2>&1 || true
adb shell settings put global animator_duration_scale 0 >/dev/null 2>&1 || true

echo "==> Installing $APK"
adb install -r "$APK" > "$OUT/install.log" 2>&1 || { cat "$OUT/install.log"; exit 1; }
cat "$OUT/install.log"

# Force the emulator display into landscape and let system rotation settle
# before launching. Otherwise a race between boot-time rotation and the
# fixed-landscape NativeActivity can leave Android in its size-compat
# letterbox window ("Tap to restart this app for a better view").
adb shell settings put system accelerometer_rotation 0 >/dev/null 2>&1 || true
adb shell settings put system user_rotation 1 >/dev/null 2>&1 || true
sleep 3
for _ in $(seq 1 20); do
  ORI="$(adb shell dumpsys input 2>/dev/null | tr -d '\r' | awk -F': ' '/SurfaceOrientation/ {print $2; exit}')"
  case "$ORI" in 1|3) echo "display landscape (SurfaceOrientation=$ORI)"; break ;; esac
  sleep 1
done
sleep 4
dismiss_system_dialog
adb logcat -c || true

echo "==> Launching $ACTIVITY"
adb shell am start -W -n "$ACTIVITY" > "$OUT/launch.log" 2>&1 || true
cat "$OUT/launch.log"
READY=0
if wait_for_game; then READY=1; fi
echo "game_initialized=$READY" | tee "$OUT/initialized.txt"
sleep 3
dismiss_system_dialog
sleep 1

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

# Emit physical coordinates for all UI / touch targets.
read -r VP_X VP_Y VP_W VP_H VIEW_W SCALE \
  START_X START_Y SET_T_X SET_T_Y \
  AUTO_X AUTO_Y MANUAL_X MANUAL_Y BACK_X BACK_Y \
  PAUSE_X PAUSE_Y P_SETTINGS_X P_SETTINGS_Y P_RESUME_X P_RESUME_Y \
  AIM_CX AIM_CY AIM_R PLAYER_SX PLAYER_SY < <(
  python3 - "$DISPW" "$DISPH" <<'PY'
import sys
w, h = map(float, sys.argv[1:3])
view_w = max(640, min(1000, int(round(360.0 * w / h))))
scale = min(w / view_w, h / 360.0)
vp_w, vp_h = view_w * scale, 360.0 * scale
vp_x, vp_y = (w - vp_w) / 2.0, (h - vp_h) / 2.0
ui_off = (view_w - 640.0) / 2.0
def mp(x, y):
    return vp_x + (x + ui_off) * scale, vp_y + y * scale
def gp(fx, fy):
    return vp_x + fx * vp_w, vp_y + fy * vp_h
start = mp(320, 154 + 27 / 2.0)            # Android title START RUN centre
settings_title = mp(320, 211 + 19 / 2.0)   # Android title SETTINGS centre
set_manual = mp(330 + 113, 74 + 73)        # settings MANUAL AIM card centre
set_auto = mp(84 + 113, 74 + 73)           # settings AUTOMATIC AIM card centre
set_back = mp(320, 260 + 14)               # settings BACK centre
p_resume = mp(320, 92 + 11)                # pause RESUME centre
p_settings = mp(320, 118 + 10)             # pause SETTINGS centre
btn = vp_h * 0.175
gap = vp_h * 0.02
right = vp_x + vp_w * 0.975
bottom = vp_y + vp_h * 0.78
pause_btn = (right - btn * 0.5, bottom - btn * 0.5)  # II button (bottom-right)
# Manual-mode dual-stick layout (matches src/main.c AndroidComputeControls):
# left MOVE stick bottom-left at (0.16 W, 0.69 H) r=0.115 H; right AIM stick on
# the right side directly above the 2x2 action pad (centred over the pad),
# centre y=0.285 H, r=0.10 H. Player screen pos ~ viewport (centerX - 24px
# look-ahead, centerY).
_pad_btn = vp_h * 0.175
_pad_gap = vp_h * 0.02
_pad_grid_w = _pad_btn * 2.0 + _pad_gap
aim_cx, aim_cy = (vp_x + vp_w * 0.975) - _pad_grid_w * 0.5, vp_y + vp_h * 0.285
aim_r = vp_h * 0.10
player_sx, player_sy = vp_x + (view_w * 0.5 - 24.0) * scale, vp_y + vp_h * 0.5
vals = [vp_x, vp_y, vp_w, vp_h, view_w, scale,
        *start, *settings_title, *set_auto, *set_manual, *set_back,
        *pause_btn, *p_settings, *p_resume,
        aim_cx, aim_cy, aim_r, player_sx, player_sy]
print(" ".join(str(int(round(v))) for v in vals))
PY
)
echo "viewport=(${VP_X},${VP_Y}) ${VP_W}x${VP_H} viewW=${VIEW_W} scale=${SCALE}"
echo "start=(${START_X},${START_Y}) titleSettings=(${SET_T_X},${SET_T_Y}) auto=(${AUTO_X},${AUTO_Y}) manual=(${MANUAL_X},${MANUAL_Y}) back=(${BACK_X},${BACK_Y})"
echo "pauseBtn=(${PAUSE_X},${PAUSE_Y}) pauseSettings=(${P_SETTINGS_X},${P_SETTINGS_Y}) resume=(${P_RESUME_X},${P_RESUME_Y})"
echo "aimStick=(${AIM_CX},${AIM_CY}) r=${AIM_R} player=(${PLAYER_SX},${PLAYER_SY})"

# Virtual 360p overlap check: dual-stick controls must not intersect HUD,
# hint strip, action buttons or each other.
if ! python3 - "$VIEW_W" <<'PY'
import sys
viewW = float(sys.argv[1]); vh = 360.0
def ov(a, b):
    return not (a[0]+a[2] <= b[0] or b[0]+b[2] <= a[0] or a[1]+a[3] <= b[1] or b[1]+b[3] <= a[1])
def bbox(cx, cy, r):
    return (cx-r, cy-r, 2*r, 2*r)
move_c = (viewW * 0.16, vh * 0.69)
radius = vh * 0.115
btn = vh * 0.175; gap = vh * 0.02; grid_w = 2 * btn + gap
gx = viewW * 0.975 - grid_w; gy = vh * 0.78 - (2 * btn + gap)
aim_c = (viewW * 0.975 - grid_w * 0.5, vh * 0.285)
aim_radius = vh * 0.10
btns = [(gx, gy, btn, btn), (gx+btn+gap, gy, btn, btn), (gx, gy+btn+gap, btn, btn), (gx+btn+gap, gy+btn+gap, btn, btn)]
hud = {
    "health": (10, 8, 186, 40),
    "wave_boss": (viewW/2 - 118, 6, 236, 42),
    "score": (viewW - 196, 8, 186, 40),
    "weapons": (10, 310, 214, 42),
    "minimap": (viewW - 92, 298, 82, 54),
}
for tag, txt in (("hint_auto", "JOYSTICK MOVE  //  AUTO-AIM FIRE  //  DASH  //  GUN  //  SWAP"),
                 ("hint_manual", "L STICK MOVE // R STICK AIM+FIRE // DASH // GUN // SWAP")):
    w = min(max(len(txt) * 6 - 1 + 14, 320), viewW - 16)
    hud[tag] = (viewW/2 - w/2, 56, w, 15)
move_box, move_hit = bbox(*move_c, radius), bbox(*move_c, radius * 1.15)
aim_box, aim_hit = bbox(*aim_c, aim_radius), bbox(*aim_c, aim_radius * 1.15)
# AIM label bbox (approx; sits above the aim ring below the score panel)
aim_label = (aim_c[0] - 20, aim_c[1] - aim_radius - 10.1 * 0.95 - 10.1 * 0.5, 40, 10.1)
bad = []
for cname, cbox in (("aim", aim_box), ("aim_hit", aim_hit), ("move", move_box), ("move_hit", move_hit)):
    for hname, hbox in hud.items():
        if ov(cbox, hbox): bad.append((cname, hname))
    for i, b in enumerate(btns):
        if ov(cbox, b): bad.append((cname, "btn%d" % i))
if ov(aim_box, move_box) or ov(aim_hit, move_hit): bad.append(("aim", "move"))
for hname in ("hint_auto", "hint_manual", "score"):
    if ov(aim_label, hud[hname]): bad.append(("aim_label", hname))
print("geometry_overlaps=" + ("NONE" if not bad else str(bad)))
sys.exit(1 if bad else 0)
PY
then
  echo "==> Dual-stick/HUD geometry overlap detected"
  exit 1
fi

# ---------------------------------------------------------------------------
# 1. Title -> Settings -> MANUAL AIM -> Back (saves config)
# ---------------------------------------------------------------------------
for _ in 1 2 3; do
  tap_phys "$SET_T_X" "$SET_T_Y"
  sleep 1
  if log_has 'IRONWAVE: settings open from title'; then break; fi
done
sleep 1
adb exec-out screencap -p > "$OUT/settings-auto.png" || true

for _ in 1 2 3; do
  tap_phys "$MANUAL_X" "$MANUAL_Y"
  sleep 1
  if log_has 'IRONWAVE: aim mode saved -> manual'; then break; fi
done
sleep 1
adb exec-out screencap -p > "$OUT/settings-manual.png" || true

for _ in 1 2 3; do
  tap_phys "$BACK_X" "$BACK_Y"
  sleep 1
  if log_has 'IRONWAVE: settings closed -> title'; then break; fi
done
sleep 1
adb exec-out screencap -p > "$OUT/title-manual.png" || true

# ---------------------------------------------------------------------------
# 2. Persistence across relaunch: force-stop + start, expect manual loaded
# ---------------------------------------------------------------------------
adb logcat -d > "$OUT/logcat-phase1.txt" || true
adb shell am force-stop "$APP_ID" >/dev/null 2>&1 || true
sleep 1
adb logcat -c || true
echo "==> Relaunching to verify aim mode persistence"
adb shell am start -W -n "$ACTIVITY" > "$OUT/launch2.log" 2>&1 || true
cat "$OUT/launch2.log"
READY2=0
if wait_for_game; then READY2=1; fi
echo "game_relaunched=$READY2" | tee "$OUT/relaunched.txt"
sleep 3
dismiss_system_dialog
sleep 1
PID2="$(adb shell pidof "$APP_ID" 2>/dev/null | tr -d '\r' | head -n 1)"
echo "pid after relaunch=$PID2" | tee "$OUT/pid-relaunch.txt"
adb exec-out screencap -p > "$OUT/title-after-relaunch.png" || true

# ---------------------------------------------------------------------------
# 3. Start run in MANUAL mode -> hold/drag to aim + fire
# ---------------------------------------------------------------------------
for _ in 1 2 3; do
  tap_phys "$START_X" "$START_Y"
  sleep 0.5
  if log_has 'IRONWAVE: wave 1 start'; then break; fi
done
sleep 1.6
adb exec-out screencap -p > "$OUT/manual-idle.png" || true
cp -f "$OUT/manual-idle.png" "$OUT/gameplay-manual.png" 2>/dev/null || true
cp -f "$OUT/manual-idle.png" "$OUT/pre-aim.png" 2>/dev/null || true

# Pick an enemy in the screenshot as the aim direction target (optional, needs
# Pillow): detect red/orange enemy pixels away from HUD/controls/player and
# cluster them. Falls back to pointing the AIM stick to the right.
AIM_TGT_X="$((PLAYER_SX + 160))"
AIM_TGT_Y="$PLAYER_SY"
AIM_SRC="fallback"
if python3 -c "import PIL" 2>/dev/null; then
  for _ in 1 2 3; do
    [ -f "$OUT/pre-aim.png" ] || adb exec-out screencap -p > "$OUT/pre-aim.png" || true
    DET="$(python3 - "$OUT/pre-aim.png" "$VP_X" "$VP_Y" "$VP_W" "$VP_H" <<'PY'
import sys
try:
    from PIL import Image
except Exception:
    sys.exit(0)
path = sys.argv[1]
vx, vy, vw, vh = map(float, sys.argv[2:6])
im = Image.open(path).convert("RGB")
px = im.load()
pcx, pcy = vx + vw * 0.5, vy + vh * 0.5
pts = []
x0, x1 = int(vx + vw * 0.06), int(vx + vw * 0.94)
y0, y1 = int(vy + vh * 0.24), int(vy + vh * 0.88)
for y in range(y0, y1, 2):
    for x in range(x0, x1, 2):
        if x < vx + vw * 0.26 and y > vy + vh * 0.52: continue   # move stick
        if x > vx + vw * 0.79 and y > vy + vh * 0.38: continue   # action pad
        if (x - pcx) ** 2 + (y - pcy) ** 2 < (vh * 0.06) ** 2: continue  # player sprite
        r, g, b = px[x, y]
        # Grunt/wave-1 enemy palette (red/orange body, g>=62 excludes the BOOM
        # LOBBER crate's red button g=56; excludes amber UI / labels).
        if r >= 180 and 62 <= g <= 125 and r - g >= 80 and r - b >= 60:
            pts.append((x, y))
clusters = []
for x, y in pts:
    placed = False
    for c in clusters:
        if abs(x - c[0] / c[2]) < 70 and abs(y - c[1] / c[2]) < 70:
            c[0] += x; c[1] += y; c[2] += 1
            placed = True
            break
    if not placed:
        clusters.append([x, y, 1])
clusters.sort(key=lambda c: c[2], reverse=True)
for c in clusters:
    if c[2] >= 25:
        print(int(round(c[0] / c[2])), int(round(c[1] / c[2])))
        break
PY
)"
    if [ -n "${DET:-}" ]; then
      read -r AIM_TGT_X AIM_TGT_Y <<< "$DET"
      AIM_SRC="detected"
      echo "==> Detected enemy direction target: ($AIM_TGT_X, $AIM_TGT_Y)"
      break
    fi
    rm -f "$OUT/pre-aim.png"
    adb exec-out screencap -p > "$OUT/pre-aim.png" || true
    sleep 0.2
  done
fi
# Push the right AIM joystick from its centre toward the enemy direction.
read -r AIM_START_X AIM_START_Y AIM_END_X AIM_END_Y < <(
  python3 - "$AIM_TGT_X" "$AIM_TGT_Y" "$PLAYER_SX" "$PLAYER_SY" "$AIM_CX" "$AIM_CY" "$AIM_R" <<'PY'
import math, sys
ex, ey, px, py, acx, acy, ar = map(float, sys.argv[1:8])
dx, dy = ex - px, ey - py
mag = math.hypot(dx, dy) or 1.0
dx /= mag; dy /= mag
print(int(round(acx)), int(round(acy)), int(round(acx + dx * ar * 0.88)), int(round(acy + dy * ar * 0.88)))
PY
)
echo "==> Pushing AIM stick ($AIM_START_X,$AIM_START_Y) -> ($AIM_END_X,$AIM_END_Y) [$AIM_SRC]"
adb shell input swipe "$AIM_START_X" "$AIM_START_Y" "$AIM_END_X" "$AIM_END_Y" 1600 >/dev/null 2>&1 &
SWEEP_PID=$!
sleep 0.95
adb exec-out screencap -p > "$OUT/manual-aiming.png" || true
wait "$SWEEP_PID" 2>/dev/null || true
sleep 0.45
adb exec-out screencap -p > "$OUT/manual-after-release.png" || true

# ---------------------------------------------------------------------------
# 4. Pause (II) -> Settings -> AUTOMATIC AIM -> Back -> Resume
# ---------------------------------------------------------------------------
for _ in 1 2 3; do
  tap_phys "$PAUSE_X" "$PAUSE_Y"
  sleep 0.8
  if log_has 'IRONWAVE: pause game'; then break; fi
done
sleep 0.6
adb exec-out screencap -p > "$OUT/paused.png" || true

for _ in 1 2 3; do
  tap_phys "$P_SETTINGS_X" "$P_SETTINGS_Y"
  sleep 1
  if log_has 'IRONWAVE: settings open from pause'; then break; fi
done
sleep 1
adb exec-out screencap -p > "$OUT/pause-settings.png" || true

for _ in 1 2 3; do
  tap_phys "$AUTO_X" "$AUTO_Y"
  sleep 1
  if log_has 'IRONWAVE: aim mode saved -> auto'; then break; fi
done
sleep 1
adb exec-out screencap -p > "$OUT/pause-settings-auto.png" || true

for _ in 1 2 3; do
  tap_phys "$BACK_X" "$BACK_Y"
  sleep 1
  if log_has 'IRONWAVE: settings closed -> pause'; then break; fi
done
sleep 0.8
adb exec-out screencap -p > "$OUT/pause-after-settings.png" || true

for _ in 1 2 3; do
  tap_phys "$P_RESUME_X" "$P_RESUME_Y"
  sleep 1.2
  if log_has 'IRONWAVE: resume game'; then break; fi
done
sleep 1.4
adb exec-out screencap -p > "$OUT/auto-play.png" || true
sleep 2.0
adb exec-out screencap -p > "$OUT/auto-play2.png" || true

PID3="$(adb shell pidof "$APP_ID" 2>/dev/null | tr -d '\r' | head -n 1)"
echo "pid after gameplay=$PID3" | tee "$OUT/pid-after.txt"
adb logcat -d > "$OUT/logcat-phase2.txt" || true
cat "$OUT/logcat-phase1.txt" "$OUT/logcat-phase2.txt" > "$OUT/logcat.txt" 2>/dev/null || true
grep -i -E 'raylib|IRONWAVE|AndroidRuntime|FATAL|libc' "$OUT/logcat.txt" > "$OUT/logcat-filtered.txt" || true
tail -n 60 "$OUT/logcat-filtered.txt" || true
# Optional: config file check via run-as (works only on debuggable builds).
adb shell run-as "$APP_ID" cat files/ironwave_aim.cfg > "$OUT/aim-config.txt" 2> "$OUT/aim-config.err" || true

STATUS=0
check_contains() { # file pattern label
  if grep -q "$2" "$1"; then echo "$3=1"; else echo "==> MISSING $3 (pattern: $2)"; STATUS=1; fi
}
if [ "$READY" -ne 1 ] || [ "$READY2" -ne 1 ]; then echo "==> Game init logs not observed"; STATUS=1; fi
if [ -z "$PID3" ]; then echo "==> Process died during gameplay"; STATUS=1; fi
if grep -q -E 'FATAL EXCEPTION|Fatal signal|AndroidRuntime: FATAL' "$OUT/logcat.txt"; then
  echo "==> Crash signature found in logcat"; STATUS=1
fi
if ! grep -q 'IRONWAVE: audio init' "$OUT/logcat.txt"; then
  echo "WARNING: expected 'IRONWAVE: audio init' log line not found"
fi
if grep -q 'IRONWAVE: missing asset' "$OUT/logcat.txt"; then echo "==> Missing asset warning"; STATUS=1; fi
if grep -q 'FILEIO: \[assets/[^]]*\] Failed to open' "$OUT/logcat.txt"; then echo "==> raylib failed to open an asset"; STATUS=1; fi
check_contains "$OUT/logcat-phase1.txt" 'IRONWAVE: aim mode default auto' 'default_auto'
check_contains "$OUT/logcat-phase1.txt" 'IRONWAVE: settings open from title' 'settings_from_title'
check_contains "$OUT/logcat-phase1.txt" 'IRONWAVE: aim mode saved -> manual' 'saved_manual'
check_contains "$OUT/logcat-phase1.txt" 'IRONWAVE: settings closed -> title' 'settings_back_title'
check_contains "$OUT/logcat-phase2.txt" 'IRONWAVE: aim mode loaded -> manual' 'persisted_manual'
check_contains "$OUT/logcat-phase2.txt" 'IRONWAVE: wave 1 start' 'gameplay_started'
check_contains "$OUT/logcat-phase2.txt" 'IRONWAVE: pause game' 'paused'
check_contains "$OUT/logcat-phase2.txt" 'IRONWAVE: settings open from pause' 'settings_from_pause'
check_contains "$OUT/logcat-phase2.txt" 'IRONWAVE: aim mode saved -> auto' 'saved_auto'
check_contains "$OUT/logcat-phase2.txt" 'IRONWAVE: settings closed -> pause' 'settings_back_pause'
check_contains "$OUT/logcat-phase2.txt" 'IRONWAVE: resume game' 'resumed'
# Verify raylib created a full-display-resolution surface (no 16:9 letterbox).
if grep -q "Screen size:.*${DISPW} x ${DISPH}" "$OUT/logcat-phase2.txt"; then
  echo "fullscreen_surface=1 (${DISPW}x${DISPH})" | tee "$OUT/fullscreen.txt"
else
  echo "==> raylib screen size does not match display ${DISPW}x${DISPH}"
  grep -E "Screen size|Render size|Upscaling|Downscaling" "$OUT/logcat-phase2.txt" | tail -n 10
  STATUS=1
fi
echo "==> Smoke test finished (status=$STATUS)"
ls -la "$OUT"
exit "$STATUS"
