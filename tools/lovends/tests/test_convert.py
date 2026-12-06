"""Texture and font converter tests."""

import os
import struct
import sys
import tempfile
import unittest

from PIL import Image

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
from lnds import dfnt, dtex, ndsrom, project  # noqa: E402
from lnds.dtex import pixels  # noqa: E402


def solid(w, h, colours, alpha=None):
    """Image whose pixel i has colours[i % len] (RGB) and alpha[i % len]."""
    img = Image.new("RGBA", (w, h))
    px = []
    for i in range(w * h):
        r, g, b = colours[i % len(colours)]
        a = 255 if alpha is None else alpha[i % len(alpha)]
        px.append((r, g, b, a))
    img.putdata(px)
    return img


def rgb555_round(c):
    return dtex.rgb555_to_rgb(dtex.rgb555(*c))


class TextureFormats(unittest.TestCase):
    def roundtrip(self, img, **kw):
        tex, notes = dtex.convert(img, **kw)
        back = dtex.parse(tex.to_bytes())
        self.assertEqual(back.fmt, tex.fmt)
        self.assertEqual(back.texels, tex.texels)
        self.assertEqual(back.palette, tex.palette)
        return tex, dtex.to_image(back), notes

    def test_pal4_with_transparency(self):
        cols = [(255, 0, 0), (0, 255, 0), (0, 0, 255), (0, 0, 0)]
        img = solid(5, 3, cols, alpha=[255, 255, 255, 0])
        tex, out, _ = self.roundtrip(img)
        self.assertEqual(tex.fmt, dtex.FMT_PAL4)
        self.assertTrue(tex.color0_transparent)
        self.assertEqual((tex.tex_w, tex.tex_h, tex.img_w, tex.img_h), (8, 8, 5, 3))
        for i, (p, q) in enumerate(zip(pixels(img), pixels(out))):
            if p[3] == 0:
                self.assertEqual(q[3], 0, "pixel %d transparent" % i)
            else:
                self.assertEqual(q[:3], rgb555_round(p[:3]), "pixel %d" % i)

    def test_pal16_and_pal256_thresholds(self):
        cols16 = [(i * 16, 0, 0) for i in range(16)]
        self.assertEqual(dtex.convert(solid(8, 8, cols16))[0].fmt, dtex.FMT_PAL16)
        # 16 colours + a transparent pixel no longer fit 16 entries.
        tex = dtex.convert(solid(17, 1, cols16 + [(0, 0, 0)], alpha=[255] * 16 + [0]))[0]
        self.assertEqual(tex.fmt, dtex.FMT_PAL256)
        # 15 colours + transparent fit.
        tex = dtex.convert(solid(16, 1, cols16[:15] + [(0, 0, 0)], alpha=[255] * 15 + [0]))[0]
        self.assertEqual(tex.fmt, dtex.FMT_PAL16)
        cols256 = [(i, 255 - i, i // 2) for i in range(0, 256, 1)]
        tex, out, notes = self.roundtrip(solid(16, 16, cols256))
        self.assertEqual(tex.fmt, dtex.FMT_PAL256)

    def test_colours_counted_after_rgb555(self):
        # 40 shades that collapse to 5 RGB555 values: no quantisation needed.
        cols = [(i, 0, 0) for i in range(40)]
        tex, _, notes = self.roundtrip(solid(8, 5, cols))
        self.assertEqual(tex.fmt, dtex.FMT_PAL16)
        self.assertEqual(notes, [])

    def test_quantise_or_truecolor(self):
        # 300 colours that stay distinct in RGB555.
        cols = [((x % 32) * 8, (x // 32) * 8, (x * 7) % 256) for x in range(300)]
        img = solid(20, 15, cols)
        tex, _, notes = self.roundtrip(img)
        self.assertEqual(tex.fmt, dtex.FMT_PAL256)
        self.assertTrue(any("quantised" in n for n in notes))
        tex, out, _ = self.roundtrip(img, truecolor=True)
        self.assertEqual(tex.fmt, dtex.FMT_DIRECT)
        self.assertEqual(out.getpixel((3, 2))[:3], rgb555_round(img.getpixel((3, 2))[:3]))

    def test_smooth_alpha_formats(self):
        img = solid(8, 8, [(255, 255, 255)], alpha=list(range(0, 256, 4)))
        tex, out, _ = self.roundtrip(img)
        self.assertEqual(tex.fmt, dtex.FMT_A5I3)
        for p, q in zip(pixels(img), pixels(out)):
            self.assertLessEqual(abs(p[3] - q[3]), 5)          # 5-bit alpha
        cols = [(i * 9, 0, 255 - i * 9) for i in range(20)]
        tex, out, _ = self.roundtrip(solid(8, 8, cols, alpha=[60, 200]))
        self.assertEqual(tex.fmt, dtex.FMT_A3I5)

    def test_binary_alpha_option(self):
        img = solid(8, 8, [(255, 255, 255)], alpha=[10, 250])
        tex, _, _ = self.roundtrip(img, alpha="binary")
        self.assertIn(tex.fmt, (dtex.FMT_PAL4, dtex.FMT_PAL16))

    def test_size_limits(self):
        with self.assertRaises(dtex.ConversionError):
            dtex.convert(Image.new("RGBA", (1025, 4)))
        tex, _ = dtex.convert(Image.new("RGBA", (1, 1), (1, 2, 3, 255)))
        self.assertEqual((tex.tex_w, tex.tex_h), (8, 8))

    def test_header_layout(self):
        tex, _ = dtex.convert(solid(20, 10, [(255, 0, 0), (0, 0, 255)]))
        data = tex.to_bytes()
        self.assertEqual(data[:4], b"DTEX")
        magic, ver, fmt, flags, _, tw, th, iw, ih, npal, _, nbytes = dtex.HEADER.unpack_from(data)
        self.assertEqual((ver, tw, th, iw, ih), (1, 32, 16, 20, 10))
        off = 24 + 2 * npal
        off += (-off) % 4
        self.assertEqual(len(data), off + nbytes)


class Fonts(unittest.TestCase):
    def test_default_font_atlas_is_consistent(self):
        data, info = dfnt.render_ttf(dfnt.DEFAULT_TTF, 12)
        head, glyphs, tex = dfnt.parse(data)
        self.assertEqual((head["height"], head["ascent"], head["descent"]), (14, 12, 3))
        cps = [g["cp"] for g in glyphs]
        self.assertEqual(cps, sorted(cps))
        self.assertIn(0xFFFD, cps)
        self.assertEqual(tex.fmt, dtex.FMT_A5I3)
        atlas = dtex.to_image(tex)
        boxes = []
        for g in glyphs:
            if g["w"]:
                self.assertLessEqual(g["x"] + g["w"], tex.img_w)
                self.assertLessEqual(g["y"] + g["h"], tex.img_h)
                region = atlas.crop((g["x"], g["y"], g["x"] + g["w"], g["y"] + g["h"]))
                self.assertIsNotNone(region.getbbox(), "glyph %r is empty" % chr(g["cp"]))
                boxes.append((g["x"], g["y"], g["x"] + g["w"], g["y"] + g["h"]))
        for i, a in enumerate(boxes):            # no overlapping glyphs
            for b in boxes[i + 1:]:
                self.assertFalse(a[0] < b[2] and b[0] < a[2] and a[1] < b[3] and b[1] < a[3])

    def test_builtin_font_file_is_current(self):
        path = os.path.join(os.path.dirname(__file__), "..", "..", "..", "runtime", "prelude", "font12.bin")
        data, _ = dfnt.render_ttf(dfnt.DEFAULT_TTF, 12)
        with open(path, "rb") as f:
            self.assertEqual(f.read(), data, "regenerate with: lovends.py default-font runtime/prelude/font12.bin")

    def test_missing_characters_are_left_out(self):
        data, info = dfnt.render_ttf(dfnt.DEFAULT_TTF, 12, dfnt.ASCII + "Ö中")
        cps = [g["cp"] for g in dfnt.parse(data)[1]]
        self.assertIn(ord("Ö"), cps)
        self.assertNotIn(ord("中"), cps)
        self.assertEqual(info["missing"], "中")

    def test_comments_do_not_count(self):
        src = ('-- a comment with Ö\nprint("keep é -- not a comment")\n'
               '--[==[ long Ü\ncomment ]==] x = [[long ß string]] -- ä\n'
               "y = 'it\\'s ñ'")
        out = project.strip_lua_comments(src)
        for ch in "éßñ":
            self.assertIn(ch, out)
        for ch in "ÖÜä":
            self.assertNotIn(ch, out)
        self.assertIn('print("keep é -- not a comment")', out)

    def test_charset_from_sources(self):
        cfg = project.Config()
        rep = project.Report()
        cs = project.font_charset(cfg, ['print("Größe → 5€")', "x = 'é'"], rep)
        for ch in "öß→€é":
            self.assertIn(ch, cs)
        self.assertTrue(cs.startswith(dfnt.ASCII))


class Packaging(unittest.TestCase):
    def test_stage_names_and_font_sizes(self):
        with tempfile.TemporaryDirectory() as d:
            with open(os.path.join(d, "main.lua"), "w") as f:
                f.write('local a = love.graphics.newFont(16)\n'
                        'local b = love.graphics.newFont("f/x.ttf", 20)\n')
            os.makedirs(os.path.join(d, "gfx"))
            os.makedirs(os.path.join(d, "f"))
            solid(4, 4, [(1, 2, 3)]).save(os.path.join(d, "gfx", "a.png"))
            with open(dfnt.DEFAULT_TTF, "rb") as src, open(os.path.join(d, "f", "x.ttf"), "wb") as dst:
                dst.write(src.read())
            files = project.stage(d)
            self.assertIn("gfx/a.png", files)
            self.assertIn("gfx/a.png.dtex", files)
            self.assertIn(".lovends/default@16.dfnt", files)
            self.assertIn("f/x.ttf@20.dfnt", files)
            self.assertNotIn("f/x.ttf", files, "TrueType files are not packaged")
            self.assertIn("main.lua", files)

    def test_default_icon_banner(self):
        idx, pal = ndsrom.icon_from_image(project.default_icon())
        self.assertEqual(len(idx), 1024)
        self.assertEqual(len(pal), 16)
        self.assertEqual(idx[0], 0, "corner is transparent")
        b = ndsrom.make_banner(["T"], idx, pal)
        self.assertEqual(len(b), ndsrom.BANNER_SIZE_V103)


if __name__ == "__main__":
    unittest.main()
