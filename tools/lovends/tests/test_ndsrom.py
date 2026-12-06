"""ROM writer tests. Run: python -m unittest discover -s tools/lovends/tests"""

import os
import struct
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
from lnds import ndsrom  # noqa: E402

# A ROM produced by BlocksDS' ndstool: the prebuilt runtime (runtime/ built
# with BlocksDS 1.21.1, with examples/hello in its NitroFS).
REFERENCE = os.path.join(os.path.dirname(__file__), "..", "runtime", "love-nds.nds")


@unittest.skipUnless(os.path.exists(REFERENCE), "no prebuilt runtime ROM")
class RebuildReference(unittest.TestCase):
    def setUp(self):
        with open(REFERENCE, "rb") as f:
            self.data = f.read()
        self.rom = ndsrom.Rom.parse(self.data)

    def test_parse(self):
        self.assertTrue(self.rom.twl)
        self.assertIn("main.lua", self.rom.files)
        self.assertEqual(len(self.rom.banner), ndsrom.BANNER_SIZE_V103)

    def test_rebuild_is_byte_identical_to_ndstool(self):
        out = self.rom.build(self.rom.files, self.rom.banner)
        self.assertEqual(len(out), len(self.data))
        if out != self.data:
            diff = [i for i in range(len(out)) if out[i] != self.data[i]]
            self.fail("%d bytes differ, first at 0x%x" % (len(diff), diff[0]))

    def test_new_files_and_banner(self):
        files = dict(self.rom.files)
        files["gfx/a.png.dtex"] = b"x" * 1000
        files["gfx/sub/b.txt"] = b"hello"
        files["main.lua"] = b"print('hi')"
        banner = ndsrom.make_banner(["My Game", "made with love-nds"], [0] * 1024, [0] * 16)
        out = self.rom.build(files, banner)
        back = ndsrom.Rom.parse(out)
        self.assertEqual(back.files, files)
        self.assertEqual(ndsrom.banner_title(back.banner), "My Game\nmade with love-nds")
        self.assertEqual(back.arm9, self.rom.arm9)
        self.assertEqual(back.arm9i, self.rom.arm9i)
        self.assertEqual(back.arm7i, self.rom.arm7i)
        h = out[:0x200]
        self.assertEqual(struct.unpack_from("<H", h, 0x15E)[0], ndsrom.crc16(h[:0x15E]))
        bo = struct.unpack_from("<I", out, 0x68)[0]
        self.assertEqual(out[0x33C:0x350], ndsrom._hmac(out[bo:bo + len(banner)]))
        self.assertEqual(out[0xFEC:0x1000], __import__("hashlib").sha1(out[:0xE00]).digest())


class BannerTests(unittest.TestCase):
    def test_banner_crcs(self):
        b = ndsrom.make_banner(["T", "S", "A"], list(range(16)) * 64, list(range(16)))
        for i, (s, e) in enumerate([(0x20, 0x840), (0x20, 0x940), (0x20, 0xA40), (0x1240, 0x23C0)]):
            self.assertEqual(struct.unpack_from("<H", b, 2 + 2 * i)[0], ndsrom.crc16(b[s:e]))

    def test_icon_tiling(self):
        idx = [0] * 1024
        idx[0] = 1          # (0, 0)
        idx[9] = 2          # (9, 0): tile 1, x 1
        b = ndsrom._icon_tiles(idx)
        self.assertEqual(b[0], 0x01)
        self.assertEqual(b[32], 0x20)


if __name__ == "__main__":
    unittest.main()
