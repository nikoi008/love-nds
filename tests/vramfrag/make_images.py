#!/usr/bin/env python3
"""Generate the test images of tests/vramfrag (run once; the PNGs are kept).

    python tests/vramfrag/make_images.py

Every image looks different (hue, stripes, border), so a texture that points
at another texture's texels or palette after a compaction shows up on screen.
lovends picks the format from the colour count: <= 4 colours PAL4, <= 16
PAL16, more PAL256.
"""
import colorsys
import os

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "gfx")

# Phase 1 (texel memory): sizes and colour counts, cycled.
SIZES = [
    (128, 128, 64),     # PAL256, 16 KB
    (64, 64, 12),       # PAL16, 2 KB
    (32, 32, 4),        # PAL4, 256 B
    (128, 64, 40),      # PAL256, 8 KB
    (8, 8, 24),         # PAL256, 64 B
    (64, 64, 48),       # PAL256, 4 KB
    (16, 16, 3),        # PAL4, 64 B
]
VARIANTS = 3


def rgb(h, s, v):
    r, g, b = colorsys.hsv_to_rgb(h % 1.0, s, v)
    return (int(r * 255), int(g * 255), int(b * 255))


def make(w, h, ncolors, hue, stripes):
    """A border (colour 0), diagonal stripes and a gradient of the rest."""
    if ncolors <= 4:
        pal = [rgb(hue, 0.2, 1.0), rgb(hue, 1.0, 0.9), rgb(hue + 0.5, 1.0, 0.6),
               rgb(hue, 1.0, 0.3)][:ncolors]
    else:
        pal = [rgb(hue, 0.15, 1.0)] + [
            rgb(hue + 0.15 * i / ncolors, 1.0, 0.35 + 0.6 * i / ncolors)
            for i in range(ncolors - 1)]
    img = Image.new("RGB", (w, h))
    px = img.load()
    period = max(2, (w + h) // (2 * stripes))
    for y in range(h):
        for x in range(w):
            if x == 0 or y == 0 or x == w - 1 or y == h - 1:
                c = 0
            elif ((x + y) // period) % 2 == 0:
                c = 1 + (x * (len(pal) - 1)) // w if len(pal) > 2 else 1
                c = min(c, len(pal) - 1)
            else:
                c = len(pal) - 1 if len(pal) <= 4 else 1 + ((y * (len(pal) - 2)) // h)
            px[x, y] = pal[c]
    # Every colour must appear, so lovends keeps the colour count (format).
    for i, col in enumerate(pal):
        px[1 + i % max(1, w - 2), 1 + (i // max(1, w - 2)) % max(1, h - 2)] = col
    return img


def main():
    os.makedirs(OUT, exist_ok=True)
    n = 0
    for v in range(VARIANTS):
        for k, (w, h, nc) in enumerate(SIZES):
            hue = (n * 0.137) % 1.0
            make(w, h, nc, hue, 1 + (n % 4)).save(os.path.join(OUT, "a%02d.png" % n))
            n += 1
    # Phase 2 (palette memory): 8x8 images with 64 colours (a 128-byte
    # palette each, PAL256 palettes are not padded) and one 16x16 image with
    # 256 colours (a 512-byte palette).
    for v in range(16):
        img = Image.new("RGB", (8, 8))
        px = img.load()
        hue = v / 16.0
        for i in range(64):
            px[i % 8, i // 8] = rgb(hue + (i % 8) * 0.01, 0.4 + 0.6 * (i // 8) / 7,
                                    0.4 + 0.6 * (i % 8) / 7)
        img.save(os.path.join(OUT, "p%02d.png" % v))
    img = Image.new("RGB", (16, 16))
    px = img.load()
    for i in range(256):
        px[i % 16, i // 16] = rgb((i // 16) / 16.0, 1.0, 0.25 + 0.75 * (i % 16) / 15)
    img.save(os.path.join(OUT, "pal_big.png"))
    # Phase 1's large image: 256x256 PAL256 = 64 KB of texels.
    make(256, 256, 100, 0.6, 3).save(os.path.join(OUT, "big.png"))
    print("wrote", n + 18, "images to", OUT)


if __name__ == "__main__":
    main()
