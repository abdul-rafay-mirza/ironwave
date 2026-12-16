#!/usr/bin/env bash
# IRONWAVE keyboard/fullscreen UI QA driver (X11/XWayland + xdotool + ImageMagick import).
# Screenshots are written to tests/out/. Runs muted. Restores ironwave.sav afterwards.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
OUT="$ROOT/tests/out"
mkdir -p "$OUT"
SAVE_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/ironwave"
SAVE_PATH="$SAVE_DIR/ironwave.sav"
SAVEBACKUP=""
if [ -f "$SAVE_PATH" ]; then SAVEBACKUP="$(mktemp)"; cp "$SAVE_PATH" "$SAVEBACKUP"; fi
cleanup() {
    if [ -n "${PID:-}" ] && kill -0 "$PID" 2>/dev/null; then kill "$PID" 2>/dev/null; fi
    if [ -n "$SAVEBACKUP" ]; then mkdir -p "$SAVE_DIR"; mv "$SAVEBACKUP" "$SAVE_PATH"; else rm -f "$SAVE_PATH"; fi
}
trap cleanup EXIT

launch() {
    IRONWAVE_MUTE=1 ./build/ironwave "$@" > "$OUT/game.log" 2>&1 &
    PID=$!
    sleep 2
    WID=$(xdotool search --onlyvisible --name IRONWAVE | head -1)
    if [ -z "${WID:-}" ]; then echo "FAIL: no IRONWAVE window found"; exit 1; fi
    xdotool windowfocus --sync "$WID" 2>/dev/null
    sleep 0.3
}
key() {
    xdotool key --window "$WID" "$1"
    sleep "${2:-0.6}"
}
shot() {
    import -window "$WID" "$OUT/$1.png"
    echo "screenshot: tests/out/$1.png"
}
geom() {
    eval "$(xdotool getwindowgeometry --shell "$WID")"
    echo "$WIDTH x $HEIGHT at $X,$Y"
}

echo "== title / how-to-play / quit (keyboard navigation) =="
rm -f "$SAVE_PATH"
launch
shot 01_title
key s; shot 02_title_howto_selected
key Return; sleep 0.4; shot 03_howto
grep -q 'wave 1 start' "$OUT/game.log" && { echo "FAIL: Enter on How-to-play started the game"; exit 1; }
key Escape; shot 04_title_back
key s; key Return; sleep 0.7
if kill -0 "$PID" 2>/dev/null; then echo "FAIL: Quit did not exit the game"; exit 1; fi
echo "menu keyboard flow OK"

echo "== start run, fullscreen hotkeys, pause =="
launch
geom
shot 05_wave1_banner
key F11 0.9; echo -n "after F11: "; geom; shot 06_fullscreen_playing
key shift+Return 0.9; echo -n "after Shift+Enter: "; geom; shot 07_windowed_again
key Escape 0.5; shot 08_paused
key Escape 0.5
key F11 0.9; echo -n "after F11 (2nd): "; geom
key shift+Return 0.9; echo -n "after Shift+Enter (2nd): "; geom
key Escape 0.5
if [ -f "$OUT/game.log" ]; then
    grep -E 'IRONWAVE: flags|FULLSCREEN|fullscreen|audio|Audio' "$OUT/game.log" | head -10
fi
echo "UI QA driver finished (inspect tests/out/*.png)"
