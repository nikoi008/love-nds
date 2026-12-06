# 8. Audio

The audio design follows the method of the Raylib-DS project: **short sounds
are plain WAV files played by the DS sound hardware; one long track at a
time is a WavPack (`.wv`) file decoded on the ARM7.** The ARM7 is otherwise
idle, so the music costs the game (which runs on the ARM9) almost nothing.

```
 ARM9 (the game)                              ARM7 (sound CPU)
 ┌──────────────────────────┐   shared RAM    ┌───────────────────────────────┐
 │ love.audio / Source (Lua)│  lnds_ipc_t     │ snd7.c: voices + music        │
 │ audio.c: 14 voices,      │ ◄────────────►  │ mstream.c + WavPack decoder   │
 │   music feeder           │ (mailboxes with │ hardware: 16 sound channels,  │
 │ reads .wv from NitroFS   │  sequence nos.) │   timers 0+1 as sample counter│
 └──────────────────────────┘                 └───────────────────────────────┘
```

## 8.1 What plays how

| | Effects | Music |
|---|---|---|
| Format on the DS | mono WAV, 8 or 16 bit PCM | WavPack 4.x lossless, mono or stereo |
| Where the samples live | in RAM (`malloc`), read by the sound hardware | the ARM9 feeds a 32 KB input ring from NitroFS; the ARM7 decodes into two 4096-sample ring buffers |
| Simultaneous | 14 (hardware channels 2–15); the oldest non-looping one is replaced | **1** (channels 0 and 1) |
| Limit per sound | 1 MB | none (it is streamed) |
| Pitch, volume, pan | live, per Source | live, per Source (pan for mono files) |
| Cost to the ARM9 | none while playing | reading ~8 KB from the card per frame, about 30–60 KB/s |

Stereo music uses two hardware channels, panned hard left and hard right
(the DS has no stereo samples), so it takes the place of two effect voices:
effects get 14 voices and the stream always keeps channels 0 and 1.

## 8.2 What a game writes

```lua
local hit  = love.audio.newSource("sfx/hit.wav", "static")    -- effect
local bgm  = love.audio.newSource("music/theme.ogg", "stream") -- music
bgm:setLooping(true)
bgm:play()
hit:setPitch(1.2); hit:play()
```

* lovends decides how each audio file is stored (§8.3). The game's code does
  not change: `newSource("music/theme.ogg")` finds `music/theme.ogg.wv` by
  itself. The lookup order is `<name>.wv`, `<name>.wav`, then `<name>`.
* Everything in `love.audio` and `Source` that makes sense on the DS works
  (docs/05-api.md). `love.nds.audioStats()` shows the driver's state: `available`, busy
  `voices`, the `music` state, `underruns`, `starved`, `samplesPlayed`,
  `ringFree`.

## 8.3 What lovends does with audio files

| Source file | Result in the ROM |
|---|---|
| `.wav` that is already mono, ≤ `sfx_rate`, 8/16 bit | unchanged |
| `.wav` stereo / too fast / 24-bit / float | `<name>.wav`, rewritten (mono, resampled, 16 bit) |
| `.ogg` `.mp3` `.flac` `.m4a` `.opus` short | `<name>.<ext>.wav` |
| long file of any kind | `<name>.<ext>.wv` |
| `.wv` | unchanged (checked) |

The originals are left out of the ROM, because the DS cannot play them.
`audio.keep_originals` keeps them.

**Short or long?** In this order:

1. the file is `.wv`: music;
2. it matches `audio.stream` / `audio.static` in `lovends.json`;
3. the code says `newSource("file", "static")` or `"stream"` with literal
   arguments;
4. it is `music_min_seconds` (default 10) long or longer: music;
5. otherwise: effect.

A file that is *forced* to be an effect but would take more than 1 MB of RAM
becomes music, with a warning.

**What the converter does** (`tools/lovends/lnds/audio.py`):

* Effects from WAV files are converted in pure Python: channels are averaged
  to mono and the sound is downsampled by area averaging (a box low-pass, so
  highs do not fold back as noise), never upsampled.
* Everything else, and all WavPack encoding, is done by **ffmpeg**:
  `install.bat` offers to install it (`winget install Gyan.FFmpeg`). Without
  ffmpeg, WAV effects still work and other files are reported and left out.
* Music keeps at most `music_channels` channels and `music_rate` Hz. Only
  rates the ARM7 decoder knows are produced (6000, 8000, 9600, 11025, 12000,
  16000, 22050, 24000, 32000, 44100, 48000 Hz).
* The default WavPack effort is "fast" (2 decorrelation terms). A higher
  level makes the file ~6 % smaller but makes the ARM7 do 3–8 times more work
  per sample, which is the wrong trade-off on a 33 MHz CPU.

```json
"audio": {
  "sfx_rate": 22050,          // effects are downsampled to at most this
  "sfx_bits": 16,             // 8 or 16
  "music_rate": 32000,        // music: at most this (then the nearest WavPack rate)
  "music_channels": 2,        // 1 or 2
  "music_min_seconds": 10,    // files this long or longer become music
  "music_level": "fast",      // "fast" | "normal" | "high"
  "stream": ["music/*"],      // force these to music
  "static": ["sfx/*"],        // force these to effects
  "keep_originals": false
}
```

**Size, honestly.** Lossless WavPack is large: roughly 45–60 % of the PCM
size, which is **about 3 MB per minute for 32 kHz stereo, 1.5 MB per minute
for 22 kHz mono**. That is why the defaults are conservative and why
`music_rate` / `music_channels` exist. ROMs run fine at tens of megabytes
in emulators and on flash carts.

## 8.4 How it works

**Shared memory.** The ARM9 creates one `lnds_ipc_t` (common/audio_ipc.h) and
sends its address to the ARM7 over a FIFO channel once. The two CPUs never
write the same cache line: every member is aligned to 32 bytes and has one
writer. The ARM9 flushes the lines it wrote and invalidates the ones the
ARM7 wrote; the ARM7 has no data cache. Parameters travel in mailboxes: the
ARM9 writes a voice's parameters, flushes them, and *then* increments a
sequence number; the ARM7 applies the parameters when the number changed and
reports it back in the same 32-bit word as the voice's busy bit, so the ARM9
can never see one without the other.

**Effects.** `audio.c` owns the 14 voices. `play()` takes a free voice (or
replaces the oldest), fills the mailbox and returns at once. When the ARM7
reports the voice idle after the start was applied, the Source becomes
stopped. Sample memory that the ARM7 might still read is freed three frames
after the stop.

**Music.** Each frame the ARM9 reads one 8 KB chunk of the `.wv` file into
the input ring (16 KB for the first fill) and publishes how many bytes it
wrote. The ARM7 keeps a ring of decoded samples about 97 % full ahead of the
hardware's play cursor, which it knows from a timer pair counting the
samples the hardware has played (TIMER0 overflows once per sample, TIMER1
counts those overflows). So a late vblank does not make the music stutter,
and `Source:tell()` is exact. Pause stops the channels and rotates the
unplayed samples to the ring's start, so resuming loses and repeats nothing.

**Looping.** For a looping stream the ARM9 keeps feeding the file again from
the start. The decoder stops at the length the file declares and reopens at
the next copy, so the loop is sample-exact. A WavPack file that does not
declare its length (streamed encodes) cannot loop and plays once.

**Fatal states are reported, not hidden.** A bad `.wv` file, or an ARM7 that
does not answer (a runtime built without the sound driver), makes
`love.audio.newSource` raise a clear error; a decoder that cannot keep up
shows in `love.nds.audioStats().underruns`.

## 8.5 Resources

| | |
|---|---|
| ARM9 RAM | 32 KB input ring + 16 KB output rings (allocated at the first stream), ~2.5 KB of shared structures, plus the samples |
| ARM7 | about 34 KB of code and 10 KB of data in its 64 KB work RAM (+32 KB shared WRAM); measured on the equivalent Raylib-DS ARM7 |
| Decode load | depends on the file; see `underruns` |
| Microphone (while recording) | a ring of 2 × the requested sample count (at least 2 KB, at most 256 KB); one ARM7 interrupt per sample (TIMER2) |

## 8.6 Verification

* `tests/audio/check.py` runs the **real ARM9 audio code, the real ARM7
  driver and the real WavPack decoder** in the host build, against a
  software model of the DS sound chip that records every sample each
  hardware channel plays. It checks that mono, stereo, looped and 20-second
  music come out **bit for bit** equal to the input, that pause/resume/
  stop/restart are exact, that effects play once and sample-exact, that 20
  sources share 14 voices, volume/pan/pitch behave, and that restarting the
  game with music playing leaks nothing (24 checks).
* The ARM7 sources are type-checked against the real libnds ARM7 headers and
  linked symbol-by-symbol against `libnds7.a` by `tools/dscheck.sh`.
* **Not yet verified:** the real ARM7 build; real sound hardware
  (timer-counter accuracy, DMA of the rings), decode speed on the 33 MHz
  ARM7 for 44 kHz stereo, and flash-cart read speed. Run
  `tools/verify.ps1`, then `examples/audio` on the DS or melonDS, and watch
  `underruns` and `starved` on the bottom screen.

## 8.7 Limits and differences from LÖVE

* One music stream at a time; starting another stops the first.
* Streamed sources can only `seek(0)`; effects can seek anywhere.
* No effects, filters, positional audio or queued sources. Those functions
  exist and raise an error that names them.
* `love.sound` has `SoundData` (mono, 8 or 16 bit) but no `Decoder`;
  `newSoundData(file)` reads WAV files only. `newSource` takes file names and
  SoundData.
* Recording is mono, 4000–32768 Hz, from the one microphone (§8.8).
* There is no MP3/OGG decoding on the DS: the ARM7 has no spare time for it
  (a software MP3 decoder would use most of it). lovends converts instead.

## 8.8 Recording

The microphone works as LÖVE's `RecordingDevice`, in DS mode and DSi mode:

```lua
local mic = love.audio.getRecordingDevices()[1]   -- nil if audio is unavailable
mic:start(8192, 8000)            -- keep up to 8192 samples, 8000 Hz, 16 bit, mono
...
local sd = mic:getData()         -- SoundData with what arrived since the last call, or nil
if sd then love.audio.newSource(sd):play() end
local loud = love.nds.getMicLevel()   -- 0..1, the last 1/60 s (love-nds extension)
```

* `start(samplecount = 8192, samplerate = 8000, bitdepth = 16, channels = 1)`
  returns `false` for stereo, bit depths other than 8 and 16, or rates
  outside 4000–32768 Hz. `samplecount` is the buffer: if the game reads less
  often, the oldest samples are dropped (at most 65536 are kept).
* `getData()` returns everything since the last `getData()` (or `start()`)
  as a SoundData, `stop()` returns the rest and stops, `getSampleCount()`
  is how many are waiting. `getSampleRate`, `getBitDepth`,
  `getChannelCount`, `isRecording`, `getName` as in LÖVE.
* `love.nds.getMicLevel()` is the loudness of the newest 1/60 s, read or
  not: the RMS level scaled so that a full-scale sine is 1, clamped to 0..1;
  0 when not recording. Good enough for blowing or shouting games: keep a
  recording running, ignore the data (it is dropped by itself), and compare
  the level with a threshold.
* `love.audio.newSource(soundData)` plays a copy of the samples as a static
  effect (up to 1 MB). `love.sound.newSoundData(samples, rate, bits)` makes
  one from scratch; `getSample`/`setSample` read and write -1..1 values.

**How it works.** `RecordingDevice:start` allocates a ring of signed 16-bit
samples and sends its address in a third mailbox (`lnds_ipc_t.mic`,
applied when `ctl.mic_seq` changes). The ARM7 powers the microphone on and
starts TIMER2 at the sample rate (TIMER0/1 are the music's sample counter,
TIMER3 is libnds' clock; libnds' own `soundMicRecord` uses TIMER1, so it is
not used). Each TIMER2 interrupt calls libnds' `micReadData16()`, which
reads the touch screen controller's 12-bit microphone input in DS mode and
the DSi microphone in DSi mode, stores the sample in the ring and publishes
the count. The ARM9 copies out what arrived, invalidating the ring's cache
lines first; the ring is twice the kept size, so the ARM7 never overwrites
samples while they are being copied. Stopping frees the ring three frames
later, after the ARM7 has stopped the timer.

**Cost.** One interrupt per sample on the ARM7: about 8000 per second at the
default rate. In DS mode each one is a short SPI transfer to the touch screen
controller. Higher rates take ARM7 time from the music decoder: if music
stutters while recording (`love.nds.audioStats().underruns` rises), record
at 8000 Hz.

**In melonDS.** Choose the microphone input in the emulator's settings. White
noise and WAV-file input are only fed while the "Mic" hotkey is held; an
external microphone is always on.

**Verified:** the host build has a simulated microphone (a 440 Hz sine at a
quarter of full scale; `LNDS_HOST_MIC=silent` makes it silent) and
`tests/api/t_sound.lua` checks SoundData, `newSource(SoundData)`,
RecordingDevice and the level. `examples/mic` records and plays back in
melonDS 1.1 in DS and DSi mode (white-noise input). **Not yet verified:**
real hardware (microphone gain, ARM7 load with music playing at the same
time).
