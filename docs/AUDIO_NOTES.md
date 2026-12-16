> **AI disclosure:** IRONWAVE's audio (music + SFX) is AI-generated: it was synthesized with the Python/numpy script `tools/gen_audio.py` by an AI agent. No human composed or recorded these tracks.

# IRONWAVE Audio & Fullscreen Notes

## Root cause of "I can't hear anything"
1. **Relative asset paths**: the game loaded `assets/audio/*.wav` and `assets/sprites/*.png`
   relative to the process CWD. Launching the binary from anywhere other than the project
   root (e.g. via its absolute path, a desktop launcher, or `build/`) made every asset lookup
   fail silently: no music, no SFX, no sprites.
2. **`IRONWAVE_MUTE=1` test instances**: background QA instances were running with
   `IRONWAVE_MUTE=1`, which forces master volume to `0.0`. They have been removed; the game
   itself defaults to unmuted master volume `1.0`.
3. The OS audio stack itself was healthy: PipeWire/PulseAudio default sink
   `alsa_output.pci-0000_03_00.6.analog-stereo` at 100% volume, unmuted; `IsAudioDeviceReady()`
   returns 1; all 23 SFX and 3 music tracks load (`sfx=23/23 music=3/3`).

### Verification evidence
- Unmuted launch from the project root showed an active, unmuted `ironwave` stream in
  `wpctl status` / `pactl list sink-inputs` routed to the analog stereo sink.
- Recording the sink monitor (`pw-cat --record --target alsa_output...monitor`) for 2 s while
  the menu music played produced non-silent audio: 85,504 frames, RMS ~0.0496, peak ~0.2978.
- Launching the binary from `/tmp` now resolves sprites/audio through the executable-relative
  fallback (`/home/rafay/Projects/ironwave/build/../assets/...`).

## Fixes
- `ResolveAssetPath()` in `src/main.c` searches CWD, executable directory, executable
  dir/.., executable dir/../.., then `/home/rafay/Projects/ironwave/`; used by `AudioInit`
  and `LoadTexAsset`. Missing assets log clear warnings.
- Audio defaults: master `1.0`, `muted=false`, music base volume `0.60` (was `0.50`).
- All loaded music streams get `UpdateMusicStream()` every frame; music switches
  menu -> battle -> boss -> battle are logged (`IRONWAVE: music track -> ...`).
- Global `M` mute toggle (single handler per frame) and `IRONWAVE_MUTE=1` still supported
  but logs a warning. Title screen shows `AUDIO: ON [M]` / `AUDIO: OFF [M]` / device warning.
- `run.sh` at project root cds to its own directory and launches `./build/ironwave`
  without any mute environment variables.

## Fullscreen
- Centralized `UpdateFullscreenHotkeys()` runs every frame in every game state:
  `F11`, `Shift+Enter` (left/right shift, Enter or KP Enter), and `Alt+Enter` toggle
  fullscreen once per press. Removed the scattered per-state handlers.
- Shift/Alt+Enter sets `fsConsumedEnter` so the title screen does not start a run and the
  game-over screen does not retry on the same keypress.
- Clickable `FULLSCREEN [F11]` buttons on the title footer and pause overlay; 640x360 canvas
  scaling/letterboxing and mouse mapping use the live window size, so they stay correct.
- Observed under KWin/XWayland (:0): 1280x720 @ (320,152) -> F11/Shift+Enter ->
  1920x1080 @ (0,0) -> Shift+Enter/F11 -> 1280x720 @ (320,152), repeatable. Shift+Enter on
  the title screen toggled fullscreen and did not emit `MENUSTART` or start wave 1.
