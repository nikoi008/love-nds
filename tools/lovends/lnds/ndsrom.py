"""NDS ROM reading and writing (no ndstool needed).

The packager takes a ROM built once by BlocksDS (the love-nds runtime) as a
template, keeps its header, ARM9/ARM7 binaries and DSi (TWL) sections, and
writes a new NitroFS (FNT/FAT + files) and banner. The layout and every
checksum match what BlocksDS' ndstool produces; tests/test_ndsrom.py checks
this by rebuilding an ndstool ROM byte for byte.

Hashes regenerated (GBATEK, verified against ndstool output):
  0x15E  header CRC16 over 0x000..0x15D
  0x300  HMAC-SHA1 of the ARM9 binary       0x314  ... of the ARM7 binary
  0x33C  HMAC-SHA1 of the banner            0x350  ... of the ARM9i binary
  0x364  HMAC-SHA1 of the ARM7i binary
  0xF80  pseudo RSA block: 00 01 FF.. 00 + SHA1(header[0:0xE00])
and the "NitroFS!" signature that ndstool writes right after the FAT.
"""

import hashlib
import hmac
import struct

# HMAC key used by ndstool (from the DSi firmware's "whitelist" hashing).
HMAC_KEY = bytes.fromhex(
    "2106C0DEBA98CE3FA692E39D46F2ED0176E3CC08562363FACAD4ECDF9A627834"
    "8F6D633CFE22CA9220889723D2CFAEC232678DFECA836498ACFD3E3787465824")

ALIGN = 0x200
UNIT_DS = 0x00
UNIT_HYBRID = 0x02         # header 0x012: runs on DS and DSi (what BlocksDS builds)
UNIT_DSI_ONLY = 0x03       # DSi exclusive
TWL_ALIGN = 0x400      # ndstool puts the DSi binaries on 1 KB boundaries (checked with
                       # ndstool 1.21.1 at nine different ROM sizes)
BANNER_SIZE_V103 = 0x23C0
NITROFS_MAGIC = b"NitroFS!"


def crc16(data, crc=0xFFFF):
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0xA001 if crc & 1 else crc >> 1
    return crc


def _align(n, a=ALIGN):
    return (n + a - 1) & ~(a - 1)


def _u32(d, o):
    return struct.unpack_from("<I", d, o)[0]


def _hmac(data):
    return hmac.new(HMAC_KEY, data, hashlib.sha1).digest()


class RomError(Exception):
    pass


class Rom:
    """Parsed ROM: header bytes, binaries, banner and NitroFS files."""

    def __init__(self):
        self.header = bytearray(0x4000)
        self.arm9 = self.arm7 = b""
        self.arm9i = self.arm7i = b""
        self.banner = b""
        self.files = {}         # path -> bytes ("dir/name")
        self.order = []         # file paths in FAT order

    @classmethod
    def parse(cls, data):
        r = cls()
        if len(data) < 0x200:
            raise RomError("file too small to be an NDS ROM")
        hsize = _u32(data, 0x84)
        if hsize not in (0x200, 0x4000):
            raise RomError("unexpected header size 0x%x" % hsize)
        r.header = bytearray(data[:0x4000]) if hsize == 0x4000 else bytearray(data[:0x200]) + bytearray(0x3E00)
        if _u32(data, 0x50) or _u32(data, 0x58):
            raise RomError("ROMs with overlays are not supported as templates")
        r.arm9 = data[_u32(data, 0x20):_u32(data, 0x20) + _u32(data, 0x2C)]
        r.arm7 = data[_u32(data, 0x30):_u32(data, 0x30) + _u32(data, 0x3C)]
        if r.twl:
            r.arm9i = data[_u32(data, 0x1C0):_u32(data, 0x1C0) + _u32(data, 0x1CC)]
            r.arm7i = data[_u32(data, 0x1D0):_u32(data, 0x1D0) + _u32(data, 0x1DC)]
        bo = _u32(data, 0x68)
        if bo:
            ver = struct.unpack_from("<H", data, bo)[0]
            size = {1: 0x840, 2: 0x940, 3: 0xA40, 0x103: BANNER_SIZE_V103}.get(ver, 0x840)
            r.banner = data[bo:bo + size]
        r.files, r.order = _read_fs(data, _u32(data, 0x40), _u32(data, 0x48), _u32(data, 0x4C))
        return r

    @property
    def unit_code(self):
        return self.header[0x12]

    @unit_code.setter
    def unit_code(self, value):
        self.header[0x12] = value

    @property
    def twl(self):
        return self.header[0x12] & 2 and _u32(self.header, 0x84) == 0x4000

    def build(self, files, banner):
        """New ROM bytes with `files` ({path: bytes}) and `banner`."""
        h = bytearray(self.header)
        out = bytearray(0x4000)

        def put(blob, align=ALIGN):
            off = _align(len(out), align)
            out.extend(b"\0" * (off - len(out)))
            out.extend(blob)
            return off

        a9 = put(self.arm9)
        a7 = put(self.arm7)
        fnt, order = _make_fnt(files)
        fnt_off = put(fnt)
        fat_off = _align(len(out))
        out.extend(b"\0" * (fat_off - len(out) + 8 * len(order)))
        # BlocksDS' ndstool marks the end of the FAT; libnds' NitroFS code
        # looks for this signature.
        out.extend(NITROFS_MAGIC)
        banner_off = put(banner)
        fat = bytearray()
        for p in order:
            start = put(files[p])
            fat += struct.pack("<II", start, start + len(files[p]))
        out[fat_off:fat_off + len(fat)] = fat
        ntr_end = len(out)

        struct.pack_into("<I", h, 0x20, a9)
        struct.pack_into("<I", h, 0x30, a7)
        struct.pack_into("<II", h, 0x40, fnt_off, len(fnt))
        struct.pack_into("<II", h, 0x48, fat_off, len(fat))
        struct.pack_into("<I", h, 0x68, banner_off)
        struct.pack_into("<I", h, 0x80, ntr_end)

        if self.twl:
            a9i = put(self.arm9i, TWL_ALIGN)
            a7i = put(self.arm7i, TWL_ALIGN)
            struct.pack_into("<I", h, 0x1C0, a9i)
            struct.pack_into("<I", h, 0x1D0, a7i)
            struct.pack_into("<I", h, 0x208, len(banner))
        end = _align(len(out))
        out.extend(b"\0" * (end - len(out)))
        if self.twl:
            struct.pack_into("<I", h, 0x210, end)

        cap = 0
        while (0x20000 << cap) < end:
            cap += 1
        h[0x14] = cap

        if self.twl:
            h[0x300:0x314] = _hmac(self.arm9)
            h[0x314:0x328] = _hmac(self.arm7)
            h[0x33C:0x350] = _hmac(banner)
            h[0x350:0x364] = _hmac(self.arm9i)
            h[0x364:0x378] = _hmac(self.arm7i)
        struct.pack_into("<H", h, 0x15E, crc16(h[:0x15E]))
        if self.twl:
            sig = b"\x00\x01" + b"\xFF" * 105 + b"\x00" + hashlib.sha1(bytes(h[:0xE00])).digest()
            h[0xF80:0x1000] = sig
        out[:0x4000] = h
        return bytes(out)


def _read_fs(data, fnt, fat, fat_size):
    files, order = {}, []
    if not fnt or not fat_size:
        return files, order
    ndirs = struct.unpack_from("<H", data, fnt + 6)[0]
    names = {}

    def walk(dir_id, prefix):
        sub, first, _ = struct.unpack_from("<IHH", data, fnt + (dir_id & 0xFFF) * 8)
        o, fid = fnt + sub, first
        while True:
            n = data[o]
            o += 1
            if n == 0:
                break
            name = data[o:o + (n & 0x7F)].decode("latin-1")
            o += n & 0x7F
            if n & 0x80:
                child = struct.unpack_from("<H", data, o)[0]
                o += 2
                walk(child, prefix + name + "/")
            else:
                names[fid] = prefix + name
                fid += 1

    if ndirs:
        walk(0xF000, "")
    for fid in range(fat_size // 8):
        s, e = struct.unpack_from("<II", data, fat + fid * 8)
        if fid in names:
            files[names[fid]] = data[s:e]
            order.append(names[fid])
    return files, order


def _make_fnt(files):
    """FNT for {path: bytes}. Files of a directory get consecutive IDs; the
    entries of a directory are sorted, files before subdirectories."""
    tree = {"": ([], [])}                   # dir -> (files, subdirs)
    for path in files:
        parts = path.split("/")
        for i in range(len(parts) - 1):
            parent, d = "/".join(parts[:i]), "/".join(parts[:i + 1])
            if d not in tree:
                tree[d] = ([], [])
                tree[parent][1].append(d)
        tree["/".join(parts[:-1])][0].append(parts[-1])
    for d in tree:
        if len(d.split("/")[-1].encode("latin-1")) > 127:
            raise RomError("directory name too long: %s" % d)

    # Directory IDs in breadth-first order (root = 0xF000).
    dirs = [""]
    i = 0
    while i < len(dirs):
        dirs.extend(sorted(tree[dirs[i]][1]))
        i += 1
    did = {d: 0xF000 + n for n, d in enumerate(dirs)}

    order = []
    first_id = {}
    for d in dirs:
        first_id[d] = len(order)
        for f in sorted(tree[d][0]):
            order.append((d + "/" + f) if d else f)

    subs = []
    for d in dirs:
        st = bytearray()
        for f in sorted(tree[d][0]):
            nb = f.encode("latin-1")
            if not 0 < len(nb) < 128:
                raise RomError("bad file name length: %s" % f)
            st += bytes([len(nb)]) + nb
        for sd in sorted(tree[d][1]):
            nb = sd.split("/")[-1].encode("latin-1")
            st += bytes([0x80 | len(nb)]) + nb + struct.pack("<H", did[sd])
        st += b"\0"
        subs.append(st)

    main = bytearray()
    off = 8 * len(dirs)
    for n, d in enumerate(dirs):
        parent = len(dirs) if n == 0 else did["/".join(d.split("/")[:-1])]
        main += struct.pack("<IHH", off, first_id[d], parent)
        off += len(subs[n])
    return bytes(main) + b"".join(subs), order


# --- banner -----------------------------------------------------------------------

def _icon_tiles(pixels):
    """32x32 palette indices (row-major) -> 4bpp 8x8-tiled bitmap (512 B)."""
    out = bytearray(512)
    for ty in range(4):
        for tx in range(4):
            for y in range(8):
                for x in range(0, 8, 2):
                    a = pixels[(ty * 8 + y) * 32 + tx * 8 + x]
                    b = pixels[(ty * 8 + y) * 32 + tx * 8 + x + 1]
                    out[(ty * 4 + tx) * 32 + y * 4 + x // 2] = (a & 15) | ((b & 15) << 4)
    return out


def make_banner(title_lines, icon_indices, icon_palette):
    """Version 0x103 banner (DS + DSi) with a static icon.

    title_lines: up to 3 strings (title, subtitle, author)
    icon_indices: 1024 palette indices (0 = transparent)
    icon_palette: 16 RGB555 colours
    """
    b = bytearray(BANNER_SIZE_V103)
    struct.pack_into("<H", b, 0, 0x0103)
    bitmap = _icon_tiles(icon_indices)
    pal = struct.pack("<16H", *icon_palette)
    b[0x20:0x220] = bitmap
    b[0x220:0x240] = pal
    title = "\n".join(t for t in title_lines if t)
    enc = title.encode("utf-16-le")[:0xFE]
    for lang in range(8):
        b[0x240 + lang * 0x100:0x240 + lang * 0x100 + len(enc)] = enc
    # DSi animated icon: frame 0 = the DS icon, shown permanently.
    b[0x1240:0x1440] = bitmap
    b[0x2240:0x2260] = pal
    struct.pack_into("<H", b, 0x2340, 0x0001)   # 1 frame, bitmap 0, palette 0
    for i, (s, e) in enumerate([(0x20, 0x840), (0x20, 0x940), (0x20, 0xA40), (0x1240, 0x23C0)]):
        struct.pack_into("<H", b, 2 + 2 * i, crc16(b[s:e]))
    return bytes(b)


def banner_title(banner):
    return banner[0x240:0x340].decode("utf-16-le").rstrip("\0")


def icon_from_image(img):
    """PIL image -> (1024 indices, 16-colour palette) for make_banner."""
    from PIL import Image
    from .dtex import pixels
    img = img.convert("RGBA").resize((32, 32), Image.LANCZOS)
    px = pixels(img)
    rgb = Image.new("RGB", (32, 32))
    rgb.putdata([(r, g, b) for r, g, b, a in px])
    q = rgb.quantize(colors=15, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    qpal = q.getpalette()[:45]
    idx = [0 if px[i][3] < 128 else v + 1 for i, v in enumerate(pixels(q))]
    pal = [0]
    for i in range(15):
        r, g, b = (qpal[3 * i:3 * i + 3] + [0, 0, 0])[:3]
        pal.append((r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10))
    return idx, pal
