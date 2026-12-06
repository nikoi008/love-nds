# 1. Technical feasibility report

Status legend: **[V]** verified on this machine, **[M]** measured with the real
toolchain, **[A]** assumption / literature value, not yet verified.

## 1.1 Toolchain (verified)

| Item | Finding |
|---|---|
| BlocksDS | Installed via Wonderful at `C:\msys64\opt\wonderful\thirdparty\blocksds\core` **[V]** |
| Compiler | `arm-none-eabi-gcc` at `/opt/wonderful/toolchain/gcc-arm-none-eabi/bin` **[V]**. It needs `/opt/wonderful/bin` on `PATH`, or it fails with exit 127 (a sub-tool can't be found). |
| Env pitfall | The Windows `BLOCKSDS` env var is a Windows path *without* `/core`, so the stock Makefile include fails. `runtime/env.sh` overrides it **[V]** |
| Libraries | libnds (incl. `gl2d.h`, `videoGL.h`, NitroFS in `filesystem.h`), maxmod, libxm7, dswifi **[V]** |
| Tools | ndstool, grit, mmutil, bin2c, mkfatimg, squeezer **[V]** |
| Host side | Python 3.14 + Pillow with FreeType, WebP and JPEG support **[V]**; ffmpeg via winget **[V]** |
| Emulator | melonDS 1.1 at `C:\Users\Nmsou\Downloads\melonDS-1.1-windows-x86_64` **[V]** |
| Memory map | `ds_arm9.mem`: EWRAM 3.5 MB at 0x02000000 (the top 512 KB is used by ARM7), ITCM 32 KB, DTCM 16 KB **[V]** |

Spike ROMs built with the real toolchain, with no warnings (the spikes
were removed from the repository once the runtime replaced them; the
results are kept here and in `docs/img/luabench/`):

* hello spike: console + key input, **95,744 B** **[M]**
* luabench, 64-bit: Lua 5.4.7, default int64/double, **307,200 B** (ELF text 239,512 B) **[M]**
* luabench, 32-bit: Lua 5.4.7, `LUA_32BITS=1`, **293,888 B** (ELF text 225,672 B) **[M]**

Both ROMs boot in melonDS (title bar shows 60/60 fps). **I could not read their
output automatically.** My screen captures of the emulator window were unusable.
**The CPU timings in §1.3 are therefore not yet measured**; see "Open items".

## 1.2 Lua interpreter evaluation

Lua core + standard libraries compiled for ARM946E-S in Thumb mode
(`-mthumb -mcpu=arm946e-s+nofp`, `-ffunction-sections`) **[M]**:

| Configuration | `-O2` text | `-Os` text |
|---|---|---|
| Lua 5.4.7, int64 + double | 133,010 B | 104,008 B |
| Lua 5.4.7, `LUA_32BITS` (int32 + float32) | 125,619 B | 98,896 B |

The biggest objects at `-Os`/32-bit are lvm 13.3 KB, lstrlib 9.0 KB, lparser
8.4 KB, lcode 6.1 KB and lgc 5.2 KB.

**Lua 5.1.5:** downloads from lua.org and GitHub failed (network timeouts).
Literature says it is roughly 15–25 % smaller **[A]**.

**LuaJIT: rejected.**
* Its JIT backend targets ARMv7 and VFP; the ARM946E-S is ARMv5TE with no FPU.
* The interpreter is hand-written assembly for those targets, so there is no
  usable ARMv5 interpreter mode.
* Its GC64 / memory assumptions also do not fit a 4 MB system.

**Smaller alternatives considered:**
* eLua/eLuaBrain: unmaintained, based on 5.1.
* MicroPython: wrong language.
* Writing our own: incompatible with LÖVE code.

All rejected.

### Recommendation: Lua 5.4.7, `LUA_32BITS=1`, with LÖVE/5.1 compatibility shims

This is a deliberate trade-off. It is not the obvious choice, because LÖVE uses
LuaJIT, which has 5.1 semantics.

1. **The integer subtype matters on a CPU without an FPU.** Lua 5.1 represents
   every number as a soft-float double, so every `i = i + 1`, table index or
   comparison calls a libgcc soft-float routine (tens of cycles each). In 5.4,
   loop counters, indices, tile coordinates and bit operations stay as native
   integer ops **[A, to be confirmed by the benchmark ROMs]**.
2. **Memory.** With `LUA_32BITS`, a `TValue` drops from 16 to 8 bytes, which
   roughly halves the size of array parts and table nodes. On 4 MB this matters
   more than anything else.
3. **Code size** is acceptable: about 99–126 KB.
4. **Compatibility gaps** can be fixed with a small Lua prelude (~1 KB):
   * `unpack = table.unpack`
   * `loadstring = load`
   * `math.pow`
   * a `setfenv`/`getfenv` subset via `debug.upvaluejoin`
   * `table.getn`
   * `math.mod`

   Remaining semantic differences will be documented, for example `3/1`
   printing `3.0` and integer vs float `tostring`.

**Risk: float32 precision** (24-bit mantissa).
* `love.timer.getTime()` would lose millisecond precision after about 4.6 hours.
  Mitigation: return time since boot, and do timer maths internally in integer
  microseconds.
* World coordinates above about 100,000 lose sub-pixel precision. This is
  acceptable for 256×192 games.

The float type stays a build flag. If the benchmark shows float32 is not
meaningfully faster than double, we switch to int32 + double for safety.

## 1.3 Performance expectations [A]

* The 67 MHz ARM946E-S with a 4 KB dcache, running code from slow 16-bit EWRAM,
  should run very roughly 0.5–1.5 M simple Lua VM instructions per second.
* That gives a per-frame Lua budget at 60 fps of roughly 10–25 k VM
  instructions.
* The engine must therefore do heavy lifting in C: draw batching, sprite
  updates, collision helpers, tile maps.
* Hot VM code (`luaV_execute`, ~13 KB) is a candidate for ITCM placement; the
  remaining ~19 KB of ITCM is for rasteriser and mixer loops.
* Target: **60 fps for simple games, a guaranteed-stable 30 fps mode**
  (`conf.lua: t.window.vsync = 2`).

## 1.4 Open items before Milestone 2 is closed

1. **Read the benchmark results.** Run the luabench ROMs (32- and 64-bit) and
   `lb64.nds` in melonDS and record the bottom-screen numbers. Alternatively,
   add a no$gba debug-port logger so results can be collected automatically.
2. Retry the Lua 5.1.5 download and size-compare it.
3. Verify that `mmStream` 4-bit (IMA-ADPCM) streaming from NitroFS sustains
   32 kHz while Lua runs.

## 1.5 Status of the open items (2026-11-13)

1. **Benchmark results:** read from the melonDS screenshot
   (`docs/img/luabench/lua32.png`, `lua64.png`). The 32-bit configuration is 1.15–1.57×
   faster on every test and needs half the peak heap, so `LUA_32BITS=1`
   is the runtime's configuration (docs/verification.md, Milestone 2).
2. **Lua 5.1.5 size comparison:** not retried. The current sandbox has no
   network, and the decision no longer depends on it.
3. **`mmStream` IMA-ADPCM:** the BlocksDS 1.21.1 maxmod headers say "ADPCM
   streaming is not supported by the DS hardware", and the 4-bit stream
   formats are compiled out. The M5 plan changes accordingly: PCM streams,
   or ADPCM decoded on the ARM9 into the stream buffer (docs/06 §7).
