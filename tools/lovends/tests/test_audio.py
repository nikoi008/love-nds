"""Audio converter tests (lnds/audio.py and its use by project.stage)."""

import array
import math
import os
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
from lnds import audio, project  # noqa: E402

HAVE_FFMPEG = audio.find_ffmpeg() is not None


def tone(seconds, rate, channels=1, freq=440.0, amp=8000):
    n = int(seconds * rate)
    out = array.array("h")
    for i in range(n):
        v = int(amp * math.sin(2 * math.pi * freq * i / rate))
        for c in range(channels):
            out.append(v if c == 0 else v // 2)
    return out


def wav_bytes(samples, rate, channels, bits=16):
    if bits == 16:
        body = samples.tobytes()
    else:
        body = bytes(max(0, min(255, (v >> 8) + 128)) for v in samples)
    hdr = b"RIFF" + struct.pack("<I", 36 + len(body)) + b"WAVE"
    hdr += b"fmt " + struct.pack("<IHHIIHH", 16, 1, channels, rate,
                                 rate * channels * bits // 8, channels * bits // 8, bits)
    return hdr + b"data" + struct.pack("<I", len(body)) + body


class WavTests(unittest.TestCase):
    def test_parse_roundtrip_16(self):
        s = tone(0.1, 22050, 2)
        p = audio.parse_wav(wav_bytes(s, 22050, 2))
        self.assertEqual((p.channels, p.rate, p.frames), (2, 22050, len(s) // 2))
        self.assertEqual(list(p.samples), list(s))

    def test_parse_8_bit_and_24_bit(self):
        s = tone(0.05, 8000)
        p = audio.parse_wav(wav_bytes(s, 8000, 1, bits=8))
        self.assertEqual(len(p.samples), len(s))
        self.assertLess(max(abs(a - b) for a, b in zip(p.samples, s)), 256)
        body = b"".join(struct.pack("<i", v << 8)[0:3] for v in s)
        wav = (b"RIFF" + struct.pack("<I", 36 + len(body)) + b"WAVE" + b"fmt " +
               struct.pack("<IHHIIHH", 16, 1, 1, 8000, 24000, 3, 24) + b"data" +
               struct.pack("<I", len(body)) + body)
        self.assertEqual(list(audio.parse_wav(wav).samples), list(s))

    def test_truncated_data_chunk(self):
        s = tone(0.1, 8000)
        wav = bytearray(wav_bytes(s, 8000, 1))
        struct.pack_into("<I", wav, 40, 1 << 30)         # a streaming header: huge size
        p = audio.parse_wav(bytes(wav))
        self.assertEqual(p.frames, len(s))

    def test_not_a_wav(self):
        with self.assertRaises(audio.AudioError):
            audio.parse_wav(b"OggS" + b"\0" * 100)

    def test_resample_length_and_level(self):
        s = tone(1.0, 44100, 1, freq=300)
        out = audio.resample(s, 44100, 22050)
        self.assertEqual(len(out), 22050)
        rms = lambda a: math.sqrt(sum(v * v for v in a) / len(a))
        self.assertAlmostEqual(rms(out) / rms(s), 1.0, delta=0.03)

    def test_mono_mixdown_averages(self):
        p = audio.Pcm(2, 8000, array.array("h", [100, 300, -50, 50, 7, 9]))
        self.assertEqual(list(audio.to_mono(p)), [200, 0, 8])

    def test_write_wav_8_bit_is_unsigned(self):
        w = audio.write_wav(None, array.array("h", [0, 32767, -32768]), 8000, 8)
        self.assertEqual(list(w[44:47]), [128, 255, 0])


class ClassifyTests(unittest.TestCase):
    def test_rules_in_order(self):
        st = audio.Settings({"stream": ["music/*"], "static": ["sfx/*"], "music_min_seconds": 10})
        c = lambda rel, secs, hints=None: audio.classify(rel, os.path.splitext(rel)[1], secs, st, hints or {})[0]
        self.assertEqual(c("a.wv", 1), "stream")
        self.assertEqual(c("music/a.wav", 1), "stream")
        self.assertEqual(c("sfx/a.wav", 99), "static")
        self.assertEqual(c("b.ogg", 1, {"b.ogg": "stream"}), "stream")
        self.assertEqual(c("b.ogg", 99, {"b.ogg": "static"}), "static")
        self.assertEqual(c("c.ogg", 9.9), "static")
        self.assertEqual(c("c.ogg", 10), "stream")

    def test_source_hints(self):
        src = ('local a = love.audio.newSource("sfx/hit.wav", "static")\n'
               "b = love.audio.newSource('./bgm/theme.ogg','stream')\n"
               'c = love.audio.newSource("x.ogg")\n')
        self.assertEqual(audio.scan_source_hints([src]),
                         {"sfx/hit.wav": "static", "bgm/theme.ogg": "stream"})

    def test_settings_validation(self):
        for bad in ({"sfx_bits": 12}, {"music_channels": 3}, {"music_rate": 100},
                    {"music_level": "extreme"}):
            with self.assertRaises(audio.AudioError):
                audio.Settings(bad)

    def test_wv_rate_table(self):
        self.assertEqual(audio.largest_wv_rate(44100), 44100)
        self.assertEqual(audio.largest_wv_rate(40000), 32000)
        self.assertEqual(audio.largest_wv_rate(23000), 22050)


class ConvertTests(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.root = self.dir.name

    def tearDown(self):
        self.dir.cleanup()

    def put(self, rel, data):
        p = os.path.join(self.root, *rel.split("/"))
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as f:
            f.write(data)
        return p

    def conv(self, rel, data, **cfg):
        self.put(rel, data)
        return audio.convert(self.root, rel, data, audio.Settings(cfg), {})

    def test_conforming_wav_is_left_alone(self):
        data = wav_bytes(tone(0.5, 22050), 22050, 1)
        r = self.conv("hit.wav", data)
        self.assertEqual(r.files, {"hit.wav": data})
        self.assertFalse(r.drop_original)

    def test_stereo_44k_effect_becomes_mono_22k(self):
        data = wav_bytes(tone(1.5, 44100, 2), 44100, 2)
        r = self.conv("boom.wav", data)
        out = audio.parse_wav(r.files["boom.wav"])
        self.assertEqual((out.channels, out.rate), (1, 22050))
        self.assertAlmostEqual(out.seconds, 1.5, delta=0.01)
        self.assertIn("effect", r.line)

    def test_effect_settings(self):
        data = wav_bytes(tone(1.0, 44100, 1), 44100, 1)
        r = self.conv("a.wav", data, sfx_rate=11025, sfx_bits=8)
        out = r.files["a.wav"]
        p = audio.parse_wav(out)
        self.assertEqual(p.rate, 11025)
        self.assertEqual(struct.unpack_from("<H", out, 34)[0], 8)
        self.assertEqual(len(out), 44 + 11025 + 1)      # 8-bit data, padded to an even length

    def test_8_bit_source_stays_8_bit(self):
        data = wav_bytes(tone(0.5, 11025), 11025, 1, bits=8)
        r = self.conv("a.wav", data)
        self.assertEqual(r.files, {"a.wav": data})

    def test_ram_estimate_and_warning(self):
        data = wav_bytes(tone(8, 22050), 22050, 1)
        r = self.conv("long.wav", data)           # 8 s mono 22 kHz = 344 KB
        self.assertEqual(r.ram_bytes, 8 * 22050 * 2)
        self.assertTrue(any("KB of RAM" in w for w in r.warnings))

    @unittest.skipUnless(HAVE_FFMPEG, "needs ffmpeg")
    def test_long_file_becomes_wavpack(self):
        data = wav_bytes(tone(12, 44100, 2), 44100, 2)
        r = self.conv("theme.wav", data)
        self.assertEqual(list(r.files), ["theme.wav.wv"])
        self.assertTrue(r.drop_original)
        wv = r.files["theme.wav.wv"]
        self.assertEqual(wv[:4], b"wvpk")
        info = audio.probe("x.wv", wv)
        self.assertEqual((info.channels, info.rate), (2, 32000))
        self.assertAlmostEqual(info.seconds, 12.0, delta=0.05)

    @unittest.skipUnless(HAVE_FFMPEG, "needs ffmpeg")
    def test_music_settings_mono_rate_level(self):
        data = wav_bytes(tone(11, 44100, 2), 44100, 2)
        fast = self.conv("t.wav", data, music_channels=1, music_rate=22050)
        info = audio.probe("x.wv", fast.files["t.wav.wv"])
        self.assertEqual((info.channels, info.rate), (1, 22050))
        # compression levels trade file size against ARM7 decode time
        a = self.conv("t.wav", data, music_level="fast").files["t.wav.wv"]
        b = self.conv("t.wav", data, music_level="high").files["t.wav.wv"]
        self.assertLessEqual(len(b), len(a))

    @unittest.skipUnless(HAVE_FFMPEG, "needs ffmpeg")
    def test_non_wav_source_via_ffmpeg(self):
        src = self.put("x.wav", wav_bytes(tone(1, 44100, 2), 44100, 2))
        flac = os.path.join(self.root, "snd.flac")
        audio._ffmpeg(["-i", src, flac])
        with open(flac, "rb") as f:
            data = f.read()
        r = audio.convert(self.root, "snd.flac", data, audio.Settings(), {})
        self.assertEqual(list(r.files), ["snd.flac.wav"])
        out = audio.parse_wav(r.files["snd.flac.wav"])
        self.assertEqual((out.channels, out.rate), (1, 22050))
        self.assertAlmostEqual(out.seconds, 1.0, delta=0.05)

    def test_wavpack_input_passes_through(self):
        # A minimal block header is enough for the pass-through checks.
        hdr = bytearray(32)
        hdr[:4] = b"wvpk"
        struct.pack_into("<IHBBIIII", hdr, 4, 24, 0x410, 0, 0, 44100, 0, 44100, 0x0400_0000 | (9 << 23))
        r = self.conv("m.wv", bytes(hdr) + b"\0" * 24)
        self.assertEqual(list(r.files), ["m.wv"])
        self.assertFalse(r.drop_original)


class StageTests(unittest.TestCase):
    def test_old_runtime_is_flagged(self):
        rt = os.path.join(os.path.dirname(__file__), "..", "runtime", "love-nds.nds")
        if not os.path.exists(rt):
            self.skipTest("no prebuilt runtime")
        with tempfile.TemporaryDirectory() as d:
            with open(os.path.join(d, "main.lua"), "w") as f:
                f.write("function love.draw() end\n")
            with open(os.path.join(d, "a.wav"), "wb") as f:
                f.write(wav_bytes(tone(0.2, 22050), 22050, 1))
            out = os.path.join(d, "o.nds")
            rep = project.build(d, rt, out)
            has_marker = b"LNDS-AUDIO-1" in open(rt, "rb").read()
            flagged = any("before audio support" in w for w in rep.warnings)
            self.assertEqual(flagged, not has_marker)

    def test_stage_names_hints_and_dropped_originals(self):
        with tempfile.TemporaryDirectory() as d:
            def put(rel, data):
                p = os.path.join(d, *rel.split("/"))
                os.makedirs(os.path.dirname(p), exist_ok=True)
                with open(p, "wb") as f:
                    f.write(data)
            put("main.lua", b'love.audio.newSource("sfx/zap.wav", "static")\n'
                            b'love.audio.newSource("bg.wav", "stream")\n')
            put("sfx/zap.wav", wav_bytes(tone(0.3, 44100, 2), 44100, 2))
            put("sfx/ok.wav", wav_bytes(tone(0.3, 22050), 22050, 1))
            put("bg.wav", wav_bytes(tone(2, 22050), 22050, 1))        # short, but the code says "stream"
            put("song.xm", b"Extended Module: ")
            if not HAVE_FFMPEG:
                os.remove(os.path.join(d, "bg.wav"))
            files = project.stage(d)
            self.assertIn("sfx/zap.wav", files)
            self.assertIn("sfx/ok.wav", files)
            self.assertIn("song.xm", files)
            out = audio.parse_wav(files["sfx/zap.wav"])
            self.assertEqual((out.channels, out.rate), (1, 22050))
            if HAVE_FFMPEG:
                self.assertIn("bg.wav.wv", files)
                self.assertNotIn("bg.wav", files, "the original is not shipped next to its .wv")


if __name__ == "__main__":
    unittest.main()
