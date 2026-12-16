#!/usr/bin/env python3
"""Generate the IRONWAVE window/desktop icon (pixel art, 64x64 -> 256x256 PNG)."""
import math
import os
from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "assets", "icon.png")

INK = (20, 18, 28, 255)
BG0 = (24, 22, 35, 255)
BG1 = (36, 33, 52, 255)
BORDER = (92, 86, 120, 255)
AMBER_D = (158, 100, 42, 255)
AMBER = (255, 188, 74, 255)
AMBER_L = (255, 222, 142, 255)
CREAM = (245, 238, 220, 255)
CYAN_D = (38, 132, 138, 255)
CYAN = (78, 230, 211, 255)
RED = (255, 78, 94, 255)


def rot(pt, ang, cx, cy):
    x, y = pt
    ca, sa = math.cos(ang), math.sin(ang)
    return (cx + x * ca - y * sa, cy + x * sa + y * ca)


def make():
    n = 64
    img = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)

    # rounded panel background with pixel-cut corners
    d.rectangle([4, 2, n - 5, n - 3], fill=BG0)
    d.rectangle([2, 4, n - 3, n - 5], fill=BG0)
    d.rectangle([4, 4, n - 5, n - 5], fill=BG1)
    # inner bevel + border
    d.rectangle([2, 4, n - 3, n - 5], outline=INK, width=1)
    d.rectangle([4, 2, n - 5, n - 3], outline=INK, width=1)
    d.rectangle([5, 4, n - 6, n - 5], outline=BORDER, width=1)
    d.rectangle([4, 5, n - 5, n - 6], outline=BORDER, width=1)
    # corner accents
    for (x, y) in [(5, 5), (n - 10, 5), (5, n - 10), (n - 10, n - 10)]:
        d.rectangle([x, y, x + 4, y], fill=AMBER)
    # inner panel
    d.rectangle([8, 8, n - 9, n - 9], fill=BG0)
    d.rectangle([9, 9, n - 10, n - 10], outline=(52, 48, 72, 255), width=1)

    cx, cy = n // 2, n // 2 + 1

    # outer gear: dark outline layer then amber layer
    def gear(radius, inner, teeth, tooth_h, tooth_w, fill, hole_fill=None, phase=0.0):
        pts = []
        for i in range(teeth):
            a0 = phase + i * 2 * math.pi / teeth
            step = 2 * math.pi / teeth
            for frac, r in [
                (0.00, radius),
                (0.14, radius),
                (0.20, radius + tooth_h),
                (0.38, radius + tooth_h),
                (0.44, radius),
                (0.56, radius),
            ]:
                ang = a0 + step * frac
                pts.append((cx + math.cos(ang) * r, cy + math.sin(ang) * r))
        d.polygon(pts, fill=fill)
        if hole_fill is not None:
            d.ellipse([cx - inner, cy - inner, cx + inner, cy + inner], fill=hole_fill)

    gear(23, 0, 12, 7, 0, INK, None, 0.0)
    gear(21.5, 0, 12, 5.5, 0, AMBER_D, None, 0.0)
    gear(20, 0, 12, 5.5, 0, AMBER, None, 0.0)
    d.ellipse([cx - 18, cy - 18, cx + 18, cy + 18], fill=BG0)
    # gear face shading ring
    d.ellipse([cx - 17, cy - 17, cx + 17, cy + 17], outline=AMBER_L, width=1)
    # cut-out ring / hub
    d.ellipse([cx - 12, cy - 12, cx + 12, cy + 12], fill=INK)
    d.ellipse([cx - 10, cy - 10, cx + 10, cy + 10], fill=(46, 42, 64, 255))
    for k in range(4):
        a = k * math.pi / 2 + math.pi / 4
        x = cx + math.cos(a) * 11
        y = cy + math.sin(a) * 11
        d.rectangle([round(x) - 1, round(y) - 1, round(x) + 1, round(y) + 1], fill=AMBER)

    # glowing cyan core
    d.ellipse([cx - 8, cy - 8, cx + 8, cy + 8], fill=INK)
    d.ellipse([cx - 7, cy - 7, cx + 7, cy + 7], fill=CYAN_D)
    d.ellipse([cx - 5, cy - 5, cx + 5, cy + 5], fill=CYAN)
    d.ellipse([cx - 3, cy - 3, cx + 3, cy + 3], fill=(185, 255, 246, 255))
    d.rectangle([round(cx) - 2, round(cy) - 2, round(cx) - 1, round(cy) - 1], fill=CREAM)

    # little wave sparks either side of the core
    d.rectangle([10, 30, 13, 31], fill=AMBER)
    d.rectangle([12, 28, 13, 33], fill=AMBER)
    d.rectangle([50, 30, 53, 31], fill=CYAN)
    d.rectangle([51, 28, 52, 33], fill=CYAN)
    d.rectangle([15, 17, 17, 17], fill=RED)
    d.rectangle([46, 46, 48, 46], fill=RED)

    # scanline / pixel texture subtle dots
    for (x, y) in [(12, 48), (18, 52), (44, 11), (50, 14), (48, 50), (16, 12)]:
        img.putpixel((x, y), (64, 58, 88, 255))

    big = img.resize((256, 256), Image.Resampling.NEAREST)
    big.save(OUT)
    print("wrote", OUT, big.size, big.mode)


if __name__ == "__main__":
    make()
