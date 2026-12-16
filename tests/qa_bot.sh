#!/usr/bin/env bash
# IRONWAVE automated bot smoke test.
# Requires an X display (uses the real windowed game, muted). Does not touch ironwave.sav
# unless the game ends a run (bot mode auto-restarts and saves); it backs up the save first.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

DURATION="${1:-35}"
LOG="${2:-/tmp/ironwave_qa_bot.log}"
SAVE_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/ironwave"
SAVE_PATH="$SAVE_DIR/ironwave.sav"
SAVEBACKUP=""
if [ -f "$SAVE_PATH" ]; then SAVEBACKUP="$(mktemp)"; cp "$SAVE_PATH" "$SAVEBACKUP"; fi

echo "[qa_bot] running bot for ${DURATION}s (muted, god mode) -> $LOG"
IRONWAVE_BOT=1 IRONWAVE_GOD=1 IRONWAVE_MUTE=1 timeout "${DURATION}s" ./build/ironwave > "$LOG" 2>&1
STATUS=$?
if [ -n "$SAVEBACKUP" ]; then mkdir -p "$SAVE_DIR"; mv "$SAVEBACKUP" "$SAVE_PATH"; else rm -f "$SAVE_PATH"; fi

echo "[qa_bot] exit status: $STATUS (124 = timed out as expected)"
WAVES_STARTED=$(grep -c 'IRONWAVE: wave .* start' "$LOG" || true)
WAVES_CLEARED=$(grep -c 'IRONWAVE: wave .* cleared' "$LOG" || true)
BOSSES=$(grep -c 'IRONWAVE: boss defeated' "$LOG" || true)
ERRORS=$(grep -c -i -E 'segmentation|assert|fatal|abort|SIGSEGV' "$LOG" || true)
echo "[qa_bot] waves started: $WAVES_STARTED | waves cleared: $WAVES_CLEARED | bosses defeated: $BOSSES | crash markers: $ERRORS"
grep 'IRONWAVE:' "$LOG" | tail -25

if [ "$ERRORS" -ne 0 ]; then echo "[qa_bot] FAIL: crash markers found"; exit 1; fi
if [ "$WAVES_CLEARED" -lt 1 ]; then echo "[qa_bot] FAIL: no wave was cleared"; exit 1; fi
if [ "$STATUS" -ne 124 ] && [ "$STATUS" -ne 0 ]; then echo "[qa_bot] FAIL: unexpected exit status"; exit 1; fi
echo "[qa_bot] PASS"
