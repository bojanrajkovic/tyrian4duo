# /// script
# requires-python = ">=3.10"
# dependencies = ["pillow"]
# ///
"""Draws the app icons and the tvOS Top Shelf images as pixel art of a small
fighter over a starry sky.

The iOS icon is this scene on a 32x32 grid, enlarged to 1024x1024. The tvOS
icon is the same scene on a 5:3 grid, with the sky as the back layer and the
fighter as the front layer. When the icon has focus, tvOS moves the two
layers against each other. The tvOS Top Shelf images are the scene on a
wider grid.

After changing this script, run `uv run ios/make-icon.py`."""
import json
import random
import shutil
from pathlib import Path

from PIL import Image

IOS_ICON = Path(__file__).parent / "Assets.xcassets/AppIcon.appiconset/icon.png"
TV_ASSETS = Path(__file__).parent / "AssetsTV.xcassets"

HULL, SHADE, DARK = (206, 216, 234), (138, 152, 186), (70, 80, 112)
GLASS, TRIM = (84, 228, 255), (255, 150, 40)
FLAME = [(255, 244, 170), (255, 190, 60), (255, 110, 30), (190, 50, 30)]
BOLT = (120, 255, 120)

FIGHTER_GRID = 32


def sky(width, height, stars):
    """Returns an opaque night sky, darker at the top, with `stars` stars."""
    img = Image.new("RGB", (width, height))
    px = img.load()
    for y in range(height):
        t = y / (height - 1)
        for x in range(width):
            px[x, y] = (int(8 + 22 * t), int(10 + 14 * t), int(34 + 44 * t))

    rng = random.Random(2000)
    for _ in range(stars):
        x, y, b = rng.randrange(width), rng.randrange(height), rng.choice((90, 140, 220))
        px[x, y] = (b, b, min(255, b + 30))
    return img


def fighter():
    """Returns the fighter, its engine flame, and two shots on a transparent
    FIGHTER_GRID x FIGHTER_GRID picture."""
    img = Image.new("RGBA", (FIGHTER_GRID, FIGHTER_GRID))
    px = img.load()

    # The hull, as half-widths per row from the nose down. It's symmetric
    # about the line between columns 15 and 16.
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
    return img


def fighter_layer(width, height, scale):
    """Returns a transparent `width` x `height` picture with the fighter,
    enlarged `scale` times, in its center."""
    size = FIGHTER_GRID * scale
    layer = Image.new("RGBA", (width, height))
    layer.paste(fighter().resize((size, size), Image.NEAREST), ((width - size) // 2, (height - size) // 2))
    return layer


def scene(width, height, stars, scale):
    """Returns the sky with the fighter on it, as one opaque picture."""
    return Image.alpha_composite(sky(width, height, stars).convert("RGBA"), fighter_layer(width, height, scale)).convert("RGB")


def enlarge(img, factor):
    return img.resize((img.width * factor, img.height * factor), Image.NEAREST)


def write_json(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, indent=2) + "\n")
    print(path)


INFO = {"author": "xcode", "version": 1}


def write_image_set(folder, img, factors):
    """Enlarges `img` by factors[0] and writes it to the image set `folder`
    as the 1x image. If `factors` has a second entry, also writes a 2x image
    enlarged by factors[1]."""
    folder.mkdir(parents=True, exist_ok=True)
    images = []
    for factor, scale in zip(factors, ("1x", "2x")):
        name = f"{folder.stem.lower().replace(' ', '-')}@{scale}.png"
        enlarge(img, factor).save(folder / name)
        images.append({"filename": name, "idiom": "tv", "scale": scale})
    write_json(folder / "Contents.json", {"images": images, "info": INFO})


def write_image_stack(folder, layers, factors):
    """Writes the image stack `folder`. `layers` maps each layer's name to
    the layer's picture, front layer first."""
    for name, img in layers.items():
        layer = folder / f"{name}.imagestacklayer"
        write_json(layer / "Contents.json", {"info": INFO})
        write_image_set(layer / "Content.imageset", img, factors)
    write_json(folder / "Contents.json", {"layers": [{"filename": f"{name}.imagestacklayer"} for name in layers], "info": INFO})


enlarge(scene(FIGHTER_GRID, FIGHTER_GRID, stars=26, scale=1), 1024 // FIGHTER_GRID).save(IOS_ICON)
print(IOS_ICON)

# Each tvOS icon size is a whole multiple of an 80x48 grid, and both Top
# Shelf sizes are whole multiples of 10 pixels.
shutil.rmtree(TV_ASSETS, ignore_errors=True)
write_json(TV_ASSETS / "Contents.json", {"info": INFO})
brand = TV_ASSETS / "App Icon & Top Shelf Image.brandassets"
icon_layers = {"Front": fighter_layer(80, 48, scale=1), "Back": sky(80, 48, stars=70)}
write_image_stack(brand / "App Icon.imagestack", icon_layers, factors=(5, 10))  # 400x240
write_image_stack(brand / "App Icon - App Store.imagestack", icon_layers, factors=(16,))  # 1280x768
write_image_set(brand / "Top Shelf Image.imageset", scene(192, 72, stars=220, scale=2), factors=(10, 20))  # 1920x720
write_image_set(brand / "Top Shelf Image Wide.imageset", scene(232, 72, stars=260, scale=2), factors=(10, 20))  # 2320x720
write_json(brand / "Contents.json", {
    "assets": [
        {"filename": "App Icon - App Store.imagestack", "idiom": "tv", "role": "primary-app-icon", "size": "1280x768"},
        {"filename": "App Icon.imagestack", "idiom": "tv", "role": "primary-app-icon", "size": "400x240"},
        {"filename": "Top Shelf Image Wide.imageset", "idiom": "tv", "role": "top-shelf-image-wide", "size": "2320x720"},
        {"filename": "Top Shelf Image.imageset", "idiom": "tv", "role": "top-shelf-image", "size": "1920x720"},
    ],
    "info": INFO,
})
