"""Draw Pixel Forge's art and make its sounds (run once; the files are committed).

    python make_assets.py

Needs Pillow for the art, only the standard library for the sounds, and ffmpeg
for music/theme.wv (WavPack). Everything is original.

Art:  gfx/tiles.png   128x32  tiles, 8 per row (see TILE_* below)
      gfx/chars.png   128x32  characters and enemies
      gfx/bg.png      256x64  parallax hills
Sound: sfx/*.wav (22.05 kHz mono), music/theme.wv (chiptune loop)
"""
import array
import math
import os
import random
import shutil
import subprocess
import wave

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
rnd = random.Random(5)


def rgb(h):
    h = h.lstrip("#")
    return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4)) + (255,)


# ----------------------------------------------------------------------------- art

OUT = rgb("#1c1626")
GRASS_L, GRASS_D = rgb("#6cc24a"), rgb("#3f8f3c")
DIRT_L, DIRT_M, DIRT_D = rgb("#a0683c"), rgb("#7a4a2c"), rgb("#58341f")
BRICK_L, BRICK_M, MORTAR = rgb("#d4663f"), rgb("#b04a35"), rgb("#6a3430")
WOOD_L, WOOD_M, WOOD_D = rgb("#e0aa5a"), rgb("#b07a3c"), rgb("#7a4f28")
STEEL_L, STEEL_D = rgb("#d8dcec"), rgb("#7c86a4")
GOLD, GOLD_D, GOLD_L = rgb("#ffcf3a"), rgb("#e0901c"), rgb("#fff2a0")
RED, RED_D = rgb("#e4404c"), rgb("#9c2436")
BLUE, BLUE_L, BLUE_D = rgb("#4a82e6"), rgb("#8cc0ff"), rgb("#2a50a8")
ORANGE, ORANGE_D = rgb("#f29a3a"), rgb("#c45e22")
WHITE = rgb("#f6f6f6")
PURPLE, PURPLE_D, PURPLE_L = rgb("#8a56c8"), rgb("#58318c"), rgb("#b88af0")
GREEN_B, GREEN_BD = rgb("#58c878"), rgb("#2a8a4c")
GRAY, GRAY_D = rgb("#9aa0b4"), rgb("#5c6278")


class Sheet:
    def __init__(self, w, h):
        self.img = Image.new("RGBA", (w, h), (0, 0, 0, 0))

    def px(self, x, y, c):
        if 0 <= x < self.img.width and 0 <= y < self.img.height and c is not None:
            self.img.putpixel((x, y), c)

    def art(self, ox, oy, rows, legend):
        for y, row in enumerate(rows):
            for x, ch in enumerate(row):
                if ch != ".":
                    self.px(ox + x, oy + y, legend[ch])

    def rect(self, x0, y0, w, h, c):
        for y in range(y0, y0 + h):
            for x in range(x0, x0 + w):
                self.px(x, y, c)

    def disc(self, cx, cy, rx, ry, c):
        for y in range(int(cy - ry) - 1, int(cy + ry) + 2):
            for x in range(int(cx - rx) - 1, int(cx + rx) + 2):
                if ((x + 0.5 - cx) / rx) ** 2 + ((y + 0.5 - cy) / ry) ** 2 <= 1.0:
                    self.px(x, y, c)


def tile_xy(i):
    return (i % 8) * 16, (i // 8) * 16


# tile numbers (also used by the game's art.lua)
T_GRASS, T_DIRT, T_BRICK, T_PLATFORM, T_SPIKE, T_SPRING_UP, T_SPRING_DOWN, T_START = range(8)
T_COIN1, T_COIN2, T_GOAL1, T_GOAL2 = 8, 9, 10, 11


def make_tiles():
    s = Sheet(128, 32)

    def dirt(ox, oy, y0=0):
        for y in range(y0, 16):
            for x in range(16):
                r = rnd.random()
                c = DIRT_M
                if r < 0.10:
                    c = DIRT_D
                elif r < 0.22:
                    c = DIRT_L
                s.px(ox + x, oy + y, c)

    # grass on top of dirt
    ox, oy = tile_xy(T_GRASS)
    dirt(ox, oy, 4)
    for x in range(16):
        s.px(ox + x, oy + 0, GRASS_L)
        s.px(ox + x, oy + 1, GRASS_L if x % 5 else GRASS_D)
        s.px(ox + x, oy + 2, GRASS_D)
        s.px(ox + x, oy + 3, GRASS_D if x % 3 else DIRT_D)
    # plain dirt
    ox, oy = tile_xy(T_DIRT)
    dirt(ox, oy)
    # brick
    ox, oy = tile_xy(T_BRICK)
    s.rect(ox, oy, 16, 16, BRICK_M)
    for row in range(4):
        y = oy + row * 4
        s.rect(ox, y + 3, 16, 1, MORTAR)
        shift = 0 if row % 2 == 0 else 4
        for bx in range(-8, 16, 8):
            x = ox + bx + shift + 7
            if 0 <= x - ox < 16:
                s.rect(x, y, 1, 3, MORTAR)
        s.rect(ox, y, 16, 1, BRICK_L)
    # one-way wooden platform
    ox, oy = tile_xy(T_PLATFORM)
    s.rect(ox, oy, 16, 1, WOOD_L)
    s.rect(ox, oy + 1, 16, 2, WOOD_M)
    s.rect(ox, oy + 3, 16, 1, WOOD_D)
    for x in (2, 13):
        s.px(ox + x, oy + 1, WOOD_D)
    # spikes
    ox, oy = tile_xy(T_SPIKE)
    s.rect(ox, oy + 13, 16, 3, STEEL_D)
    for k in range(4):
        cx = ox + k * 4 + 1
        for h in range(9):
            w = (9 - h) // 3 + 1
            for dx in range(-(w - 1), w + 1):
                s.px(cx + dx, oy + 4 + h, STEEL_L if dx <= 0 else STEEL_D)
        s.px(cx, oy + 3, STEEL_L)
    # spring (two frames)
    for t, hgt in ((T_SPRING_UP, 11), (T_SPRING_DOWN, 6)):
        ox, oy = tile_xy(t)
        s.rect(ox + 1, oy + 14, 14, 2, GRAY_D)
        for y in range(oy + 14 - hgt + 2, oy + 14, 2):
            s.rect(ox + 4, y, 8, 1, GRAY)
            s.rect(ox + 5, y + 1, 6, 1, GRAY_D)
        s.rect(ox + 1, oy + 14 - hgt, 14, 3, RED)
        s.rect(ox + 1, oy + 14 - hgt, 14, 1, rgb("#ff7a84"))
    # start marker (editor only): a signpost with an arrow
    ox, oy = tile_xy(T_START)
    s.rect(ox + 7, oy + 6, 2, 10, WOOD_D)
    s.rect(ox + 2, oy + 2, 12, 6, WOOD_M)
    s.rect(ox + 2, oy + 2, 12, 1, WOOD_L)
    for k in range(4):
        s.px(ox + 5 + k, oy + 5, WHITE)
    s.px(ox + 9, oy + 4, WHITE)
    s.px(ox + 9, oy + 6, WHITE)
    s.px(ox + 10, oy + 5, WHITE)
    # coins (gears), two frames: face-on and edge-on
    for t, rx in ((T_COIN1, 5.5), (T_COIN2, 2.5)):
        ox, oy = tile_xy(t)
        s.disc(ox + 8, oy + 8, rx + 1, 6.5, GOLD_D)
        s.disc(ox + 8, oy + 8, rx, 5.5, GOLD)
        if rx > 4:
            s.disc(ox + 8, oy + 8, 1.8, 1.8, GOLD_D)
            s.px(ox + 6, oy + 5, GOLD_L)
            s.px(ox + 5, oy + 6, GOLD_L)
        else:
            s.rect(ox + 7, oy + 4, 1, 4, GOLD_L)
    # goal beacon, two frames of a waving flag
    for t, wave in ((T_GOAL1, 0), (T_GOAL2, 1)):
        ox, oy = tile_xy(t)
        s.rect(ox + 3, oy + 1, 2, 15, GRAY)
        s.rect(ox + 3, oy + 1, 1, 15, STEEL_L)
        s.disc(ox + 4, oy + 1.5, 2, 2, GOLD)
        for y in range(5):
            for x in range(9):
                yy = oy + 2 + y + (1 if (x // 3 + wave) % 2 else 0)
                s.px(ox + 5 + x, yy, RED if (x + y) % 4 < 2 else WHITE)
        s.rect(ox + 1, oy + 15, 6, 1, GRAY_D)
    s.img.save(os.path.join(HERE, "gfx", "tiles.png"))


# --- characters: 16x16 frames, 8 per row
CH_PLAYER_IDLE, CH_PLAYER_WALK1, CH_PLAYER_WALK2, CH_PLAYER_JUMP, CH_PLAYER_DEAD = range(5)
CH_CRAWL1, CH_CRAWL2, CH_CRAWL_FLAT = 5, 6, 7
CH_SPIKE1, CH_SPIKE2, CH_FLUT1, CH_FLUT2 = 8, 9, 10, 11

BOLT = {"K": OUT, "B": BLUE, "b": BLUE_L, "d": BLUE_D, "W": WHITE, "R": RED, "O": ORANGE, "o": ORANGE_D,
        "Y": GOLD, "X": OUT}


def bolt(legs, arms="down", dead=False):
    rows = [
        ".......R........",
        ".......K........",
        "....KKKKKKKK....",
        "...KBBBBBBBBK...",
        "...KBbbBBBBBK...",
        "...KBWKBBWKBK...",
        "...KBWKBBWKBK...",
        "...KdBBBBBBdK...",
        "....KKKKKKKK....",
        "....KOOOOOOK....",
        "...KKOoYYoOKK...",
        "...K.KOOOOK.K...",
        "....KOOOOOOK....",
    ]
    if dead:
        rows[5] = "...KBXWBBXWBK..."[:16]
        rows[5] = "...KBWXBBWXBK..."
        rows[6] = "...KBXWBBXWBK..."
    if arms == "up":
        rows[10] = "..KKKOoYYoOKKK.."
        rows[11] = "..K..KOOOOK..K.."
    return rows + legs


LEGS_IDLE = ["....KK....KK....", "...KKK....KKK...", "................"]
LEGS_W1 = ["....KK...KK.....", "...KKK..KKK.....", "................"]
LEGS_W2 = ["......KK..KK....", ".....KKK.KKK....", "................"]
LEGS_JUMP = ["....KK.KK.......", "....KK.KK.......", "................"]
LEGS_JUMP = [".....K....K.....", ".....KK..KK.....", "................"]

CRAWLER = {"K": OUT, "R": RED, "r": RED_D, "W": WHITE, "Y": GOLD, "o": ORANGE_D}


def crawler(step):
    rows = [
        "................",
        "................",
        "................",
        "................",
        "......KKKKKK....",
        "....KKRRRRRRKK..",
        "...KRRRRrRRRRRK.",
        "..KRRrRRRRrRRRRK",
        "..KRRRRRRRRRRRRK",
        "..KWKRRrRRRRWKRK",
        "..KRRRRRRRRRRRRK",
        "...KKKKKKKKKKKK.",
    ]
    if step == 0:
        rows += ["..KK.KK..KK.KK..", "..K..K....K..K..", "................", "................"]
    else:
        rows += [".KK..KK..KK..KK.", "......K....K....", "................", "................"]
    return rows


FLAT = ["................"] * 11 + [
    "..KKKKKKKKKKKK..",
    ".KRRrRRRRrRRRRK.",
    ".KWKRRRRRRRWKRK.",
    "..KKKKKKKKKKKK..",
    "................",
]

SPIKER = {"K": OUT, "S": STEEL_L, "s": STEEL_D, "G": GREEN_B, "g": GREEN_BD, "W": WHITE}


def spiker(step):
    rows = [
        "................",
        "......S..S......",
        "....S.S..S.S....",
        "...sS.SsSS.Ss...",
        "..SsSSsSSsSSsS..",
        ".KsSSSsSSSsSSsK.",
        ".KsSSSSSSSSSSsK.",
        "KsSSsSSSsSSsSSsK",
        "KsSSSSsSSSSSSsGK",
        "KsssssssssssGWKK",
        ".KKKKKKKKKKGGgK.",
    ]
    if step == 0:
        rows += ["...KGK..KGK.....", "..KGGK..KGGK....", "................", "................", "................"]
    else:
        rows += ["....KGK.KGK.....", "...KGGK.KGGK....", "................", "................", "................"]
    return rows


BAT = {"K": OUT, "P": PURPLE, "p": PURPLE_D, "L": PURPLE_L, "W": WHITE, "Y": GOLD}


def bat(flap):
    if flap == 0:
        rows = [
            "................",
            "................",
            "................",
            "KK............KK",
            "KPK..KK.KK..KPK.",
            "KPPKKPPKPPKKPPK.",
            "KPPPPPPPPPPPPPPK"[:16],
            ".KPPpPPLLPPpPPK.",
            "..KPPPWKKWPPPK..",
            "...KKPPPPPPKK...",
            "....K.KYYK.K....",
            ".....K.KK.K.....",
        ]
    else:
        rows = [
            "................",
            "................",
            "................",
            "................",
            "................",
            "................",
            "..KK........KK..",
            ".KPPKK.KK.KKPPK.",
            "KPPpPPKPPKPPpPPK",
            ".KKPPPWKKWPPPKK.",
            "...KKPPPPPPKK...",
            "....K.KYYK.K....",
        ]
    return rows + ["................"] * (16 - len(rows))


def make_chars():
    s = Sheet(128, 32)
    legend = {**BOLT}
    frames = {
        CH_PLAYER_IDLE: (bolt(LEGS_IDLE), legend),
        CH_PLAYER_WALK1: (bolt(LEGS_W1), legend),
        CH_PLAYER_WALK2: (bolt(LEGS_W2), legend),
        CH_PLAYER_JUMP: (bolt(LEGS_JUMP, arms="up"), legend),
        CH_PLAYER_DEAD: (bolt(LEGS_IDLE, arms="up", dead=True), legend),
        CH_CRAWL1: (crawler(0), CRAWLER),
        CH_CRAWL2: (crawler(1), CRAWLER),
        CH_CRAWL_FLAT: (FLAT, CRAWLER),
        CH_SPIKE1: (spiker(0), SPIKER),
        CH_SPIKE2: (spiker(1), SPIKER),
        CH_FLUT1: (bat(0), BAT),
        CH_FLUT2: (bat(1), BAT),
    }
    for i, (rows, lg) in frames.items():
        assert len(rows) == 16 and all(len(r) == 16 for r in rows), (i, len(rows), [len(r) for r in rows])
        s.art(*tile_xy(i), rows, lg)
    s.img.save(os.path.join(HERE, "gfx", "chars.png"))


def make_bg():
    s = Sheet(256, 64)
    far = rgb("#9fd0ee")
    mid = rgb("#7fbf9a")
    near = rgb("#5aa86e")
    cloud = rgb("#ffffff")
    for x in range(256):
        h = 22 + int(10 * math.sin(x / 256 * 2 * math.pi * 2) + 6 * math.sin(x / 256 * 2 * math.pi * 5))
        for y in range(64 - h, 64):
            s.px(x, y, far)
        h2 = 12 + int(8 * math.sin(x / 256 * 2 * math.pi * 3 + 1) + 4 * math.sin(x / 256 * 2 * math.pi * 7))
        for y in range(64 - h2, 64):
            s.px(x, y, mid)
        h3 = 4 + int(3 * math.sin(x / 256 * 2 * math.pi * 6 + 2))
        for y in range(64 - h3, 64):
            s.px(x, y, near)
    for cx, cy in ((30, 8), (140, 14), (210, 6)):
        s.disc(cx, cy, 9, 4, cloud)
        s.disc(cx + 8, cy + 1, 7, 3.5, cloud)
        s.disc(cx - 8, cy + 1, 6, 3, cloud)
    s.img.save(os.path.join(HERE, "gfx", "bg.png"))


# ----------------------------------------------------------------------------- sound

def write_wav(name, samples, rate=22050):
    path = os.path.join(HERE, "sfx", name)
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(samples.tobytes())


def clip(v):
    return max(-32768, min(32767, int(v)))


def tone(seq, rate=22050, vol=9000, shape="square", decay=1.2):
    """seq: list of (frequency_hz, seconds); frequency may slide: (f0, f1, seconds)."""
    out = array.array("h")
    ph = 0.0
    total = sum(item[-1] for item in seq)
    n_total = int(total * rate)
    pos = 0
    for item in seq:
        f0, f1, sec = (item[0], item[0], item[1]) if len(item) == 2 else item
        n = int(sec * rate)
        for i in range(n):
            f = f0 + (f1 - f0) * i / max(1, n)
            ph += f / rate
            p = ph % 1.0
            if shape == "square":
                v = 1.0 if p < 0.5 else -1.0
            elif shape == "pulse":
                v = 1.0 if p < 0.25 else -1.0
            elif shape == "tri":
                v = 4 * abs(p - 0.5) - 1
            else:
                v = math.sin(2 * math.pi * p)
            env = (1 - pos / n_total) ** decay
            out.append(clip(v * vol * env))
            pos += 1
    return out


def noise(sec, rate=22050, vol=8000, decay=2.0, lp=0.3):
    out = array.array("h")
    n = int(sec * rate)
    y = 0.0
    for i in range(n):
        y += lp * (rnd.uniform(-1, 1) - y)
        out.append(clip(y * vol * (1 - i / n) ** decay))
    return out


def mix(a, b):
    n = max(len(a), len(b))
    out = array.array("h")
    for i in range(n):
        out.append(clip((a[i] if i < len(a) else 0) + (b[i] if i < len(b) else 0)))
    return out


def make_sfx():
    os.makedirs(os.path.join(HERE, "sfx"), exist_ok=True)
    write_wav("jump.wav", tone([(260, 620, 0.16)], shape="pulse"))
    write_wav("coin.wav", tone([(1320, 0.06), (1760, 0.18)], vol=8000, decay=1.5))
    write_wav("stomp.wav", mix(tone([(220, 70, 0.14)], shape="tri", vol=12000), noise(0.08, vol=5000)))
    write_wav("hurt.wav", tone([(500, 120, 0.5)], shape="square", vol=9000, decay=1.0))
    write_wav("spring.wav", tone([(200, 900, 0.22)], shape="tri", vol=11000))
    seq = [(523, 0.09), (659, 0.09), (784, 0.09), (1047, 0.30)]
    write_wav("win.wav", tone(seq, vol=9000, decay=0.8))
    write_wav("place.wav", tone([(700, 0.04), (900, 0.05)], shape="pulse", vol=6000))
    write_wav("erase.wav", tone([(500, 300, 0.07)], shape="pulse", vol=6000))
    write_wav("click.wav", tone([(1000, 0.03)], shape="square", vol=5000))
    write_wav("save.wav", tone([(660, 0.07), (880, 0.07), (1320, 0.14)], vol=7000, decay=1.0))
    write_wav("error.wav", tone([(180, 0.12), (140, 0.2)], shape="square", vol=7000))


def make_music():
    """A cheerful 16-bar loop in C major, 140 bpm: lead, arpeggio, bass, drums."""
    rate = 16000
    bpm = 140
    beat = 60.0 / bpm
    bars = 16
    total = int(rate * beat * 4 * bars)
    chords = [(0, 4, 7), (9, 0, 4), (5, 9, 0), (7, 11, 2)] * 4     # C Am F G
    lead_notes = [12, 16, 19, 16, 14, 17, 21, 17, 12, 16, 19, 24, 23, 19, 16, 19]   # per 8th, repeated

    def hz(semi):
        return 261.63 * 2 ** (semi / 12.0)

    out = array.array("h")
    drum_rnd = random.Random(11)
    for i in range(total):
        t = i / rate
        bar = int(t / (beat * 4))
        chord = chords[bar % len(chords)]
        step8 = int(t / (beat / 2))
        frac8 = (t % (beat / 2)) / (beat / 2)
        step16 = int(t / (beat / 4))
        frac16 = (t % (beat / 4)) / (beat / 4)
        # arpeggio, 16th notes, pulse
        a = chord[step16 % 3] + 12
        pa = (t * hz(a)) % 1.0
        arp = (1.0 if pa < 0.25 else -1.0) * 2200 * (1 - frac16) ** 1.5
        # bass, triangle, eighth notes alternating root / fifth
        b = chord[0] - 12 + (7 if step8 % 2 else 0)
        pb = (t * hz(b)) % 1.0
        bass = (4 * abs(pb - 0.5) - 1) * 4800
        # lead melody in the second half of every 4 bars
        lead = 0.0
        if bar % 8 >= 4:
            n = lead_notes[(step8 + bar * 3) % len(lead_notes)] + chord[0] * 0
            pl = (t * hz(n)) % 1.0
            lead = (1.0 if pl < 0.5 else -1.0) * 2600 * (1 - frac8) ** 1.0
        # drums: kick on beats 1 and 3, hat on offbeats
        bt = t % beat
        kick = 0.0
        if int(t / beat) % 2 == 0:
            kick = math.sin(2 * math.pi * (50 + 100 * math.exp(-bt * 30)) * bt) * 6500 * math.exp(-bt * 16)
        hat = 0.0
        if step16 % 2 == 1:
            hat = drum_rnd.uniform(-1, 1) * 1800 * (1 - frac16) ** 3
        out.append(clip(arp + bass + lead + kick + hat))
    tmp = os.path.join(HERE, "music", "theme.src.wav")
    os.makedirs(os.path.dirname(tmp), exist_ok=True)
    with wave.open(tmp, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(out.tobytes())
    ff = shutil.which("ffmpeg")
    if ff:
        subprocess.run([ff, "-v", "error", "-y", "-i", tmp, "-c:a", "wavpack", "-compression_level", "0",
                        os.path.join(HERE, "music", "theme.wv")], check=True)
        os.remove(tmp)
        print("wrote music/theme.wv")
    else:
        print("ffmpeg not found: music/theme.src.wav left for lovends to convert")


if __name__ == "__main__":
    os.makedirs(os.path.join(HERE, "gfx"), exist_ok=True)
    make_tiles()
    make_chars()
    make_bg()
    make_sfx()
    make_music()
    print("done")
