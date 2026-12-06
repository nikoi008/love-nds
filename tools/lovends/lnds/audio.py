"""Audio conversion for the DS (docs/08-audio.md).

love-nds plays two kinds of audio:

* **sound effects**: mono 8 or 16 bit PCM in a WAV file, loaded into RAM and
  played by the DS sound hardware (14 at once). Short sounds.
* **music**: one WavPack (.wv) stream at a time, decoded on the ARM7 while
  the game runs on the ARM9. Long files.

lovends decides which each file is, converts it, and leaves the original
out of the ROM when its converted copy has another name:

    hit.wav    -> hit.wav           (rewritten only if it needs conversion)
    boom.ogg   -> boom.ogg.wav      (short: effect)
    theme.ogg  -> theme.ogg.wv      (long: music)
    theme.wav  -> theme.wav.wv

love.audio.newSource("theme.ogg") finds "theme.ogg.wv" by itself.

WAV files that need only mixing down and resampling are handled in pure
Python. Everything else (ogg, mp3, flac, 24-bit float ...) and all WavPack
encoding needs ffmpeg.
"""

import array
import os
import re
import shutil
import struct
import subprocess
import tempfile

AUDIO_EXT = {".wav", ".ogg", ".mp3", ".flac", ".wv", ".m4a", ".aac", ".opus", ".wma"}
TRACKER_EXT = {".xm", ".mod", ".it", ".s3m"}    # not supported: warned about

# Sample rates the WavPack tiny decoder on the ARM7 knows (anything else is
# read as 44100 Hz).
WV_RATES = [6000, 8000, 9600, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000]

SAMPLE_MAX_BYTES = 1024 * 1024          # runtime limit of one static sound
STATIC_WARN_BYTES = 256 * 1024
STATIC_TOTAL_WARN = 1536 * 1024

LEVELS = {"fast": 0, "normal": 1, "high": 3}


class AudioError(Exception):
    pass


class Settings:
    """The "audio" section of lovends.json, with defaults."""

    def __init__(self, d=None):
        d = d or {}
        self.sfx_rate = int(d.get("sfx_rate", 22050))
        self.sfx_bits = int(d.get("sfx_bits", 16))
        self.music_rate = int(d.get("music_rate", 32000))
        self.music_channels = int(d.get("music_channels", 2))
        self.music_min_seconds = float(d.get("music_min_seconds", 10))
        self.music_level = d.get("music_level", "fast")
        self.stream = list(d.get("stream", []))
        self.static = list(d.get("static", []))
        self.keep_originals = bool(d.get("keep_originals", False))
        if self.sfx_bits not in (8, 16):
            raise AudioError("audio.sfx_bits must be 8 or 16")
        if self.music_channels not in (1, 2):
            raise AudioError("audio.music_channels must be 1 or 2")
        if not 4000 <= self.sfx_rate <= 48000 or not 4000 <= self.music_rate <= 48000:
            raise AudioError("audio rates must be between 4000 and 48000 Hz")
        if self.music_level not in LEVELS:
            raise AudioError("audio.music_level must be one of: " + ", ".join(LEVELS))


# --- ffmpeg ------------------------------------------------------------------------------

_ffmpeg_cache = []


def find_ffmpeg():
    """Path of ffmpeg, or None. LOVENDS_FFMPEG overrides the search."""
    if _ffmpeg_cache:
        return _ffmpeg_cache[0]
    found = os.environ.get("LOVENDS_FFMPEG") or shutil.which("ffmpeg")
    if not found:
        local = os.environ.get("LOCALAPPDATA")
        if local:   # where "winget install ffmpeg" puts its link
            cand = os.path.join(local, "Microsoft", "WinGet", "Links", "ffmpeg.exe")
            if os.path.exists(cand):
                found = cand
    _ffmpeg_cache[:] = [found]
    return found


NO_FFMPEG = ("ffmpeg is needed for this (ogg, mp3, flac, long music): install it with "
             "\"winget install Gyan.FFmpeg\" (Windows), \"brew install ffmpeg\" or your "
             "package manager, or convert the file to WAV yourself")


def _ffmpeg(args):
    ff = find_ffmpeg()
    if not ff:
        raise AudioError(NO_FFMPEG)
    r = subprocess.run([ff, "-v", "error", "-y"] + args, capture_output=True, text=True)
    if r.returncode != 0:
        raise AudioError("ffmpeg failed: " + (r.stderr.strip().splitlines() or ["?"])[-1])
    return r


# --- WAV ------------------------------------------------------------------------------------

class Pcm:
    """Decoded audio: interleaved 16-bit samples."""

    def __init__(self, channels, rate, samples):
        self.channels = channels
        self.rate = rate
        self.samples = samples          # array('h'), interleaved

    @property
    def frames(self):
        return len(self.samples) // self.channels

    @property
    def seconds(self):
        return self.frames / float(self.rate)


def parse_wav(data):
    """Parse a RIFF WAVE file into Pcm, or raise AudioError. Handles PCM 8/16/24/32
    bit and 32-bit float, including WAVE_FORMAT_EXTENSIBLE and truncated headers."""
    if len(data) < 12 or data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise AudioError("not a WAV file")
    pos, fmt, pcm = 12, None, None
    while pos + 8 <= len(data):
        cid, size = data[pos:pos + 4], struct.unpack_from("<I", data, pos + 4)[0]
        body = pos + 8
        if cid == b"fmt " and size >= 16:
            tag, ch, rate, _, _, bits = struct.unpack_from("<HHIIHH", data, body)
            if tag == 0xFFFE and size >= 26:
                tag = struct.unpack_from("<H", data, body + 24)[0]
            fmt = (tag, ch, rate, bits)
        elif cid == b"data":
            pcm = data[body:body + size] if size <= len(data) - body else data[body:]
            break
        pos = body + size + (size & 1)
    if fmt is None or pcm is None:
        raise AudioError("the WAV file has no fmt or data chunk")
    tag, ch, rate, bits = fmt
    if ch < 1 or ch > 8 or rate < 1:
        raise AudioError("unusable WAV header")
    width = bits // 8
    if tag == 1 and bits in (8, 16, 24, 32):
        pass
    elif tag == 3 and bits == 32:
        pass
    else:
        raise AudioError("WAV format %d with %d bits needs ffmpeg" % (tag, bits))
    frames = len(pcm) // (width * ch)
    n = frames * ch
    pcm = pcm[:n * width]
    out = array.array("h")
    if tag == 3:
        f = array.array("f")
        f.frombytes(pcm)
        out.extend(max(-32768, min(32767, int(v * 32767.0))) for v in f)
    elif bits == 8:
        out.extend((b - 128) << 8 for b in pcm)
    elif bits == 16:
        out.frombytes(pcm)
        if struct.pack("=H", 1) != struct.pack("<H", 1):
            out.byteswap()
    elif bits == 24:
        out.extend(struct.unpack_from("<h", pcm, 3 * i + 1)[0] for i in range(n))
    else:
        i32 = array.array("i")
        i32.frombytes(pcm)
        out.extend(v >> 16 for v in i32)
    return Pcm(ch, rate, out)


def write_wav(path_or_none, pcm_mono, rate, bits):
    """Mono WAV bytes (8 or 16 bit)."""
    if bits == 16:
        body = pcm_mono.tobytes() if struct.pack("=H", 1) == struct.pack("<H", 1) else \
            b"".join(struct.pack("<h", v) for v in pcm_mono)
    else:
        body = bytes(max(0, min(255, ((v + 128) >> 8) + 128)) for v in pcm_mono)
    pad = b"\0" if len(body) & 1 else b""
    hdr = b"RIFF" + struct.pack("<I", 36 + len(body) + len(pad)) + b"WAVE"
    hdr += b"fmt " + struct.pack("<IHHIIHH", 16, 1, 1, rate, rate * (bits // 8), bits // 8, bits)
    hdr += b"data" + struct.pack("<I", len(body))
    return hdr + body + pad


def to_mono(pcm):
    ch = pcm.channels
    if ch == 1:
        return pcm.samples
    cols = [pcm.samples[c::ch] for c in range(ch)]
    out = array.array("h")
    out.extend(sum(vals) // ch for vals in zip(*cols))
    return out


def resample(x, src, dst):
    """Area-averaging downsampler (a box low-pass, so no aliasing from the
    highs that would fold back). dst must be <= src."""
    if dst >= src or len(x) == 0:
        return x
    n = len(x)
    cs = [0] * (n + 1)
    acc = 0
    for i, v in enumerate(x):
        acc += v
        cs[i + 1] = acc
    r = src / float(dst)
    m = int(n / r)
    out = array.array("h")
    for j in range(m):
        a, b = j * r, min((j + 1) * r, float(n))
        ia, ib = int(a), int(b)
        total = (cs[ib] - cs[ia]) - x[ia] * (a - ia)
        if ib < n:
            total += x[ib] * (b - ib)
        v = int(round(total / (b - a)))
        out.append(max(-32768, min(32767, v)))
    return out


def largest_wv_rate(limit):
    ok = [r for r in WV_RATES if r <= limit]
    return ok[-1] if ok else WV_RATES[0]


# --- probing ----------------------------------------------------------------------------------------

class Info:
    def __init__(self, seconds, channels, rate):
        self.seconds, self.channels, self.rate = seconds, channels, rate


def probe(path, data=None):
    """Duration, channel count and rate of an audio file."""
    ext = os.path.splitext(path)[1].lower()
    if data is None:
        with open(path, "rb") as f:
            data = f.read()
    if ext == ".wav":
        try:
            p = parse_wav(data)
            return Info(p.seconds, p.channels, p.rate)
        except AudioError:
            pass                                    # exotic WAV: ask ffmpeg
    if ext == ".wv":
        if len(data) < 32 or data[:4] != b"wvpk":
            raise AudioError("not a WavPack file")
        flags = struct.unpack_from("<I", data, 24)[0]
        total = struct.unpack_from("<I", data, 12)[0]
        ri = (flags >> 23) & 15
        rate = WV_RATES_ALL[ri] if ri < len(WV_RATES_ALL) else 44100
        secs = total / float(rate) if total != 0xFFFFFFFF else 0.0
        return Info(secs, 1 if flags & 4 else 2, rate)
    ff = find_ffmpeg()
    if not ff:
        raise AudioError(NO_FFMPEG)
    r = subprocess.run([ff, "-hide_banner", "-i", path], capture_output=True, text=True)
    text = r.stderr
    m = re.search(r"Duration:\s*(\d+):(\d+):(\d+(?:\.\d+)?)", text)
    a = re.search(r"Audio:.*?(\d+) Hz,\s*([^,]+)", text)
    if not m or not a:
        raise AudioError("ffmpeg could not read " + os.path.basename(path))
    secs = int(m.group(1)) * 3600 + int(m.group(2)) * 60 + float(m.group(3))
    layout = a.group(2).strip().lower()
    ch = 1 if layout.startswith("mono") else (2 if layout.startswith("stereo") else 2)
    return Info(secs, ch, int(a.group(1)))


WV_RATES_ALL = [6000, 8000, 9600, 11025, 12000, 16000, 22050, 24000, 32000, 44100,
                48000, 64000, 88200, 96000, 192000]


# --- classification -------------------------------------------------------------------------------------

_SRC_HINT = re.compile(r"newSource\s*\(\s*([\"'])([^\"']+)\1\s*,\s*([\"'])(static|stream)\3")


def scan_source_hints(lua_sources):
    """{normalised path: "static" | "stream"} for newSource("file", "type")
    calls with literal arguments."""
    hints = {}
    for src in lua_sources:
        for m in _SRC_HINT.finditer(src):
            name = re.sub(r"^(\./)+", "", m.group(2).replace("\\", "/")).lstrip("/")
            hints[name] = m.group(4)
    return hints


def _matches(rel, patterns):
    import fnmatch
    return any(fnmatch.fnmatch(rel, p) or fnmatch.fnmatch(os.path.basename(rel), p) for p in patterns)


def classify(rel, ext, seconds, settings, hints):
    """"static" or "stream", and why."""
    if ext == ".wv":
        return "stream", "WavPack files are music streams"
    if _matches(rel, settings.stream):
        return "stream", "listed in audio.stream"
    if _matches(rel, settings.static):
        return "static", "listed in audio.static"
    if rel in hints:
        return hints[rel], 'newSource(..., "%s") in the code' % hints[rel]
    if seconds >= settings.music_min_seconds:
        return "stream", "%.0f s or longer" % settings.music_min_seconds
    return "static", "shorter than %.0f s" % settings.music_min_seconds


# --- conversion ----------------------------------------------------------------------------------------------

class Result:
    def __init__(self, files, drop_original, line, warnings, ram_bytes=0):
        self.files = files                  # {nitrofs path: bytes}
        self.drop_original = drop_original
        self.line = line
        self.warnings = warnings
        self.ram_bytes = ram_bytes          # RAM a static sound uses when loaded


def _fmt_time(s):
    return "%d:%02d" % (int(s) // 60, int(s) % 60) if s >= 60 else "%.1f s" % s


def _static_from_pcm(rel, pcm, settings):
    mono = to_mono(pcm)
    rate = pcm.rate
    target = min(rate, settings.sfx_rate)
    out = resample(mono, rate, target) if target < rate else mono
    if len(out) == 0:
        raise AudioError("the sound is empty")
    return write_wav(None, out, target, settings.sfx_bits), target, len(out)


def _static_via_ffmpeg(path, settings, src_rate):
    target = min(src_rate, settings.sfx_rate)
    fmt = "pcm_s16le" if settings.sfx_bits == 16 else "pcm_u8"
    with tempfile.TemporaryDirectory() as d:
        out = os.path.join(d, "out.wav")
        _ffmpeg(["-i", path, "-vn", "-ac", "1", "-ar", str(target), "-c:a", fmt, out])
        with open(out, "rb") as f:
            return f.read(), target


def convert(game_dir, rel, data, settings, hints):
    """Convert one audio file. `rel` is its path in the game (with '/')."""
    path = os.path.join(game_dir, *rel.split("/"))
    ext = os.path.splitext(rel)[1].lower()
    warnings = []
    info = probe(path, data)
    kind, why = classify(rel, ext, info.seconds, settings, hints)

    if kind == "static" and info.seconds * min(info.rate, settings.sfx_rate) * (settings.sfx_bits // 8) > SAMPLE_MAX_BYTES:
        warnings.append("%s is too long for an effect (limit 1 MB in RAM); it becomes a music "
                        "stream, of which only one plays at a time" % rel)
        kind, why = "stream", "too big for RAM"

    if kind == "static":
        wav, rate = None, None
        if ext == ".wav":
            try:
                pcm = parse_wav(data)
                # Already right? Leave the file exactly as it is.
                if (pcm.channels == 1 and pcm.rate <= settings.sfx_rate and
                        _wav_tag(data) == 1 and _wav_bits(data) in (8, 16) and
                        _wav_bits(data) <= settings.sfx_bits):
                    wav, rate = data, pcm.rate
                    nframes = pcm.frames
                else:
                    wav, rate, nframes = _static_from_pcm(rel, pcm, settings)
            except AudioError:
                wav = None
        if wav is None:
            wav, rate = _static_via_ffmpeg(path, settings, info.rate)
            nframes = parse_wav(wav).frames
        bits = _wav_bits(wav)
        out_rel = rel if ext == ".wav" else rel + ".wav"
        ram = (nframes * (bits // 8) + 3) & ~3
        line = "audio %-34s effect: mono %d Hz %d-bit, %s, %d KB RAM when loaded (%s)" % (
            rel, rate, bits, _fmt_time(nframes / float(rate)), (ram + 1023) // 1024, why)
        if ram > STATIC_WARN_BYTES:
            warnings.append("%s uses %d KB of RAM whenever it is loaded" % (rel, ram // 1024))
        return Result({out_rel: wav}, ext != ".wav", line, warnings, ram)

    # --- music -----------------------------------------------------------------
    if ext == ".wv":
        if len(data) < 32 or data[:4] != b"wvpk":
            raise AudioError("not a WavPack file")
        wv, rate = data, info.rate
        flags = struct.unpack_from("<I", data, 24)[0]
        total = struct.unpack_from("<I", data, 12)[0]
        if total == 0xFFFFFFFF:
            warnings.append("%s does not say how long it is, so it cannot loop" % rel)
        if rate not in WV_RATES or rate > 48000:
            warnings.append("%s has an unsupported sample rate (%d Hz)" % (rel, rate))
        if (flags & 0x8) or (flags & 0x80):
            warnings.append("%s is a hybrid or float WavPack file, which the DS decoder does not play" % rel)
        out_rel = rel
        ch = 1 if flags & 4 else 2
    else:
        rate = largest_wv_rate(min(info.rate, settings.music_rate))
        ch = min(info.channels, settings.music_channels)
        with tempfile.TemporaryDirectory() as d:
            out = os.path.join(d, "out.wv")
            _ffmpeg(["-i", path, "-vn", "-map", "0:a:0", "-ac", str(ch), "-ar", str(rate),
                     "-sample_fmt", "s16p", "-c:a", "wavpack",
                     "-compression_level", str(LEVELS[settings.music_level]), out])
            with open(out, "rb") as f:
                wv = f.read()
        out_rel = rel + ".wv"
    kb = (len(wv) + 1023) // 1024
    line = "audio %-34s music:  %s %d Hz, %s, %s (%s)" % (
        rel, "stereo" if ch == 2 else "mono", rate, _fmt_time(info.seconds),
        ("%.1f MB" % (len(wv) / 1048576.0)) if kb >= 1024 else ("%d KB" % kb), why)
    return Result({out_rel: wv}, out_rel != rel, line, warnings)


def _wav_tag(data):
    p = 12
    while p + 8 <= len(data):
        cid, size = data[p:p + 4], struct.unpack_from("<I", data, p + 4)[0]
        if cid == b"fmt ":
            return struct.unpack_from("<H", data, p + 8)[0]
        p += 8 + size + (size & 1)
    return 0


def _wav_bits(data):
    p = 12
    while p + 8 <= len(data):
        cid, size = data[p:p + 4], struct.unpack_from("<I", data, p + 4)[0]
        if cid == b"fmt ":
            return struct.unpack_from("<H", data, p + 8 + 14)[0]
        p += 8 + size + (size & 1)
    return 0
