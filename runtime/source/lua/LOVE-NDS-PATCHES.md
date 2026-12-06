# Changes to the vendored Lua 5.4.7

All other files are unmodified Lua 5.4.7 sources.

| File | Change | Why |
|---|---|---|
| `luaconf.h` | `LUA_32BITS` defaults to 0 but can be set from the command line (`#ifndef`); the runtime builds with `-DLUA_32BITS=1` | 32-bit integers and floats: 1.15–1.57× faster on the ARM946E-S and half the heap (docs/verification.md) |
| `lobject.c` | With `LNDS_LUA51_TOSTRING`, floats with an integral value convert to strings without `.0` | LÖVE (LuaJIT) prints `10/2` as `5`; Lua 5.4 prints `5.0`. Game text should look the same |
| `lstrlib.c` | `string.format` integer conversions (`%d %i %u %o %x %X %c`) truncate non-integral numbers instead of raising "number has no integer representation" | Lua 5.1/LuaJIT behaviour; `string.format("%d", x)` with float `x` is common in LÖVE code |
| `lvm.h` | `luaV_execute` gets `LNDS_ITCM` (ITCM section, ARM mode, long call) on the Nintendo DS only | the 11 KB interpreter loop does not fit the 8 KB instruction cache. Defining `LNDS_NO_ITCM` turns it off |

`math.type`, integer division, and the integer/float subtypes themselves
are unchanged.
