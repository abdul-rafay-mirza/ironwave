# IRONWAVE v1.0.0 — first public release

**A top-down pixel-art arena wave shooter written in C with raylib.**
You are the last foundry knight in the Cog-7 district. The clockwork swarm is flooding the
arena in endless waves: grab a new gun from supply crates, stack upgrades after every wave,
dash through bullet patterns, and scrap **The Foreman** every fifth wave.

Free and open source under the MIT License. Windows and Linux builds are below — or
**play it right in your browser** (desktop + touch controls) at
<https://abdul-rafay-mirza.github.io/ironwave/play/>.

---

## Downloads

| Platform | File | How to run |
|---|---|---|
| **Windows 10/11 (64-bit)** | `IRONWAVE-windows-x86_64.zip` | Unzip, keep the `assets` folder beside `IRONWAVE.exe`, double-click `IRONWAVE.exe`. No installer needed. |
| **Linux (Flatpak, x86_64)** | `IRONWAVE-x86_64.flatpak` | `flatpak install --user ./IRONWAVE-x86_64.flatpak`, then launch **IRONWAVE** from your app launcher or run `flatpak run io.github.ironwave.IRONWAVE`. |
| **Linux (tarball, advanced)** | `IRONWAVE-linux-x86_64.tar.gz` | Extract, then `cd IRONWAVE && ./run.sh`. Needs system X11/OpenGL/ALSA libraries; if it does not start on your distro, use the Flatpak. |
| **Checksums** | `SHA256SUMS.txt` | Verify with `sha256sum -c SHA256SUMS.txt` (Linux) or `Get-FileHash <file> -Algorithm SHA256` (Windows PowerShell). |

The Flatpak bundles only the game; Flatpak downloads the `org.kde.Platform//6.11` runtime from
Flathub on first install. If you do not have the Flathub remote configured yet:

```bash
flatpak remote-add --user --if-not-exists flathub https://flathub.org/repo/flathub.flatpakrepo
```

### From source

```bash
git clone https://github.com/abdul-rafay-mirza/ironwave.git
cd ironwave
make && ./run.sh
```

Needs a C11 compiler, `make`, `pkg-config` and raylib 6.x. See the README for details.

---

## What's in the game

- **Endless waves** of Grunts, Runners, Spitters, Splitters, charging Brutes, elites and the
  boss **The Foreman** (Mk-II, Prime, Omega…) every fifth wave.
- **Five guns**: infinite-ammo Rivet Pistol plus Scattergun, Rattler SMG, Rail Driver and Boom
  Lobber from supply crates.
- **13 stacking upgrades** with 2–5 levels each, chosen from 1-of-3 cards after every wave.
- **Hand-built pixel art**: 640×360 sprites, custom 5×7 bitmap font, telegraphed attacks,
  screen shake, minimap, boss bar, fullscreen or windowed.
- **Original synthwave soundtrack**: 3 seamless looping tracks and 23 sound effects,
  synthesized from scratch — no third-party art or audio.
- **Single-player, mouse + keyboard** (no gamepad support in v1.0).

## Controls

| Action | Input |
|---|---|
| Move | `W` `A` `S` `D` or arrow keys |
| Aim / Fire | Mouse / hold left mouse button |
| Dash (invulnerable) | `Space` or `Left Shift` |
| Swap pistol ↔ special gun | `Q` |
| Take gun from a nearby supply crate | `E` |
| Pick an upgrade card | Left click or `1` `2` `3` |
| Pause / resume | `Esc` or `P` |
| Toggle fullscreen | `F11` or `Shift`+`Enter` |
| Mute / unmute | `M` |
| Screenshot | `F12` (saved to `screenshots/`) |

## Notes and known limitations

- **Windows SmartScreen**: `IRONWAVE.exe` is not code-signed. If Windows shows "Windows
  protected your PC", click **More info → Run anyway** (or check the SHA-256 checksum first).
- **Requirements**: Windows 10/11 64-bit with OpenGL 3.3 drivers; Linux x86_64 with Flatpak
  (Wayland or X11); for the tarball/native build, X11, OpenGL and ALSA libraries.
- **Audio is ON by default.** If it is silent, press `M` and check that the title screen shows
  `AUDIO ON`, then check your system volume/output device.
- **Saves**: high scores and stats are written on exit — `%APPDATA%\IRONWAVE\ironwave.sav` on
  Windows, `~/.local/share/ironwave/ironwave.sav` for the tarball/native build, and
  `~/.var/app/io.github.ironwave.IRONWAVE/data/ironwave/ironwave.sav` for the Flatpak.
- **Single-player, mouse + keyboard only** (no gamepad support). No online play.
- A browser (WebAssembly) build is available on the
  [landing page](https://abdul-rafay-mirza.github.io/ironwave/) (at `/play/`) rather than as a
  release asset. It needs a modern desktop or mobile browser; the first load fetches about
  13 MB of assets.

## License

IRONWAVE code, tools, documentation and all original assets are released under the
[MIT License](https://github.com/abdul-rafay-mirza/ironwave/blob/main/LICENSE).
Built with [raylib](https://www.raylib.com/) 6.2 (zlib/libpng license) and its embedded
permissively licensed libraries — see
[THIRD_PARTY_NOTICES.md](https://github.com/abdul-rafay-mirza/ironwave/blob/main/THIRD_PARTY_NOTICES.md).

Found a bug or have an idea? Open an issue on the
[issue tracker](https://github.com/abdul-rafay-mirza/ironwave/issues). Have fun, and scrap the
Foreman!
