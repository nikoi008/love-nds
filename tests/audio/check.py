#!/usr/bin/env python3
"""Audio end-to-end tests for the host build.

    python3 tests/audio/check.py path/to/lnds-host

Each scenario is a small Lua game that drives love.audio on a script of frame
numbers. The host build runs the real ARM9 audio code, the real ARM7 driver
(WavPack decoder included) and a software model of the sound chip, and records
every sample each hardware channel consumed. The lossless music must come out
bit for bit as it went in.

Needs ffmpeg (to encode WavPack test files); without it the stream scenarios
are skipped and the script exits with status 77.
"""

import array
import math
import os
import random
import shutil
import struct
import subprocess
import sys
import tempfile
import wave

HOST = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else None
FFMPEG = shutil.which("ffmpeg")
results = []


def check(name, ok, detail=""):
    results.append((name, bool(ok), detail))
    print("  %s %s%s" % ("ok  " if ok else "FAIL", name, ("  (%s)" % detail) if detail and not ok else ""))


# --- test material -------------------------------------------------------------------

def synth(n, rate, channels, seed=1):
    rnd = random.Random(seed)
    out = array.array("h")
    for i in range(n):
        t = i / rate
        base = 9000 * math.sin(2 * math.pi * 220 * t) + 5000 * math.sin(2 * math.pi * 331 * t + 1)
        noise = rnd.randint(-1500, 1500) if (i // 4000) % 3 == 2 else 0
        for c in range(channels):
            v = base * (1.0 if c == 0 else 0.7) + noise
            out.append(max(-32768, min(32767, int(v))))
    return out


def write_wav(path, pcm, rate, channels):
    with wave.open(path, "wb") as w:
        w.setnchannels(channels)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(pcm.tobytes())


def make_wv(path, pcm, rate, channels):
    tmp = path + ".src.wav"
    write_wav(tmp, pcm, rate, channels)
    subprocess.run([FFMPEG, "-v", "error", "-y", "-i", tmp, "-c:a", "wavpack", path], check=True)
    os.remove(tmp)


def assets(root, need_streams):
    m22 = synth(22050 * 6, 22050, 1)
    blip = array.array("h", [int(12000 * math.sin(2 * math.pi * 880 * i / 22050) * (1 - i / 4410))
                             for i in range(4410)])
    longsfx = array.array("h", [int(8000 * math.sin(2 * math.pi * 330 * i / 16000)) for i in range(24000)])
    write_wav(os.path.join(root, "blip.wav"), blip, 22050, 1)
    write_wav(os.path.join(root, "long.wav"), longsfx, 16000, 1)
    if need_streams:
        s22 = synth(22050 * 4, 22050, 2, seed=2)
        big = synth(16000 * 20, 16000, 1, seed=3)
        make_wv(os.path.join(root, "m22.wv"), m22, 22050, 1)
        make_wv(os.path.join(root, "s22.wv"), s22, 22050, 2)
        make_wv(os.path.join(root, "big.wv"), big, 16000, 1)
    else:
        s22 = big = array.array("h")
    return {"m22": m22, "blip": blip, "long": longsfx, "s22": s22, "big": big}


# --- harness ---------------------------------------------------------------------------

LUA_PRELUDE = """
local script, f = {}, 0
function at(n, fn) script[n] = fn end
function love.update()
    f = f + 1
    local fn = script[f]
    if fn then fn() end
end
function stats(tag)
    local s = love.nds.audioStats()
    print(string.format("STATS %s music=%s underruns=%d starved=%d", tag, s.music, s.underruns, s.starved))
end
"""


def run(src_assets, name, lua, frames, extra=(), capture=True):
    with tempfile.TemporaryDirectory() as d:
        game = os.path.join(d, "game")
        shutil.copytree(src_assets, game)
        with open(os.path.join(game, "main.lua"), "w") as f:
            f.write(LUA_PRELUDE + lua)
        taps = os.path.join(d, "tap")
        mix = os.path.join(d, "mix.wav")
        # The recording buffers grow with every frame, which would look like
        # a leak to the host build's "-r" restart check: leave them out there.
        record = ["-A", mix, "-T", taps] if capture else []
        p = subprocess.run([HOST, "-n", str(frames)] + record + list(extra) + [game],
                           capture_output=True, text=True, timeout=170)
        out = {}
        for c in range(16):
            fn = "%s_ch%d.raw" % (taps, c)
            if os.path.exists(fn):
                a = array.array("h")
                with open(fn, "rb") as fh:
                    a.frombytes(fh.read())
                out[c] = a
        mixed = None
        if os.path.exists(mix):
            with wave.open(mix) as w:
                mixed = array.array("h")
                mixed.frombytes(w.readframes(w.getnframes()))
        return p, out, mixed


def lines(p, prefix):
    return [l for l in p.stdout.splitlines() if l.startswith(prefix)]


def ok_run(p):
    return p.returncode == 0 and "runtime error" not in p.stderr and "ERROR" not in p.stderr


def no_stalls(p):
    s = lines(p, "STATS")
    return bool(s) and all("underruns=0 starved=0" in l for l in s)


def all_zero(a):
    return not any(a)


# --- scenarios ------------------------------------------------------------------------------

def scenarios(root, data):
    m22, blip, longsfx, s22, big = data["m22"], data["blip"], data["long"], data["s22"], data["big"]
    have_streams = FFMPEG is not None

    print("effects")
    p, taps, mix = run(root, "sfx", """
    function love.load() sfx = love.audio.newSource("blip.wav", "static") end
    at(5, function() print("PLAY", sfx:play(), sfx:isPlaying()) end)
    at(40, function() print("DONE", sfx:isPlaying(), sfx:isStopped()) end)
    at(41, love.event.quit)
    """, 50)
    check("static effect plays exactly once, sample for sample", ok_run(p) and taps.get(2) == blip,
          p.stderr[-200:])
    check("isPlaying is true at once, false after the sound ended",
          lines(p, "PLAY") == ["PLAY\ttrue\ttrue"] and lines(p, "DONE") == ["DONE\tfalse\ttrue"], p.stdout)

    p, taps, mix = run(root, "voices", """
    function love.load()
        base = love.audio.newSource("long.wav", "static")
        srcs = {}
        for i = 1, 20 do srcs[i] = base:clone() end
    end
    at(5, function() for i = 1, 20 do srcs[i]:play() end print("ACTIVE", love.audio.getActiveSourceCount()) end)
    at(30, function() print("PLAYING", #(function() local n = {} for i = 1, 20 do if srcs[i]:isPlaying() then n[#n+1] = i end end return n end)()) end)
    at(40, function() love.audio.stop() print("AFTER", love.audio.getActiveSourceCount()) end)
    at(50, love.event.quit)
    """, 60)
    check("20 sources on 14 voices: oldest are stolen, 14 play, stop() silences all",
          ok_run(p) and lines(p, "ACTIVE") == ["ACTIVE\t14"] and lines(p, "PLAYING") == ["PLAYING\t14"]
          and lines(p, "AFTER") == ["AFTER\t0"], p.stdout + p.stderr[-200:])
    check("every effect voice (channels 2..15) was used", all(c in taps for c in range(2, 16)))

    p, taps, mix = run(root, "gain", """
    function love.load()
        a = love.audio.newSource("blip.wav", "static"); a:setVolume(0.5); a:setPan(-1)
        b = love.audio.newSource("blip.wav", "static"); b:setPitch(2)
    end
    at(5, function() a:play() end)
    at(60, function() b:play() end)
    at(60 + 7, function() print("FAST", b:isPlaying()) end)
    at(60 + 14, function() print("FAST_DONE", b:isPlaying()) end)
    at(90, love.event.quit)
    """, 100)
    if mix is not None:
        left = max(abs(v) for v in mix[0:2 * 32768:2][:7000])
        right = max(abs(v) for v in mix[1:2 * 32768:2][:7000])
        check("volume 0.5 and pan -1: right channel silent, left at about half level",
              right == 0 and 5500 < left < 6500, "L=%d R=%d" % (left, right))
    check("pitch 2 halves the playing time", lines(p, "FAST\t") == ["FAST\ttrue"]
          and lines(p, "FAST_DONE\t") == ["FAST_DONE\tfalse"], p.stdout)

    p, taps, mix = run(root, "pause_static", """
    function love.load() s = love.audio.newSource("long.wav", "static") end
    at(5, function() s:play() end)
    at(25, function() s:pause(); print("PAUSED", s:isPaused(), s:isPlaying()) end)
    at(45, function() s:play() end)
    at(120, function() print("END", s:isStopped()); love.event.quit() end)
    """, 130)
    t = taps.get(2, array.array("h"))
    # The two halves are slices of the original; the resume point comes from the clock, so allow a small error.
    first = None
    for cut in range(1, len(t)):
        if t[cut:cut + 32] == longsfx[:0] or False:
            break
    seg2_start = None
    for start in range(200, len(t) - 64):
        probe = t[start:start + 64]
        idx = bytes(longsfx.tobytes()).find(probe.tobytes()) if any(probe) else -1
        if idx >= 0 and idx // 2 + 64 <= len(longsfx) and t[:start] == longsfx[:start]:
            seg2_start = (start, idx // 2)
            break
    check("pausing a static sound and resuming continues near where it stopped",
          seg2_start is not None and abs(seg2_start[0] - seg2_start[1]) < 1500 and len(t) > 20000,
          "len=%d split=%s" % (len(t), seg2_start))

    if not have_streams:
        print("streams: SKIPPED (no ffmpeg)")
        return

    print("music streams (WavPack, decoded by the ARM7 driver)")
    p, taps, mix = run(root, "mono", """
    function love.load() m = love.audio.newSource("m22.wv", "stream") end
    at(20, function() print("PLAY", m:play(), m:getDuration(), m:getChannelCount()) end)
    at(60, function() stats("mid") end)
    at(420, function() stats("end"); love.event.quit() end)
    """, 430)
    t = taps.get(0, array.array("h"))
    n = len(m22)
    check("mono music is bit-exact, then silence", ok_run(p) and t[:n] == m22 and all_zero(t[n:]),
          "len=%d first-diff=%s" % (len(t), next((i for i in range(min(len(t), n)) if t[i] != m22[i]), None)))
    check("no decoder underruns, no input starvation", no_stalls(p), p.stdout)
    check("duration and channel count are read from the file", lines(p, "PLAY") == ["PLAY\ttrue\t6\t1"], p.stdout)
    check("a stream ends by itself", "music=ended" in p.stdout, p.stdout)

    p, taps, mix = run(root, "stereo", """
    function love.load() m = love.audio.newSource("s22.wv", "stream") end
    at(20, function() m:play() end)
    at(320, function() stats("end"); love.event.quit() end)
    """, 330)
    l, r = taps.get(0, array.array("h")), taps.get(1, array.array("h"))
    n = len(s22) // 2
    check("stereo music: left and right channels are bit-exact",
          ok_run(p) and l[:n] == s22[0::2] and r[:n] == s22[1::2], "len %d/%d" % (len(l), len(r)))
    check("stereo: no stalls", no_stalls(p), p.stdout)

    p, taps, mix = run(root, "loop", """
    function love.load() m = love.audio.newSource("m22.wv", "stream"); m:setLooping(true) end
    at(20, function() m:play() end)
    at(1000, function() stats("end"); print("STILL", m:isPlaying()); love.event.quit() end)
    """, 1010)
    t = taps.get(0, array.array("h"))
    n = len(m22)
    want = (m22 * 3)[:len(t)] if len(t) <= 3 * n else m22 * 3
    check("looping music repeats seamlessly (2.5 loops, bit-exact)",
          ok_run(p) and len(t) > 2 * n and t[:len(want)] == want[:len(t)],
          "len=%d" % len(t))
    check("a looping stream is still playing", lines(p, "STILL") == ["STILL\ttrue"], p.stdout)
    check("loop: no stalls", no_stalls(p), p.stdout)

    p, taps, mix = run(root, "pause", """
    function love.load() m = love.audio.newSource("m22.wv", "stream") end
    at(20, function() m:play() end)
    at(100, function() m:pause(); print("PAUSED", m:isPaused()) end)
    at(180, function() m:play(); print("RESUMED", m:isPlaying()) end)
    at(520, function() stats("end"); love.event.quit() end)
    """, 530)
    t = taps.get(0, array.array("h"))
    n = len(m22)
    check("pause and resume lose and repeat nothing (bit-exact across the gap)",
          ok_run(p) and t[:n] == m22 and all_zero(t[n:]), "len=%d" % len(t))
    check("pause state is reported", lines(p, "PAUSED") == ["PAUSED\ttrue"] and lines(p, "RESUMED") == ["RESUMED\ttrue"])

    p, taps, mix = run(root, "restart", """
    function love.load() m = love.audio.newSource("m22.wv", "stream") end
    at(20, function() m:play() end)
    at(150, function() m:stop(); print("STOPPED", m:isStopped()) end)
    at(170, function() m:play() end)
    at(620, function() stats("end"); love.event.quit() end)
    """, 630)
    t = taps.get(0, array.array("h"))
    pos = t.tobytes().find(m22.tobytes())
    k = pos // 2 if pos >= 0 else -1
    check("stop then play restarts from the beginning (old part is a prefix, new part complete)",
          ok_run(p) and k > 1000 and t[:k] == m22[:k], "split at %d" % k)

    p, taps, mix = run(root, "ring", """
    function love.load() m = love.audio.newSource("big.wv", "stream") end
    at(20, function() m:play() end)
    at(1300, function() stats("end"); love.event.quit() end)
    """, 1310)
    t = taps.get(0, array.array("h"))
    n = len(big)
    check("20 s stream (the 32 KB input ring wraps many times) is bit-exact",
          ok_run(p) and t[:n] == big and all_zero(t[n:]), "len=%d of %d" % (len(t), n))
    check("long stream: no stalls", no_stalls(p), p.stdout)

    p, taps, mix = run(root, "both", """
    function love.load()
        m = love.audio.newSource("m22.wv", "stream")
        s = love.audio.newSource("blip.wav", "static")
    end
    at(20, function() m:play() end)
    at(60, function() s:play() end)
    at(100, function() s:play() end)   -- already playing: ignored
    at(200, function() s:stop(); s:play() end)
    at(430, function() stats("end"); love.event.quit() end)
    """, 440)
    t = taps.get(0, array.array("h"))
    check("music is unaffected by effects playing at the same time",
          ok_run(p) and t[:len(m22)] == m22 and no_stalls(p), p.stdout)

    p, taps, mix = run(root, "second_stream", """
    function love.load()
        a = love.audio.newSource("m22.wv", "stream")
        b = love.audio.newSource("s22.wv", "stream")
    end
    at(20, function() a:play() end)
    at(120, function() b:play(); print("SWITCH", a:isPlaying(), b:isPlaying()) end)
    at(500, function() stats("end"); love.event.quit() end)
    """, 510)
    l = taps.get(0, array.array("h"))
    pos = l.tobytes().find(s22[0::2].tobytes())
    check("starting a second stream stops the first (one music stream at a time)",
          ok_run(p) and lines(p, "SWITCH") == ["SWITCH\tfalse\ttrue"] and pos >= 0, p.stdout)

    p, taps, mix = run(root, "bye", """
    function love.load() m = love.audio.newSource("m22.wv", "stream"); m:setLooping(true) end
    at(20, function() m:play() end)
    at(120, love.event.quit)
    """, 130, extra=["-r"], capture=False)
    check("restart (lua_close and reboot, twice) with music playing: no leak, no crash",
          p.returncode == 0 and "leak" not in p.stderr and "grew" not in p.stderr, p.stderr[-300:])


def main():
    if HOST is None or not os.path.exists(HOST):
        print(__doc__)
        return 2
    with tempfile.TemporaryDirectory() as root:
        data = assets(root, FFMPEG is not None)
        scenarios(root, data)
    failed = [n for n, ok, _ in results if not ok]
    print("\n%d checks, %d failed" % (len(results), len(failed)))
    if failed:
        return 1
    return 77 if FFMPEG is None else 0


if __name__ == "__main__":
    sys.exit(main())
