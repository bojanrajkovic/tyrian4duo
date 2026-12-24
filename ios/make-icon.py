# /// script
# requires-python = ">=3.10"
# dependencies = ["pillow"]
# ///
"""Draws the app icon: a small fighter over a starfield, as 32x32 pixel art
enlarged to 1024x1024. Run with `uv run ios/make-icon.py` after changing it."""
import random
from pathlib import Path

from PIL import Image

GRID, SIZE = 32, 1024
OUT = Path(__file__).parent / "Assets.xcassets/AppIcon.appiconset/icon.png"

HULL, SHADE, DARK = (206, 216, 234), (138, 152, 186), (70, 80, 112)
GLASS, TRIM = (84, 228, 255), (255, 150, 40)
FLAME = [(255, 244, 170), (255, 190, 60), (255, 110, 30), (190, 50, 30)]
BOLT = (120, 255, 120)

img = Image.new("RGB", (GRID, GRID))
px = img.load()

# Night sky, darker at the top.
for y in range(GRID):
    t = y / (GRID - 1)
    for x in range(GRID):
        px[x, y] = (int(8 + 22 * t), int(10 + 14 * t), int(34 + 44 * t))

random.seed(2000)
for _ in range(26):
    x, y, b = random.randrange(GRID), random.randrange(GRID), random.choice((90, 140, 220))
    px[x, y] = (b, b, min(255, b + 30))

# The fighter, as half-widths per row from the nose down. It's symmetric about
# the line between columns 15 and 16.
half_widths = [0, 0, 1, 1, 1, 2, 2, 2, 3, 4, 6, 8, 10, 11, 11, 7, 3]
top = 7
for i, half in enumerate(half_widths):
    y = top + i
    for x in range(15 - half, 17 + half):
        edge = x in (15 - half, 16 + half)
        px[x, y] = DARK if edge and half > 1 else (HULL if x < 16 else SHADE)

for y in (12, 13, 14):  # canopy
    px[15, y] = GLASS
    px[16, y] = (40, 150, 200)
for y in (19, 20):  # wing tips
    for x in (5, 6, 25, 26):
        px[x, y] = TRIM

# Engine flame under the tail.
for i, color in enumerate(FLAME):
    half = max(0, 2 - i)
    for x in range(15 - half, 17 + half):
        px[x, top + len(half_widths) + i] = color

# Two shots ahead of the wings.
for x in (8, 23):
    for y in (4, 5, 6, 7):
        px[x, y] = BOLT

img.resize((SIZE, SIZE), Image.NEAREST).save(OUT)
print(OUT)
