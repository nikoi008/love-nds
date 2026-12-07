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
  * When the free texture memory is split into holes that are each too
    small, the runtime compacts it automatically and the load succeeds
    (§4.3.1). When VRAM is really full, the loader collects garbage once
    and retries. If it still does not fit, `newImage` / `newFont` raise
    "out of texture memory" (a Lua error). Nothing is evicted or swapped
    out automatically.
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

**The DSi camera** (`love.nds.camera.open`) is a 256×192 canvas: 96 KB of
the 128 KB canvas slot in banks C/D, so at most one more small canvas fits
(up to 32 KB, e.g. 128×128) while it is open, and dual-screen mode cannot
be used with it. In main RAM it takes the canvas bitmap (128 KB, the
texture is 256×256) plus a 96 KB buffer the camera's DMA fills; DSi mode
has plenty of both. `close()` frees the buffer; the canvas goes like any
canvas (`:release()`, or when nothing refers to it).

### 4.3.1 Texture memory: fragmentation and compaction

The runtime manages texture memory itself (`gfx/tvram.c`, used by
`gfx/r3d_hw_ds.c` and by the host build). libnds' GL allocator
(`glTexImage2D` / `glColorTable`) is not used: it never moves a texture, so
free memory could end up split into holes that are each too small for a
new image although they would be enough together.

* **Two pools:** texels in banks A+B (256 KB, one address range across
  both banks) and palettes in bank E (64 KB). Each image or font atlas
  takes one block in each (a direct-colour image has no palette). Blocks
  are 8-byte multiples; palettes are 8-byte aligned for 4-colour images
  and 16-byte aligned otherwise (the hardware's palette address units).
* **Allocation** is first-fit over the free space between live blocks.
  `:release()` (or the garbage collector) gives the block back at once, and
  neighbouring free space merges by itself.
* **Fragmentation:** after images of different sizes have been loaded and
  released, the free memory can be spread over many holes. Example (the
  `tests/vramfrag` test): 118 KB free, but no hole larger than 16 KB, and a
  256×256 image needs 64 KB.
* **Automatic compaction:** when a texel or palette block does not fit in
  any hole but the free space in total is enough, the runtime slides every
  live block of that pool down to the lowest address it can take, so all
  the free space becomes one block at the end, then places the new one.
  Each moved texture's texture parameters (the VRAM address in
  `TEXIMAGE_PARAM`, or the palette base) are updated in the table that
  drawing uses, so texture names, `Image` and `Font` objects, quads and
  sprite batches all stay valid. Nothing changes for the game.
* **When:** only inside `newImage` / `newFont` (or any other call that
  creates a texture) when the allocation would otherwise fail; never
  periodically and never while drawing. If even the compacted pool is too
  small, the loader collects garbage, tries again (compacting again if
  that helps), and only then raises "out of texture memory".
* **Cost:** the call waits for the next vertical blank (up to one frame),
  copies the live data inside VRAM (only the blocks above the first hole
  move; `tests/vramfrag` moved 121 KB), then keeps the bank mapped to the
  CPU until line 215 has passed (at most one more frame). In total about
  one to two frames, inside a call that is loading a file anyway.
* **What you may see:** while the copy runs, the 3D engine cannot read the
  banks, and the frame on screen was built before the compaction with the
  old addresses. Images that moved can look wrong for one frame, until the
  game draws its next frame. melonDS's threaded software renderer keeps
  its own copy of texture memory and showed stale texels after a
  compaction until the banks were seen remapped at line 215; that is why
  the banks stay unmapped until then.
* **Statistics:** `love.graphics.getStats()` has `texturefree`,
  `texturelargest`, `palettefree`, `palettelargest` (bytes; "largest" is
  the largest image or palette that fits without compacting),
  `compactions` and `compactedbytes`.
* **Limits:** compaction cannot create memory: a texture larger than the
  free total still fails. Up to 999 textures can exist at once (texture
  names). Canvases (banks C/D, §4.1) have their own 128 KB allocator, which
  is not compacted: creating and releasing canvases of different sizes can
  still leave "Out of canvas memory" with enough canvas memory free in
  total. Inline C must not use libnds' `glTexImage2D` / `glColorTable`:
  banks A, B and E are locked against libnds' allocator, so such calls
  fail.
* **Main RAM:** the allocator's tables take about 30 KB of static memory
  (bss).
* **Test ROM:** `tests/vramfrag` (`build.bat tests\vramfrag`) fragments
  both pools on purpose, loads an image that only fits after a compaction,
  draws every live image in a fixed place (the picture must not change when
  textures move) and prints PASS or FAIL. The host build models both pools
  byte for byte, with the same allocator, so host screenshots show a
  texture that moved wrongly too.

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
