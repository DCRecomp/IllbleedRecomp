# SPDX-License-Identifier: MIT
"""Draws app/res/illbleed.ico: a red drop on a dark rounded square.

The drawing is original and made of the shapes below; nothing comes from the game.
Usage: python tools/dev/make_icon.py [OUTPUT.ico]   (needs Pillow)
"""
import math
import pathlib
import sys

from PIL import Image, ImageDraw

SIZES = (16, 20, 24, 32, 48, 64, 128, 256)
SCALE = 8  # drawn larger and reduced, for smooth edges


def drop(cx, top, bottom, radius):
    """Outline of a drop: a point at the top, a circle at the bottom, tangent sides."""
    cy = bottom - radius
    angle = math.acos(radius / (cy - top))
    start, end = -math.pi / 2 + angle, 1.5 * math.pi - angle
    arc = [start + (end - start) * i / 96 for i in range(97)]
    return [(cx, top)] + [(cx + radius * math.cos(a), cy + radius * math.sin(a)) for a in arc]


def draw(size):
    n = size * SCALE
    picture = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    pen = ImageDraw.Draw(picture)
    pen.rounded_rectangle((n * 0.03, n * 0.03, n * 0.97, n * 0.97), n * 0.2, fill=(28, 26, 34, 255))
    pen.polygon(drop(n * 0.5, n * 0.12, n * 0.87, n * 0.255), fill=(206, 28, 40, 255))
    if size >= 32:  # the highlight only blurs the small sizes
        pen.arc((n * 0.33, n * 0.46, n * 0.67, n * 0.80), 100, 175, fill=(255, 150, 150, 255), width=round(n * 0.035))
    return picture.resize((size, size), Image.LANCZOS)


def main():
    out = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else pathlib.Path(__file__).parents[2] / "app/res/illbleed.ico"
    pictures = [draw(size) for size in SIZES]
    pictures[-1].save(out, format="ICO", sizes=[(s, s) for s in SIZES], append_images=pictures[:-1])
    print(out.name, out.stat().st_size, "bytes")


if __name__ == "__main__":
    main()
