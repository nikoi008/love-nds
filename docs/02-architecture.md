# 2. Architecture

## 2.1 Overview

```
 Host (PC)                                   Nintendo DS
 mygame/                                     ARM9: love-nds runtime (prebuilt)
   main.lua conf.lua                          ┌───────────────────────────────┐
   gfx/*.png fonts/*.ttf data/*               │ Lua 5.4 VM (LUA_32BITS)       │
        │                                     │  └ prelude: compat, love.run, │
        ▼                                     │    Text, filesystem helpers   │
 lovends build mygame   (Python + Pillow)     │ love.* bindings (lnds/l_*.c)  │
   1 scan, read conf.lua / lovends.json       │ portable backends: r3d, input,│
   2 PNG/... -> DTEX, TTF -> DFNT,            │  fs, clock, layout, audio     │
     audio -> WAV / WavPack                   │ platform layer (*_ds.c)       │
   3 NitroFS tree + banner/icon               └───────────────────────────────┘
   4 ROM = runtime ROM's ARM9/ARM7/DSi        ARM7: love-nds sound driver +
       sections + new NitroFS, all hashes       WavPack decoder (runtime/arm7),
       and CRCs regenerated                     touch, power; see 08-audio.md
```

**The C runtime is compiled once, by BlocksDS, into `runtime.nds`.** lovends
uses that ROM as a template.

* It keeps the header, the ARM9/ARM7 binaries and the DSi sections.
* It writes a new NitroFS and banner.
* It recomputes every CRC and HMAC.

The rebuild is byte-identical to what ndstool produces (unit test). A game
developer needs Python and Pillow only: no compiler, no ndstool, no BlocksDS.

## 2.2 Source layout

```
runtime/
  source/main.c         DS boot and the restart loop
  source/lua/           Lua 5.4.7 (3 small patches, see LOVE-NDS-PATCHES.md)
  source/core/          fix.h (16.16), trig (sin/cos table), lheap (capped
                        allocator), plat.h / clock.h / log.h / errscreen.h
                        interfaces + their *_ds.c implementations
  source/gfx/           r3d.arm.c (renderer, portable, built in ARM mode), r3d_hw.h + r3d_hw_ds.c
                        (hardware), dtex.c (texture files)
  source/input/         inp.c (mapping, repeat; portable), inp_hw_ds.c
  source/fs/            fs.c (game files over stdio/dirent; portable)
  source/lnds/          vm.c (lua_State lifecycle), lbind.c (helpers), one
                        l_*.c per love module
  prelude/              boot.bin (Lua prelude), font12.bin (built-in font)
  host/                 host test build: r3d_soft.c, plat_host.c, inp_host.c
tools/lovends/          packager: lnds/{dtex,dfnt,ndsrom,project}.py
tests/api/              API test suite (a LÖVE game)
examples/               demo games
```

**Rule:** only `*_ds.c` files and `main.c` include `<nds.h>`. Everything else
is portable C99/C11 and runs unchanged in the host build. The platform layer
is these headers:

| Header | Provides | DS | Host |
|---|---|---|---|
| `gfx/r3d_hw.h` | geometry commands, texture memory, scissor | inline libnds GL calls + `r3d_hw_ds.c` | `r3d_soft.c` software model |
| `input/inp_hw.h` | button and stylus state | `scanKeys`/`touchRead` | scripted input file |
| `core/plat.h` | vblank wait, sleep, DSi check, battery, screen swap, console | `plat_ds.c` | `plat_host.c` (simulated 59.83 Hz clock) |
| `core/clock.h` | microseconds since boot | timers 2+3 | simulated |
| `core/log.h`, `core/errscreen.h` | console / no$gba log, error screen | `log_ds.c`, `errscreen_ds.c` | stdout / stderr |

On the DS, the hot geometry calls (`r3d_hw_vertex`, `r3d_hw_texcoord`, …) are
`static inline` wrappers over single FIFO register writes. The split costs
nothing per vertex.

## 2.3 Main loop

`love.run` lives in the prelude and can be overridden as in LÖVE:

```
love.load(arg)
loop (one call of the function love.run returned, per frame):
  love.event.pump()        stylus -> touch* + mouse*, buttons -> key events,
                           lid -> focus (and sleep)
  dispatch love.handlers   keypressed, touchmoved, ..., custom events
  love.update(dt)          dt from the hardware clock, clamped to 0.25 s
  origin(); clear(bg); love.draw()
  present()                frame -> hardware (glFlush); opens the next frame
  wait for vblank          1 vblank (vsync 1) or 2 (vsync 2 = 30 fps)
```

* Errors in any callback go through `lua_pcall` with a traceback to the
  error screen; START restarts with a fresh `lua_State`.
* `love.event.quit()` shows a "quit" screen, because there is no OS to
  return to. `love.event.quit("restart")` restarts at once.
* Before booting, `vm.c` opens the libraries, runs the prelude (which runs
  `conf.lua`), then `main.lua`, then `love.run()`.

## 2.4 Objects and ownership

* **Image** and **Font** are Lua userdata that own their VRAM texture. Their
  `__gc` metamethod frees it, and `:release()` frees it early. A released
  object raises `Cannot use object after it has been released.` (LÖVE's
  message); it never touches freed memory.
* If a texture does not fit into VRAM, the loader runs a full garbage
  collection once and retries. Unreachable objects that are not yet
  collected therefore cannot cause a spurious "out of texture memory".
* **Quad**, **RandomGenerator**: plain userdata, no external resources.
* **Text**, **File**: Lua tables implemented in the prelude.
* The current font, the event queue and the clipboard are registry
  references, which the garbage collector can see.

(The original design used C handle pools with generation counters. Userdata
with `__gc` gives the same safety with less code.)

## 2.5 Error reporting

* Unsupported LÖVE functions exist and raise
  `love.graphics.newShader is not supported on love-nds (see docs/05-api.md)`.
* Supported functions with DS-specific limits raise errors that name the
  limit. Example: `love.graphics.push: maximum stack depth reached (31 on
  love-nds)`.
* Approximations print a one-time warning to the console and the debug
  log. Examples: blend mode `"add"` drawn as alpha, `"linear"` filtering,
  a font size that was not packaged.
