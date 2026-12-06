"""Regenerate the image fixtures of the API test suite (tests/api/gfx/).

    python tests/api/make_fixtures.py

Each image exercises one texture-format path of lovends (docs/07-formats.md).
"""

import os

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "gfx")


def save(img, name):
    os.makedirs(OUT, exist_ok=True)
    img.save(os.path.join(OUT, name))


def main():
    # 3 colours + transparent, 20x10 -> PAL4, padded to 32x16.
    img = Image.new("RGBA", (20, 10), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    d.rectangle([0, 0, 9, 9], fill=(255, 0, 0, 255))
    d.rectangle([10, 0, 19, 4], fill=(0, 255, 0, 255))
    d.rectangle([10, 5, 14, 9], fill=(0, 0, 255, 255))
    save(img, "pal4.png")

    # 12 opaque colours, exactly 32x32 (power of two: setWrap("repeat")).
    img = Image.new("RGBA", (32, 32))
    for y in range(32):
        for x in range(32):
            c = ((x // 8) * 4 + (y // 11)) % 12
            img.putpixel((x, y), (c * 21, 255 - c * 21, (c * 97) % 256, 255))
    save(img, "pal16.png")

    # 200 colours -> PAL256.
    img = Image.new("RGBA", (40, 40))
    for y in range(40):
        for x in range(40):
            i = (y // 4) * 20 + x // 2
            img.putpixel((x, y), ((i * 8) % 256, (i * 3) % 256, 255 - i, 255))
    save(img, "pal256.png")

    # A white circle with a smooth edge: few colours, smooth alpha -> A5I3.
    img = Image.new("RGBA", (24, 24), (255, 255, 255, 0))
    for y in range(24):
        for x in range(24):
            r = ((x - 11.5) ** 2 + (y - 11.5) ** 2) ** 0.5
            a = max(0.0, min(1.0, 11.0 - r))
            img.putpixel((x, y), (255, 255, 255, int(a * 255)))
    save(img, "soft.png")

    # A smooth gradient with many colours -> quantised PAL256 (no alpha).
    img = Image.new("RGB", (64, 48))
    for y in range(48):
        for x in range(64):
            img.putpixel((x, y), (x * 4, y * 5, 128 + (x - y)))
    save(img, "photo.png")

    # LÖVE-style image font: glyphs " AB" separated by magenta columns,
    # glyph widths 3, 5, 4, height 7.
    widths = [3, 5, 4]
    total = 1 + sum(w + 1 for w in widths)
    img = Image.new("RGBA", (total, 7), (255, 0, 255, 255))
    x = 1
    for i, w in enumerate(widths):
        for gx in range(w):
            for gy in range(7):
                if i == 0:
                    col = (0, 0, 0, 0)              # space: transparent
                else:
                    col = (255, 255, 255, 255) if (gx + gy) % 2 == 0 else (0, 0, 0, 0)
                img.putpixel((x + gx, gy), col)
        x += w + 1
    save(img, "imagefont.png")


if __name__ == "__main__":
    main()
