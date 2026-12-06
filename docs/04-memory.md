# 4. Memory budget and ownership

## 4.1 Ownership rules

* **Lua heap:** a custom `lua_Alloc` (`core/lheap.c`) with a hard cap (2 MB,
  `LNDS_LUA_HEAP_CAP`; about 12 MB in DSi mode, see §4.4) and running/peak
  counters.
  * A refused allocation becomes a normal Lua out-of-memory error, shown on
    the error screen. The rest of the runtime keeps working.
  * The counters are read by `love.nds.getMemory()`.
* **Images and fonts:** Lua userdata that own their VRAM (§2.4 of the
  architecture document). VRAM is freed by `:release()` or the garbage
  collector.
  * When VRAM is full, the loader collects garbage once and retries. If it
    still does not fit, `newImage` / `newFont` raise "out of texture memory"
    (a Lua error). Nothing is evicted or swapped out automatically.
  * Glyph tables, about 16 bytes per glyph, are allocated with malloc and
    freed with the font.
* **Loading:** images and fonts are loaded when `newImage` / `newFont` is
  called, from NitroFS inside the ROM (`nitro:/`; lovends converts PNGs to
  `.dtex` there). The file is read into one malloc buffer, parsed in place,
  uploaded to VRAM, then the buffer is freed. Peak transient use is the size
  of the largest asset file (a 256×256 PAL256 texture is 66 KB). There is no
  lazy loading: an image takes VRAM from `newImage` until it is released.
* **RAM copy of every texture:** the upload also keeps a copy of the texels
  (plus a 512-byte palette) in main RAM, made with malloc outside the Lua
  heap cap (`cv_tex_add`, `gfx/cv.arm.c`). The software canvas renderer
  needs it to draw images and text into canvases. It is freed with the
  texture. So a game that fills the 256 KB of texture VRAM also uses about
  256 KB of main RAM for the copies. If that malloc fails, the image still
  draws on screen but not into canvases.
* **Canvases:** the bitmap lives in main RAM (texture width × height × 2
  bytes, malloc) and is copied by DMA to VRAM banks C/D in frames where it
  changed. Banks C and D hold 128 KB of canvases in total ("Out of canvas
  memory" past that).
* **No allocation per draw call.** Geometry is sent to the hardware
  immediately; there is no command buffer. The fixed scratch buffers are:

| Buffer | Size | Used by |
|---|---|---|
| Text layout: 2048 codepoints + colour runs + 256 lines + 128 glyph quads | ~19 KB | `print`, `printf`, `getWidth`, `getWrap` |
| Polyline / polygon / points coordinates (512 points) | 4 KB | `line`, `polygon`, `points` |
| Arc / rounded-rectangle outline points | 1 KB | `arc`, `rectangle` with radii |
| Transform stack, 32 × 2×3 fixed point | 0.8 KB | `push`/`pop` |
| Graphics state stack for `push("all")` | ~2.5 KB | `push`/`pop` |
| Event queue: 64 events × 7 values | in a Lua table | `love.event` |

## 4.2 ARM9 main RAM (3.5 MB usable, from `ds_arm9.mem`)

| Region | Budget | Notes |
|---|---|---|
| Program image | ~453 KB | Measured (arm9.map, 2026-12): code ~298 KB, rodata ~93 KB, ITCM copy ~30 KB, bss ~47 KB. The image ends near 0x02073000; malloc gets the rest up to 0x02380000 (~3.05 MB) |
| Static buffers | ~40 KB | §4.1, plus the libnds console and the Lua core |
| **Lua heap** | **2048 KB** | Configurable cap |
| Sample heap | 512 KB (soft budget; one effect may be up to 1 MB) | effects live in malloc'd RAM, see [08-audio.md](08-audio.md) |
| Music buffers | 32 KB input ring + 16 KB output rings, allocated at the first stream | ARM7 reads and writes them |
| Transient asset buffer | largest asset | malloc, freed after loading |
| Texture RAM copies | up to ~256 KB | one per loaded image / font atlas, see §4.1 |
| Canvas bitmaps | up to 128 KB | one per canvas, see §4.1 |
| Slack | ~400 KB | newlib/picolibc malloc overhead, fragmentation |
| ITCM 32 KB | ~30 KB used | `luaV_execute` (`LNDS_ITCM`) and the hot call / argument / draw functions (`LNDS_HOT`, `core/hot.h`), plus libnds' own ITCM code. About 2 KB free: keep additions small |
| ARM7 | ~34 KB code + 10 KB data | the sound driver and the WavPack decoder, estimated from the Raylib-DS ARM7 build, which uses the same decoder |
| DTCM 16 KB | | Stack. Nothing large goes on the stack: directory listings use the heap |

### Lua heap use

Measured on the host build, 64-bit (`tools/test.sh`). DS figures are
smaller because a TValue is 8 bytes with `LUA_32BITS` instead of 16, and
pointers are 4 bytes. M2 measured 34 KB on the DS for a small game.

| | Host, 64-bit |
|---|---|
| Runtime + prelude, empty `main.lua` | 124 KB |
| Examples (hello … breakout), steady state | 132–172 KB |

The prelude's compatibility shims (`bit`, `File`) take about 15 KB of
that on the host. Precompiling the prelude without debug information is an
open option if DS measurements show it matters.

## 4.3 VRAM (656 KB)

| Bank | Size | Use |
|---|---|---|
| A, B | 256 KB | 3D textures (images and font atlases) |
| C, D | 256 KB | Canvases (128 KB, shown alternately), or dual-screen mode (C: the sub screen's picture, D: the 3D capture). The two can't be used at the same time |
| E | 64 KB | 3D texture palettes |
| H | 32 KB | Sub-screen text console (font tiles and map) |
| F, G, I | 48 KB | Free |

What a texture costs (texels + palette):

| Asset | VRAM |
|---|---|
| Default 12 px font | 16 KB (only once it is used) |
| 9 / 16 / 24 px default font | 8 / 16 / 32 KB |
| 22 px Caladea (example) | 32 KB |
| 32×32 PAL16 sprite sheet | 0.5 KB |
| 64×64 PAL256 image | 4.5 KB |
| 256×256 PAL256 image | 64.5 KB |

**Rule of thumb:** 256 KB holds the default font plus, for example, twelve
128×128 8-bit images, or forty 64×64 ones. Deciding what is loaded at once
is up to the game: `:release()` old images when a scene changes. lovends
prints every image's cost. Remember that each loaded texture also costs
the same amount of main RAM (§4.1).

## 4.4 DSi mode (16 MB)

In DSi mode malloc reaches the whole 16 MB of main RAM by itself (BlocksDS
sizes the heap at start-up). The runtime then raises the Lua heap cap
(`lnds_plat_lua_heap_cap`, `core/plat_ds.c`) to the malloc heap minus a 3 MB
reserve for the C side, in whole 256 KB steps: about **12 MB**. In DS mode
it stays at 2 MB. `love.nds.getMemory()` returns the cap in effect.

What does not grow: VRAM (textures stay at 256 KB, §4.3), the 1 MB limit
for one sound effect, ITCM and DTCM.

A game is in DSi mode only when the loader starts it that way: from the SD
card through TWiLight Menu++ (DSi mode on), Unlaunch or hiyaCFW, or on a 3DS
in DSi mode. A DS-mode flashcart (R4 and similar) always starts it in DS
mode, even on a DSi.

A game that relies on the extra memory should be built with
`lovends.py build --dsi-only` (or `"dsi_only": true` in `lovends.json`):

* the ROM header's unit code becomes 3 (DSi only), so DSi-aware loaders
  start it in DSi mode;
* the packager adds `.lovends/dsi-only` to NitroFS, and the runtime shows an
  error ("This game needs DSi mode") instead of starting in DS mode, rather
  than running out of memory later.

Without the flag a game runs everywhere, and gets the larger cap whenever it
happens to run in DSi mode: keep such a game under 2 MB, or check
`love.nds.isDSi()`. The host test build simulates DSi mode with
`LNDS_HOST_DSI=1` (12 MB cap). Test ROM: `tests/dsiram` (fills the heap and
shows the cap).
