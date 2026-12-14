#!/usr/bin/env python3
"""Cools the backdrop to a frosty grade. Reads assets/background_original.png, writes assets/background.png.
The cottage lights, the moon and the stars keep their warm glow."""
import os, colorsys, sys
import numpy as np
from PIL import Image
root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
im = np.asarray(Image.open(os.path.join(root, "assets", "background_original.png")).convert("RGB")).astype(float) / 255
H, W, _ = im.shape
out = im.copy()
AMOUNT = 0.7                                # 0 = the original warm dusk, 1 = fully frosty
U = [0, 60, 110, 140, 180, 220, 360]        # hue measured from 200 degrees
V = [-10, 14, 34, 50, 66, 76, 350]          # where it goes: purples to blue, pinks to periwinkle, peach to pale lilac
SAT = [1.0, 0.95, 0.78, 0.62, 0.5, 0.5, 1.0]
for y in range(H):
    for x in range(W):
        r, g, b = im[y, x]; h, s, v = colorsys.rgb_to_hsv(r, g, b); hd = h * 360
        warm_light = 15 <= hd <= 62 and s > 0.45 and v > 0.72
        keep = warm_light and ((60 <= x <= 96 and 88 <= y <= 106 and s > 0.5) or y < 26)       # cottage and lantern, moon and stars
        if keep: continue
        u = (hd - 200) % 360
        h2 = (200 + np.interp(u, U, V)) % 360; s2 = s * np.interp(u, U, SAT)
        v2 = min(1.0, v * 1.03 + 0.03)
        out[y, x] = AMOUNT * np.array(colorsys.hsv_to_rgb(h2 / 360, min(1, s2), v2)) + (1 - AMOUNT) * im[y, x]
Image.fromarray((out * 255).round().astype(np.uint8)).save(os.path.join(root, "assets", "background.png"))
print("graded")
