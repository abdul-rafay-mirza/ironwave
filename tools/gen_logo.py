#!/usr/bin/env python3
"""
IRONWAVE - pixel-art logo generator.

Creates:
  assets/logo.png          384x104 RGBA  main wordmark "IRONWAVE"
  assets/logo_emblem.png    64x64  RGBA  gear + cyan core emblem
  docs/logo_preview.png                  contact sheet (1x, 2x, swatches, emblem)
  docs/logo_mockup.png                  1280x720 mock title screen (2x of 640x360)

Everything is drawn on the integer pixel grid (polygon fills tested at pixel
centres, hard colour bands, no anti-aliasing, alpha only 0 or 255).
Deterministic: running the script twice produces identical files.

Run:  python3 tools/gen_logo.py
"""
import math
import os

from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LOGO_PATH = os.path.join(ROOT, "assets", "logo.png")
EMBLEM_PATH = os.path.join(ROOT, "assets", "logo_emblem.png")
PREVIEW_PATH = os.path.join(ROOT, "docs", "logo_preview.png")
MOCKUP_PATH = os.path.join(ROOT, "docs", "logo_mockup.png")

INK = "#14121c"


def rgba(h):
    h = h.lstrip("#")
    return (int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16), 255)


# ---------------------------------------------------------------------------
# palette
# ---------------------------------------------------------------------------
IRON = {
    "hi": "#fffdf4", "light": "#f1eee2", "light2": "#dedce6",
    "top": "#d4d3e0", "base": "#c2c2d6", "mid": "#a7a9c4",
    "shade": "#878aab", "deep": "#62668b", "dark": "#42466c",
}
WAVE = {
    "hi": "#fff6c8", "light": "#ffe49a", "light2": "#ffd470",
    "top": "#ffc95c", "base": "#ffb246", "mid": "#ff963c",
    "shade": "#f2792b", "deep": "#c5521e", "dark": "#923616",
}
BRASS = {
    "hi": "#fff6c8", "light": "#ffe08a", "light2": "#ffd067",
    "top": "#ffc65a", "base": "#f6b246", "mid": "#e39337",
    "shade": "#c0702a", "deep": "#8f4d20", "dark": "#5e3018",
}
IRON_RAMP = [(0, "top"), (14, "base"), (36, "mid"), (52, "shade")]
WAVE_RAMP = [(0, "top"), (14, "base"), (34, "mid"), (50, "shade")]


# ---------------------------------------------------------------------------
# integer pixel geometry helpers (coordinates are pixel-edge coordinates)
# ---------------------------------------------------------------------------
def rect(x0, y0, x1, y1):
    """Half-open rectangle: pixels x0..x1-1, y0..y1-1."""
    return {(x, y) for y in range(y0, y1) for x in range(x0, x1)}


def poly(points):
    """Fill polygon (vertex coords on pixel edges); pixel centres at +0.5."""
    xs = [p[0] for p in points]
    ys = [p[1] for p in points]
    out = set()
    n = len(points)
    for y in range(int(math.floor(min(ys))), int(math.ceil(max(ys)))):
        py = y + 0.5
        for x in range(int(math.floor(min(xs))), int(math.ceil(max(xs)))):
            px = x + 0.5
            inside = False
            j = n - 1
            for i in range(n):
                xi, yi = points[i]
                xj, yj = points[j]
                if ((yi > py) != (yj > py)) and (px < (xj - xi) * (py - yi) / (yj - yi) + xi):
                    inside = not inside
                j = i
            if inside:
                out.add((x, y))
    return out


def shift(pixels, dx, dy):
    return {(x + dx, y + dy) for (x, y) in pixels}


def dilate(pixels, n=1, diag=True):
    """Morphological dilation by n pixels (8-neighbourhood if diag else 4)."""
    cur = set(pixels)
    nb = [(-1, -1), (0, -1), (1, -1), (-1, 0), (1, 0), (-1, 1), (0, 1), (1, 1)] if diag else \
         [(0, -1), (-1, 0), (1, 0), (0, 1)]
    for _ in range(n):
        add = set()
        for (x, y) in cur:
            for dx, dy in nb:
                p = (x + dx, y + dy)
                if p not in cur:
                    add.add(p)
        cur |= add
    return cur


def run_len(pixels, x, y, dx, dy):
    """Distance from (x, y) (which is in pixels) to the first pixel outside."""
    k = 1
    while (x + dx * k, y + dy * k) in pixels:
        k += 1
    return k


def ramp_color(ramp, ly):
    c = ramp[0][1]
    for cut, key in ramp:
        if ly >= cut:
            c = key
    return c


def shade_region(pixels, pal, ramp, y_top, sheen=None, y_origin=None):
    """Bevel-shade a pixel region: lit top/left rim, shaded bottom/right rim,
    vertical colour ramp in the body. All hard bands, no AA.
    sheen: optional list of (key_from, key_to, bands) to brighten diagonal
    gloss streaks across the body colour."""
    out = {}
    for (x, y) in pixels:
        dt = run_len(pixels, x, y, 0, -1)
        dl = run_len(pixels, x, y, -1, 0)
        db = run_len(pixels, x, y, 0, 1)
        dr = run_len(pixels, x, y, 1, 0)
        e_tl = min(dt, dl)
        e_br = min(db, dr)
        if e_tl == 1:
            c = pal["hi"]
        elif e_tl == 2:
            c = pal["light"]
        elif e_br == 1:
            c = pal["dark"]
        elif e_tl == 3:
            c = pal["light2"]
        elif e_br == 2:
            c = pal["deep"]
        elif e_br == 3:
            c = pal["shade"]
        else:
            key = ramp_color(ramp, y - y_top)
            if sheen is not None:
                yy = (y - y_origin) if y_origin is not None else y
                d = x + 2 * yy
                for (k_from, k_to, bands) in sheen:
                    if key == k_from and any(a <= d <= b for (a, b) in bands):
                        key = k_to
            c = pal[key]
        out[(x, y)] = c
    return out


# ---------------------------------------------------------------------------
# custom chunky letterforms (H = 58 px, pixel-edge coordinates)
# ---------------------------------------------------------------------------
H_CAP = 58


def glyph_I():
    m = set()
    m |= poly([(2, 0), (18, 0), (20, 2), (20, 11), (0, 11), (0, 2)])          # top flange
    m |= rect(5, 0, 15, 58)                                                   # stem
    m |= poly([(0, 47), (20, 47), (20, 56), (18, 58), (2, 58), (0, 56)])      # bottom flange
    return m, 20


def glyph_R():
    m = set()
    m |= rect(0, 0, 10, 58)                                                   # stem
    bowl = poly([(10, 0), (30, 0), (37, 7), (37, 28), (30, 35), (10, 35)])
    bowl -= rect(10, 11, 28, 25)                                              # counter
    m |= bowl
    m |= poly([(11, 35), (24, 35), (37, 51), (37, 58), (25, 58), (12, 40)])   # leg
    return m, 37


def glyph_N():
    m = set()
    m |= rect(0, 0, 10, 58)                                                   # left stem
    m |= rect(27, 0, 37, 58)                                                  # right stem
    m |= poly([(0, 0), (13, 0), (37, 43), (37, 58), (24, 58), (0, 15)])       # diagonal
    return m, 37


def glyph_W():
    m = set()
    m |= poly([(0, 0), (11, 0), (23, 58), (9, 58)])
    m |= poly([(19, 0), (31, 0), (23, 58), (9, 58)])
    m |= poly([(20, 0), (32, 0), (43, 58), (29, 58)])
    m |= poly([(40, 0), (51, 0), (43, 58), (29, 58)])
    return m, 51


def glyph_A():
    m = set()
    m |= poly([(8, 0), (19, 0), (12, 58), (0, 58)])                           # left leg
    m |= poly([(19, 0), (31, 0), (39, 58), (27, 58)])                         # right leg
    m |= rect(4, 34, 36, 45)                                                  # crossbar
    return m, 39


def glyph_V():
    m = set()
    m |= poly([(0, 0), (11, 0), (26, 58), (13, 58)])
    m |= poly([(28, 0), (39, 0), (26, 58), (13, 58)])
    return m, 39


def glyph_E():
    m = set()
    m |= rect(0, 0, 10, 58)                                                   # stem
    m |= poly([(10, 0), (29, 0), (31, 2), (31, 11), (10, 11)])                # top bar
    m |= rect(10, 23, 26, 34)                                                 # mid bar
    m |= poly([(10, 47), (31, 47), (31, 56), (29, 58), (10, 58)])             # bottom bar
    return m, 31


# ---------------------------------------------------------------------------
# gear "O" renderer (also reused for the emblem)
# ---------------------------------------------------------------------------
def gear_mask(cx, cy, r_inner, r_ring, r_tooth, n_teeth=12, phase_deg=0.0, tooth_frac=0.46,
              bounds=None):
    """Annular gear: ring from r_inner..r_ring plus trapezoid teeth out to r_tooth."""
    out = set()
    if bounds is None:
        bounds = (0, 0, 64, 64)
    x0, y0, x1, y1 = bounds
    pitch = 360.0 / n_teeth
    half = pitch * tooth_frac / 2.0
    for y in range(y0, y1):
        for x in range(x0, x1):
            dx = x + 0.5 - cx
            dy = y + 0.5 - cy
            r = math.hypot(dx, dy)
            if r <= r_inner or r > r_tooth:
                continue
            if r <= r_ring:
                out.add((x, y))
                continue
            t = (r - r_ring) / (r_tooth - r_ring)
            ang = (math.degrees(math.atan2(dy, dx)) - phase_deg) % pitch
            da = min(ang, pitch - ang)
            allowed = half * (1.0 - 0.42 * t)
            if da <= allowed:
                out.add((x, y))
    return out


def gear_core_colors(cx, cy, r_inner, cyan=True):
    """Pixels inside the gear hole: dark void ring + glowing cyan reactor core."""
    out = {}
    ri = int(math.ceil(r_inner)) + 1
    for y in range(int(cy) - ri, int(cy) + ri + 1):
        for x in range(int(cx) - ri, int(cx) + ri + 1):
            dx = x + 0.5 - cx
            dy = y + 0.5 - cy
            r = math.hypot(dx, dy)
            if r > r_inner:
                continue
            if cyan:
                if r > r_inner - 1.4:
                    c = "#0e0d17"                      # deep inner wall shadow
                elif r > 10.7:
                    c = "#1a1a2e"                      # void ring
                elif r > 9.2:
                    c = "#12394c"                      # teal glow bloom
                elif r > 7.9:
                    c = "#176f80"                      # deep cyan
                elif r > 6.5:
                    c = "#25aeb0"                      # cyan dark
                elif r > 5.0:
                    c = "#4ee6d3"                      # cyan
                elif r > 3.3:
                    c = "#9ff8ee"                      # cyan light
                elif r > 1.7:
                    c = "#e8fffb"                      # hot core
                else:
                    c = "#ffffff"
                out[(x, y)] = c
            else:
                out[(x, y)] = "#1a1a2e" if r < r_inner - 4 else "#12111c"
    return out


def gear_studs(cx, cy, radius, size=2):
    """Four small brass studs at the diagonals inside the reactor void."""
    out = {}
    offs = [(-1, -1), (0, -1), (-1, 0), (0, 0)] if size == 2 else [(-1, -1), (0, -1), (1, -1), (-1, 0), (0, 0), (1, 0), (-1, 1), (0, 1), (1, 1)]
    for k in range(4):
        a = math.radians(45 + 90 * k)
        px = int(math.floor(cx + math.cos(a) * radius))
        py = int(math.floor(cy + math.sin(a) * radius))
        for dx, dy in offs:
            out[(px + dx, py + dy)] = "#ffd067"
        out[(px + 1, py + 1)] = "#8f4d20"
        out[(px, py)] = "#fff6c8"
    return out


# ---------------------------------------------------------------------------
# extrusion (3D drop shadow) + outline
# ---------------------------------------------------------------------------
EXT_BOTTOM = {1: "#9a4229", 2: "#7c3327", 3: "#602a27", 4: "#462127", 5: "#311a25", 6: "#241522"}
EXT_RIGHT = {1: "#5a262b", 2: "#47212b", 3: "#371b29", 4: "#2a1726", 5: "#221422", 6: "#1c1220"}
EXT_BOTH = {1: "#6c2e27", 2: "#502329", 3: "#3b1d27", 4: "#2c1825", 5: "#211421", 6: "#1b1220"}


def build_extrusion(mask, dx, dy):
    xs = [p[0] for p in mask]
    ys = [p[1] for p in mask]
    out = {}
    for x in range(min(xs) - dx, max(xs) + dx + 1):
        for y in range(min(ys) - dy, max(ys) + dy + 1):
            if (x, y) in mask:
                continue
            best = None
            for j in range(0, dy + 1):
                for i in range(0, dx + 1):
                    if (x - i, y - j) in mask:
                        if i == 0 and j == 0:
                            continue
                        if i == 0:
                            side = 0  # bottom face
                        elif j == 0:
                            side = 1  # right face
                        else:
                            side = 2  # corner
                        depth = max(i, j)
                        cost = depth * 10 + side
                        if best is None or cost < best[0]:
                            best = (cost, side, depth)
            if best is not None:
                _, side, depth = best
                depth = min(depth, 6)
                col = (EXT_BOTTOM, EXT_RIGHT, EXT_BOTH)[side][depth]
                out[(x, y)] = col
    return out


# ---------------------------------------------------------------------------
# decorative helpers: sparkle, energy rail
# ---------------------------------------------------------------------------
def sparkle(cx, cy, core, mid, edge, small=False):
    """5x5 diamond sparkle (or 3x3 when small)."""
    out = {}
    if small:
        out[(cx, cy)] = core
        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            out[(cx + dx, cy + dy)] = mid
        return out
    art = [
        "..e..",
        "..m..",
        "emWme",
        "..m..",
        "..e..",
    ]
    pal = {"W": core, "m": mid, "e": edge}
    for j, row in enumerate(art):
        for i, ch in enumerate(row):
            if ch != ".":
                out[(cx - 2 + i, cy - 2 + j)] = pal[ch]
    return out


RAIL_PAL = {
    "hi": "#7573ab", "light": "#54527f", "light2": "#444267",
    "top": "#383552", "base": "#302e46", "mid": "#29273c",
    "shade": "#232135", "deep": "#1c1a2c", "dark": "#161424",
}
RAIL_RAMP = [(0, "top"), (4, "base"), (8, "mid")]
RAIL_POLY = [(27, 90), (39, 84), (337, 84), (355, 90), (337, 96), (39, 96)]


def make_rail():
    bar = poly(RAIL_POLY)
    out = {}
    for p in dilate(bar, OUTLINE_PX, diag=True):
        out[p] = INK
    out.update(shade_region(bar, RAIL_PAL, RAIL_RAMP, 84))
    # brass bolts at both ends
    for bx in (45, 329):
        bolt = rect(bx - 3, 87, bx + 3, 93)
        out.update(shade_region(bolt, BRASS, [(0, "top"), (3, "base")], 87))
        # bolt slot
        for x in range(bx - 1, bx + 2):
            out[(x, 89)] = "#5e3018"
            out[(x, 90)] = "#8f4d20"
    # red indicator LEDs next to the bolts
    for lx in (56, 322):
        out[(lx, 89)] = "#ff4e5e"
        out[(lx + 1, 89)] = "#ff8a8f"
        out[(lx, 90)] = "#c22a42"
        out[(lx + 1, 90)] = "#ff4e5e"
    # glowing cyan wave pulse running along the rail
    x_start, x_end = 66, 316
    wl = 52.0
    amp = 2.6
    for x in range(x_start, x_end + 1):
        t = (x - x_start) / wl
        yc = 90.0 - amp * math.sin(2 * math.pi * t)
        for y in range(84, 96):
            d = abs(y + 0.5 - yc)
            if d <= 1.95:
                out[(x, y)] = "#2fbdb8" if d > 1.25 else "#4ee6d3"
            if d <= 0.80:
                out[(x, y)] = "#d6fffb"
    # bright flare caps at both ends of the wave
    for ex, dirn in ((x_start - 1, -1), (x_end + 1, 1)):
        for dy in (-1, 0, 1):
            out[(ex, 90 + dy)] = "#9ff8ee" if dy == 0 else "#4ee6d3"
        out[(ex + dirn, 90)] = "#4ee6d3"
        out[(ex, 90)] = "#ffffff"
    return out


# ---------------------------------------------------------------------------
# logo composition
# ---------------------------------------------------------------------------
LOGO_W, LOGO_H = 384, 104
Y_TOP = 8
GEAR_CX, GEAR_CY = 110.0, 37.0
GEAR_R_IN = 14.0
GEAR_R_RING = 25.0
GEAR_R_TOOTH = 29.5
EXT_DX, EXT_DY = 4, 5
OUTLINE_PX = 2


def build_wordmark():
    """Returns dict pixel -> '#rrggbb' for the complete wordmark (no bar)."""
    iron = set()
    wave = set()
    gear = set()
    rivets = {}

    # ---- IRON letters (steel / cream) ----
    placements = [
        ("I", glyph_I, 15, iron),
        ("R", glyph_R, 39, iron),
        # O = gear, inserted at 79..139
        ("N", glyph_N, 142, iron),
        ("W", glyph_W, 193, wave),
        ("A", glyph_A, 249, wave),
        ("V", glyph_V, 293, wave),
        ("E", glyph_E, 337, wave),
    ]
    letter_masks = {}
    for name, fn, x, target in placements:
        m, w = fn()
        m = shift(m, x, Y_TOP)
        letter_masks[name] = m
        target |= m

    # ---- gear "O" ----
    gear_ring = gear_mask(GEAR_CX, GEAR_CY, GEAR_R_IN, GEAR_R_RING, GEAR_R_TOOTH,
                          n_teeth=12, phase_deg=0.0, bounds=(0, 0, LOGO_W, LOGO_H))
    gear |= gear_ring

    # ---- assembly ----
    solid = iron | wave | gear
    ext = build_extrusion(solid, EXT_DX, EXT_DY)
    outline = dilate(solid | set(ext.keys()), OUTLINE_PX, diag=True)

    px = {}
    for p in outline:
        px[p] = INK
    for p, c in ext.items():
        px[p] = c
    # bevel shaded faces
    iron_sheen = [("base", "top", [(150, 163), (176, 180)]),
                  ("mid", "base", [(150, 163), (176, 180)])]
    px.update(shade_region(iron, IRON, IRON_RAMP, Y_TOP, sheen=iron_sheen))
    px.update(shade_region(wave, WAVE, WAVE_RAMP, Y_TOP))
    px.update(shade_region(gear, BRASS, WAVE_RAMP, Y_TOP))
    # reactor hole
    px.update(gear_core_colors(GEAR_CX, GEAR_CY, GEAR_R_IN))
    px.update(gear_studs(GEAR_CX, GEAR_CY, 11.2))

    # ---- rivets on the cool steel letters ----
    def rivet(x, y):
        # 3x3 pixel bolt: dark ring, bright top-left glint
        rivets[(x - 1, y - 1)] = "#5a5d82"
        rivets[(x, y - 1)] = "#50547a"
        rivets[(x + 1, y - 1)] = "#3e4268"
        rivets[(x - 1, y)] = "#50547a"
        rivets[(x, y)] = "#f4f1e6"
        rivets[(x + 1, y)] = "#3e4268"
        rivets[(x - 1, y + 1)] = "#3e4268"
        rivets[(x, y + 1)] = "#3a3e62"
        rivets[(x + 1, y + 1)] = "#34385c"

    rivet(25, Y_TOP + 5)       # I top flange
    rivet(25, Y_TOP + 52)      # I bottom flange
    rivet(44, Y_TOP + 46)      # R stem
    rivet(44, Y_TOP + 52)      # R stem
    rivet(147, Y_TOP + 52)     # N left stem
    rivet(174, Y_TOP + 5)      # N right stem
    px.update(rivets)

    # ---- tiny cyan sparkle on the top-right tip of the W ----
    px.update(sparkle(246, 4, core="#ffffff", mid="#c8fffa", edge="#4ee6d3"))
    px.update(sparkle(253, 3, core="#e8fffb", mid="#4ee6d3", edge="#2fbdb8", small=True))

    # ---- underlined riveted energy-rail with a cyan wave pulse ----
    px.update(make_rail())

    return px


def pixels_to_image(px, w, h):
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    p = img.load()
    for (x, y), c in px.items():
        if 0 <= x < w and 0 <= y < h:
            p[x, y] = rgba(c)
    return img


def make_logo():
    px = build_wordmark()
    return pixels_to_image(px, LOGO_W, LOGO_H)


# ---------------------------------------------------------------------------
# emblem (64x64): gear + cyan reactor core, derived from the logo "O"
# ---------------------------------------------------------------------------
def plus_spark(px, cx, cy, core, edge):
    px[(cx, cy)] = core
    for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
        px[(cx + dx, cy + dy)] = edge


def make_emblem():
    n = 64
    cx = cy = 32.0
    r_in, r_ring, r_tooth = 14.0, 25.0, 29.5
    gear = gear_mask(cx, cy, r_in, r_ring, r_tooth, n_teeth=12, phase_deg=0.0,
                     bounds=(0, 0, n, n))
    outline = dilate(gear, OUTLINE_PX, diag=True)
    px = {p: INK for p in outline}
    px.update(shade_region(gear, BRASS, [(0, "top"), (14, "base"), (34, "mid"), (50, "shade")], 2))
    px.update(gear_core_colors(cx, cy, r_in))
    px.update(gear_studs(cx, cy, 11.4))
    # corner sparks: cyan at top-right / bottom-left, amber embers at top-left / bottom-right
    plus_spark(px, 53, 10, "#e8fffb", "#4ee6d3")
    plus_spark(px, 10, 53, "#e8fffb", "#4ee6d3")
    for (x, y, c) in ((9, 9, "#ffd470"), (10, 9, "#ffb246"), (9, 10, "#ffb246"), (10, 10, "#ff8a3d"),
                      (53, 53, "#ffd470"), (54, 53, "#ffb246"), (53, 54, "#ffb246"), (54, 54, "#ff8a3d")):
        if (x, y) not in outline and (x, y) not in gear:
            px[(x, y)] = c
    return pixels_to_image(px, n, n)


# ---------------------------------------------------------------------------
# preview / mockup helpers
# ---------------------------------------------------------------------------
def scaled(img, s):
    return img.resize((img.width * s, img.height * s), Image.NEAREST)


def get_font(size=14):
    try:
        return ImageFont.load_default(size=size)
    except Exception:
        return ImageFont.load_default()


# tiny 5x7 pixel font for the mock title screen
FONT5 = {
    "A": ["01110", "10001", "10001", "11111", "10001", "10001", "10001"],
    "C": ["01111", "10000", "10000", "10000", "10000", "10000", "01111"],
    "D": ["11110", "10001", "10001", "10001", "10001", "10001", "11110"],
    "E": ["11111", "10000", "10000", "11110", "10000", "10000", "11111"],
    "H": ["10001", "10001", "10001", "11111", "10001", "10001", "10001"],
    "I": ["11111", "00100", "00100", "00100", "00100", "00100", "11111"],
    "L": ["10000", "10000", "10000", "10000", "10000", "10000", "11111"],
    "M": ["10001", "11011", "10101", "10101", "10001", "10001", "10001"],
    "N": ["10001", "11001", "10101", "10101", "10011", "10001", "10001"],
    "O": ["01110", "10001", "10001", "10001", "10001", "10001", "01110"],
    "P": ["11110", "10001", "10001", "11110", "10000", "10000", "10000"],
    "Q": ["01110", "10001", "10001", "10001", "10101", "10010", "01101"],
    "R": ["11110", "10001", "10001", "11110", "10100", "10010", "10001"],
    "S": ["01111", "10000", "10000", "01110", "00001", "00001", "11110"],
    "T": ["11111", "00100", "00100", "00100", "00100", "00100", "00100"],
    "U": ["10001", "10001", "10001", "10001", "10001", "10001", "01110"],
    "V": ["10001", "10001", "10001", "10001", "10001", "01010", "00100"],
    "W": ["10001", "10001", "10001", "10101", "10101", "11011", "10001"],
    "Y": ["10001", "10001", "01010", "00100", "00100", "00100", "00100"],
    "0": ["01110", "10001", "10011", "10101", "11001", "10001", "01110"],
    "1": ["00100", "01100", "00100", "00100", "00100", "00100", "01110"],
    "2": ["01110", "10001", "00001", "00010", "00100", "01000", "11111"],
    "5": ["11111", "10000", "11110", "00001", "00001", "10001", "01110"],
    "7": ["11111", "00001", "00010", "00100", "01000", "01000", "01000"],
    "-": ["00000", "00000", "00000", "11111", "00000", "00000", "00000"],
    " ": ["00000", "00000", "00000", "00000", "00000", "00000", "00000"],
}


def text5_width(text, scale=1, tracking=1):
    return len(text) * (5 * scale + tracking) - tracking


def draw_text5(img, x, y, text, color, scale=1, tracking=1, shadow=None):
    px = img.load()
    col = rgba(color) if isinstance(color, str) else color
    sh = rgba(shadow) if isinstance(shadow, str) else shadow

    def put(ox, oy, c):
        if c is None:
            return
        for row_i, row in enumerate(FONT5[ch]):
            for col_i, bit in enumerate(row):
                if bit == "1":
                    for sy in range(scale):
                        for sx in range(scale):
                            px_x, px_y = ox + col_i * scale + sx, oy + row_i * scale + sy
                            if 0 <= px_x < img.width and 0 <= px_y < img.height:
                                px[px_x, px_y] = c

    for i, ch in enumerate(text):
        ox = x + i * (5 * scale + tracking)
        if sh is not None:
            put(ox + max(1, scale // 2), y + max(1, scale // 2), sh)
        put(ox, y, col)


def draw_text_centered(img, y, text, color, scale=1, tracking=1, shadow=None, cx=None):
    cx = img.width // 2 if cx is None else cx
    x = cx - text5_width(text, scale, tracking) // 2
    draw_text5(img, x, y, text, color, scale, tracking, shadow)
    return x


def vgrad(w, h, top, bottom, steps=8):
    """Hard-stepped vertical gradient swatch (no smooth interpolation)."""
    img = Image.new("RGBA", (w, h), (0, 0, 0, 255))
    px = img.load()
    t = rgba(top) if isinstance(top, str) else top
    b = rgba(bottom) if isinstance(bottom, str) else bottom
    for y in range(h):
        band = min(steps - 1, y * steps // h)
        f = band / max(1, steps - 1)
        c = tuple(int(round(t[k] + (b[k] - t[k]) * f)) for k in range(3)) + (255,)
        for x in range(w):
            px[x, y] = c
    return img


def load_sprite(name):
    return Image.open(os.path.join(ROOT, "assets", "sprites", name)).convert("RGBA")


def frame_of(name, frame, fw, fh):
    img = load_sprite(name)
    return img.crop((frame * fw, 0, (frame + 1) * fw, fh))


# ---------------------------------------------------------------------------
# contact sheet
# ---------------------------------------------------------------------------
def build_preview(logo, emblem):
    W, H = 1240, 850
    canvas = Image.new("RGBA", (W, H), rgba("#121119"))
    d = ImageDraw.Draw(canvas)
    f_title = get_font(20)
    f_small = get_font(12)
    f_tiny = get_font(11)

    d.text((24, 18), "IRONWAVE  /  PIXEL-ART LOGO  -  contact sheet", font=f_title, fill=rgba("#eef0fb"))
    d.text((24, 46), "wordmark 384x104 RGBA (alpha 0/255)  |  emblem 64x64 RGBA  |  nearest-neighbour enlargements",
           font=f_small, fill=rgba("#8a90ab"))

    def card(x, y, w, h, label, fill="#1a1826"):
        d.rounded_rectangle([x, y, x + w, y + h], radius=6, fill=rgba(fill), outline=rgba("#2b2e3f"), width=1)
        d.text((x + 12, y + 8), label, font=f_small, fill=rgba("#aab0c8"))

    # ---------------- left column ----------------
    x0 = 24
    lw = 812
    # (b) logo 2x nearest-neighbour
    yb = 84
    card(x0, yb, lw, 278, "(b) logo.png at 2x nearest-neighbour  (768 px wide on the 1280x720 window)  -  slate #1a1826")
    canvas.alpha_composite(scaled(logo, 2), (x0 + (lw - 768) // 2, yb + 42))

    # (a) logo 1x on dark slate swatch
    ya = 374
    card(x0, ya, lw, 128, "(a) logo.png at 1x  -  dark slate swatch #1a1826")
    canvas.alpha_composite(logo, (x0 + (lw - 384) // 2, ya + 34))

    # (c) logo 1x on menu-like stepped dark background
    yc = 514
    card(x0, yc, lw, 142, "(c) logo.png at 1x  -  menu-like background  #1d1b2b -> #34314a")
    sw_w, sw_h = lw - 24, 106
    sw = vgrad(sw_w, sw_h, "#1d1b2b", "#34314a", steps=7)
    canvas.alpha_composite(sw, (x0 + 12, yc + 28))
    canvas.alpha_composite(logo, (x0 + 12 + (sw_w - 384) // 2, yc + 28 + (sw_h - 104) // 2))

    # ---------------- right column ----------------
    xe = 860
    rw = 356
    # (d) emblem 3x
    ye = 84
    card(xe, ye, rw, 278, "(d) logo_emblem.png at 3x  (192x192)  -  slate #1a1826")
    canvas.alpha_composite(scaled(emblem, 3), (xe + (rw - 192) // 2, ye + 42))
    d.text((xe + 12, ye + 244), "64x64 gear + cyan reactor core (derived from the O)",
           font=f_tiny, fill=rgba("#7c839d"))

    # emblem 1x cards
    y1 = 374
    card(xe, y1, 172, 142, "emblem 1x  -  #1a1826")
    canvas.alpha_composite(emblem, (xe + (172 - 64) // 2, y1 + 44))
    card(xe + 184, y1, 172, 142, "emblem 1x  -  #2d2b3c")
    swap = vgrad(140, 106, "#252334", "#2f2d40", steps=5)
    canvas.alpha_composite(swap, (xe + 184 + 16, y1 + 28))
    canvas.alpha_composite(emblem, (xe + 184 + 16 + (140 - 64) // 2, y1 + 28 + (106 - 64) // 2))

    # palette card
    yp = 528
    card(xe, yp, rw, 128, "palette")
    chips = [("#14121c", "ink"), ("#f1eee2", "steel hi"), ("#c2c2d6", "steel"), ("#a7a9c4", "steel mid"),
             ("#7c3327", "rust"), ("#ffc65a", "brass"), ("#ffb246", "amber"), ("#ff963c", "orange"),
             ("#f2792b", "shade"), ("#4ee6d3", "cyan"), ("#ff4e5e", "red"), ("#9ff8ee", "cyan hi")]
    for i, (col, name) in enumerate(chips):
        cx = xe + 14 + (i % 4) * 84
        cy = yp + 36 + (i // 4) * 30
        d.rectangle([cx, cy, cx + 22, cy + 16], fill=rgba(col), outline=rgba("#3a3d52"))
        d.text((cx + 28, cy + 2), name, font=f_tiny, fill=rgba("#9aa0b8"))

    # ---------------- notes ----------------
    yn = 668
    card(x0, yn, 1192, 164, "design notes")
    notes = [
        "wordmark: custom chunky arcade letterforms, 58 px caps, 2 px ink outline (#14121c), 5 px rust extrusion (down-right)",
        "IRON = cool cream/steel bevel with rivets and diagonal sheen   |   WAVE = hot amber-to-orange bevel, cyan sparkle on the W",
        "O = 12-tooth brass gear with glowing cyan reactor core + 4 studs   |   underline = riveted energy rail with cyan wave pulse",
        "emblem (64x64) reuses the gear O for pause / save / launcher spots   |   alpha strictly 0 or 255, no AA / blur / soft gradients",
        "generated deterministically by tools/gen_logo.py  -  see docs/logo_mockup.png for the 1280x720 title-screen mockup",
    ]
    for i, line in enumerate(notes):
        d.text((x0 + 16, yn + 34 + i * 24), line, font=f_small, fill=rgba("#b4bad2"))
    return canvas


# ---------------------------------------------------------------------------
# mock 640x360 title screen
# ---------------------------------------------------------------------------
def build_mock_base(logo):
    """Returns a 640x360 RGBA mock title screen (logo at native 1x)."""
    W, H = 640, 360
    scr = Image.new("RGBA", (W, H), rgba("#1a1826"))

    # ---- background: real floor tiles, walls, pillars & sprites, dimmed ----
    bg = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    tiles = load_sprite("tiles.png")
    tv = [tiles.crop((i * 16, 0, i * 16 + 16, 16)) for i in range(4)]
    order = [0, 2, 1, 3, 2, 0, 3, 1, 1, 3, 0, 2, 3, 1, 2, 0, 0, 1, 2, 3]
    for ty in range(0, H // 16):
        for tx in range(0, W // 16):
            bg.paste(tv[order[(tx * 7 + ty * 13 + (tx * ty) % 5) % len(order)]], (tx * 16, ty * 16))

    def spr(name, fx, fy, frame=None, fw=None, fh=None):
        im = frame_of(name, frame, fw, fh) if frame is not None else load_sprite(name)
        bg.alpha_composite(im, (fx, fy))

    # arena pillars
    spr("pillar.png", 40, 214)
    spr("pillar.png", 568, 214)
    # player + enemies scattered around the arena (title screen diorama)
    spr("player.png", 124, 232, 0, 16, 16)
    spr("grunt.png", 70, 252, 0, 16, 16)
    spr("grunt.png", 168, 268, 1, 16, 16)
    spr("runner.png", 96, 286, 0, 16, 16)
    spr("runner.png", 190, 210, 1, 16, 16)
    spr("spitter.png", 60, 172, 1, 16, 16)
    spr("splitter.png", 184, 172, 0, 16, 16)
    spr("brute.png", 420, 244, 0, 24, 24)
    spr("grunt.png", 556, 268, 0, 16, 16)
    spr("runner.png", 470, 284, 1, 16, 16)
    spr("spitter.png", 500, 170, 0, 16, 16)
    spr("splitter.png", 594, 176, 1, 16, 16) if False else None
    spr("pickup_shotgun.png", 222, 258)
    spr("pickup_health.png", 396, 258)

    # walls around the arena border
    wall = load_sprite("wall.png")
    for tx in range(0, W // 16):
        bg.alpha_composite(wall, (tx * 16, 0))
        bg.alpha_composite(wall, (tx * 16, H - 16))
    for ty in range(1, H // 16 - 1):
        bg.alpha_composite(wall, (0, ty * 16))
        bg.alpha_composite(wall, (W - 16, ty * 16))

    # dim the diorama so the logo and menu stay readable
    dim = Image.new("RGBA", (W, H), (15, 14, 26, 142))
    bg.alpha_composite(dim)
    scr.alpha_composite(bg)

    # ---- HUD strip text ----
    draw_text5(scr, 26, 22, "HI 012500", "#c9c3a8", 1, 1, shadow="#14121c")
    w_txt = "WAVE 07"
    draw_text5(scr, W - 26 - text5_width(w_txt, 1, 1), 22, w_txt, "#ffbc4a", 1, 1, shadow="#14121c")

    # ---- logo at native 1x ----
    scr.alpha_composite(logo, ((W - logo.width) // 2, 10))

    # ---- subtitle with cyan diamonds ----
    sub = "ARENA SURVIVAL"
    sub_scale, sub_track = 2, 2
    sub_w = text5_width(sub, sub_scale, sub_track)
    sub_x = (W - sub_w) // 2
    sub_y = 118
    draw_text5(scr, sub_x, sub_y, sub, "#f5eedc", sub_scale, sub_track, shadow="#5a2526")
    for dx_sign, xx in ((-1, sub_x - 18), (1, sub_x + sub_w + 18)):
        px = scr.load()
        for (ox, oy, c) in ((0, -3, "#4ee6d3"), (-1, -2, "#4ee6d3"), (0, -2, "#c8fffa"), (1, -2, "#4ee6d3"),
                            (0, -1, "#c8fffa"), (-2, 0, "#4ee6d3"), (-1, 0, "#c8fffa"), (0, 0, "#ffffff"),
                            (1, 0, "#c8fffa"), (2, 0, "#4ee6d3"), (0, 1, "#c8fffa"), (0, 2, "#c8fffa"),
                            (0, 3, "#4ee6d3")):
            px[xx + ox, sub_y + 7 + oy - 1] = rgba(c)

    # ---- menu buttons ----
    def button(cx, cy, w, h, label, selected=False):
        px = scr.load()
        x0, y0, x1, y1 = cx - w // 2, cy - h // 2, cx + w // 2, cy + h // 2
        # ink outline
        for y in range(y0 - 2, y1 + 3):
            for x in range(x0 - 2, x1 + 3):
                px[x, y] = rgba("#14121c")
        if selected:
            fill, top, bot, edge = "#ffbc4a", "#ffe08a", "#e0872f", "#fff3c4"
            tcol, tshadow = "#14121c", None
        else:
            fill, top, bot, edge = "#2b2940", "#464369", "#1e1c2e", "#5a5788"
            tcol, tshadow = "#c9cce0", "#14121c"
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                c = fill
                if y == y0 or x == x0:
                    c = edge
                elif y == y0 + 1 or x == x0 + 1:
                    c = top
                elif y >= y1 - 2:
                    c = bot
                px[x, y] = rgba(c)
        # tiny corner rivets
        for (rx, ry) in ((x0 + 4, y0 + 4), (x1 - 4, y0 + 4), (x0 + 4, y1 - 4), (x1 - 4, y1 - 4)):
            px[rx, ry] = rgba("#14121c" if selected else "#5a5788")
        tw = text5_width(label, 1, 2)
        draw_text5(scr, cx - tw // 2, cy - 3, label, tcol, 1, 2, shadow=tshadow)
        if selected:
            # little amber arrow markers on both sides
            for side in (-1, 1):
                ax = cx + side * (w // 2 + 12)
                for i in range(4):
                    for j in range(-3 + i, 4 - i):
                        px[ax + side * i, cy + j] = rgba("#ffbc4a")

    button(320, 166, 136, 21, "START RUN", selected=True)
    button(320, 194, 136, 21, "ARMORY", selected=False)
    button(320, 222, 136, 21, "QUIT", selected=False)

    # ---- footer prompt ----
    foot = "PRESS ENTER TO DEPLOY"
    draw_text_centered(scr, 313, foot, "#ffbc4a", 1, 2, shadow="#14121c")

    # thin ink line above footer to separate from arena
    return scr


def build_mockup(logo):
    scr = build_mock_base(logo)
    big = scaled(scr, 2)
    return scr, big


def main():
    os.makedirs(os.path.dirname(LOGO_PATH), exist_ok=True)
    os.makedirs(os.path.dirname(PREVIEW_PATH), exist_ok=True)
    logo = make_logo()
    logo.save(LOGO_PATH)
    emblem = make_emblem()
    emblem.save(EMBLEM_PATH)
    preview = build_preview(logo, emblem)
    preview.save(PREVIEW_PATH)
    scr, big = build_mockup(logo)
    big.save(MOCKUP_PATH)
    print("logo:   ", LOGO_PATH, logo.size, logo.mode)
    print("emblem: ", EMBLEM_PATH, emblem.size, emblem.mode)
    print("preview:", PREVIEW_PATH, preview.size, preview.mode)
    print("mockup: ", MOCKUP_PATH, big.size, big.mode)


if __name__ == "__main__":
    main()
