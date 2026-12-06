"""DFNT bitmap fonts: TrueType/OpenType -> glyph atlas (docs/07-formats.md, 7.3).

Metrics follow LÖVE's TrueTypeRasterizer (FreeType size metrics at
FT_Set_Pixel_Sizes(size)): height, ascent and descent are FreeType's
rounded pixel values, advances are hinted and rounded.
"""

import os
import struct

from PIL import Image, ImageDraw, ImageFont

from . import dtex

ASCII = "".join(chr(c) for c in range(32, 127))
LATIN1 = ASCII + "".join(chr(c) for c in range(160, 256))
HEADER = struct.Struct("<4sBBHhhhHII")         # 24 bytes
GLYPH = struct.Struct("<IHHBBbbhH")            # 16 bytes

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_TTF = os.path.join(HERE, "..", "fonts", "DejaVuSans.ttf")


class Glyph:
    def __init__(self, cp, img, ox, oy, advance):
        self.cp, self.img, self.ox, self.oy, self.advance = cp, img, ox, oy, advance
        self.x = self.y = 0


def _pack_atlas(glyphs):
    """Shelf packing; returns (width, height) and sets glyph.x/y."""
    items = sorted((g for g in glyphs if g.img is not None),
                   key=lambda g: (-g.img.size[1], -g.img.size[0], g.cp))
    best = None
    for width in (64, 128, 256, 512, 1024):
        x = y = shelf = 0
        placed = []
        ok = True
        for g in items:
            w, h = g.img.size
            if w + 1 > width:
                ok = False
                break
            if x + w + 1 > width:
                y += shelf + 1
                x = shelf = 0
            placed.append((g, x, y))
            x += w + 1
            shelf = max(shelf, h)
        if not ok:
            continue
        height = dtex.pow2(y + shelf)
        if height > 1024:
            continue
        if best is None or width * height < best[0] * best[1]:
            best = (width, height, placed)
    if best is None:
        raise dtex.ConversionError("glyphs do not fit in a 1024x1024 atlas")
    width, height, placed = best
    for g, x, y in placed:
        g.x, g.y = x, y
    return width, height


FALLBACK = "\uFFFD"          # drawn by the runtime for missing characters
_ABSENT = chr(0x10FFFD)      # private use; no font maps it -> .notdef


def _render(font, ch, mode):
    """(bbox, advance, bitmap or None) of one character."""
    x0, y0, x1, y1 = font.getbbox(ch, anchor="ls")
    advance = int(round(font.getlength(ch)))
    img = None
    if x1 > x0 and y1 > y0:
        img = Image.new("L", (x1 - x0, y1 - y0), 0)
        draw = ImageDraw.Draw(img)
        draw.fontmode = mode
        draw.text((-x0, -y0), ch, font=font, fill=255, anchor="ls")
        if img.getbbox() is None:
            img = None
    return (x0, y0, x1, y1), advance, img


def _same(a, b):
    return a[0] == b[0] and a[1] == b[1] and (
        (a[2] is None and b[2] is None) or
        (a[2] is not None and b[2] is not None and a[2].tobytes() == b[2].tobytes()))


def render_ttf(font_path, size, charset=ASCII, antialias=True):
    """Render a TrueType/OpenType font. Returns (dfnt bytes, info dict).

    Characters the font does not contain are left out (and listed in
    info["missing"]), so the runtime draws its fallback glyph for them, the
    font's U+FFFD or, failing that, the font's .notdef box."""
    font = ImageFont.truetype(font_path, size, layout_engine=ImageFont.Layout.BASIC)
    ascent, descent = font.font.ascent, font.font.descent
    height = font.font.height
    mode = "L" if antialias else "1"
    notdef = _render(font, _ABSENT, mode)
    glyphs = []
    missing = []
    for ch in sorted(set(charset) | {FALLBACK}, key=ord):
        cp = ord(ch)
        try:
            r = _render(font, ch, mode)
        except (OSError, ValueError):
            missing.append(ch)
            continue
        if cp >= 0x80 and _same(r, notdef) and ch != FALLBACK:
            missing.append(ch)
            continue
        (x0, y0, _, _), advance, img = r
        glyphs.append(Glyph(cp, img, x0, ascent + y0, advance))

    aw, ah = _pack_atlas(glyphs)
    canvas = Image.new("L", (aw, ah), 0)
    for g in glyphs:
        if g.img is not None:
            canvas.paste(g.img, (g.x, g.y))
    alpha = dtex.pixels(canvas)
    if antialias:
        # A5I3: white (palette index 0), 5-bit alpha.
        vals = [((a * 31 + 127) // 255) << 3 for a in alpha]
        tex = dtex.Texture(dtex.FMT_A5I3, aw, ah, aw, ah, [0x7FFF] + [0] * 7,
                           dtex._pack(vals, aw, ah, aw, ah, 8), False)
    else:
        vals = [1 if a >= 128 else 0 for a in alpha]
        tex = dtex.Texture(dtex.FMT_PAL4, aw, ah, aw, ah, [0, 0x7FFF, 0, 0],
                           dtex._pack(vals, aw, ah, aw, ah, 2), True)

    out = bytearray()
    atlas_offset = HEADER.size + GLYPH.size * len(glyphs)
    out += HEADER.pack(b"DFNT", 1, 1 if antialias else 0, len(glyphs), height,
                       ascent, descent, size, HEADER.size, atlas_offset)
    for g in glyphs:
        w, h = g.img.size if g.img is not None else (0, 0)
        out += GLYPH.pack(g.cp, g.x, g.y, w, h, max(-128, min(127, g.ox)),
                          max(-128, min(127, g.oy)), g.advance, 0)
    out += tex.to_bytes()
    info = {"size": size, "height": height, "ascent": ascent, "descent": descent,
            "glyphs": len(glyphs), "atlas": "%dx%d" % (aw, ah),
            "vram": tex.vram_bytes(), "missing": "".join(missing)}
    return bytes(out), info


def parse(data):
    """Parse a DFNT into (header dict, glyph list, Texture). For tests."""
    magic, ver, flags, n, height, ascent, descent, size, goff, aoff = HEADER.unpack_from(data, 0)
    if magic != b"DFNT" or ver != 1:
        raise ValueError("not a DFNT v1 file")
    glyphs = []
    for i in range(n):
        cp, x, y, w, h, ox, oy, adv, _ = GLYPH.unpack_from(data, goff + i * GLYPH.size)
        glyphs.append({"cp": cp, "x": x, "y": y, "w": w, "h": h, "ox": ox, "oy": oy,
                       "advance": adv})
    head = {"flags": flags, "height": height, "ascent": ascent, "descent": descent,
            "size": size}
    return head, glyphs, dtex.parse(data[aoff:])
