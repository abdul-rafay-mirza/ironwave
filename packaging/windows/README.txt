IRONWAVE 1.0 - Windows x86_64
=============================

A top-down pixel-art arena wave shooter. You are the last foundry knight in
the Cog-7 district, holding out against an endless clockwork swarm.

QUICK START
-----------
Double-click IRONWAVE.exe. No installer is required.
Everything the game needs is in this folder. Keep IRONWAVE.exe and the
"assets" folder together; if you move the game, move the whole folder.

Requirements: 64-bit Windows 10/11 with an OpenGL 3.3 capable graphics driver.


CONTROLS
--------
  Move ..................... W A S D or Arrow keys
  Aim ...................... Mouse
  Fire ..................... Hold Left Mouse Button
  Dash (invulnerable) ...... Space or Left Shift
  Swap pistol / special gun  Q
  Take gun from supply crate E (walk up to a crate, then press E)
  Pick an upgrade card ..... Left click or 1 / 2 / 3
  Pause / resume ........... Esc or P
  Toggle fullscreen ........ F11 or Shift+Enter (Alt+Enter also works;
                             on-screen buttons are available in menus/pause)
  Mute / unmute ............ M
  In-game screenshot ....... F12 (saved to a "screenshots" folder beside
                             IRONWAVE.exe)
  Debug overlay ............ F3

Menus also work with the keyboard: Enter starts a run / confirms, Esc goes
back. On the title screen, S / W move the selection and Enter activates it.


AUDIO
-----
Audio is ON by default. Press M at any time to mute or unmute; the title
screen shows "AUDIO ON" or "AUDIO OFF". If you hear nothing, check the Windows
volume mixer for IRONWAVE and make sure a playback device is connected.


SAVES
-----
High score, best wave, total runs and total kills are saved on exit to:

  %APPDATA%\IRONWAVE\ironwave.sav

(typically C:\Users\<you>\AppData\Roaming\IRONWAVE\ironwave.sav).
Delete that file to reset your records.


TROUBLESHOOTING
---------------
* Missing sprites / silent game / "missing asset" warnings:
  Make sure the "assets" folder is directly beside IRONWAVE.exe, e.g.
      IRONWAVE\IRONWAVE.exe
      IRONWAVE\assets\audio\*.wav
      IRONWAVE\assets\sprites\*.png
  Do not run IRONWAVE.exe from inside the ZIP archive; extract the whole
  IRONWAVE folder first.

* Windows SmartScreen warning:
  This build is not code-signed. If Windows shows "Windows protected your PC",
  click "More info" -> "Run anyway".

* No sound:
  Press M to confirm audio is enabled. Check the Windows volume mixer.
  The game uses raylib/miniaudio and the default playback device (WASAPI).

* Window too small / wrong screen size:
  Press F11 or Shift+Enter to toggle fullscreen. The 640x360 pixel-art canvas
  is letterboxed to any window size.

* Antivirus false positive:
  The executable is a static MinGW-w64 build of a small open-source C game
  and raylib; unsigned static binaries occasionally trigger heuristics.

* Crash on startup or black window:
  Update your graphics driver. The game needs OpenGL 3.3.


CREDITS
-------
Game code, pixel art, music and sound effects: IRONWAVE contributors.
IRONWAVE is free software released under the MIT License (see LICENSE.txt).
Built with raylib 6.2 (https://www.raylib.com/, zlib/libpng licensed).
raylib bundles GLFW, miniaudio, stb_image and other permissively licensed
third-party libraries; see the raylib LICENSE at https://github.com/raysan5/raylib.

Have fun, and scrap the Foreman!
