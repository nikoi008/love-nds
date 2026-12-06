"""Draw the example's pixel art (run once; the PNGs are committed)."""
import math
import os

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))


def save(img, name):
    img.save(os.path.join(HERE, "gfx", name))


# hero.png: 4 walk frames of 16x16 in one sheet (64x16), 6 colours + transparent.
SKIN, HAIR, SHIRT, PANTS, SHOE, EYE = (250, 200, 160), (90, 50, 20), (60, 120, 220), (40, 40, 70), (30, 20, 20), (20, 20, 20)
hero = Image.new("RGBA", (64, 16), (0, 0, 0, 0))
for f in range(4):
    ox = f * 16
    def px(x, y, c):
        hero.putpixel((ox + x, y), c + (255,))
    for x in range(5, 11):
        px(x, 1, HAIR)
        px(x, 2, HAIR)
    for y in range(3, 7):
        for x in range(5, 11):
            px(x, y, SKIN)
    px(6, 4, EYE)
    px(9, 4, EYE)
    for y in range(7, 11):
        for x in range(4, 12):
            px(x, y, SHIRT)
    swing = [0, 1, 0, -1][f]
    for y in range(11, 14):
        px(6 + (swing if y > 11 else 0), y, PANTS)
        px(9 - (swing if y > 11 else 0), y, PANTS)
    px(6 + swing, 14, SHOE)
    px(9 - swing, 14, SHOE)
    px(3, 8 + (f % 2), SKIN)
    px(12, 8 + ((f + 1) % 2), SKIN)
save(hero, "hero.png")

# coin.png: 8 spin frames of 12x12 (96x12), smooth alpha edge -> A3I5/A5I3.
coin = Image.new("RGBA", (96, 12), (0, 0, 0, 0))
for f in range(8):
    w = abs(math.cos(f * math.pi / 8)) * 5 + 0.6
    for y in range(12):
        for x in range(12):
            dx, dy = (x - 5.5) / w, (y - 5.5) / 5.5
            d = math.sqrt(dx * dx + dy * dy)
            a = max(0.0, min(1.0, (1.05 - d) * 4))
            if a > 0:
                shade = 1.0 - 0.35 * max(0.0, dx)
                coin.putpixel((f * 12 + x, y), (int(255 * shade), int(200 * shade), 40, int(a * 255)))
save(coin, "coin.png")

# tiles.png: 2 tiles of 16x16 (grass, brick), 32x16, opaque.
tiles = Image.new("RGBA", (32, 16))
for y in range(16):
    for x in range(16):
        g = 120 + ((x * 7 + y * 13) % 5) * 12
        tiles.putpixel((x, y), (40, g, 50, 255))
        mortar = y % 8 == 7 or (x + (8 if (y // 8) % 2 else 0)) % 16 == 15
        tiles.putpixel((16 + x, y), (110, 100, 95, 255) if mortar else (170, 70 + (x * y) % 20, 50, 255))
save(tiles, "tiles.png")
print("assets written")
