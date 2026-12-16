# IRONWAVE — Audio Contract

Project root: `/home/rafay/Projects/ironwave`.
All audio is synthesized from scratch with Python (stdlib + numpy; no copyrighted
samples, no external downloads). Keep a reproducible generator at
`tools/gen_audio.py`. Only write inside `assets/audio/` and `tools/gen_audio.py`.

## Format
- WAV, PCM 16-bit, mono for SFX (32000 Hz is good), stereo for music (32000 Hz).
- SFX normalized to roughly -1 to -3 dBFS peak, no clipping, short fade in/out to
  avoid clicks. Music peaks around -3 dBFS with comfortable RMS; NO clipping.
- SFX filenames are exact (lowercase, `.wav`).

## SFX files (assets/audio/)
| File | Length | Character |
|---|---|---|
| `shoot_pistol.wav` | ~0.13s | Punchy, snappy rivet-gun shot with a short low thump + noise click |
| `shoot_shotgun.wav` | ~0.32s | Wide boomy scatter blast, low thump + noisy tail |
| `shoot_smg.wav` | ~0.08s | Very short tight ticky pop (played 11x/sec, don't make it harsh) |
| `shoot_rail.wav` | ~0.45s | Sci-fi rail zap: descending chirp + electric sizzle + low thump |
| `shoot_cannon.wav` | ~0.38s | Hollow thumping grenade launch ("thoomp") with mechanical clunk |
| `hit.wav` | ~0.05s | Crisp metallic tick for a bullet hitting an enemy |
| `enemy_die.wav` | ~0.20s | Crunchy mechanical pop / squelch, satisfying |
| `explosion.wav` | ~0.55s | Big low boom with noise crackle tail |
| `player_hurt.wav` | ~0.28s | Harsh dissonant buzz/thud |
| `dash.wav` | ~0.20s | Fast airy whoosh |
| `pickup_weapon.wav` | ~0.26s | Mechanical clack + rising 3-note confirm |
| `pickup_scrap.wav` | ~0.07s | Bright metallic coin/bolt blip (will be pitch-varied and played often; keep it soft) |
| `pickup_health.wav` | ~0.30s | Warm rising two-tone repair chime |
| `upgrade_pick.wav` | ~0.42s | Satisfying ascending power-up chime/arpeggio |
| `wave_start.wav` | ~0.85s | Industrial alarm horn / two-tone warning with punch |
| `wave_clear.wav` | ~0.95s | Bright triumphant 4-note synth fanfare |
| `boss_roar.wav` | ~1.20s | Deep mechanical growl/horn with rattle |
| `boss_die.wav` | ~1.60s | Cascading explosions + descending power-down |
| `ui_click.wav` | ~0.07s | Tight tactile click/confirm |
| `ui_hover.wav` | ~0.04s | Very soft tick (low volume) |
| `empty.wav` | ~0.08s | Dry click/deny |
| `game_over.wav` | ~1.30s | Descending dark synth phrase / power-down |
| `dash_ready.wav` | ~0.10s | Subtle two-tone ready blip |

## Music files (assets/audio/, must loop cleanly)
| File | Length | Character |
|---|---|---|
| `music_menu.wav` | ~24s, seamless loop | Moody dark industrial synthwave, slow pulse (~92 BPM), brooding bass, sparse bell/arp, foundry atmosphere. Sets a moody title-screen tone. |
| `music_battle.wav` | ~38s, seamless loop | Driving upbeat synthwave/industrial action track (~120 BPM): punchy kick, snare/clap, hats, rolling bassline, arpeggiated lead, chord pads. Energetic but not fatiguing; mix leaves room for SFX (no piercing highs). |
| `music_boss.wav` | ~32s, seamless loop | More intense/faster (~136 BPM) boss track: heavier distorted bass, urgent arp, tom fills, darker harmony, same family as battle theme. |

Loop seams: compose on an exact number of bars so the pattern wraps, and either make
the loop exactly periodic (preferred) or fold any release/reverb tail from the end back
into the start. Do not leave dead silence at the end.

## Deliverables / verification
- Generate all 23 SFX + 3 music WAVs into `assets/audio/`.
- Write `assets/audio/manifest.txt` with each file, duration, sample rate, channels, peak dBFS, and RMS dBFS.
- Programmatically verify: every file exists, has expected sample rate/channels, non-silent, peak <= 0 dBFS, start/end not clicky (check loop seam discontinuity for music).
- Keep the generator deterministic (fixed random seed) and moderately fast (< 60s if possible).
