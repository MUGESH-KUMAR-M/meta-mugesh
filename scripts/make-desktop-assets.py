#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Generate the Weston desktop assets for mugesh-image-gui.

    python3 scripts/make-desktop-assets.py

Writes into edgemon/desktop/:
    wallpaper.png        1920x1080 dark gradient with soft colour glows
    icon-edgemon.png     32x32 launcher icon (sparkline on a blue tile)
    icon-terminal.png    32x32 launcher icon (prompt on a dark tile)

The PNGs are committed; this script documents how they were made.
Requires Pillow.
"""
import math
import os

from PIL import Image, ImageDraw, ImageFilter

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "edgemon", "desktop")


def lerp(a, b, t):
    return tuple(int(round(a[i] + (b[i] - a[i]) * t)) for i in range(3))


def wallpaper(path, w=1920, h=1080):
    top_left, bottom_right = (10, 14, 26), (18, 20, 38)
    img = Image.new("RGB", (w, h))
    px = img.load()
    for y in range(h):
        for x in range(w):
            px[x, y] = lerp(top_left, bottom_right, (x / w + y / h) / 2)

    glow = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    g = ImageDraw.Draw(glow)
    # palette blue and violet, kept dim so windows stay the focus
    g.ellipse((-200, 560, 900, 1500), fill=(37, 125, 224, 70))
    g.ellipse((1250, -350, 2250, 600), fill=(106, 76, 226, 60))
    g.ellipse((900, 650, 1500, 1200), fill=(0, 184, 148, 22))
    glow = glow.filter(ImageFilter.GaussianBlur(160))
    img = Image.alpha_composite(img.convert("RGBA"), glow)

    # faint grid, like a technical drawing
    grid = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(grid)
    for x in range(0, w, 64):
        d.line((x, 0, x, h), fill=(255, 255, 255, 6))
    for y in range(0, h, 64):
        d.line((0, y, w, y), fill=(255, 255, 255, 6))
    img = Image.alpha_composite(img, grid)
    img.convert("RGB").save(path, optimize=True)


def tile(size, top, bottom, scale=8):
    """Rounded square with a vertical gradient, drawn large and downsampled."""
    s = size * scale
    grad = Image.new("RGBA", (s, s))
    gd = ImageDraw.Draw(grad)
    for y in range(s):
        gd.line((0, y, s, y), fill=lerp(top, bottom, y / s) + (255,))
    mask = Image.new("L", (s, s), 0)
    ImageDraw.Draw(mask).rounded_rectangle((0, 0, s - 1, s - 1), radius=int(s * 0.24), fill=255)
    out = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    out.paste(grad, (0, 0), mask)
    return out, ImageDraw.Draw(out), s


def icon_edgemon(path, size=32):
    img, d, s = tile(size, (64, 150, 245), (27, 100, 190))
    pts = [0.62, 0.55, 0.66, 0.40, 0.48, 0.30, 0.42, 0.24]
    xs = [s * (0.18 + 0.64 * i / (len(pts) - 1)) for i in range(len(pts))]
    line = [(xs[i], s * pts[i]) for i in range(len(pts))]
    d.line(line, fill=(255, 255, 255, 255), width=int(s * 0.085), joint="curve")
    r = s * 0.07
    x, y = line[-1]
    d.ellipse((x - r, y - r, x + r, y + r), fill=(255, 255, 255, 255))
    img.resize((size, size), Image.LANCZOS).save(path)


def icon_terminal(path, size=32):
    img, d, s = tile(size, (52, 56, 66), (28, 30, 36))
    w = int(s * 0.085)
    d.line([(s * 0.24, s * 0.34), (s * 0.42, s * 0.50), (s * 0.24, s * 0.66)],
           fill=(239, 239, 239, 255), width=w, joint="curve")
    d.line([(s * 0.50, s * 0.68), (s * 0.76, s * 0.68)], fill=(239, 239, 239, 255), width=w)
    img.resize((size, size), Image.LANCZOS).save(path)


def main():
    os.makedirs(OUT, exist_ok=True)
    wallpaper(os.path.join(OUT, "wallpaper.png"))
    icon_edgemon(os.path.join(OUT, "icon-edgemon.png"))
    icon_terminal(os.path.join(OUT, "icon-terminal.png"))
    for f in sorted(os.listdir(OUT)):
        print(f, os.path.getsize(os.path.join(OUT, f)), "bytes")


if __name__ == "__main__":
    main()
