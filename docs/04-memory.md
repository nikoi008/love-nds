# 4. Memory budget and ownership

## 4.1 Ownership rules

* **Lua heap:** a custom `lua_Alloc` (`core/lheap.c`) with a hard cap (2 MB,
  `LNDS_LUA_HEAP_CAP`) and running/peak counters.
  * A refused allocation becomes a normal Lua out-of-memory error, shown on
    the error screen. The rest of the runtime keeps working.
  * The counters are read by `love.nds.getMemory()`.
* **Images and fonts:** Lua userdata that own their VRAM (§2.4 of the
  architecture document). VRAM is freed by `:release()` or the garbage
  collector.
  * When VRAM is full, the loader collects garbage once and retries.
  * Glyph tables, about 16 bytes per glyph, are allocated with malloc and
    freed with the font.
* **Loading:** an asset file is read into one malloc buffer, parsed in
  place, uploaded to VRAM, then freed. Nothing is kept in RAM. Peak
  transient use is the size of the largest asset file (a 256×256 PAL256
  texture is 66 KB).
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
| Code + rodata | 450 KB | M2 measured 247 KB of text including Lua. M3/M4 add the bindings, the 18 KB built-in font and the 17 KB prelude source: **to be measured by `tools/verify.ps1`** |
| Static buffers | ~40 KB | §4.1, plus the libnds console and the Lua core |
| **Lua heap** | **2048 KB** | Configurable cap |
| Sample heap | 512 KB (soft budget; one effect may be up to 1 MB) | effects live in malloc'd RAM, see [08-audio.md](08-audio.md) |
| Music buffers | 32 KB input ring + 16 KB output rings, allocated at the first stream | ARM7 reads and writes them |
| Transient asset buffer | largest asset | malloc, freed after loading |
| Slack | ~400 KB | newlib/picolibc malloc overhead, fragmentation |
| ITCM 32 KB | | `luaV_execute` is placed there (`LNDS_ITCM`); **never linked by a real ARM toolchain yet: check the ELF size with `tools/verify.ps1`** |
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
| C | 128 KB | Sub-screen console |
| D | 128 KB | Free (sub-screen sprites later) |
| E | 64 KB | 3D texture palettes |
| F, G, H, I | 80 KB | Free |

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
prints every image's cost.
