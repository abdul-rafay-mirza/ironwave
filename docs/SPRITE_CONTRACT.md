# IRONWAVE — Pixel Art Sprite Contract

All sprites are AI-generated for the game **IRONWAVE** using the project root
`/home/rafay/Projects/ironwave`.

## Global rules
- Format: PNG, RGBA 8-bit, transparent background (alpha 0 outside the sprite).
- Style: crisp AI-generated pixel art with a 1px dark outline (near-black indigo `#14121c`).
  No anti-aliasing, no blur, no soft shadows, no gradients that break the pixel grid.
- Orientation: every character / enemy faces **RIGHT (+X)**. Guns for the player are
  drawn by the game code, so do NOT draw a gun on `player.png`.
- Frame layout: horizontal strip (frame 0 left, frame 1 right), each frame exactly the
  size listed below. No padding between frames.
- Palette: dark foundry / clockwork industrial. Background floor is dark slate, so
  characters should have bright, saturated accents that pop at 2x zoom on a 1280x720
  window. Keep the outline dark so they read against dark floors.
- Do not put any text/letters on the sprites unless specified.
- Keep a Python generator at `tools/gen_sprites.py` (PIL allowed) so the art is
  reproducible, but hand-tune the pixel data in that script for quality. Do NOT edit
  anything outside `assets/sprites/` and `tools/gen_sprites.py` (and a preview image
  under `docs/`).

## Required files

| File | Dimensions | Frame size | Description |
|---|---|---|---|
| `player.png` | 32x16 | 2 frames, 16x16 | The player: compact amber/orange foundry knight (top-down 3/4 view). Cream/ivory helmet with a bright **cyan visor** facing right, orange armor, dark outline. Frame 0 idle, frame 1 walk (legs/arms alternate). Must be the most readable, heroic sprite. |
| `grunt.png` | 32x16 | 2 frames, 16x16 | Rust-red clockwork beetle/crawler. Round armored shell, two pincers reaching right, one yellow eye. Frames = leg cycle. |
| `runner.png` | 32x16 | 2 frames, 16x16 | Acid-green / lime sprinting hound-drone. Sleek low body, swept-back fins, bright white-green eye, thin legs trailing. Frames = stride cycle. |
| `spitter.png` | 32x16 | 2 frames, 16x16 | Violet floating orb-drone with a short cannon barrel/mouth pointing right and a glowing pink/cyan core. Frames = core pulse (barrel stays right). |
| `splitter.png` | 32x16 | 2 frames, 16x16 | Orange mitotic blob-bot: two lobes splitting apart around a darker hot core, little eye facing right. Frames = pulsing. |
| `brute.png` | 48x24 | 2 frames, 24x24 | Heavy blue-grey armored furnace golem. Huge shoulders/fists, small head facing right, glowing orange vents/slits in its back/chest. Slow walk cycle between frames. |
| `boss.png` | 96x48 | 2 frames, 48x48 | **THE FOREMAN**: massive iron titan. Dark steel armor with gold/brass trim, a large circular gear/furnace core on its body glowing orange-red, heavy fists and horned/crenellated head facing right. Frame 1 = core/pose pulse. Must read as a boss at a glance. |
| `pickup_shotgun.png` | 16x16 | 1 | Supply crate / weapon cache with an orange color code and a recognizable short double-barrel shotgun icon. |
| `pickup_smg.png` | 16x16 | 1 | Supply crate / weapon cache with cyan color code and a recognizable boxy SMG icon. |
| `pickup_railgun.png` | 16x16 | 1 | Supply crate / weapon cache with magenta color code and a recognizable long railgun icon. |
| `pickup_cannon.png` | 16x16 | 1 | Supply crate / weapon cache with yellow/red color code and a recognizable stubby cannon icon. |
| `pickup_health.png` | 16x16 | 1 | Red/white medkit canister with a clear white cross. Bright and immediately readable. |
| `tiles.png` | 64x16 | 4 frames, 16x16 | 4 seamless dark metal floor tiles (slate/indigo, ~#252331 to #2d2b3c). Subtle seams, rivets, panel lines, a few scratches. Low contrast, must tile in a 16px grid in any order without obvious seams. |
| `wall.png` | 16x16 | 1 | Seamless tileable heavy steel wall block (top-down). Darker than floor with a 1px-top highlight/plate seam and rivets. Tiles in any direction. |
| `pillar.png` | 32x32 | 1 | Top-down circular GEAR PYLON / reactor, opaque (no transparency needed except corners): dark iron gear ring, brass teeth, glowing cyan/amber core. Used as a solid circular obstacle (radius 16). |

## Deliverables / verification
- Generate all files into `assets/sprites/`.
- Build a contact sheet at `docs/sprite_preview.png` (enlarged 4x, nearest-neighbor) so a
  human can inspect the sprites quickly.
- Verify every PNG's size and mode with PIL, and visually inspect the preview (open the
  image with the read tool) and iterate until it genuinely looks like cohesive, appealing
  pixel art rather than geometric placeholders.
- Write `assets/sprites/manifest.txt` listing file, dimensions, frames.
