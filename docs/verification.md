# Verification log

Legend:
* **[V]** verified by building with BlocksDS, or by inspecting its output
* **[E]** observed in melonDS 1.1 only
* **[H]** verified on real hardware
* **[T]** tested in the host test build (`runtime/host`, `tools/test.sh`): the
  portable runtime code compiled for the PC and run headlessly with a
  software model of the DS 3D rules. This is not a DS build
* **[C]** checked against the BlocksDS 1.21.1 headers and ARM libraries with
  `tools/dscheck.sh`: type check plus symbol resolution. This is not an ARM
  build
* **[ ]** not yet verified

No hardware testing has been done yet, so nothing is **[H]**.

## Milestone 1: runtime skeleton (`runtime/`)

Build: `C:\msys64\usr\bin\bash.exe -lc 'bash /c/.../love-nds/runtime/build.sh'`
(today: `install.bat`). M2 screenshots: `docs/img/m2/`.

| Check | Result |
|---|---|
| Clean build, `-Wall -Wextra` | 0 warnings, 0 errors **[V]** |
| `arm-none-eabi-size build/runtime.elf` | text 47,116 B, data 128 B, bss 7,152 B **[V]** |
| ROM size `runtime.nds` | 115,200 B **[V]** |
| Boots in melonDS, title bar | `[60/60]` **[E]** |
| CPU time per frame (demo scene, 15 draws / 44 polys / 176 verts) | 1,167 µs of 16,667 µs (7 %) **[E]** |
| Dropped draws | 0 **[E]** |

Screenshot (captured with `tools/capture.ps1`): `docs/img/m1_demo.png`

Visually confirmed in the screenshot **[E]**:

* Top-left origin and 1 unit = 1 pixel: shapes appear at the coordinates the
  demo passes in.
* Painter's order: later draws are on top (green over red, white player quad
  over green).
* Alpha blending: the overlap of the two 160/255-alpha rectangles is blended.
* `rect_line` (2 px), `line` (8-line fan), `circle_fill`, and `circle_line`
  (3 px) all render.
* Transform stack: the textured sprite is translated, rotated, and scaled.
  Its angle differs between two captures taken seconds apart, so rotation is
  animating.
* GL_RGBA texture upload, transparent texels, and the vertex-colour tint path.
* Bottom-screen console with live stats.

**Not yet verified:**

* **[ ]** D-pad/A/B/touch handling. Synthetic key and mouse events sent from
  the capture script did not reach melonDS (the capture was identical to the
  baseline), so the input path is untested beyond compiling. Manual test:
  * D-pad moves the white square.
  * A cycles its colour.
  * Holding B freezes the rotation.
  * Stylus shows a dot.
* **[ ]** The no$gba debug log (`nocashMessage`) output.
* **[ ]** Behaviour at the polygon / vertex limits (`dropped` counter path).
* **[ ]** Real hardware.

**Measurement caveat:** `cpu` is measured from after `swiWaitForVBlank` to
after `glFlush`. It covers CPU time spent issuing commands, not the
geometry-engine time, which runs in parallel.

## Milestone 2: Lua runtime (runtime/, examples/hello/)

Lua 5.4.7 with LUA_32BITS=1 (chosen from the spike benchmark). Game source is packed into NitroFS from NITROFSDIR (default examples/hello; override with make GAME=...).

| Check | Result |
|---|---|
| Clean build, -Wall -Wextra | 0 warnings, 0 errors [V] |
| arm-none-eabi-size build/runtime.elf | text 247,116 B, data 292 B, bss 11,136 B [V] |
| ROM size runtime.nds | 320,512 B [V] |
| main.lua and require("util") load from NitroFS | demo draws and runs [E] |
| Frame rate, demo game | 60 fps, about 4.2 ms frame work [E] |
| Lua heap in use, demo game | about 34 KB [E] |
| Error path: error raised in love.update on frame 30 | error screen shown [E] |
| Restart after error (LNDS_TEST_AUTORESTART) | not confirmed [ ] |
| Lua heap after lua_close | not confirmed [ ] |

Lua integer vs float benchmark (luabench spike, melonDS; screenshots in docs/img/luabench/): the 32-bit build is 1.15-1.57x faster on every test and uses about half the peak heap, so LUA_32BITS=1 is the default.

Known issues / not verified:

* [ ] Automatic restart after an error is untested.
* [ ] Input (START, SELECT, stylus) was not exercised live.
* [ ] Traceback on the top screen is not wrapped, so long lines are cut at the screen edge.
* [ ] Real hardware.

## Milestones 3 and 4 (2026-11-12/13): host-tested, DS build pending

This session's sandbox has no network and no ARM compiler, so this work was
tested in two other ways:

* the host build **[T]**,
* checks against the real BlocksDS install, which the user made available
  read-only **[C]**.

**The next step is `tools/verify.ps1` on the Windows machine.** It
performs the real BlocksDS build, packages everything and takes melonDS
screenshots into `docs/verify/latest/`. The tables below should then be
updated.

| Check | Result |
|---|---|
| Host build of the whole portable runtime + Lua, `-Wall -Wextra`, ASan + UBSan | 0 warnings, no sanitizer reports **[T]** |
| `tools/dscheck.sh`: 56 DS sources at `-O2 -Wall -Wextra` against libnds/maxmod/picolibc headers | 0 diagnostics **[C]** |
| `tools/dscheck.sh`: external symbols of the love-nds objects | 261 referenced, all defined in libnds9 / libmm9 / picolibc / libgcc (or the runtime itself) **[C]** |
| lovends unit tests (texture formats, font atlases, charset collection, ROM writer) | 20 pass **[T]** |
| ROM writer vs ndstool: parse `runtime/runtime.nds` (built by ndstool), rebuild from its parts | byte-identical, all CRCs, HMACs and the header SHA-1 match **[V]** |
| API suite `tests/api` (10 suites, packaged with lovends) | 82 pass **[T]** |
| `love.errorhandler`: called with the error stack, its loop runs and quits | pass **[T]** |
| Examples hello, primitives, input, sprites, text, breakout: 180 frames with scripted input | no errors, 0 dropped draws **[T]** |
| Renderer accounting: polygons/vertices counted by r3d equal those received by the model "hardware", every frame | match in all runs **[T]** |
| `lua_close` returns every byte; 3 consecutive boots | Lua heap 0 B after close, malloc use unchanged **[T]** |

Screenshots from the host build (software model, not the DS):
`docs/img/host/*.png`.

**Not verified, and what could differ on the DS:**

* **[ ]** The ARM build itself: warnings, code size, and whether the code
  still fits the 450 KB code budget. The prelude (20 KB source) and the
  built-in font (18 KB) are new rodata.
* **[ ]** Texture upload of every DTEX format through
  `glTexImageNtr2D`/`glColorTableNtr`, colour-0 transparency, and
  A3I5/A5I3 alpha. The host model decodes these formats itself, following
  GBATEK.
* **[ ]** Scissor implemented as viewport + projection: does the geometry
  engine clip exactly at the viewport edge as expected?
* **[ ]** Thin lines as degenerate triangles (the gl2d technique), and
  `POLY_RENDER_1DOT_POLYS` for single-pixel points.
* **[ ]** Translucent polygon-ID behaviour for text and outlines.
* **[ ]** Screen swap (`lcdMainOnBottom`) with the console, lid sleep
  control (`enableSleep`/`disableSleep`), battery level.
* **[ ]** Performance: cost per glyph, prelude parse time at boot, frame
  time of the sprites example (233 draws), RNG and noise speed with soft
  floats.
* **[ ]** Memory on the DS: the host figures are 64-bit. On the DS a
  TValue is 8 bytes and a pointer 4.

Fixed during this work (found by the host build and dscheck):

* Undefined behaviour from shifting negative values left in fixed-point
  code (UBSan).
* Thin lines: 1 px wide quads round to zero-area polygons.
  * The DS draws those as lines (the M1 melonDS screenshot shows the line
    fan), but the first host model did not.
  * The renderer now sends thin lines explicitly as degenerate triangles
    (gl2d's method, 3 vertices instead of 4).
  * The host model draws degenerate polygons as lines, as the DS does.
* `quad_t` clashing with a glibc type.
* `snprintf` truncation warnings that only appear at `-O2` with picolibc's
  fortified headers.
* First FPS reading counting two frames at time zero.

## First real build of Milestones 3 and 4 (2026-11-15)

Built on the Windows machine with BlocksDS 1.21.1, from the same sources
that passed the host tests and `dscheck.sh`. The build was run through the
one-off `build-aphid-attack.bat`, now replaced by `install.bat`/`build.bat`.

| Check | Result |
|---|---|
| Runtime build with BlocksDS (`runtime/build.sh`) | built, `runtime.nds` 435,200 B **[V]** |
| `arm-none-eabi-size runtime.elf` | text 362,020 B, data 292 B, bss 36,488 B: within the 450 KB code budget **[V]** |
| ROM writer vs this new ndstool ROM | byte-identical rebuild (test_ndsrom, now using `tools/lovends/runtime/love-nds.nds`) **[V]** |
| Aphid Attack packaged by lovends against it | `aphid-attack.nds` 517,120 B **[V]** |
| Build warnings | not recorded (the console output was not saved): **[ ]** |
| Running the M3/M4 ROMs in melonDS | **[ ]** (run `tools/verify.ps1` for screenshots) |

That ROM is now the prebuilt runtime in `tools/lovends/runtime/love-nds.nds`,
so games can be packaged without BlocksDS. **It is the pre-audio runtime.**

## Audio and optimisation (2026-11-19)

Written and tested in the sandbox, which has no ARM compiler. Nothing here
has been built for the DS yet.

| Check | Result |
|---|---|
| `tools/test.sh`, everything | all pass **[T]** |
| Audio suite `tests/audio`: real ARM9 feeder + real ARM7 driver + real WavPack decoder against a software model of the sound chip | 24/24 pass: mono, stereo, looped and 20 s music bit-exact; pause/resume/stop/restart; 20 sources on 14 voices; volume, pan, pitch; no leak across restarts **[T]** |
| API suite (now with `t_audio`) | 94 pass **[T]** |
| lovends tests (22 new for audio conversion) | 42 pass **[T]** |
| float32 → fixed conversions vs the float code | 1,024,000 random + edge values: 16.16 identical, colour within 1/255, angle within 2/32768 turn **[T]** |
| `tools/dscheck.sh`: 59 ARM9 + 10 ARM7 sources | 0 diagnostics; 297 / 64 external symbols all found in the BlocksDS libraries (2 ARM7 asm symbols checked by name only) **[C]** |
| Combined ARM9+ARM7 Makefile | dry run only (`make -n`) **[ ]** |
| ARM7 ELF builds and fits | **[ ]** (expected about 34 KB text, from Raylib-DS) |
| `luaV_execute` placed in ITCM, ARM-mode WavPack files, ITCM size | **[ ]** |
| Sound on a DS / melonDS; decode keeps up (`underruns` = 0) at 32 kHz stereo | **[ ]** |
| Speed-up of the draw bindings (about 80 soft-float operations removed per `draw` with a quad, by operation count) | **not measured** **[ ]**: compare `love.nds.getCPU()` on `examples/sprites` before and after |

To close the open rows: run `install.bat` (rebuilds the runtime with the
ARM7 driver), `tools/verify.ps1`, then `examples/audio` in melonDS and on
the DS.

## First real build with audio (2026-12-05)

Built on the Windows machine with BlocksDS 1.21.1 (`runtime/build.sh`).

| Check | Result |
|---|---|
| Combined ARM9+ARM7 build | builds, no warnings in the log **[V]** |
| `arm-none-eabi-size` | ARM9 text 379,356 B (budget 450 KB); ARM7 text 36,644 B, bss 7,912 B **[V]** |
| `runtime.nds` | 448,000 B, now copied to `tools/lovends/runtime/love-nds.nds` **[V]** |
| `LNDS-AUDIO-1` marker | was dropped by the linker (`--gc-sections`), so lovends warned for every audio game; fixed by referencing it from `lnds_open_audio` **[V]** |
| `examples/audio` and `examples/sprites` packaged | OK, no warning **[V]** |
| Sound in melonDS / on a DS, `underruns`, ITCM placement, speed gain | **[ ]** still to do |

## SD save support (2026-12-05)

| Check | Result |
|---|---|
| `runtime/build.sh` with the save layer (`fs.c`, `plat_ds.c`: `fatInitDefault`, `fat:/love/data/<identity>/`) | builds, no warnings; ARM9 text 383,960 B **[V]** |
| New API tests (`t_filesystem`: write, append, remove, mkdir, listing, save-over-game, File "w"/"a") and `examples/save` | written; they need the host build (`tools/test.sh -w` simulates the SD) and were **not run**: this machine has no host compiler with libpng **[ ]** |
| On an SD image in melonDS / on a DS | saving works (user-tested, 2026-12-05) **[V]** |

## SpriteBatch (2026-12-05)

| Check | Result |
|---|---|
| Runtime rebuild with the prelude's SpriteBatch | builds, no warnings **[V]** |
| `t.sprite_batch` in `tests/api/t_graphics.lua`; the SpriteBatch code smoke-tested under plain Lua 5.4 with a stubbed `love.graphics` | stub test passes **[T]**; the real API suite has **not been run** (no host compiler with libpng here) **[ ]** |
| Drawing a batch on the DS / in melonDS | **[ ]** |

## Profiler (2026-12-05)

| Check | Result |
|---|---|
| Runtime build with `l_profile.c` (phase marks in `love.run`, sampling hook, console report, `getProfile`) | builds, no warnings; ARM9 text 393,304 B **[V]** |
| Numbers on a real DS (what the timings are for sprites / Aphid Attack) | **[ ]** first on-device reading still to be taken |
| Host tests (`t.profiler_api`) | written, **not run** (no host compiler here) **[ ]** |

## Optimisation round (2026-12-05)

A host test build now runs on the Windows machine (MinGW gcc, stub PNG writer
instead of libpng; not part of the repo). With it:

| Check | Result |
|---|---|
| API suite (`tests/api`, now 102 checks incl. save, SpriteBatch, profiler) | all pass **[T]** |
| Screenshots of `hello`, `primitives`, `sprites`, `text`, `input`, `spritebatch`, `save` before and after the changes | byte-identical **[T]** (`breakout` and `aphid-attack` use unseeded random numbers, so their frames differ from run to run) |
| 90 overlapping, rotated, scaled, tinted, translucent sprites drawn one by one and as a SpriteBatch | identical frames **[T]** |
| `love.math.random`: integer code vs the double code, 20,000,000 random cases (float result, and `floor(v * n)` for n up to 2^32) | 0 differences **[T]** |
| DS build (`runtime/build.sh`) | builds, no warnings; ARM9 text 406,248 B (budget 450 KB) **[V]** |
| `__aeabi_lmul` calls in the renderer object | 276 before, 0 after (280 inline `smull`/`smlal`/`umull`) **[V]** |
| Timings on a DS: draw phase of `examples/spritebatch`, `sprites`, `aphid-attack` | **[ ]** to be taken with the profiler (L+R+SELECT) |
| `tools/lovends` unit tests | 42 pass **[T]**. One had been failing since the audio runtime was copied in: the ROM writer put the DSi binaries on 16 KB boundaries, ndstool uses 1 KB (measured with ndstool 1.21.1 at nine ROM sizes). Fixed in `ndsrom.py`; the rebuild is byte-identical to ndstool's ROM again, and every ROM in `out\` was repackaged **[T]** |

## Dual-screen mode (2026-12-05)

| Check | Result |
|---|---|
| Host build: `examples/dualscreen` with scripted stylus and A-button toggle: both screens show their own scene, toggling off draws only `love.draw()`, toggling on again works | screenshots checked **[T]** |
| API test `dual_screen_api` (toggle, remembered main screen) | 103 API tests pass **[T]** |
| DS build with the capture, DMA and sub-engine bitmap code | builds, no warnings **[V]** |
| On melonDS / a DS: both screens show their picture, no flicker or tearing, toggle off restores the console, error screen still works | **[ ]** not run yet |
| Host: `examples/dualscreen` with the interval changed from 2 to 3 and the profiler on: the profiler overlay reports top 39 / bottom 22 fps at a 61 Hz loop (expected 40 / 20) **[T]** |

## Canvas (2026-12-05)

| Check | Result |
|---|---|
| A busy scene (tiled SpriteBatch, rotated / scaled / tinted / translucent sprites, filled and outlined shapes, lines of several widths, polygons, ellipses, arcs, text with alpha, scissor) drawn straight to the screen and through a 256x192 canvas | 21 of 49,152 pixels differ, all on one-pixel edges (tie-breaking at pixel centres): colours, blending, texture sampling and text match **[T]** |
| API tests `t_canvas` (15: create, query, release, size and memory limits, target round trip, `renderTo` with errors, clear, fill, blending, scissor, transform, canvas into canvas, self-draw error, draw to screen / quad / SpriteBatch, no hardware budget used, target reset by present) | 119 API tests pass **[T]** |
| Existing examples and the SpriteBatch scene | screenshots unchanged **[T]** |
| Fuzz: 216,000 random shapes, sprites and transforms (far outside the canvas, negative scales, huge radii, random scissors) on 144 canvases of odd sizes (1x1 to 1024x16 and 7x300) | no crash, no write outside any bitmap (guard areas) **[T]** |
| DS build with `cv.arm.c`, `l_canvas.c`, `cv_vram_ds.c` | builds, no warnings; ARM9 text 437 KB (budget 450 KB) **[V]** |
| On melonDS / a DS: canvas shows, changes show in the same frame, no flicker, content kept between frames, console still works (it moved to bank H), `examples/canvas` | **[ ]** not run yet |
