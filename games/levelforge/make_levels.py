"""Build the three levels that come with the game (run once; the files are committed).

    python make_levels.py

Levels are text files, 16 lines of 64 characters after a header line (see
level.lua for the characters). They are generated so that every line has the
right length, then they can be edited by hand or in the game's editor.
"""
import os

HERE = os.path.dirname(os.path.abspath(__file__))
W, H = 64, 16
GROUND = 13                      # first ground row


class L:
    def __init__(self):
        self.g = [["."] * W for _ in range(H)]

    def put(self, x, y, c):
        if 0 <= x < W and 0 <= y < H:
            self.g[y][x] = c

    def rect(self, x0, y0, x1, y1, c):
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                self.put(x, y, c)

    def ground(self, x0, x1, top=GROUND):
        self.rect(x0, top, x1, H - 1, "#")

    def coins(self, xs, y):
        for x in xs:
            self.put(x, y, "o")

    def arc(self, x0, x1, y_base, height):
        n = x1 - x0 + 1
        for i in range(n):
            t = i / max(1, n - 1)
            self.put(x0 + i, y_base - round(4 * height * t * (1 - t)), "o")

    def save(self, name):
        path = os.path.join(HERE, "levels", name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", newline="\n") as f:
            f.write("PIXELFORGE 1\n")
            for row in self.g:
                f.write("".join(row) + "\n")
        print("wrote", name)


# --- 1. Green Hills: easy, to learn the controls ---------------------------------------------
a = L()
a.ground(0, 19)
a.ground(23, 39)
a.ground(43, 63)
a.put(3, 12, "P")
a.rect(9, 12, 9, 12, "B")                     # a step
a.rect(14, 11, 15, 12, "B")
a.coins([14, 15], 10)
a.arc(19, 23, 11, 3)                          # coins over the first gap
a.put(28, 12, "c")
a.put(33, 12, "o")
a.rect(32, 9, 35, 9, "=")                     # a floating platform
a.coins([32, 33, 34, 35], 8)
a.rect(36, 12, 36, 12, "^")                   # a short row of spikes
a.rect(37, 12, 37, 12, "^")
a.arc(37, 44, 11, 4)
a.put(48, 12, "c")
a.rect(53, 12, 53, 12, "S")                   # a spring to a high shelf
a.rect(55, 7, 58, 7, "=")
a.coins([55, 56, 57, 58], 6)
a.put(61, 12, "G")
a.save("demo1.lvl")

# --- 2. Spike Valley: more enemies and gaps -----------------------------------------------------
b = L()
b.ground(0, 11)
b.ground(15, 26)
b.ground(31, 45)
b.ground(49, 63)
b.put(2, 12, "P")
b.arc(11, 15, 11, 3)
b.put(8, 12, "c")
b.rect(18, 12, 19, 12, "^")
b.rect(17, 10, 20, 10, "=")
b.coins([17, 18, 19, 20], 9)
b.put(23, 12, "k")
b.arc(26, 31, 11, 3)
b.rect(33, 12, 33, 12, "B")
b.rect(34, 11, 34, 12, "B")
b.rect(35, 10, 35, 12, "B")
b.put(40, 12, "c")
b.put(42, 8, "f")
b.coins([38, 39, 40, 41], 10)
b.arc(45, 49, 11, 3)
b.rect(52, 12, 52, 12, "S")
b.rect(54, 6, 57, 6, "=")
b.coins([54, 55, 56, 57], 5)
b.put(57, 12, "k")
b.put(60, 12, "G")
b.save("demo2.lvl")

# --- 3. Sky Garden: platforms over a pit ---------------------------------------------------------
c = L()
c.ground(0, 7)
c.ground(56, 63)
c.put(2, 12, "P")
c.put(5, 12, "c")
for i, (x, y) in enumerate([(10, 11), (14, 10), (18, 9), (23, 9), (28, 10), (33, 11), (38, 10), (43, 9), (48, 10), (52, 11)]):
    c.rect(x, y, x + 2, y, "=")
    c.put(x + 1, y - 1, "o")
c.put(20, 6, "f")
c.put(31, 7, "f")
c.put(45, 5, "f")
c.rect(23, 8, 25, 8, "B")
c.rect(0, 15, 63, 15, "#")
c.rect(8, 15, 55, 15, "^")                    # the pit is full of spikes
c.rect(8, 14, 55, 14, ".")
c.put(60, 12, "G")
c.rect(58, 12, 58, 12, "S")
c.save("demo3.lvl")
