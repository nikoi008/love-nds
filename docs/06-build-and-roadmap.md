# 6. Build and packaging

## 6.1 Developer workflow

Windows:

* **`install.bat`** (double-click, once):
  * installs Pillow if it is missing;
  * builds the runtime with BlocksDS if it is installed in `C:\msys64` (or
    `MSYS2_ROOT`);
  * builds every example into `out\`.
* **`build.bat`**: drag a game folder onto it to get `out\<game>.nds`.
  * Several folders at once work too.
  * With no arguments it builds `examples\*` and `games\*`.
  * After a single build it starts melonDS if it is found: `MELONDS`
    variable, `PATH`, or `Downloads\melonDS*`.

Any OS:

```
python tools/lovends/lovends.py build mygame/ -o mygame.nds
python tools/lovends/lovends.py stage mygame/ out/     # convert only (host tests)
python tools/lovends/lovends.py info  mygame.nds       # list a ROM's files
```

**Host dependencies:** Python ≥ 3.8 and Pillow ≥ 9.1, with FreeType for
fonts. ndstool, BlocksDS and a C compiler are **not** needed to package
games.

lovends needs a runtime ROM. It uses the newer of:
* `runtime/runtime.nds` (built from source by `runtime/build.sh` or
  `install.bat`),
* `tools/lovends/runtime/love-nds.nds` (prebuilt and committed).

`--runtime` overrides this. **After changing the runtime, copy the new
`runtime/runtime.nds` to `tools/lovends/runtime/love-nds.nds` before
committing**, so users without BlocksDS get it. A runtime built before
audio support lacks the `LNDS-AUDIO-1` marker, and lovends warns when a
game with sounds is packaged against it.

## 6.2 Pipeline

1. **Scan.** Walk the game directory and skip:
   * version control and editor files (`.git`, `*.psd`, `*.aseprite`, …),
   * Python files, `test-input.txt`,
   * the `"ignore"` patterns of `lovends.json`.

   The title comes from `lovends.json`, then `conf.lua`'s `t.window.title`,
   then the directory name.
2. **Convert:**

   | Source | Output | How |
   |---|---|---|
   | PNG, JPEG, BMP, GIF, WebP, TGA | `name.ext.dtex` | Pillow decode → format choice (docs/03 §3.3) → median-cut quantisation if needed → power-of-two padding |
   | TTF, OTF | `name.ttf@SIZE.dfnt` | FreeType via Pillow, antialiased (A5I3 atlas). Sizes: literal `newFont` arguments in the code plus `lovends.json` |
   | default font sizes other than 12 | `.lovends/default@SIZE.dfnt` | the same, from DejaVu Sans |
   | `.lua`, JSON, text, other files | copied | |
   | WAV, OGG, MP3, FLAC, M4A, Opus, WavPack | `.wav` (effects) or `.wv` (music) | pure Python for WAV effects; ffmpeg for the rest and for WavPack encoding. See [08-audio.md](08-audio.md) |

   * Original images stay in the ROM so that `love.filesystem.read` still
     returns them (`"strip_originals": true` removes them).
   * TrueType files are left out, because the DS only needs the atlases
     (`"keep_font_files": true` keeps them).
   * Characters: ASCII, plus every non-ASCII character in the game's Lua
     strings and text files, plus U+FFFD.
3. **ROM.** lovends reads the runtime ROM and keeps the header, the
   ARM9/ARM7 binaries and the DSi sections. It writes:
   * a NitroFS with the converted files (FNT/FAT, sorted; files before
     directories),
   * a version 0x103 banner (title, subtitle, author, and a 32×32 icon
     from `"icon"`, or a default heart).

   It regenerates the header CRC, the banner CRCs, the five HMAC-SHA1
   section hashes and the SHA-1 header signature.
   `tests/test_ndsrom.py` rebuilds an ndstool ROM byte for byte.
4. **Report:** every image's format and VRAM cost, every font's atlas
   size, quantisation notes, missing glyphs, and the total VRAM of all
   images if it is above 256 KB.

### lovends.json (all keys optional)

```json
{
  "title": "My Game", "subtitle": "a love-nds game", "author": "me",
  "icon": "gfx/icon.png",
  "fonts": { "fonts/pixel.ttf": [8, 16] },
  "default_font_sizes": [16, 24],
  "font_charset": "ascii",
  "images": { "gfx/bg*.png": { "truecolor": true }, "gfx/glow.png": { "alpha": "smooth" } },
  "ignore": ["docs/*", "*.wav"],
  "strip_originals": false,
  "keep_font_files": false,
  "truecolor": false,
  "dsi_only": false,
  "audio": { "sfx_rate": 22050, "music_rate": 32000, "stream": ["music/*"] }
}
```

* `font_charset` is `"ascii"`, `"latin1"`, or a string of extra
  characters.
* Image `alpha` is `"auto"`, `"smooth"` (A3I5/A5I3) or `"binary"`.
  `dither` is a boolean.
* `dsi_only` (or `build --dsi-only`) makes a DSi-only ROM: the Lua heap can
  grow to about 12 MB, and the game shows an error in DS mode. See
  [04-memory.md](04-memory.md#44-dsi-mode-16-mb).

## 6.3 Runtime build (BlocksDS)

```
C:\msys64\usr\bin\bash.exe -lc 'bash /c/.../love-nds/runtime/build.sh'
```

* `runtime/Makefile` builds **both CPUs** with BlocksDS' `rom_arm9arm7`
  makefiles (`Makefile.arm9`, `Makefile.arm7`), passing our sources and
  flags (`LUA_32BITS=1`, `LNDS_LUA51_TOSTRING`, `-Wextra`) as variables,
  then joins them with `ndstool`. The ARM7 is our own sound driver
  (`runtime/arm7`) plus the WavPack decoder (`runtime/vendor/wavpack`),
  not `arm7_maxmod`. `runtime/build.sh` prints both ELF sizes.
* `prelude/*.bin` (the Lua prelude and the built-in font) are embedded by
  bin2c.
* `GAME=../examples/x` puts a game into the runtime ROM's own NitroFS,
  for quick tests without lovends.

## 6.4 Testing

| Tool | Where | What |
|---|---|---|
| `tools/test.sh` | any POSIX shell with gcc, libpng, Python + Pillow | Host build of the runtime with ASan/UBSan; lovends unit tests; the API suite (`tests/api`) and the error-handler test packaged with lovends; every example run 180 frames with scripted input, with checks that the renderer's polygon/vertex accounting matches what reached the "hardware", that `lua_close` frees all memory, and that 3 boots do not grow malloc use |
| `tools/dscheck.sh` | Linux with an AArch64 gcc (ILP32) and a BlocksDS install | Every DS source compiled against the real libnds/maxmod/picolibc headers at `-O2 -Wall -Wextra`; every external symbol looked up in the BlocksDS ARM libraries |
| `tools/verify.ps1` | the Windows machine with BlocksDS + melonDS | Real build (warnings, sizes), lovends packaging of every example and the API suite, melonDS screenshots → `docs/verify/latest/` |

# 7. Roadmap

Each milestone ends with a clean build (`-Wall -Wextra`, zero warnings), a
recorded `arm-none-eabi-size`, demo ROMs and a melonDS run. Status is
tracked in [verification.md](verification.md).

| # | Deliverable | Status |
|---|---|---|
| 0 | Toolchain spikes, Lua size and speed measurements | done |
| 1 | Runtime skeleton: video, input, vblank loop | done (melonDS) |
| 2 | Lua integration: capped allocator, NitroFS `main.lua`, error screen, prelude | done (melonDS) |
| 3 | `love.run`, callbacks, primitives, transforms, scissor, keyboard/mouse/touch, timer, math, event, window, system | done (host build + DS header check); **needs `verify.ps1`** |
| 4 | lovends: images, fonts, ROM writer; `newImage`, Quad, `draw`, fonts, `print`/`printf`, Text, filesystem | done (host build + DS header check); **needs `verify.ps1`** |
| 5a | Audio: WAV effects + WavPack music on the ARM7 (the Raylib-DS method), lovends audio conversion; ARM9 optimisation (no soft-float in the draw bindings, quad cache, `luaV_execute` in ITCM, ARM-mode decoder) | done on the host (audio suite 24/24 bit-exact against a model of the sound chip); **ARM7 build, ITCM and speed gains need `verify.ps1` and a DS** |
| 5b | Save directory (FAT/SD): works (tested by the user on an SD image). SpriteBatch: native, in C | done; SpriteBatch **needs a run on a DS** |
| 5c | On-device profiler, first optimisation round (see below) | done on the host and in the DS build; **timings on a DS to be taken** |
| 6 | Sub-screen roles: **both screens as 3D screens done** (dual-screen mode, below; needs a run on melonDS / a DS), canvas done (software, host-tested; needs a run on melonDS / a DS), screen off still to do. On-device test report, performance work (ITCM placement, precompiled prelude), more examples | partly done |

**Why audio does not use maxmod:** its `mmStream` only supports 8- and
16-bit PCM (the ADPCM stream format is compiled out in BlocksDS 1.21.1), so
music would be uncompressed. The WavPack-on-ARM7 method from Raylib-DS
gives lossless compression at no ARM9 cost, so love-nds uses it
([08-audio.md](08-audio.md)).

## First optimisation round (2026-12-05)

The profiler (docs/05) showed `draw` taking 26 ms for 197 sprites. Findings
and changes, none of them measured on a DS yet:

* **The profiler's own Lua hook was slowing the game.** Lua 5.4 sends every
  instruction through a trace check while a hook is installed. The sampling
  is now off by default.
* **BlocksDS compiles ARM9 C code as Thumb.** Thumb-1 has no 64-bit
  multiply instruction, so every `(int64_t)a * b` in the renderer was a call
  to `__aeabi_lmul` (276 of them in `r3d.o`, four per transformed vertex).
  Files named `*.arm.c` are built in ARM mode by the BlocksDS makefile, so
  `gfx/r3d.arm.c`, `core/trig.arm.c`, `lnds/l_spritebatch.arm.c` and
  `lnds/l_math.arm.c` now use `smull` inline (0 library calls).
* **SpriteBatch in C** (`lnds/l_spritebatch.arm.c`, `r3d_draw_pquads`): the
  corners of each sprite are computed once, when it is added. Drawing the
  batch is one call; runs of opaque sprites share one polygon format and one
  Begin/End, each sprite keeps its own depth step.
* **`love.graphics.draw`**: the Image and Quad checks compare the metatable's
  address instead of looking it up by name in the registry; arguments that
  were not passed are not asked for; sprites without rotation or shear
  transform four corner values with 4 multiplications instead of 16.
* **`love.math.random`** no longer uses doubles (a double division and
  multiplication are thousands of cycles in software): same results, bit for
  bit (checked over 20 million values), with integer arithmetic.

Not done (needs numbers first): a pool allocator for small Lua objects,
placing the draw path in ITCM, an ARM-mode Lua core.

## Dual-screen mode (2026-12-05)

`love.nds.setDualScreen(true)` / `t.nds.dualscreen = true`: `love.draw` is the
top screen and `love.draw_screen_1` the bottom screen, alternating frames
(30 fps each). Off by default: the bottom screen stays the console.
`setDualInterval(n)` changes the share: the bottom screen is drawn once every
`n` frames (0: only on `redrawBottom()`), the top screen in the rest, up to
60 fps. When the scene does not change from one frame to the next the
capture is not copied again.

Implementation (`core/plat_ds.c`, `lnds_plat_dual_*`):

* The 3D engine feeds one screen per frame (`lcdMainOnTop` / `lcdMainOnBottom`
  chosen per frame) and its output is captured with display capture
  (`REG_DISPCAPCNT`, 3D only, 256x192) into VRAM D, which is mapped as LCD.
* Right after the vblank that showed a frame, the previous capture is copied
  (DMA, 96 KB, inside vblank) to VRAM C, which the sub engine shows as a
  16-bit bitmap on BG3 on the *other* screen.
* Why a copy: capture needs an LCD-mapped bank, and only C can be a sub-engine
  background, so the two banks cannot swap roles.
* The sub-engine console lives in C; it is re-created when the mode is turned
  off, on an error and on a restart.
* Host test build: the two screens are kept as images, the example screenshots
  come out as `frame_N_top.png` and `frame_N_bottom.png`. The capture, the
  bank mapping and the timing are DS hardware behaviour that the host build
  does not model.

## Canvas (2026-12-05)

`love.graphics.newCanvas` / `setCanvas` / `Canvas:renderTo`, drawn by the CPU
(`gfx/cv.arm.c`) and shown by the 3D engine from texture slot 2 (VRAM banks C
and D, double-buffered). Details in docs/03-graphics.md §3.8, limits in
docs/05-api.md. All canvases share 128 KB; canvases and dual-screen mode
exclude each other. The sub-screen console now lives in VRAM bank H.
