"""DTEX textures: image -> DS texture data (docs/07-formats.md, section 7.2)."""

import struct

from PIL import Image

FMT_A3I5, FMT_PAL4, FMT_PAL16, FMT_PAL256, FMT_A5I3, FMT_DIRECT = 1, 2, 3, 4, 6, 7
BPP = {FMT_A3I5: 8, FMT_PAL4: 2, FMT_PAL16: 4, FMT_PAL256: 8, FMT_A5I3: 8, FMT_DIRECT: 16}
NAMES = {FMT_A3I5: "A3I5", FMT_PAL4: "PAL4", FMT_PAL16: "PAL16",
         FMT_PAL256: "PAL256", FMT_A5I3: "A5I3", FMT_DIRECT: "DIRECT"}
MAX_SIZE = 1024
HEADER = struct.Struct("<4sBBBBHHHHHHI")      # 24 bytes


class ConversionError(Exception):
    pass


def pixels(img):
    """Pixel values as a list (Pillow >= 12 deprecates Image.getdata)."""
    get = getattr(img, "get_flattened_data", None)
    return list(get() if get is not None else img.getdata())


def rgb555(r, g, b):
    return (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10)


def rgb555_to_rgb(c):
    r, g, b = c & 31, (c >> 5) & 31, (c >> 10) & 31
    return ((r << 3) | (r >> 2), (g << 3) | (g >> 2), (b << 3) | (b >> 2))


def pow2(n):
    p = 8
    while p < n:
        p *= 2
    return p


class Texture:
    """A converted texture: palette (RGB555 ints) and packed texels."""

    def __init__(self, fmt, tex_w, tex_h, img_w, img_h, palette, texels,
                 color0_transparent):
        self.fmt = fmt
        self.tex_w, self.tex_h = tex_w, tex_h
        self.img_w, self.img_h = img_w, img_h
        self.palette = list(palette)
        self.texels = bytes(texels)
        self.color0_transparent = color0_transparent
        assert len(self.texels) == tex_w * tex_h * BPP[fmt] // 8

    def vram_bytes(self):
        return len(self.texels) + 2 * len(self.palette)

    def to_bytes(self):
        out = bytearray(HEADER.pack(b"DTEX", 1, self.fmt,
                                    1 if self.color0_transparent else 0, 0,
                                    self.tex_w, self.tex_h, self.img_w,
                                    self.img_h, len(self.palette), 0,
                                    len(self.texels)))
        for c in self.palette:
            out += struct.pack("<H", c)
        while len(out) % 4:
            out += b"\0"
        out += self.texels
        return bytes(out)

    def describe(self):
        return "%s %dx%d (image %dx%d), %d colours, %d B VRAM" % (
            NAMES[self.fmt], self.tex_w, self.tex_h, self.img_w, self.img_h,
            len(self.palette), self.vram_bytes())


def parse(data):
    """Inverse of Texture.to_bytes (used by tests and tools)."""
    magic, ver, fmt, flags, _, tw, th, iw, ih, npal, _, nbytes = HEADER.unpack_from(data, 0)
    if magic != b"DTEX" or ver != 1:
        raise ValueError("not a DTEX v1 file")
    pal = list(struct.unpack_from("<%dH" % npal, data, HEADER.size))
    off = HEADER.size + 2 * npal
    off += (-off) % 4
    return Texture(fmt, tw, th, iw, ih, pal, data[off:off + nbytes], bool(flags & 1))


def _pack(indices, tex_w, tex_h, img_w, img_h, bpp, fill=0):
    """Pack per-pixel values (row-major over the image) into texel bytes."""
    out = bytearray(tex_w * tex_h * bpp // 8)
    per_byte = 8 // bpp if bpp < 8 else 1
    for y in range(tex_h):
        for x in range(tex_w):
            v = indices[y * img_w + x] if (x < img_w and y < img_h) else fill
            i = y * tex_w + x
            if bpp == 16:
                out[2 * i] = v & 0xFF
                out[2 * i + 1] = v >> 8
            elif bpp == 8:
                out[i] = v
            else:
                out[i // per_byte] |= (v & ((1 << bpp) - 1)) << ((i % per_byte) * bpp)
    return out


def _quantize(rgb_image, colors, dither):
    q = rgb_image.quantize(colors=colors, method=Image.Quantize.MEDIANCUT,
                           dither=Image.Dither.FLOYDSTEINBERG if dither else Image.Dither.NONE)
    pal = q.getpalette()[:3 * colors]
    return pixels(q), [tuple(pal[3 * i:3 * i + 3]) for i in range(len(pal) // 3)]


def convert(img, truecolor=False, alpha="auto", dither=True):
    """Convert a PIL image. alpha: "auto", "smooth" (force A3I5/A5I3) or
    "binary" (threshold to 1 bit). Returns (Texture, [notes])."""
    notes = []
    img = img.convert("RGBA")
    w, h = img.size
    if w > MAX_SIZE or h > MAX_SIZE:
        raise ConversionError("%dx%d is larger than the DS texture limit (%dx%d)"
                              % (w, h, MAX_SIZE, MAX_SIZE))
    if w == 0 or h == 0:
        raise ConversionError("empty image")
    tw, th = pow2(w), pow2(h)
    px = pixels(img)

    alphas = set(p[3] for p in px)
    smooth = any(0 < a < 255 for a in alphas)

    if smooth and alpha != "binary":
        visible = set(rgb555(r, g, b) for r, g, b, a in px if a > 0)
        if len(visible) <= 8:
            return _alpha_fmt(px, w, h, tw, th, FMT_A5I3, 8, 31, img, notes, False), notes
        if len(visible) <= 32 or alpha == "smooth":
            return _alpha_fmt(px, w, h, tw, th, FMT_A3I5, 32, 7, img, notes, dither), notes
        notes.append("smooth alpha with %d colours: alpha reduced to 1 bit "
                     "(set \"alpha\": \"smooth\" for A3I5 with 32 colours)" % len(visible))

    # 1-bit alpha path.
    opaque_px = [(r, g, b) if a >= 128 else None for r, g, b, a in px]
    has_transparent = any(p is None for p in opaque_px)
    colors = {}
    for p in opaque_px:
        if p is not None:
            colors.setdefault(rgb555(*p), None)
            if len(colors) > 256:
                break
    slots = 255 if has_transparent else 256

    if len(colors) > slots and truecolor:
        vals = [0 if p is None else (0x8000 | rgb555(*p)) for p in opaque_px]
        return Texture(FMT_DIRECT, tw, th, w, h, [], _pack(vals, tw, th, w, h, 16),
                       False), notes

    if len(colors) <= slots:
        palette = sorted(colors)
        index = {c: i + (1 if has_transparent else 0) for i, c in enumerate(palette)}
        idx = [0 if p is None else index[rgb555(*p)] for p in opaque_px]
        pal = ([0] if has_transparent else []) + palette
    else:
        notes.append("%s colours quantised to %d" % ("> 256" if len(colors) > 256 else len(colors), slots))
        rgb = Image.new("RGB", (w, h))
        rgb.putdata([p if p is not None else (0, 0, 0) for p in opaque_px])
        qidx, qpal = _quantize(rgb, slots, dither)
        off = 1 if has_transparent else 0
        idx = [0 if p is None else qidx[i] + off for i, p in enumerate(opaque_px)]
        pal = ([0] if has_transparent else []) + [rgb555(*c) for c in qpal]

    n = len(pal)
    if n <= 4:
        fmt, size = FMT_PAL4, 4
    elif n <= 16:
        fmt, size = FMT_PAL16, 16
    else:
        fmt, size = FMT_PAL256, 256
    pal = pal + [0] * (size - n) if fmt != FMT_PAL256 else pal
    return Texture(fmt, tw, th, w, h, pal, _pack(idx, tw, th, w, h, BPP[fmt]),
                   has_transparent), notes


def _alpha_fmt(px, w, h, tw, th, fmt, ncolors, amax, img, notes, dither):
    index_bits = 5 if fmt == FMT_A3I5 else 3
    visible = {}
    for r, g, b, a in px:
        if a > 0:
            visible.setdefault(rgb555(r, g, b), None)
    if len(visible) <= ncolors:
        pal = sorted(visible)
        index = {c: i for i, c in enumerate(pal)}
        idx = [index[rgb555(r, g, b)] if a > 0 else 0 for r, g, b, a in px]
    else:
        notes.append("%d colours quantised to %d for %s" % (len(visible), ncolors, NAMES[fmt]))
        rgb = Image.new("RGB", (w, h))
        rgb.putdata([(r, g, b) for r, g, b, a in px])
        idx, qpal = _quantize(rgb, ncolors, dither)
        pal = [rgb555(*c) for c in qpal]
    pal = pal + [0] * (ncolors - len(pal))
    vals = [((a * amax + 127) // 255) << index_bits | i for i, (r, g, b, a) in zip(idx, px)]
    return Texture(fmt, tw, th, w, h, pal, _pack(vals, tw, th, w, h, 8), False)


def to_image(tex):
    """Decode a Texture back to an RGBA PIL image of the image area."""
    out = []
    bpp = BPP[tex.fmt]
    for y in range(tex.img_h):
        for x in range(tex.img_w):
            i = y * tex.tex_w + x
            if bpp == 16:
                v = tex.texels[2 * i] | (tex.texels[2 * i + 1] << 8)
                out.append(rgb555_to_rgb(v & 0x7FFF) + ((255 if v & 0x8000 else 0),))
                continue
            if bpp == 8:
                b = tex.texels[i]
            else:
                per = 8 // bpp
                b = (tex.texels[i // per] >> ((i % per) * bpp)) & ((1 << bpp) - 1)
            a = 255
            if tex.fmt == FMT_A3I5:
                a = ((b >> 5) * 255 + 3) // 7
                b &= 31
            elif tex.fmt == FMT_A5I3:
                a = ((b >> 3) * 255 + 15) // 31
                b &= 7
            elif b == 0 and tex.color0_transparent:
                a = 0
            out.append(rgb555_to_rgb(tex.palette[b]) + (a,))
    img = Image.new("RGBA", (tex.img_w, tex.img_h))
    img.putdata(out)
    return img
