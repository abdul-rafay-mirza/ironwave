# Third-party notices

IRONWAVE's own code, assets, tools and documentation are released under the MIT
License (see [`LICENSE`](LICENSE)). The prebuilt binaries and packages also
contain or link against the following third-party software.

## raylib 6.2

- Project: <https://www.raylib.com/> — <https://github.com/raysan5/raylib>
- Copyright: Copyright (c) 2013-2026 Ramon Santamaria (@raysan5)
- License: zlib/libpng (an OSI-certified, BSD-like license that allows static
  linking, including in closed-source software).

The full raylib license text ships with raylib and reads:

> This software is provided "as-is", without any express or implied warranty. In
> no event will the authors be held liable for any damages arising from the use
> of this software.
>
> Permission is granted to anyone to use this software for any purpose,
> including commercial applications, and to alter it and redistribute it freely,
> subject to the following restrictions:
>
> 1. The origin of this software must not be misrepresented; you must not claim
>    that you wrote the original software. If you use this software in a product,
>    an acknowledgment in the product documentation would be appreciated but is
>    not required.
> 2. Altered source versions must be plainly marked as such, and must not be
>    misrepresented as being the original software.
> 3. This notice may not be removed or altered from any source distribution.

### Libraries embedded in raylib

raylib bundles a number of internal helper libraries (for windowing, input,
audio and asset decoding) inside its `src/external/` directory. They are built
into the raylib library/binary and keep their own permissive licenses
(zlib, MIT, BSD-style, Apache-2.0 or public domain). These include, among
others: GLFW, miniaudio, stb (image, image_write, rect_pack, truetype,
vorbis), cgltf, dr_wav / dr_mp3 / dr_flac, jar_xm, jar_mod, qoa, TinyEXR,
SPIRV-Cross, rl_gfx and rl_sw.

The authoritative, per-library license texts live in raylib's
[`src/external`](https://github.com/raysan5/raylib/tree/master/src/external)
directory and are summarized on the raylib wiki:
<https://github.com/raysan5/raylib/wiki/raylib-dependencies>.

## Platform runtimes (not redistributed, installed by the user)

- **Flatpak bundle**: depends on the Freedesktop SDK / KDE runtime
  (`org.freedesktop.Platform`, `org.freedesktop.Sdk`, and the KDE runtime if
  used), which Flatpak downloads from Flathub when the bundle is installed.
  Those runtimes are distributed under their own licenses (LGPL, MIT, GPL and
  others). See `packaging/flatpak/` for the exact runtime refs used.
- **Windows package**: built with MinGW-w64 (GCC runtime components are linked
  statically under the GCC Runtime Library Exception) and links against the
  Windows system DLLs (OpenGL32, GDI32, WinMM, etc.) provided by Windows.

## Assets

All sprites, tiles, the icon, the logos, the bitmap font, all 23 sound effects
and the 3 music tracks were generated from scratch for IRONWAVE by scripts in
`tools/`. They are original works released under the project's MIT License and
do not incorporate any third-party art, audio or fonts.
