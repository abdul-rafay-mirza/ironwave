# IRONWAVE

**A top-down pixel-art arena wave shooter written in C with [raylib](https://www.raylib.com/).**

You are the last foundry knight in the Cog-7 district. The clockwork swarm is flooding the
arena in endless waves. Grab a new gun from supply crates, stack upgrades after every wave,
dash through bullet patterns, and scrap the Foreman every fifth wave.

Everything you see and hear is original and generated from scratch for this project:
hand-built 640×360 pixel art rendered on a 1280×720 (or fullscreen) canvas, a custom 5×7
bitmap pixel font, procedural pixel sprites, and a fully synthesized 3-track synthwave
soundtrack plus 23 sound effects.

---

## Quick start

```bash
cd /home/rafay/Projects/ironwave
./run.sh          # or: make run
```

`run.sh` changes into the game directory before launching, so audio and sprites are always
found. You can also run `./build/ironwave` from the project root, or from anywhere (the game
resolves its assets relative to the executable as a fallback).

**Requirements to rebuild:** a C11 compiler, `make`, `pkg-config`, and raylib 6.x
(`libraylib` / `raylib.pc`). On this machine raylib is already installed system-wide.
The prebuilt binary lives at `build/ironwave`.

```bash
make              # compile build/ironwave
make clean        # remove the build directory
make verify-audio # re-check all WAV files and loop seams
make verify-sprites
```

**Audio note:** the game starts unmuted. If you hear nothing, press **M** (the title screen
shows `AUDIO ON/OFF`), check your system volume/output device, and make sure no stale test
process with `IRONWAVE_MUTE=1` is running. See `docs/AUDIO_NOTES.md` for the audio setup
and diagnostics.

---

## Controls

| Action | Input |
|---|---|
| Move | **W A S D** or **Arrow keys** |
| Aim | **Mouse** |
| Fire (hold) | **Left mouse button** |
| Dash (invulnerable during dash) | **Space** or **Left Shift** |
| Swap between Rivet Pistol and special gun | **Q** |
| Take a gun from a nearby supply crate | **E** |
| Pick an upgrade card | **Left click** or **1 / 2 / 3** |
| Pause / resume | **Esc** or **P** |
| Toggle fullscreen | **F11** or **Shift + Enter** (also Alt+Enter / on-screen controls) |
| Mute / unmute | **M** |
| Screenshot (in-game) | **F12** (saved to `screenshots/`) |
| Debug overlay (optional) | **F3** |

Menus work with the keyboard as well: **Enter** starts a run / confirms, **Esc** goes back.
The title screen has clickable **Start Run**, **How to Play**, and **Quit** buttons, and the
pause and game-over screens have clickable buttons too.

---

## What is in the game

### Core loop
- 100 HP foundry knight; **5.5 px** radius hurtbox so grazing feels fair.
- Endless waves with escalating enemy counts, HP, and damage.
- Every **5th wave** is a boss wave: **The Foreman** (then Foreman Mk-II, Prime, Omega…).
- Clearing a wave **vacuum-collects leftover scrap** and opens a choice of **1 of 3 upgrade
  cards** (13 different upgrades, each with 2–5 levels; upgrades stack for the whole run).
- Each wave starts with **2 supply crates** (3 on boss waves). Each crate holds one of the
  four special guns with full ammo. Walking over a crate and pressing **E** replaces your
  current special gun (the pistol is always available as a fallback).
- When a special gun runs out of ammo it is discarded and you automatically switch back to
  the infinite-ammo Rivet Pistol.

### Weapons

| Weapon | Damage | Fire rate | Ammo | Notes |
|---|---|---|---|---|
| **Rivet Pistol** | 9 | 4.8/s | Infinite | Reliable all-rounder, always in slot 1. |
| **Scattergun** | 6 × 6 pellets | 1.55/s | 20 | Wide cone, heavy knockback and muzzle shake. |
| **Rattler SMG** | 4.5 | 11/s | 120 | Shreds swarms and bosses at close range. |
| **Rail Driver** | 48 | 1.2/s | 14 | Fast piercing slug; pierces 3 enemies before upgrades. |
| **Boom Lobber** | 14 + 34 splash | 1.15/s | 9 | Arcing-feel explosive shells (36 px blast radius). |

### Enemies

| Enemy | Behavior |
|---|---|
| **Grunt** | Rust-red clockwork beetle. Steady chaser; the swarm's bread and butter. |
| **Runner** | Fast acid-green drone that weaves side-to-side. Fragile. |
| **Spitter** | Violet orb-drone that keeps its distance and charges a telegraphed orb shot. Elites fire a 3-way spread. |
| **Splitter** | Orange blob-bot that bursts into **two mini swarmers** when killed. |
| **Brute** | Blue-grey furnace golem. Slow until it locks a red charge line, then charges. Armored and knockback-resistant. |
| **Mini** | Tiny fast spawn from Splitters. |
| **The Foreman** | Boss. Radial bullet bursts, aimed fan shots, a tracked charge attack, and (from the second boss on) summons. Enrages below 50% HP with faster attacks and denser patterns. |

All elite enemies (from wave 4 onward) are larger, golden-aura'd, have more HP and damage,
and drop extra scrap and a better chance of health. Every attack with a wind-up has a
visible red/pink telegraph on the floor.

### Upgrades (13 total)

| Upgrade | Effect per level | Max |
|---|---|---|
| Sharp Rounds | All damage +20% | 5 |
| Oiled Trigger | Fire rate +15% | 5 |
| Twin Barrel | +1 projectile per shot (pistols fan, shotguns add pellets) | 2 |
| AP Core | Bullets pierce +1 enemy | 3 |
| Lucky Lens | +10% crit chance (crits deal ×2 and are larger/brighter) | 5 |
| Light Frame | Move speed +10% | 4 |
| Plate Armor | Max HP +25 and heal 25 | 5 |
| Quick Dash | Dash cooldown −15% (dash also grants brief invulnerability) | 4 |
| Magnet Coil | Scrap pull radius +40%, scrap value +10% | 3 |
| Vampiric Gear | 6% chance on hit to heal 3 HP | 3 |
| Volatile Core | +12% chance for shots to explode on impact | 4 |
| Nanite Repair | Regenerate 0.5 HP/s, and heal 12 HP after each wave | 4 |
| Tungsten Tips | Bullet speed +20% | 3 |

When every upgrade is maxed, the card pool falls back to **Field Repair** (+40 HP) and
**Scrap Cache** (+500 score).

### Scoring & saves
- Score comes from kills (elites ×3, bosses ×500 × boss tier) and collected scrap.
- High score, best wave, total runs, and total kills are saved to `ironwave.sav` in the
  project directory when a run ends. The title screen shows your best score and wave.
- Items dropped: scrap bolts (home in on you within magnet range or at wave clear), health
  canisters (heal 20), and the wave's weapon supply crates.

### Presentation & feel
- **Native 640×360 canvas** rendered to a `RenderTexture2D` and scaled with nearest-neighbor
  filtering, letterboxed to any window size or fullscreen resolution.
- Hand-built 5×7 pixel font for all text, crisp paneled HUD with corner brackets.
- Custom pixel-art sprites: 2-frame animations for the player, all enemies, and the boss;
  4 floor tile variants; tileable walls; gear pylons; weapon crates; medkit.
- Animated arena backdrop with giant rotating gears and drifting embers for menus.
- Camera look-ahead toward the mouse, clamped to a 1600×1024 world with a foundry emblem in
  the center and four solid gear pylons for cover and bullet blocking.
- Juice: screen shake, hit flashes, knockback, muzzle flashes, shell casings, dash
  afterimages, expanding shockwave rings, smoke, floating damage numbers, crit pops,
  low-HP vignette, hit flash, crate glow beams, minimap, boss bar, wave banners, and full
  upgrade/pause/game-over overlays.
- Pause shows your current build. Upgrade choices are also shown before the next wave.
- Title, how-to-play manual (enemy briefing with sprites), pause, upgrade, and game-over
  screens.

---

## Project layout

```
ironwave/
├── run.sh                    # launcher (cd's to project root, starts build/ironwave)
├── Makefile                  # build, run, asset regen and verification targets
├── README.md
├── src/
│   ├── main.c                # game logic, rendering, UI, audio + asset loading
│   └── font.h                # 5×7 bitmap pixel font renderer
├── assets/
│   ├── audio/                # 23 SFX + 3 looping music WAVs + manifest.txt
│   └── sprites/              # 15 PNGs + manifest.txt
├── docs/
│   ├── AUDIO_NOTES.md        # audio troubleshooting + loudness notes
│   ├── AUDIO_CONTRACT.md     # sound design brief
│   ├── SPRITE_CONTRACT.md    # sprite design brief
│   └── sprite_preview.png    # 4× contact sheet
├── tools/
│   ├── gen_audio.py          # deterministic numpy synth/music generator (also --verify)
│   ├── gen_sprites.py        # deterministic pixel-art PNG generator
│   └── verify_sprites.py     # checks sprite sizes/modes
├── build/ironwave            # compiled binary
├── ironwave.sav              # high score save (created after first run)
└── screenshots/              # F12 screenshots
```

## Regenerating assets

```bash
python3 tools/gen_audio.py          # all 26 WAVs (~35 s)
python3 tools/gen_audio.py --verify # verify existing WAVs, loudness, loop seams
python3 tools/gen_sprites.py        # all PNGs + docs/sprite_preview.png
```

- Audio is written with Python + numpy only (standard `wave` writer), 16-bit PCM at 32 kHz.
  SFX are mono, music is stereo. Music tracks are sample-exact seamless loops composed on
  bar boundaries; peaks are around −3 dBFS with no clipping.
- Sprites are drawn on exact pixels with PIL; no anti-aliasing or external art.

## Developer / QA flags

These environment variables exist for automated testing and debugging. Normal play does
not need them.

| Variable | Effect |
|---|---|
| `IRONWAVE_AUTOSTART=1` | Skip the title screen and start a run immediately. |
| `IRONWAVE_WAVE=N` | Start at wave N (clean arena, base stats — great for testing a boss, e.g. `IRONWAVE_WAVE=5`). |
| `IRONWAVE_BOT=1` | Auto-play bot (aims/shoots/moves/dashes, takes upgrades). Combine with `IRONWAVE_GOD=1` for soak tests. |
| `IRONWAVE_GOD=1` | Bot/player takes no damage. |
| `IRONWAVE_MUTE=1` | Start muted (for automated tests; **never** used by `run.sh`). |
| `IRONWAVE_DEBUG=1` | Show the F3 debug overlay from launch. |

Saved data is stored in `ironwave.sav` next to the game when launched via `run.sh`.

Example boss soak test:

```bash
IRONWAVE_BOT=1 IRONWAVE_GOD=1 IRONWAVE_WAVE=5 timeout 60s ./build/ironwave
```

The game logs wave starts/clears, boss defeats, run endings, and loaded assets to stdout via
raylib's `TraceLog`.

## Known limitations / notes

- Single-player, mouse-and-keyboard only (no gamepad support).
- Fullscreen uses raylib's `ToggleFullscreen()`; the virtual canvas scales to any monitor
  aspect ratio with letterboxing.
- Music and SFX are synthetic chiptune/synthwave, not recorded instruments.
- Audio output depends on the system's active sound server/device (PipeWire/PulseAudio/ALSA).
