#!/usr/bin/env python3
"""
IRONWAVE - pixel art sprite generator.

Generates every sprite listed in docs/SPRITE_CONTRACT.md into assets/sprites/,
writes assets/sprites/manifest.txt and renders docs/sprite_preview.png.

All art is AI-generated pixel data (ASCII pixel maps) or exact-pixel procedural
construction on the integer pixel grid. No anti-aliasing, no blur, no gradient.
Run:  python3 tools/gen_sprites.py
"""
import math
import os
import random

from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SPRITE_DIR = os.path.join(ROOT, "assets", "sprites")
PREVIEW_PATH = os.path.join(ROOT, "docs", "sprite_preview.png")
SCALE = 4

OUTLINE = "#14121c"


# ----------------------------------------------------------------------------
# core helpers
# ----------------------------------------------------------------------------
def to_rgba(hex_color, alpha=255):
    h = hex_color.lstrip("#")
    return (int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16), alpha)


def ascii_sprite(rows, pal, name="sprite"):
    """Build an RGBA image from an ASCII pixel map. '.' is transparent."""
    w = len(rows[0])
    h = len(rows)
    for i, row in enumerate(rows):
        if len(row) != w:
            raise ValueError(f"{name}: row {i} has length {len(row)} (expected {w}): {row!r}")
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    px = img.load()
    for y, row in enumerate(rows):
        for x, ch in enumerate(row):
            if ch in ". ":
                continue
            if ch not in pal:
                raise KeyError(f"{name}: unknown palette char {ch!r} at ({x},{y})")
            px[x, y] = to_rgba(pal[ch])
    return img


def strip(frames):
    """Concatenate frames horizontally, no padding."""
    w = sum(f.width for f in frames)
    h = frames[0].height
    out = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    x = 0
    for f in frames:
        assert f.height == h
        out.paste(f, (x, 0))
        x += f.width
    return out


def save(img, name):
    os.makedirs(SPRITE_DIR, exist_ok=True)
    with open(os.path.join(SPRITE_DIR, name), "wb") as f:
        img.save(f, "PNG")


class Canvas:
    """Integer pixel grid: None = transparent, otherwise '#rrggbb'."""

    def __init__(self, w, h):
        self.w = w
        self.h = h
        self.px = [[None] * w for _ in range(h)]

    def set(self, x, y, c):
        if 0 <= x < self.w and 0 <= y < self.h:
            self.px[y][x] = c

    def get(self, x, y):
        if 0 <= x < self.w and 0 <= y < self.h:
            return self.px[y][x]
        return None

    def rect(self, x0, y0, x1, y1, c):
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                self.set(x, y, c)

    def shade(self, cx, cy, rx, ry, p, pal):
        """Posterised (hard-band) top-left lit superellipse. p=2 circle, p>2 box."""
        for y in range(self.h):
            for x in range(self.w):
                nx = (x + 0.5 - cx) / rx
                ny = (y + 0.5 - cy) / ry
                q = (abs(nx) ** p + abs(ny) ** p) ** (1.0 / p)
                if q <= 1.0:
                    s = -(nx * 0.62 + ny * 0.78)
                    if q > 0.80 and s > 0.42:
                        c = pal["hi"]
                    elif q > 0.60 and s > 0.10:
                        c = pal["light"]
                    elif q > 0.84 and s < -0.40:
                        c = pal["deep"]
                    elif q > 0.60 and s < -0.08:
                        c = pal["dark"]
                    else:
                        c = pal["base"]
                    self.px[y][x] = c

    def paste_ascii(self, rows, pal, ox=0, oy=0):
        for y, row in enumerate(rows):
            for x, ch in enumerate(row):
                if ch in ". ":
                    continue
                self.set(ox + x, oy + y, pal[ch])

    def outline(self, color=OUTLINE):
        """Add a 1px dark outline on every transparent pixel touching the sprite."""
        src = [row[:] for row in self.px]
        for y in range(self.h):
            for x in range(self.w):
                if src[y][x] is None:
                    touching = False
                    for dy in (-1, 0, 1):
                        for dx in (-1, 0, 1):
                            if dx == 0 and dy == 0:
                                continue
                            nx, ny = x + dx, y + dy
                            if 0 <= nx < self.w and 0 <= ny < self.h and src[ny][nx] is not None:
                                touching = True
                                break
                        if touching:
                            break
                    if touching:
                        self.px[y][x] = color

    def to_image(self):
        img = Image.new("RGBA", (self.w, self.h), (0, 0, 0, 0))
        px = img.load()
        for y in range(self.h):
            for x in range(self.w):
                c = self.px[y][x]
                if c:
                    px[x, y] = to_rgba(c)
        return img


def circle_paint(cv, cx, cy, rx, ry, color, rmax=None):
    """Fill an ellipse centred on (cx, cy) in pixel-centre coords."""
    for y in range(cv.h):
        for x in range(cv.w):
            nx = (x + 0.5 - cx) / rx
            ny = (y + 0.5 - cy) / ry
            if nx * nx + ny * ny <= 1.0:
                cv.set(x, y, color)


# ----------------------------------------------------------------------------
# PLAYER - amber foundry knight, 16x16, facing right, no gun
# ----------------------------------------------------------------------------
PLAYER_PAL = {
    "O": OUTLINE,
    "H": "#fffdf4",  # ivory specular
    "I": "#fff3da",  # ivory highlight
    "W": "#efdfbd",  # ivory base
    "S": "#cdb992",  # ivory shade
    "C": "#5fe9fa",  # cyan visor
    "c": "#d4ffff",  # cyan glint
    "V": "#1e9cc4",  # cyan deep
    "A": "#ff9a2e",  # amber armor
    "B": "#ffc654",  # amber bright
    "R": "#d2601c",  # orange shade
    "J": "#3c3450",  # dark joint
    "G": "#b9b3cd",  # steel buckle / gauntlet
    "K": "#6b4226",  # leather
    "k": "#452818",  # leather dark
}

PLAYER_F0 = [
    "................",
    ".....OOOOOO.....",
    "....OHIIIIWO....",
    "...OHIIIIIIWO...",
    "..OHIIIIICcccO..",
    "..OWIIIIICCCVO..",
    "..OSWIIIIICCVO..",
    "...OOSSSSSSOO...",
    "..OBOOAAAAOOBO..",
    ".OBBBBBHAABBBBO.",
    ".OBBBOAAAROBBBO.",
    "..OJOOARRROOJO..",
    "..OOJKKGGKKJOO..",
    "...OAAO..OABO...",
    "...OKkO..OKkO...",
    "...OOOO..OOOO...",
]

PLAYER_F1 = [
    "................",
    ".....OOOOOO.....",
    "....OHIIIIWO....",
    "...OHIIIIIIWO...",
    "..OHIIIIICcccO..",
    "..OWIIIIICCCVO..",
    "..OSWIIIIICCVO..",
    "...OOSSSSSSOO...",
    "..OBOOAAAAOOBO..",
    ".OBBBBBHAABBBBO.",
    ".OBBBOAAAROBBBO.",
    "..OGOOARRROOJO..",
    "..OOJKKGGKKJOO..",
    "..OAAO...OABBO..",
    "..OOOO...OKkkO..",
    ".........OOOOO..",
]


# ----------------------------------------------------------------------------
# GRUNT - rust-red clockwork beetle, 16x16, pincers + yellow eye, facing right
# ----------------------------------------------------------------------------
def make_grunt(frame):
    cv = Canvas(16, 16)
    RUST = dict(base="#c4472b", light="#ec6a3c", hi="#ffa066", dark="#8a2f24", deep="#55202a")
    POD = dict(base="#311a26", light="#4d2436", hi="#7c3648", dark="#1e1019", deep="#130a11")
    LEG = {"L": "#b3aac6", "M": "#6f687f", "m": "#4a4459"}
    BRASS = {"h": "#ffd98a", "T": "#e6b64f", "t": "#9c6f2a"}

    # legs first (they emerge from under the shell)
    if frame == 0:
        legs = [(2, 13, "L"), (1, 14, "M"), (5, 13, "L"), (4, 14, "M"),
                (8, 13, "L"), (9, 14, "M"), (11, 13, "L"), (12, 14, "M")]
    else:
        legs = [(2, 13, "L"), (3, 14, "M"), (5, 13, "L"), (5, 14, "M"),
                (8, 13, "L"), (7, 14, "M"), (11, 13, "L"), (10, 14, "M")]
    for (x, y, k) in legs:
        cv.set(x, y, LEG[k])

    # round rust-red shell
    cv.shade(6.5, 7.5, 5.2, 5.2, 2.0, RUST)
    # shell highlight glints
    cv.set(3, 4, "#ffc08a")
    cv.set(4, 4, "#ffb27a")
    # shell plate seam (curved elytra line)
    for (x, y) in ((9, 4), (8, 5), (7, 6), (6, 7), (5, 8), (4, 9), (3, 10)):
        if cv.get(x, y) is not None:
            cv.set(x, y, RUST["dark"])
    # brass rivets on the shell rim
    for (x, y) in ((2, 7), (3, 11)):
        if cv.get(x, y) is not None:
            cv.set(x, y, "#ffd98a")

    # eye pod (dark iron housing on the front)
    cv.shade(10.2, 7.5, 2.3, 2.7, 2.0, POD)
    # single yellow eye, 2x2 with glint
    cv.set(10, 6, "#fffbd0")
    cv.set(11, 6, "#ffe14a")
    cv.set(10, 7, "#ffe14a")
    cv.set(11, 7, "#ffc21f")
    # amber glow rim under the eye
    cv.set(10, 8, "#a85a1e")
    cv.set(11, 8, "#8a441a")

    # two brass pincers reaching right (open claws)
    upper = [(12, 3, "h"), (13, 3, "T"), (14, 3, "T"),
             (11, 4, "T"), (12, 4, "T"), (13, 4, "T"), (14, 4, "T"),
             (13, 5, "t"), (14, 5, "T")]
    lower = [(12, 12, "T"), (13, 12, "T"), (14, 12, "h"),
             (11, 11, "T"), (12, 11, "T"), (13, 11, "T"), (14, 11, "T"),
             (13, 10, "T"), (14, 10, "t")]
    for (x, y, k) in upper + lower:
        cv.set(x, y, BRASS[k])

    cv.outline()
    return cv.to_image()


# ----------------------------------------------------------------------------
# RUNNER - acid-green hound-drone, 16x16, sleek low body, swept fins
# ----------------------------------------------------------------------------
def make_runner(frame):
    cv = Canvas(16, 16)
    LIME = dict(base="#8fd82c", light="#b9f542", hi="#edffb0", dark="#4f8f1e", deep="#2b5a1c")
    HEAD = dict(base="#a4e838", light="#c9ff5e", hi="#f2ffc0", dark="#5aa322", deep="#32601e")
    DK = "#38483f"
    LT = "#93a892"

    # thin trailing legs
    if frame == 0:
        legs = [(11, 10, DK), (11, 11, LT), (12, 12, DK), (12, 13, LT),
                (7, 10, DK), (7, 11, LT), (6, 12, DK), (6, 13, DK),
                (4, 10, DK), (3, 11, LT), (3, 12, DK), (2, 13, LT)]
    else:
        legs = [(11, 10, DK), (12, 11, LT), (13, 12, DK), (14, 13, LT),
                (7, 10, DK), (8, 11, LT), (8, 12, DK), (9, 13, DK),
                (4, 10, DK), (3, 11, LT), (2, 12, DK), (1, 13, LT)]
    for (x, y, c) in legs:
        cv.set(x, y, c)

    # swept-back upper fin (leading edge bright, trailing edge dark)
    if frame == 0:
        fin = [(2, 1, "H"), (1, 2, "H"), (2, 2, "B"), (3, 2, "B"), (2, 3, "L"), (3, 3, "B"),
               (4, 3, "B"), (3, 4, "L"), (4, 4, "B"), (5, 4, "B"), (4, 5, "D"), (5, 5, "B"),
               (6, 5, "D")]
    else:
        fin = [(1, 1, "H"), (2, 1, "B"), (3, 1, "B"), (2, 2, "L"), (3, 2, "B"), (4, 2, "B"),
               (3, 3, "L"), (4, 3, "B"), (5, 3, "B"), (4, 4, "D"), (5, 4, "B"), (6, 4, "B"),
               (5, 5, "D"), (6, 5, "B")]
    for (x, y, k) in fin:
        cv.set(x, y, {"H": "#f2ffc8", "L": "#c9ff5e", "B": "#9fe434", "D": "#4f8f1e"}[k])

    # small swept-back tail fin on the left
    tail = [(1, 7, "#c9ff5e"), (1, 8, "#9fe434"), (1, 9, "#4f8f1e")]
    if frame == 1:
        tail = [(1, 6, "#e6ff9a"), (1, 7, "#c9ff5e"), (2, 8, "#9fe434"), (1, 9, "#4f8f1e")]
    for (x, y, c) in tail:
        cv.set(x, y, c)

    # sleek low body
    cv.shade(7.4, 7.9, 5.4, 2.1, 2.0, LIME)
    # prominent wedge head
    cv.shade(12.4, 7.4, 2.8, 1.9, 2.2, HEAD)
    # dark eye socket with bright white-green eye (2x2) facing right
    for (x, y) in ((12, 5), (13, 5), (11, 6), (11, 7), (12, 8), (13, 8), (14, 6), (14, 7)):
        cv.set(x, y, "#1c3a1a")
    cv.set(12, 6, "#ffffff")
    cv.set(13, 6, "#fbffe8")
    cv.set(12, 7, "#e9ffa6")
    cv.set(13, 7, "#c9ff5e")
    if frame == 1:
        cv.set(13, 7, "#f2ffc0")
    # nose highlight
    cv.set(14, 8, "#4f8f1e")
    # body back-stripe highlight
    cv.set(6, 6, "#f2ffc0")
    cv.set(7, 6, "#edffb0")

    cv.outline()
    return cv.to_image()


# ----------------------------------------------------------------------------
# SPITTER - violet floating orb-drone, 16x16, short cannon barrel right
# ----------------------------------------------------------------------------
def make_spitter(frame):
    cv = Canvas(16, 16)
    VIO = dict(base="#7a4ad8", light="#a678f2", hi="#e0ccff", dark="#4a2a92", deep="#2c1a5c")

    # cannon collar behind the orb
    cv.rect(10, 5, 11, 10, "#4a4462")
    cv.set(10, 5, "#7a7496")
    cv.set(11, 5, "#8f89ab")
    cv.set(11, 10, "#2e2a44")
    cv.set(10, 10, "#2e2a44")
    # barrel tube
    cv.rect(11, 6, 13, 9, "#8c86a8")
    cv.rect(11, 6, 13, 6, "#d8d3ee")
    cv.rect(11, 7, 13, 7, "#a8a2c6")
    cv.rect(11, 8, 13, 8, "#7d7799")
    cv.rect(11, 9, 13, 9, "#3f3a58")
    # muzzle block (col 14, rows 5..10) with dark bore
    for y, c in {5: "#ece8fa", 6: "#c8c2e0", 7: "#241f38", 8: "#181428", 9: "#8c86a8", 10: "#3f3a58"}.items():
        cv.set(14, y, c)
    if frame == 1:
        # charging glow in the bore
        cv.set(14, 8, "#ff2e7a")
        cv.set(14, 7, "#ff8ac8")
        cv.set(13, 8, "#7a3a8a")

    # violet orb
    cv.shade(5.5, 8.0, 4.9, 4.9, 2.0, VIO)
    # plates / orbit rivets on the orb
    for (x, y, c) in ((2, 10, "#4a2a92"), (3, 11, "#4a2a92"), (9, 4, "#e0ccff"), (8, 3, "#a678f2")):
        cv.set(x, y, c)

    # glowing core (pulse between frames)
    for y in range(16):
        for x in range(16):
            dx = x + 0.5 - 5.5
            dy = y + 0.5 - 8.0
            r = math.hypot(dx, dy)
            if frame == 0:
                if r <= 3.05:
                    cv.set(x, y, "#c9359a")
                if r <= 2.35:
                    cv.set(x, y, "#ff2e7a")
                if r <= 1.65:
                    cv.set(x, y, "#ff62b4")
                if r <= 0.95:
                    cv.set(x, y, "#ffd0ea")
            else:
                if r <= 4.35:
                    cv.set(x, y, "#1c7fa8")
                if r <= 3.75:
                    cv.set(x, y, "#27b8dc")
                if r <= 3.15:
                    cv.set(x, y, "#5ff4ff")
                if r <= 2.55:
                    cv.set(x, y, "#ff5ab0")
                if r <= 2.0:
                    cv.set(x, y, "#ff2e7a")
                if r <= 1.25:
                    cv.set(x, y, "#ffd0ea")
    cv.set(4, 7, "#ffffff")
    if frame == 1:
        cv.set(3, 8, "#c8ffff")

    cv.outline()
    return cv.to_image()


# ----------------------------------------------------------------------------
# SPLITTER - orange mitotic blob-bot, 16x16, two lobes around hot core
# ----------------------------------------------------------------------------
def make_splitter(frame):
    cv = Canvas(16, 16)
    ORANGE = dict(base="#ff8a1f", light="#ffb347", hi="#ffe08a", dark="#c2521a", deep="#7e2f14")
    ORANGE2 = dict(base="#ff9a2e", light="#ffc25a", hi="#ffeb9f", dark="#cf5b1c", deep="#8a3516")
    SOCKET = "#14121c"

    if frame == 0:
        cv.shade(4.5, 8.0, 3.3, 4.6, 2.0, ORANGE)
        cv.shade(11.7, 8.0, 3.3, 4.6, 2.0, ORANGE2)
    else:
        cv.shade(4.0, 8.0, 3.2, 4.7, 2.0, ORANGE)
        cv.shade(11.9, 8.0, 3.2, 4.8, 2.0, ORANGE2)
        # thin mitotic bridge strands above/below the core
        for (x, y, c) in ((7, 5, "#c2521a"), (8, 5, "#7e2f14"), (7, 11, "#7e2f14"), (8, 11, "#8a3516")):
            cv.set(x, y, c)

    # eye on the right lobe, facing right (dark socket, cyan 2x2 eye)
    if frame == 0:
        for (x, y) in ((11, 5), (12, 5), (13, 5), (14, 5), (11, 6), (11, 7), (11, 8),
                       (12, 8), (13, 8), (14, 6), (14, 7), (14, 8)):
            cv.set(x, y, SOCKET)
        cv.set(12, 6, "#ffffff")
        cv.set(13, 6, "#aef8ff")
        cv.set(12, 7, "#7df5ff")
        cv.set(13, 7, "#2fc8e8")
    else:
        for (x, y) in ((12, 5), (13, 5), (14, 5), (12, 6), (12, 7), (12, 8), (13, 8), (14, 6), (14, 7), (14, 8)):
            cv.set(x, y, SOCKET)
        cv.set(13, 6, "#ffffff")
        cv.set(13, 7, "#7df5ff")
        cv.set(14, 6, "#aef8ff")
        cv.set(14, 7, "#2fc8e8")

    # darker hot core between the lobes
    cxc, cyc = 7.9, 8.0
    if frame == 0:
        circle_paint(cv, cxc, cyc, 2.0, 3.6, "#7e1814")
        circle_paint(cv, cxc, cyc, 1.55, 3.0, "#e0301c")
        circle_paint(cv, cxc, cyc, 1.05, 2.2, "#ff7a1f")
        circle_paint(cv, cxc, cyc, 0.75, 1.5, "#ffe14a")
        cv.set(7, 7, "#fff7c8")
        cv.set(8, 8, "#ffb03a")
    else:
        circle_paint(cv, cxc, cyc, 2.7, 4.0, "#b8221a")
        circle_paint(cv, cxc, cyc, 2.3, 3.6, "#ff3b1f")
        circle_paint(cv, cxc, cyc, 1.7, 2.9, "#ff9a26")
        circle_paint(cv, cxc, cyc, 1.1, 2.1, "#ffe14a")
        circle_paint(cv, cxc, cyc, 0.8, 1.4, "#fff7c8")
        cv.set(7, 6, "#ffffff")
        cv.set(7, 7, "#ffffff")

    cv.outline()
    return cv.to_image()


# ----------------------------------------------------------------------------
# weapon pickup icons + crates
# ----------------------------------------------------------------------------
def build_icon(core_rows, pal, name):
    """core_rows: 12x9 ASCII pixel map WITHOUT outline; auto-outlines it."""
    cv = Canvas(12, 9)
    for i, row in enumerate(core_rows):
        if len(row) != 12:
            raise ValueError(f"{name}: icon row {i} length {len(row)}: {row!r}")
    pal = dict(pal)
    pal.setdefault("O", OUTLINE)
    cv.paste_ascii(core_rows, pal)
    cv.outline()
    return cv.to_image()


CRATE_PAL_L = {"O": OUTLINE, "L": "#3b3f55", "D": "#2c2f42", "M": "#34384c"}
CRATE_ROWS = [
    "..OOOOOOOOOOOO..",
    ".OkkkkkkkkkkkjO.",
    ".OKKKKKKKKKKKjO.",
    ".OOOOOOOOOOOOOO.",
    ".OLLLLLLLLLLLLO.",
    ".OLLLLLLLLLLLLO.",
    ".OLLLLLLLLLLLLO.",
    ".OLLLLLLLLLLLLO.",
    ".OLLLLLLLLLLLLO.",
    ".OLLLLLLLLLLLLO.",
    ".OLLLLLLLLLLLLO.",
    ".OLLLLLLLLLLLLO.",
    ".OLLLLLLLLLLLLO.",
    ".OMMMMMMMMMMMMO.",
    ".ODDDDDDDDDDDDO.",
    ".OOOOOOOOOOOOOO.",
]


def make_crate(code_hi, code, code_lo, icon):
    pal = dict(CRATE_PAL_L)
    pal.update({"k": code_hi, "K": code, "j": code_lo})
    img = ascii_sprite(CRATE_ROWS, pal, "crate")
    px = img.load()
    for rx0, ry0 in ((2, 4), (13, 4), (2, 12), (13, 12)):
        px[rx0, ry0] = to_rgba("#5a5f7a")
    img.alpha_composite(icon, (2, 4))
    return img


# --- shotgun icon: short double-barrel, wooden stock, orange furniture ------
SHOTGUN_ICON_PAL = {
    "1": "#f4f7fc",  # barrel highlight
    "2": "#b4bfd4",  # barrel mid
    "3": "#6a7590",  # barrel shade
    "G": "#ffb04a",  # receiver orange
    "g": "#c96a1c",  # receiver shade
    "W": "#e0a266",  # wood highlight
    "w": "#a2602f",  # wood mid
    "x": "#6b3a1c",  # wood dark
}
SHOTGUN_ICON = [
    "............",
    "....1111111.",
    ".GG2222233..",
    ".wGg........",
    "wwww1111111.",
    "xwwx2222233.",
    ".xx.........",
    "............",
    "............",
]

# --- SMG icon: boxy SMG, cyan furniture, slanted magazine -------------------
SMG_PAL = {
    "1": "#eef2fa",
    "2": "#a7b2c9",
    "3": "#636e8a",
    "C": "#5fe9fa",  # cyan accent
    "c": "#1f9fc4",
    "k": "#2a2f42",
}
SMG_ICON = [
    "............",
    "....3333....",
    "11111C22C223",
    "12221c22c223",
    "3333333333..",
    "..k22.22....",
    "..k22.22....",
    "....2322....",
    "....2322....",
]

# --- railgun icon: long twin-rail gun with glowing magenta energy line ------
RAILGUN_PAL = {
    "1": "#eef2fa",
    "2": "#9aa6c0",
    "3": "#5c6784",
    "4": "#3c4560",
    "M": "#ff6ad8",  # magenta bright
    "m": "#c92fb0",  # magenta base
    "p": "#ffe0fa",  # magenta white-hot
    "d": "#7c1a72",  # magenta dark
}
RAILGUN_ICON = [
    "............",
    "...23m......",
    ".1112211123.",
    ".1.12mMMMpM.",
    ".1343323333.",
    ".1..........",
    "............",
    "............",
    "............",
]

# --- cannon icon: stubby wide-bore cannon on carriage with gold wheel --------
CANNON_PAL = {
    "1": "#fff0c2",  # barrel highlight
    "2": "#d9a04a",  # barrel brass
    "3": "#7a4a20",  # barrel shade
    "R": "#e8382c",  # red band / carriage
    "r": "#9c1e22",  # red dark
    "Y": "#ffd23f",  # yellow gold
    "y": "#fff3a8",  # yellow highlight
    "o": "#2a1418",  # bore dark
    "w": "#b06a34",  # carriage wood
}
CANNON_ICON = [
    "............",
    ".......YyYY.",
    "....112YooY.",
    "...1122YooY.",
    "...R2R3YyyY.",
    "..YYYRRRRRR.",
    ".YyYYYRRRR..",
    "..YYY.RRR...",
    "............",
]

# --- health pickup: red/white medkit canister with clear white cross --------
HEALTH_PAL = {
    "O": OUTLINE,
    "R": "#e8323c",  # red base
    "H": "#ff6a5c",  # red highlight
    "D": "#a81e2c",  # red dark
    "E": "#7a1420",  # red deep
    "W": "#ffffff",  # white cross
    "w": "#cfd6e2",  # white shade
    "I": "#f4f7fb",  # cap light
    "G": "#8f97ab",  # cap shade
}
HEALTH_ROWS = [
    "....OOOOOOOO....",
    "...OIIIIIIIIO...",
    "...OWWWWWWWWO...",
    "..OOGGGGGGGGOO..",
    ".ORHRRRRRRRRDDO.",
    ".ORHRRRWWRRRRDO.",
    ".ORHRRRWWRRRRDO.",
    ".ORWWWWWWWWWWDO.",
    ".ORWWWWWWWWWWDO.",
    ".ORRRRRWWRRRRDO.",
    ".ORRRRRWWRRRRDO.",
    ".ORRRRRwwRRRRDO.",
    ".ODRRRRwwRRREDO.",
    "..OODDDDDDDDOO..",
    "...OOOOOOOOOO...",
    "................",
]


# ----------------------------------------------------------------------------
# BRUTE - heavy blue-grey furnace golem, 24x24 per frame, 2 frames
# ----------------------------------------------------------------------------
BRUTE_BODY = dict(base="#566c8b", light="#738cae", hi="#a9c1de", dark="#3a4c68", deep="#27344b")
BRUTE_LIGHT = dict(base="#647c9d", light="#86a0c3", hi="#c2d6ee", dark="#425672", deep="#2c3b55")
BRUTE_DARK = dict(base="#3f5270", light="#566c8e", hi="#8399ba", dark="#2c3b53", deep="#1e2a3f")
BRUTE_BOOT = dict(base="#2f3f59", light="#40536f", hi="#6b82a3", dark="#222f46", deep="#182236")


def brute_rivet(cv, x, y):
    cv.set(x, y, "#d9e6f7")
    cv.set(x + 1, y, "#8da4c6")
    cv.set(x, y + 1, "#33445f")
    cv.set(x + 1, y + 1, "#223047")


def make_brute(pulse):
    cv = Canvas(24, 24)
    top_dx = -pulse            # top arm swings back on frame 1
    bot_dx = pulse             # bottom arm reaches forward on frame 1

    # ---- torso ----
    cv.shade(11.5, 12.0, 7.6, 8.4, 3.0, BRUTE_BODY)
    # waist seam
    for x in range(6, 17):
        if cv.get(x, 18) is not None:
            cv.set(x, 18, "#2e3f58")

    # ---- recessed furnace vent plate on its back (left of torso) ----
    px0, px1, py0, py1 = 5, 11, 8, 17
    for y in range(py0, py1 + 1):
        for x in range(px0, px1 + 1):
            if (x in (px0, px1)) and (y in (py0, py1)):
                continue
            cv.set(x, y, "#182032")
    for x in range(px0 + 1, px1):
        cv.set(x, py0, "#41587a")
    cv.set(px0, py0 + 1, "#41587a")
    cv.set(px0, py0 + 2, "#344962")
    cv.set(px1, py0 + 1, "#2a3b54")
    # three glowing slits (2px tall, separated by dark gaps)
    slit_tops = (9, 12, 15)
    for si, sy in enumerate(slit_tops):
        if pulse == 0:
            top = ["#c8371c", "#ff8a1f", "#ffc654", "#ff8a1f", "#c8371c"]
            bot = ["#7a2416", "#d8501c", "#ff9a26", "#d8501c", "#7a2416"]
        else:
            top = ["#e8501c", "#ffb03a", "#fff6c0", "#ffb03a", "#e8501c"]
            bot = ["#a83018", "#ff7a1f", "#ffc654", "#ff7a1f", "#a83018"]
        for i, x in enumerate(range(6, 11)):
            cv.set(x, sy, top[i])
            cv.set(x, sy + 1, bot[i])

    # ---- boots peek out below the torso ----
    cv.shade(11.0 + (1 if pulse else 0), 21.6, 2.6, 1.5, 4.0, BRUTE_BOOT)
    cv.shade(15.2 - (1 if pulse else 0), 21.9, 2.2, 1.3, 4.0, BRUTE_BOOT)

    # ---- arms ----
    cv.shade(25.0 + top_dx, 5.5, 12.0, 2.7, 4.0, BRUTE_DARK)
    cv.shade(25.0 + bot_dx, 18.5, 12.0, 2.7, 4.0, BRUTE_DARK)

    # ---- head: small helm with glowing orange visor facing right ----
    cv.shade(18.2, 12.5, 3.6, 2.95, 3.2, BRUTE_LIGHT)
    cv.set(16, 10, "#c2d6ee")
    cv.set(17, 10, "#d9e6f7")
    cv.set(18, 10, "#9db6d6")
    # dark visor recess
    for y in (11, 12):
        cv.set(17, y, "#1c2740")
        cv.set(18, y, "#2b3a55")
    # glowing visor slit
    for y in (11, 12):
        cv.set(18, y, "#d8401c" if y == 12 else "#ff7a1f")
        cv.set(19, y, "#ff9a26" if y == 12 else "#ffc654")
        cv.set(20, y, "#ffb03a" if y == 12 else "#ffe27a")
        cv.set(21, y, "#fff0a0" if pulse else "#ffd35c")
    if pulse:
        cv.set(21, 11, "#ffffff")
        cv.set(20, 11, "#fff6c0")
    else:
        cv.set(21, 11, "#ffe27a")
    # jaw plate (plain shaded armor so it does not read as a second eye)
    cv.set(17, 13, "#3a4c68")
    cv.set(18, 13, "#586f90")
    cv.set(19, 13, "#86a0c3")
    cv.set(20, 13, "#6f88aa")
    cv.set(21, 13, "#4a5f7e")

    # ---- top fist ----
    fcx, fcy = 18.0 + top_dx, 5.2
    cv.shade(fcx, fcy, 4.0, 3.7, 4.0, BRUTE_LIGHT)
    for gy in (4, 6):
        for x in range(17 + top_dx, 22 + top_dx):
            if cv.get(x, gy) is not None:
                cv.set(x, gy, "#33455f")
    for gy in (3, 5):
        for x in range(17 + top_dx, 22 + top_dx):
            if cv.get(x, gy) == "#86a0c3":
                cv.set(x, gy, "#a9c1de")
    cv.set(15 + top_dx, 2, "#d9e6f7")
    cv.set(16 + top_dx, 2, "#d9e6f7")
    cv.set(15 + top_dx, 3, "#a9c1de")
    brute_rivet(cv, 15 + top_dx, 7)

    # ---- bottom fist ----
    fcx, fcy = 18.0 + bot_dx, 18.8
    cv.shade(fcx, fcy, 4.0, 3.7, 4.0, BRUTE_LIGHT)
    for gy in (17, 19):
        for x in range(17 + bot_dx, 22 + bot_dx):
            if cv.get(x, gy) is not None:
                cv.set(x, gy, "#33455f")
    for gy in (16, 18):
        for x in range(17 + bot_dx, 22 + bot_dx):
            if cv.get(x, gy) == "#86a0c3":
                cv.set(x, gy, "#a9c1de")
    cv.set(15 + bot_dx, 16, "#d9e6f7")
    cv.set(16 + bot_dx, 16, "#d9e6f7")
    cv.set(15 + bot_dx, 17, "#a9c1de")
    brute_rivet(cv, 15 + bot_dx, 21)

    # ---- top pauldron ----
    pcx = 7.0 + top_dx
    cv.shade(pcx, 5.2, 4.9, 3.9, 2.6, BRUTE_LIGHT)
    for (x, y) in ((4, 3), (5, 2), (6, 2), (7, 2), (8, 3), (9, 4)):
        cv.set(x + top_dx, y, "#d9e6f7" if y == 2 else "#c2d6ee")
    for x in range(3, 11):
        if cv.get(x + top_dx, 8) is not None:
            cv.set(x + top_dx, 8, "#33455f")
    brute_rivet(cv, 5 + top_dx, 5)
    brute_rivet(cv, 9 + top_dx, 5)

    # ---- bottom pauldron ----
    pcx = 7.0 + bot_dx
    cv.shade(pcx, 18.8, 4.9, 3.9, 2.6, BRUTE_LIGHT)
    for (x, y) in ((4, 17), (5, 16), (6, 16), (7, 16), (8, 17), (9, 18)):
        cv.set(x + bot_dx, y, "#d9e6f7" if y == 16 else "#c2d6ee")
    for x in range(3, 11):
        if cv.get(x + bot_dx, 22) is not None:
            cv.set(x + bot_dx, 22, "#33455f")
    brute_rivet(cv, 5 + bot_dx, 19)
    brute_rivet(cv, 9 + bot_dx, 19)

    cv.outline()
    return cv.to_image()


# ----------------------------------------------------------------------------
# BOSS - THE FOREMAN, 48x48 per frame, 2 frames
# ----------------------------------------------------------------------------
BOSS_IRON = dict(base="#3c4359", light="#4f5973", hi="#7a87a8", dark="#2a3045", deep="#1d2234")
BOSS_IRON_L = dict(base="#4a5370", light="#5f6b8c", hi="#93a3c6", dark="#333b55", deep="#232a41")
BOSS_IRON_D = dict(base="#31374d", light="#3f4760", hi="#5d6a88", dark="#242940", deep="#191d2e")
BOSS_GOLD = dict(base="#d9a12e", light="#f5bf45", hi="#ffe27a", dark="#9a6b1d", deep="#6b4713")
BOSS_HORN = dict(base="#e6dcc4", light="#f6efdf", hi="#fffbf0", dark="#b3a78c", deep="#7e745e")


def draw_boss_core(cv, cx, cy, pulse):
    """Brass gear ring + glowing orange-red furnace core. Frame 1 = gear spins
    half a tooth and the furnace flares white-hot."""
    n = 10
    phase = 18.0 * pulse
    r_tooth = 11.0
    r_trench = 9.2
    r_gold = 8.2
    r_cav = 7.4
    G = BOSS_GOLD
    for y in range(cv.h):
        for x in range(cv.w):
            dx = x + 0.5 - cx
            dy = y + 0.5 - cy
            r = math.hypot(dx, dy)
            if r > r_tooth:
                continue
            ang = (math.degrees(math.atan2(dy, dx)) - phase) % (360.0 / n)
            da = min(ang, 360.0 / n - ang)
            s = -(dx * 0.62 + dy * 0.78) / max(r, 1e-6)
            if r > r_trench:
                # brass gear teeth
                if da <= 9.0:
                    if s > 0.30:
                        c = G["hi"]
                    elif s < -0.30:
                        c = G["dark"]
                    elif r > (r_trench + r_tooth) * 0.5:
                        c = G["light"]
                    else:
                        c = G["base"]
                    cv.set(x, y, c)
            elif r > r_gold:
                # dark trench between teeth and ring
                cv.set(x, y, "#2c3249" if s > 0 else "#1a1e30")
            elif r > r_cav:
                # thick brass ring
                if s > 0.42:
                    c = G["hi"]
                elif s < -0.42:
                    c = G["deep"]
                elif s < -0.05:
                    c = G["dark"]
                elif s > 0.15:
                    c = G["light"]
                else:
                    c = G["base"]
                cv.set(x, y, c)
            elif r > r_cav - 0.75:
                cv.set(x, y, "#151827")
            else:
                # furnace interior: concentric hard bands (no soft gradient)
                if pulse == 0:
                    bands = [(6.6, "#c8281a"), (5.7, "#ff5a1f"), (4.6, "#ff8a1f"),
                             (3.3, "#ffb03a"), (2.0, "#ffd35c"), (1.05, "#fff0a0")]
                else:
                    bands = [(6.6, "#ff6a1f"), (6.0, "#ff8a1f"), (5.1, "#ffb03a"),
                             (4.0, "#ffd35c"), (2.8, "#fff0a0"), (1.7, "#fffbe0"),
                             (0.8, "#ffffff")]
                c = bands[0][1]
                for rad, col in bands:
                    if r <= rad:
                        c = col
                cv.set(x, y, c)

    # four iron grille spokes over the furnace (shorter when the core flares)
    r0 = 3.3 if pulse else 3.5
    r1 = 6.3
    bar = "#6a2214" if pulse else "#551a14"
    for k in range(4):
        a = math.radians(45 + 90 * k + phase * 0.5)
        steps = int((r1 - r0) * 4)
        for i in range(steps + 1):
            rr = r0 + (r1 - r0) * i / steps
            px = int(math.floor(cx + math.cos(a) * rr))
            py = int(math.floor(cy + math.sin(a) * rr))
            cv.set(px, py, bar)
            cv.set(px, py - 1 if math.sin(a) < 0 else py, bar)

    # hot hub glint
    ix, iy = int(math.floor(cx)) - 1, int(math.floor(cy)) - 1
    cv.set(ix, iy, "#ffffff" if pulse else "#fff6c8")
    cv.set(ix - 1, iy, "#fff6c8" if pulse else "#ffe27a")
    cv.set(ix, iy - 1, "#fff6c8" if pulse else "#ffe27a")


def make_boss(pulse):
    cv = Canvas(48, 48)
    fx = pulse  # fists shift 1px forward on the pulse frame
    G, GH, GL, GD, GDP = (BOSS_GOLD["base"], BOSS_GOLD["hi"], BOSS_GOLD["light"],
                          BOSS_GOLD["dark"], BOSS_GOLD["deep"])

    # ================= 1. torso =================
    cv.shade(18.5, 24.0, 14.8, 17.8, 2.6, BOSS_IRON)
    # brass trim bracket framing the core on the left flank
    for y in range(48):
        for x in range(48):
            dx = x + 0.5 - 19.0
            dy = y + 0.5 - 24.0
            r = math.hypot(dx, dy)
            a = math.degrees(math.atan2(dy, dx))
            if 12.2 <= r <= 13.4 and 126 <= a <= 234 and cv.get(x, y) is not None:
                s = -(dx * 0.62 + dy * 0.78) / r
                if s > 0.45:
                    cv.set(x, y, GH)
                elif s < -0.35:
                    cv.set(x, y, GD)
                else:
                    cv.set(x, y, G)
    # flank rivets
    for (rx_, ry_) in ((4, 22), (4, 25), (5, 19), (5, 29)):
        if cv.get(rx_, ry_) is not None:
            cv.set(rx_, ry_, "#b6c4e2")
            cv.set(rx_, ry_ + 1, "#222840")
    # torso panel seams top & bottom
    for x in range(10, 16):
        if cv.get(x, 9) is not None:
            cv.set(x, 9, "#262c42")

    # ================= 2. arms =================
    cv.shade(25.0 + fx, 7.2, 8.0, 3.4, 4.0, BOSS_IRON_D)
    for y in range(4, 11):
        for x in range(24 + fx, 27 + fx):
            if cv.get(x, y) is not None:
                if y <= 4:
                    c = GH
                elif y == 5:
                    c = GL
                elif y >= 9:
                    c = GD
                else:
                    c = G if x == 24 + fx else GL
                cv.set(x, y, c)

    cv.shade(25.0 + fx, 40.8, 8.0, 3.4, 4.0, BOSS_IRON_D)
    for y in range(37, 45):
        for x in range(24 + fx, 27 + fx):
            if cv.get(x, y) is not None:
                if y <= 38:
                    c = GH
                elif y == 39:
                    c = GL
                elif y >= 43:
                    c = GD
                else:
                    c = G if x == 24 + fx else GL
                cv.set(x, y, c)

    # ================= 3. fists =================
    for (cy_, base_row) in ((6.8, 3), (41.2, 37)):
        tcx = 37.5 + fx
        cv.shade(tcx, cy_, 7.6, 4.9, 4.5, BOSS_IRON_L)
        kx0, kx1 = int(tcx + 3), int(tcx + 4)
        # brass knuckle band
        for y in range(48):
            if abs(y + 0.5 - cy_) > 6:
                continue
            for x in range(kx0, kx1 + 1):
                if cv.get(x, y) is not None:
                    if y <= base_row + 0:
                        c = GH
                    elif y == base_row + 1:
                        c = GL
                    elif y >= base_row + 6:
                        c = GD
                    else:
                        c = GL if x == kx0 else G
                    cv.set(x, y, c)
        # finger grooves (stacked fingers pointing right)
        g1, g2 = int(cy_ - 1.8), int(cy_ + 1.2)
        for gy in (g1, g2):
            for x in range(34 + fx, kx0):
                if cv.get(x, gy) is not None:
                    cv.set(x, gy, "#262c42")
            for x in range(34 + fx, kx0):
                if cv.get(x, gy + 1) == BOSS_IRON_L["light"]:
                    cv.set(x, gy + 1, BOSS_IRON_L["hi"])
        # bright top-left facet
        for (x, y) in ((33, base_row), (34, base_row), (35, base_row),
                       (33, base_row + 1), (34, base_row + 1)):
            cv.set(x + fx, y, "#b3c2e2")
        # rivet on the knuckle band
        cv.set(kx0 + 1, base_row + 2, "#fff6c8")
        cv.set(kx0 + 1, base_row + 3, "#8a5f19")

    # ================= 4. pauldrons =================
    for (pcy, top) in ((7.0, True), (40.6, False)):
        pcx = 9.8
        cv.shade(pcx, pcy, 8.3, 6.2, 2.5, BOSS_GOLD)      # brass rim
        cv.shade(pcx, pcy, 7.15, 5.05, 2.5, BOSS_IRON_L)  # iron dome
        cv.shade(pcx - 0.3, pcy - 0.2, 4.1, 2.9, 2.5, BOSS_IRON_D)  # inner boss plate
        # inner dome highlight arc
        hy = 4 if top else 37
        for (x, y) in ((8, hy + 1), (9, hy), (10, hy), (11, hy), (12, hy + 1)):
            cv.set(x, y, "#b3c2e2")
        # rivets on the dome
        ry_ = 7 if top else 41
        for (x, y) in ((6, ry_), (13, ry_), (9, ry_ + 3)):
            cv.set(x, y, "#eef3fd")
            cv.set(x + 1, y, "#8fa0c0")
            cv.set(x, y + 1, "#252b42")
        # brass spikes on the rim
        if top:
            for (x, y, c) in ((4, 3, GH), (3, 2, GL), (4, 2, GH), (5, 2, GH), (15, 3, G), (16, 3, GL)):
                cv.set(x, y, c)
        else:
            for (x, y, c) in ((4, 44, GH), (3, 45, GD), (4, 45, G), (5, 45, GD), (15, 44, G), (16, 44, GL)):
                cv.set(x, y, c)

    # ================= 5. head: horned, crenellated helm =================
    hcx, hcy = 36.5, 24.0
    cv.shade(hcx, hcy, 7.2, 8.3, 3.0, BOSS_IRON_L)
    # darken the back-left edge of the helm
    for y in range(15, 33):
        c = cv.get(30, y)
        if c in (BOSS_IRON_L["light"], BOSS_IRON_L["hi"], BOSS_IRON_L["base"]):
            cv.set(30, y, BOSS_IRON_L["dark"])
    # brow and cheek ridges
    for x in range(34, 43):
        if cv.get(x, 20) is not None:
            cv.set(x, 20, "#2b3350")
    # glowing visor slit, facing right
    visor_rows = {
        21: [(37, "dark"), (38, "base"), (39, "light"), (40, "light"), (41, "hi"), (42, "hi")],
        22: [(35, "dark"), (36, "base"), (37, "light"), (38, "light"), (39, "hi"), (40, "hi"),
             (41, "hi"), (42, "hi"), (43, "hi")],
        23: [(35, "dark"), (36, "base"), (37, "light"), (38, "light"), (39, "hi"), (40, "hi"),
             (41, "hi"), (42, "hi"), (43, "hi")],
        24: [(37, "dark"), (38, "base"), (39, "light"), (40, "light"), (41, "hi"), (42, "hi")],
    }
    vc = {"dark": "#a81e16", "base": "#e8401c", "light": "#ff7a1f", "hi": "#ffc24d"}
    for y, cells in visor_rows.items():
        for x, k in cells:
            cv.set(x, y, vc[k])
    # white-hot eye glints
    cv.set(42, 22, "#fff8d0")
    cv.set(43, 23, "#fff8d0")
    if pulse:
        cv.set(43, 22, "#fff8d0")
        cv.set(42, 23, "#fff8d0")
        cv.set(40, 21, "#ffe27a")
        cv.set(40, 24, "#ffe27a")
        cv.set(39, 22, "#ffe27a")
        cv.set(39, 23, "#ffe27a")

    # brass jaw / cheek guard
    jaw_pixels = []
    for x in range(34, 43):
        jaw_pixels.append((x, 26, "light" if x < 39 else "base"))
    for x in range(34, 42):
        jaw_pixels.append((x, 27, "base" if x < 38 else "dark"))
    for x in range(36, 41):
        jaw_pixels.append((x, 28, "dark"))
    for (x, y, k) in jaw_pixels:
        cv.set(x, y, BOSS_GOLD[k])
    # mouth vent slits in the jaw
    for x in (36, 38, 40):
        cv.set(x, 27, "#3a2612" if x != 38 else "#6a1512")
    # helm rivets and highlight
    for (x, y) in ((32, 21), (32, 24), (33, 30)):
        cv.set(x, y, "#eef3fd")
        cv.set(x + 1, y, "#8fa0c0")
        cv.set(x, y + 1, "#252b42")
    for (x, y, c) in ((33, 18, "#b3c2e2"), (34, 17, "#b3c2e2"), (35, 17, "#93a3c6"), (33, 19, "#93a3c6")):
        cv.set(x, y, c)

    # crenellated brass crown on top of the helm
    for x0 in (31, 35, 39):
        for x in (x0, x0 + 1):
            cv.set(x, 14, GH if x == x0 else GL)
            cv.set(x, 15, GL if x == x0 else G)
        cv.set(x0 + 1, 15, G if x0 != 35 else GL)
    # glowing jewel in the middle battlement
    cv.set(35, 14, "#ff9a2e")
    cv.set(36, 14, "#ffe27a")

    # horns: bone-ivory, sweeping forward from the helm
    H = BOSS_HORN
    upper_horn = [
        (41, 16, "hi"), (42, 16, "light"), (43, 16, "light"),
        (41, 17, "light"), (42, 17, "base"), (43, 17, "base"), (44, 17, "light"),
        (43, 18, "dark"), (44, 18, "base"), (45, 18, "hi"), (46, 18, "hi"),
        (45, 19, "dark"), (46, 19, "base"),
    ]
    lower_horn = [
        (41, 31, "dark"), (42, 31, "base"), (43, 31, "dark"),
        (41, 30, "base"), (42, 30, "base"), (43, 30, "base"), (44, 30, "light"),
        (43, 29, "light"), (44, 29, "base"), (45, 29, "hi"), (46, 29, "hi"),
        (45, 28, "base"), (46, 28, "hi"),
    ]
    for (x, y, k) in upper_horn + lower_horn:
        cv.set(x, y, H[k])

    # ================= 6. furnace core (always on top) =================
    draw_boss_core(cv, 19.0, 24.0, pulse)

    cv.outline()
    return cv.to_image()


# ----------------------------------------------------------------------------
# PILLAR - top-down circular gear pylon / reactor, 32x32
# ----------------------------------------------------------------------------
def make_pillar():
    cv = Canvas(32, 32)
    cx = cy = 16.0
    for y in range(32):
        for x in range(32):
            dx = x + 0.5 - cx
            dy = y + 0.5 - cy
            r = math.hypot(dx, dy)
            if r > 15.35:
                continue
            ang45 = (math.degrees(math.atan2(dy, dx)) + 22.5) % 45.0
            da45 = min(ang45, 45.0 - ang45)
            s = -(dx * 0.62 + dy * 0.78) / max(r, 1e-6)
            if r > 13.15:
                # 8 brass gear teeth
                if da45 <= 12.0:
                    c = "#ffe27a" if s > 0.30 else ("#9a6b1d" if s < -0.30 else "#e0aa38")
                    cv.set(x, y, c)
            elif r > 11.5:
                # heavy dark iron gear ring with bevel
                if r > 12.75:
                    c = "#7886a8" if s > 0.25 else ("#1e2336" if s < -0.2 else "#3d4760")
                else:
                    c = "#4f5a78" if s > 0.30 else ("#252b40" if s < -0.15 else "#363e56")
                cv.set(x, y, c)
            elif r > 10.75:
                cv.set(x, y, "#171a27")  # groove
            elif r > 9.9:
                # thin brass ring
                c = "#ffe27a" if s > 0.40 else ("#8f631c" if s < -0.35 else "#d9a12e")
                cv.set(x, y, c)
            elif r > 8.45:
                # reactor cavity with glow spill near the core
                if r < 8.95:
                    c = "#155a7c" if s > 0.0 else "#124766"
                else:
                    c = "#1b1e2e" if s < 0.2 else "#232a40"
                cv.set(x, y, c)
            else:
                # glowing core: cyan halo around an amber sun
                if r > 7.55:
                    c = "#1b7fa8"
                elif r > 6.6:
                    c = "#27b8dc"
                elif r > 5.55:
                    c = "#59e6f7"
                elif r > 4.75:
                    c = "#a9fbff"
                elif r > 4.0:
                    c = "#ff8a1f"
                elif r > 3.1:
                    c = "#ffb347"
                elif r > 1.95:
                    c = "#ffe37a"
                elif r > 0.9:
                    c = "#fff9d6"
                else:
                    c = "#ffffff"
                cv.set(x, y, c)
    # 8 rivets on the iron ring
    for k in range(8):
        a = math.radians(22.5 + 45 * k)
        px = int(math.floor(cx + math.cos(a) * 12.15))
        py = int(math.floor(cy + math.sin(a) * 12.15))
        if cv.get(px, py) is not None:
            cv.set(px, py, "#c9d4ea")
            qx = int(math.floor(cx + math.cos(a) * 12.9))
            qy = int(math.floor(cy + math.sin(a) * 12.9))
            cv.set(qx, qy, "#151826")
    # 4 dark clamp tabs over the cyan ring (cardinal directions)
    for k in range(4):
        a = math.radians(90 * k)
        for rr in (7.1, 7.45, 7.8, 8.15, 8.5):
            px = int(math.floor(cx + math.cos(a) * rr))
            py = int(math.floor(cy + math.sin(a) * rr))
            cv.set(px, py, "#2b3148" if k in (0, 3) else "#1d2234")
    # highlight arc on top-left of iron ring
    for px, py, c in ((6, 9, "#9fb0d4"), (7, 8, "#9fb0d4"), (8, 7, "#7f8fb4")):
        if cv.get(px, py) is not None:
            cv.set(px, py, c)
    # core sparkle
    cv.set(14, 14, "#ffffff")
    cv.set(15, 13, "#fff9d6")
    cv.set(13, 15, "#ffe37a")
    cv.outline()
    return cv.to_image()


# ----------------------------------------------------------------------------
# FLOOR TILES - 4 seamless 16x16 dark metal panels
# ----------------------------------------------------------------------------
TILE_SEAM = "#1d1b27"
TILE_BASE = "#272533"
TILE_TOP_BEVEL = "#2d2b3b"
TILE_EDGE_LIGHT = "#2f2d40"
TILE_CORNER = "#35334a"
TILE_SCRATCH = "#333146"
TILE_RIVET_HI = "#3c3a52"
TILE_RIVET_LO = "#1c1a27"
TILE_PLATE = "#2b2939"
TILE_PLATE_HI = "#302e40"
TILE_SLOT = "#1f1d2a"


def make_tile(variant):
    rng = random.Random(1000 + variant)
    base = TILE_BASE if variant in (0, 2) else "#282634"
    cv = Canvas(16, 16)
    cv.rect(0, 0, 15, 15, base)
    # subtle mottling (low contrast)
    for _ in range(9):
        x = rng.randint(2, 12)
        y = rng.randint(2, 12)
        c = "#292735" if rng.random() < 0.5 else "#252331"
        cv.set(x, y, c)
        if rng.random() < 0.4:
            cv.set(x + 1, y, c)
    # seams & bevels: top/left dark groove, bottom/right light lip
    for i in range(16):
        cv.set(i, 0, TILE_SEAM)
        cv.set(0, i, TILE_SEAM)
        cv.set(i, 15, TILE_EDGE_LIGHT)
        cv.set(15, i, TILE_EDGE_LIGHT)
    for i in range(1, 15):
        cv.set(i, 1, TILE_TOP_BEVEL)
        cv.set(1, i, TILE_TOP_BEVEL)
    cv.set(15, 15, TILE_CORNER)
    cv.set(14, 15, TILE_EDGE_LIGHT)
    cv.set(15, 14, TILE_EDGE_LIGHT)

    if variant == 0:
        # plain panel: four rivets + long diagonal scratch + short nick
        for (x, y) in ((3, 3), (12, 3), (3, 12), (12, 12)):
            cv.set(x, y, TILE_RIVET_HI)
            cv.set(x + 1, y + 1, TILE_RIVET_LO)
        for (x, y) in ((5, 11), (6, 10), (7, 9), (8, 8), (9, 7)):
            cv.set(x, y, TILE_SCRATCH)
        cv.set(10, 6, "#38364c")
        cv.set(11, 12, TILE_SCRATCH)
        cv.set(12, 11, TILE_SCRATCH)
    elif variant == 1:
        # vent slot plate
        for y in range(6, 10):
            for x in range(4, 12):
                cv.set(x, y, TILE_SLOT)
        for x in range(4, 12):
            cv.set(x, 10, "#333146")
        for x in (5, 7, 9, 11):
            for y in range(6, 10):
                cv.set(x, y, "#24222f")
        for y in range(6, 10):
            cv.set(3, y, TILE_SLOT)
            cv.set(12, y, TILE_SLOT)
        for (x, y) in ((3, 3), (12, 3), (3, 12), (12, 12)):
            cv.set(x, y, TILE_RIVET_HI)
            cv.set(x + 1, y + 1, TILE_RIVET_LO)
    elif variant == 2:
        # inset hatch plate with bevel
        for y in range(5, 12):
            for x in range(5, 12):
                cv.set(x, y, TILE_PLATE)
        for x in range(5, 12):
            cv.set(x, 5, TILE_PLATE_HI)
            cv.set(x, 11, "#232130")
        for y in range(5, 12):
            cv.set(5, y, TILE_PLATE_HI)
            cv.set(11, y, "#232130")
        cv.set(5, 11, TILE_PLATE)
        cv.set(11, 5, TILE_PLATE)
        for (x, y) in ((6, 6), (10, 6), (6, 10), (10, 10)):
            cv.set(x, y, TILE_RIVET_HI)
        cv.set(8, 8, "#24222f")
        cv.set(9, 8, "#24222f")
        cv.set(3, 4, TILE_RIVET_HI)
        cv.set(12, 11, TILE_SCRATCH)
        cv.set(13, 10, TILE_SCRATCH)
    else:
        # riveted seam panel: horizontal plate line + rivets + scratches
        for x in range(2, 14):
            cv.set(x, 8, TILE_SEAM)
            cv.set(x, 9, TILE_TOP_BEVEL)
        for (x, y) in ((3, 4), (12, 4), (4, 12), (11, 12)):
            cv.set(x, y, TILE_RIVET_HI)
            cv.set(x + 1, y + 1, TILE_RIVET_LO)
        cv.set(7, 4, TILE_RIVET_HI)
        cv.set(8, 5, TILE_RIVET_LO)
        cv.set(5, 12, TILE_SCRATCH)
        cv.set(6, 11, TILE_SCRATCH)
        cv.set(7, 11, "#38364c")
    return cv.to_image()


# ----------------------------------------------------------------------------
# WALL - seamless heavy steel wall block, 16x16, tiles in any direction
# ----------------------------------------------------------------------------
WALL_PAL = {
    "O": OUTLINE,       # dark grout edge (tiles seamlessly in any direction)
    "L": "#454363",     # top/left plate highlight
    "M": "#55537a",     # top corner glint
    "A": "#222031",     # steel plate face
    "a": "#252336",     # steel plate lighter facet
    "K": "#181623",     # right / bottom shadow
    "P": "#2c2a40",     # inner raised plate
    "p": "#34324b",     # inner plate highlight
    "q": "#1b1928",     # inner plate shadow
    "R": "#6a6890",     # rivet highlight
    "r": "#3b3954",     # rivet body
    "S": "#14121c",     # deep slot
}
WALL_ROWS = [
    "OOOOOOOOOOOOOOOO",
    "OLLLLLLLLLLLLLMO",
    "OLAaaaaaaaaaaAKO",
    "OLAaPPPPPPPPqAKO",
    "OLAaPpPPPPPPqAKO",
    "OLAaPPPPPPPPqAKO",
    "OLAaPPPPPPPPqAKO",
    "OLAaPPPPPPPPqAKO",
    "OLAaPPPPPPPPqAKO",
    "OLAaPPPPPPPPqAKO",
    "OLAaPPPPPPPPqAKO",
    "OLAaPPPPPPPPqAKO",
    "OLAaqqqqqqqqqAKO",
    "OLAAAAAAAAAAAAKO",
    "OKKKKKKKKKKKKKKO",
    "OOOOOOOOOOOOOOOO",
]


def make_wall():
    img = ascii_sprite(WALL_ROWS, WALL_PAL, "wall")
    px = img.load()
    for (x, y) in ((5, 5), (10, 5), (5, 10), (10, 10)):
        px[x, y] = to_rgba(WALL_PAL["R"])
        px[x + 1, y] = to_rgba(WALL_PAL["r"])
        px[x, y + 1] = to_rgba(WALL_PAL["r"])
        px[x + 1, y + 1] = to_rgba(WALL_PAL["S"])
    px[7, 7] = to_rgba(WALL_PAL["q"])
    px[8, 7] = to_rgba(WALL_PAL["q"])
    px[7, 8] = to_rgba(WALL_PAL["p"])
    px[8, 8] = to_rgba(WALL_PAL["p"])
    return img


# ----------------------------------------------------------------------------
# assemble everything
# ----------------------------------------------------------------------------
def build_all():
    sprites = {}

    def two(frames, size):
        return strip(frames), size, 2

    sprites["player.png"] = two([
        ascii_sprite(PLAYER_F0, PLAYER_PAL, "player f0"),
        ascii_sprite(PLAYER_F1, PLAYER_PAL, "player f1"),
    ], (32, 16))
    sprites["grunt.png"] = two([make_grunt(0), make_grunt(1)], (32, 16))
    sprites["runner.png"] = two([make_runner(0), make_runner(1)], (32, 16))
    sprites["spitter.png"] = two([make_spitter(0), make_spitter(1)], (32, 16))
    sprites["splitter.png"] = two([make_splitter(0), make_splitter(1)], (32, 16))
    sprites["brute.png"] = two([make_brute(0), make_brute(1)], (48, 24))
    sprites["boss.png"] = two([make_boss(0), make_boss(1)], (96, 48))

    shotgun_icon = build_icon(SHOTGUN_ICON, SHOTGUN_ICON_PAL, "shotgun")
    smg_icon = build_icon(SMG_ICON, SMG_PAL, "smg")
    rail_icon = build_icon(RAILGUN_ICON, RAILGUN_PAL, "railgun")
    cannon_icon = build_icon(CANNON_ICON, CANNON_PAL, "cannon")

    sprites["pickup_shotgun.png"] = (make_crate("#ffc266", "#ff8a1f", "#a34a10", shotgun_icon), (16, 16), 1)
    sprites["pickup_smg.png"] = (make_crate("#9af4ff", "#38c8e8", "#14708f", smg_icon), (16, 16), 1)
    sprites["pickup_railgun.png"] = (make_crate("#ff9ae6", "#e83fc4", "#8a1a7a", rail_icon), (16, 16), 1)
    sprites["pickup_cannon.png"] = (make_crate("#ffe27a", "#f2b62c", "#c2291f", cannon_icon), (16, 16), 1)
    sprites["pickup_health.png"] = (ascii_sprite(HEALTH_ROWS, HEALTH_PAL, "health"), (16, 16), 1)

    sprites["tiles.png"] = (strip([make_tile(i) for i in range(4)]), (64, 16), 4)
    sprites["wall.png"] = (make_wall(), (16, 16), 1)
    sprites["pillar.png"] = (make_pillar(), (32, 32), 1)

    for name, (img, size, frames) in sprites.items():
        if img.size != size:
            raise ValueError(f"{name}: generated size {img.size} != {size}")
        if img.mode != "RGBA":
            raise ValueError(f"{name}: mode {img.mode} != RGBA")
        save(img, name)

    return sprites


def write_manifest(sprites):
    lines = ["# IRONWAVE sprite manifest", "# file | dimensions | frames", ""]
    for name in sorted(sprites.keys()):
        img, _, frames = sprites[name]
        lines.append(f"{name} | {img.width}x{img.height} | {frames}")
    path = os.path.join(SPRITE_DIR, "manifest.txt")
    with open(path, "w") as f:
        f.write("\n".join(lines) + "\n")
    return path


# ----------------------------------------------------------------------------
# preview contact sheet
# ----------------------------------------------------------------------------
def load_sprite(name):
    return Image.open(os.path.join(SPRITE_DIR, name)).convert("RGBA")


def scaled(img, s=SCALE):
    return img.resize((img.width * s, img.height * s), Image.NEAREST)


def get_font(size=14):
    try:
        return ImageFont.load_default(size=size)
    except Exception:
        return ImageFont.load_default()


def build_preview(sprites):
    W = 1440
    BG = to_rgba("#14151d")
    PANEL = to_rgba("#1d1f2b")
    PANEL_EDGE = to_rgba("#2b2e3f")
    LABEL = to_rgba("#c3c8dc")
    SUBLABEL = to_rgba("#7c839d")
    FONT = get_font(14)
    SMALL = get_font(12)
    TINY = get_font(11)

    canvas = Image.new("RGBA", (W, 1500), BG)
    d = ImageDraw.Draw(canvas)

    def panel(x, y, w, h, title=None):
        d.rounded_rectangle([x, y, x + w, y + h], radius=8, fill=PANEL, outline=PANEL_EDGE, width=1)
        if title:
            d.text((x + 14, y + 10), title, font=FONT, fill=LABEL)

    def frame_img(name, frame, fw, fh):
        img = load_sprite(name)
        return img.crop((frame * fw, 0, (frame + 1) * fw, fh))

    # title
    d.text((24, 16), "IRONWAVE  /  SPRITE CONTACT SHEET  (4x nearest-neighbour, dark slate)",
           font=get_font(18), fill=to_rgba("#e8ebf7"))
    d.text((24, 44), "every character / enemy faces RIGHT (+X)  |  1px outline #14121c  |  RGBA 8-bit PNG",
           font=SMALL, fill=SUBLABEL)

    # ---------------- row 1: 16x16 characters ----------------
    y0 = 76
    panel(20, y0, 1400, 172, "TROOPS & CRITTERS  -  16x16 frames (frame 0 idle | frame 1 animation)")
    names16 = ["player.png", "grunt.png", "runner.png", "spitter.png", "splitter.png"]
    titles16 = ["player (amber knight, cyan visor)", "grunt (clockwork beetle)", "runner (acid hound-drone)",
                "spitter (violet orb-drone)", "splitter (mitotic blob-bot)"]
    x = 44
    for nm, tt in zip(names16, titles16):
        d.text((x, y0 + 42), tt, font=SMALL, fill=LABEL)
        for f in range(2):
            canvas.alpha_composite(scaled(frame_img(nm, f, 16, 16)), (x + f * 76, y0 + 64))
            d.text((x + f * 76 + 2, y0 + 64 + 66), "frame " + str(f), font=TINY, fill=SUBLABEL)
        x += 270

    # ---------------- row 2: heavies ----------------
    y1 = 262
    panel(20, y1, 1400, 326, "HEAVIES")
    d.text((44, y1 + 42), "brute.png  -  furnace golem, 24x24", font=SMALL, fill=LABEL)
    canvas.alpha_composite(scaled(frame_img("brute.png", 0, 24, 24)), (44, y1 + 62))
    canvas.alpha_composite(scaled(frame_img("brute.png", 1, 24, 24)), (44 + 96 + 12, y1 + 62))
    d.text((44, y1 + 62 + 96 + 4), "frame 0", font=TINY, fill=SUBLABEL)
    d.text((44 + 108, y1 + 62 + 96 + 4), "frame 1", font=TINY, fill=SUBLABEL)

    bx = 286
    d.text((bx, y1 + 42), "boss.png  -  THE FOREMAN, 48x48, brass trim + gear/furnace core",
           font=SMALL, fill=LABEL)
    canvas.alpha_composite(scaled(frame_img("boss.png", 0, 48, 48)), (bx, y1 + 62))
    canvas.alpha_composite(scaled(frame_img("boss.png", 1, 48, 48)), (bx + 192 + 16, y1 + 62))
    d.text((bx, y1 + 62 + 192 + 4), "frame 0", font=TINY, fill=SUBLABEL)
    d.text((bx + 208, y1 + 62 + 192 + 4), "frame 1 (core pulse)", font=TINY, fill=SUBLABEL)

    px0 = bx + 192 * 2 + 16 + 30
    d.text((px0, y1 + 42), "pillar.png  -  32x32", font=SMALL, fill=LABEL)
    canvas.alpha_composite(scaled(load_sprite("pillar.png")), (px0, y1 + 62))
    d.text((px0, y1 + 62 + 128 + 4), "gear pylon / reactor (r=16)", font=TINY, fill=SUBLABEL)

    # ---------------- row 3: pickups, wall, tiles ----------------
    y2 = 602
    panel(20, y2, 1400, 304, "PICKUPS, WALL & FLOOR TILES  (pickup colour codes: orange / cyan / magenta / yellow-red / red-white)")
    px = 44
    pk = [("pickup_shotgun.png", "shotgun", "orange"), ("pickup_smg.png", "smg", "cyan"),
          ("pickup_railgun.png", "railgun", "magenta"), ("pickup_cannon.png", "cannon", "yellow-red"),
          ("pickup_health.png", "health", "red-white")]
    for nm, lab, code in pk:
        canvas.alpha_composite(scaled(load_sprite(nm)), (px, y2 + 46))
        d.text((px, y2 + 46 + 68), lab, font=TINY, fill=LABEL)
        d.text((px, y2 + 46 + 82), code, font=TINY, fill=SUBLABEL)
        px += 92

    wx = px + 12
    d.text((wx, y2 + 42), "wall.png  -  3x3 tiled (4x)", font=TINY, fill=LABEL)
    wall = load_sprite("wall.png")
    tw = Image.new("RGBA", (48, 48), (0, 0, 0, 0))
    for ty in range(3):
        for tx in range(3):
            tw.paste(wall, (tx * 16, ty * 16))
    canvas.alpha_composite(scaled(tw), (wx, y2 + 62))
    d.text((wx, y2 + 62 + 192 + 4), "tiles seamlessly in any direction", font=TINY, fill=SUBLABEL)

    tx0 = wx + 192 + 34
    d.text((tx0, y2 + 42), "tiles.png  -  frames 0..3 (top row) + mixed random rows, 4x", font=TINY, fill=LABEL)
    tiles = load_sprite("tiles.png")
    tv = [tiles.crop((i * 16, 0, i * 16 + 16, 16)) for i in range(4)]
    for i in range(4):
        canvas.alpha_composite(scaled(tv[i]), (tx0 + i * 68, y2 + 62))
        d.text((tx0 + i * 68 + 2, y2 + 62 + 66), "frame " + str(i), font=TINY, fill=SUBLABEL)
    mixed = [(2, 0, 3, 1), (0, 3, 1, 2)]
    for r, rowv in enumerate(mixed):
        for i, v in enumerate(rowv):
            canvas.alpha_composite(scaled(tv[v]), (tx0 + i * 68, y2 + 62 + 86 + r * 64))
    d.text((tx0 + 4 * 68 + 4, y2 + 62 + 86 + 16), "mixed rows:", font=TINY, fill=SUBLABEL)
    d.text((tx0 + 4 * 68 + 4, y2 + 62 + 86 + 32), "random variant per", font=TINY, fill=SUBLABEL)
    d.text((tx0 + 4 * 68 + 4, y2 + 62 + 86 + 46), "cell, any order", font=TINY, fill=SUBLABEL)

    # ---------------- bottom: floor tile strip test ----------------
    y4 = 918
    cols, rows = 21, 6
    strip_x = 28
    strip_y = y4 + 46
    panel(20, y4, 1400, 46 + rows * 64 + 36,
          "FLOOR STRIP TEST  -  random tiles.png variants on the 16px grid at 4x, sprites composited on top, wall.png row at the bottom")
    rng = random.Random(77)
    floor = Image.new("RGBA", (cols * 16, rows * 16), (0, 0, 0, 0))
    for ty in range(rows):
        for tx in range(cols):
            v = rng.randrange(4)
            floor.paste(tv[v], (tx * 16, ty * 16))
    canvas.alpha_composite(scaled(floor), (strip_x, strip_y))

    def put_on_floor(img, fx, fy, frame=None, fw=None, fh=None):
        if frame is not None:
            img = img.crop((frame * fw, 0, (frame + 1) * fw, fh))
        canvas.alpha_composite(scaled(img), (strip_x + fx * 64, strip_y + fy * 64))

    put_on_floor(load_sprite("player.png"), 1, 1, frame=0, fw=16, fh=16)
    put_on_floor(load_sprite("grunt.png"), 3, 1, frame=0, fw=16, fh=16)
    put_on_floor(load_sprite("grunt.png"), 4, 2, frame=1, fw=16, fh=16)
    put_on_floor(load_sprite("runner.png"), 6, 1, frame=0, fw=16, fh=16)
    put_on_floor(load_sprite("runner.png"), 7, 2, frame=1, fw=16, fh=16)
    put_on_floor(load_sprite("spitter.png"), 9, 1, frame=0, fw=16, fh=16)
    put_on_floor(load_sprite("splitter.png"), 11, 1, frame=0, fw=16, fh=16)
    put_on_floor(load_sprite("splitter.png"), 12, 2, frame=1, fw=16, fh=16)
    put_on_floor(load_sprite("pickup_shotgun.png"), 14, 1)
    put_on_floor(load_sprite("pickup_smg.png"), 15, 1)
    put_on_floor(load_sprite("pickup_railgun.png"), 14, 2)
    put_on_floor(load_sprite("pickup_cannon.png"), 15, 2)
    put_on_floor(load_sprite("pickup_health.png"), 18, 1)
    put_on_floor(load_sprite("pillar.png"), 19, 3)
    put_on_floor(load_sprite("brute.png"), 0, 3, frame=0, fw=24, fh=24)
    put_on_floor(load_sprite("brute.png"), 5, 3, frame=1, fw=24, fh=24)
    put_on_floor(load_sprite("boss.png"), 10, 2, frame=0, fw=48, fh=48)
    put_on_floor(load_sprite("player.png"), 3, 4, frame=1, fw=16, fh=16)
    put_on_floor(load_sprite("grunt.png"), 1, 4, frame=1, fw=16, fh=16)
    # wall row at the bottom
    for tx in range(cols):
        canvas.alpha_composite(scaled(wall), (strip_x + tx * 64, strip_y + (rows - 1) * 64))

    final_h = strip_y + rows * 64 + 12
    canvas = canvas.crop((0, 0, W, final_h))
    canvas.save(PREVIEW_PATH)
    return PREVIEW_PATH


def main():
    sprites = build_all()
    mpath = write_manifest(sprites)
    ppath = build_preview(sprites)
    print("generated", len(sprites), "sprites in", SPRITE_DIR)
    for name in sorted(sprites.keys()):
        img = Image.open(os.path.join(SPRITE_DIR, name))
        print(f"  {name:22s} {img.width}x{img.height} {img.mode} frames={sprites[name][2]}")
    print("manifest:", mpath)
    print("preview:", ppath)


if __name__ == "__main__":
    main()
