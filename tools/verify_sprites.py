#!/usr/bin/env python3
"""Verify IRONWAVE sprite dimensions/modes and print a quick summary."""
import os
import sys
from PIL import Image

SPEC = {
    "player.png": (32, 16), "grunt.png": (32, 16), "runner.png": (32, 16),
    "spitter.png": (32, 16), "splitter.png": (32, 16), "brute.png": (48, 24),
    "boss.png": (96, 48), "pickup_shotgun.png": (16, 16), "pickup_smg.png": (16, 16),
    "pickup_railgun.png": (16, 16), "pickup_cannon.png": (16, 16),
    "pickup_health.png": (16, 16), "tiles.png": (64, 16), "wall.png": (16, 16),
    "pillar.png": (32, 32),
}

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sprites = os.path.join(root, "assets", "sprites")
ok = True
for name, size in SPEC.items():
    path = os.path.join(sprites, name)
    if not os.path.exists(path):
        print("MISSING", path)
        ok = False
        continue
    im = Image.open(path)
    if im.size != size or im.mode != "RGBA":
        print("BAD", name, im.size, im.mode)
        ok = False
    else:
        print(f"OK   {name:20s} {im.size[0]}x{im.size[1]} RGBA")
print("sprites OK" if ok else "sprite verification FAILED")
sys.exit(0 if ok else 1)
