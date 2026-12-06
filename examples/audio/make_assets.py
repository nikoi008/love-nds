"""Generate the example's sounds (run once; the files are committed).

    python make_assets.py

Needs only the standard library, plus ffmpeg for music/theme.wv (WavPack).
The effects are WAV files; boom.wav is stereo 44.1 kHz on purpose, so that
lovends has something to convert (it becomes mono 22.05 kHz in the ROM).
"""
import array
import math
import os
import random
import shutil
import subprocess
import wave

HERE = os.path.dirname(os.path.abspath(__file__))


def write(path, samples, rate, channels=1):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with wave.open(path, "wb") as w:
        w.setnchannels(channels)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(samples.tobytes())


def clip(v):
    return max(-32768, min(32767, int(v)))


# blip: a short square-wave beep, 22.05 kHz mono
rate = 22050
n = int(rate * 0.12)
s = array.array("h", [clip((1 if (i * 880 // rate) % 2 == 0 else -1) * 9000 * (1 - i / n) ** 1.5) for i in range(n)])
write(os.path.join(HERE, "sfx", "blip.wav"), s, rate)

# laser: a falling sweep, 22.05 kHz mono
n = int(rate * 0.35)
ph, s = 0.0, array.array("h")
for i in range(n):
    f = 1800 * (1 - i / n) ** 2 + 120
    ph += 2 * math.pi * f / rate
    s.append(clip(9000 * math.sin(ph) * (1 - i / n)))
write(os.path.join(HERE, "sfx", "laser.wav"), s, rate)

# boom: noise burst with a falling thump, stereo 44.1 kHz
rate = 44100
n = int(rate * 0.7)
rnd = random.Random(3)
s = array.array("h")
ph = 0.0
for i in range(n):
    env = (1 - i / n) ** 2
    ph += 2 * math.pi * (140 * (1 - i / n) + 40) / rate
    v = env * (7000 * math.sin(ph) + rnd.uniform(-1, 1) * 6000)
    s.append(clip(v))
    s.append(clip(v * 0.8 + rnd.uniform(-1, 1) * 800 * env))
write(os.path.join(HERE, "sfx", "boom.wav"), s, rate, 2)

# theme: a looping chiptune, 16 kHz stereo, 12 s (8 bars at 160 bpm)
rate = 16000
bpm = 160
beat = 60.0 / bpm
bars = 8
total = int(rate * beat * 4 * bars)
notes = [0, 3, 7, 10, 12, 10, 7, 3]           # minor pentatonic arpeggio, in semitones
roots = [0, 0, 5, 5, 3, 3, 7, 7]              # one root per bar
mel = array.array("h")


def hz(semi):
    return 220.0 * 2 ** (semi / 12.0)


for i in range(total):
    t = i / rate
    step = int(t / (beat / 2))                  # eighth notes
    bar = min(bars - 1, int(t / (beat * 4)))
    root = roots[bar]
    f = hz(root + notes[step % len(notes)] + 12)
    frac = (t % (beat / 2)) / (beat / 2)
    arp = (1 if (t * f) % 1.0 < 0.5 else -1) * 3800 * (1 - frac) ** 1.2
    bf = hz(root - 12)
    bass = (4.0 * abs(((t * bf) % 1.0) - 0.5) - 1.0) * 5200
    kick = math.sin(2 * math.pi * (60 + 90 * math.exp(-frac * 9)) * (t % beat)) * 6000 * math.exp(-(t % beat) * 14) \
        if int(t / beat) % 2 == 0 else 0
    pan = 0.5 + 0.35 * math.sin(2 * math.pi * t / (beat * 8))
    l = clip(arp * (1 - pan) * 1.6 + bass * 0.7 + kick)
    r = clip(arp * pan * 1.6 + bass * 0.7 + kick)
    mel.append(l)
    mel.append(r)
tmp = os.path.join(HERE, "music", "theme.src.wav")
write(tmp, mel, rate, 2)
ff = shutil.which("ffmpeg")
if ff:
    subprocess.run([ff, "-v", "error", "-y", "-i", tmp, "-c:a", "wavpack", "-compression_level", "0",
                    os.path.join(HERE, "music", "theme.wv")], check=True)
    os.remove(tmp)
    print("wrote music/theme.wv")
else:
    print("ffmpeg not found: music/theme.src.wav left for lovends to convert")
print("done")
