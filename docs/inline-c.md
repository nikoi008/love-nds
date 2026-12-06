# Inline C

You can write C functions inside a game's `.lua` files and call them from
Lua. Use it for the few hot loops where Lua is too slow on the DS's 67 MHz
ARM9: collision checks over many objects, procedural generation,
decompression, pathfinding.

```lua
--[[C
export int collatz_total(int limit)
{
    int total = 0;
    for (int n = 1; n <= limit; n++)
        for (uint32_t x = n; x != 1; total++)
            x = (x & 1) ? 3 * x + 1 : x >> 1;
    return total;
}
]]

local c = require("c.main")

function love.update(dt)
    steps = c.collatz_total(100)
end
```

The C is compiled **on your PC when you build the game**, not on the DS.
lovends cuts the blocks out of the Lua files, compiles them into the runtime
with BlocksDS, and packages your game into that ROM. A complete example is
in [`tests/inlinec`](../tests/inlinec/main.lua).

## What you need

Inline C needs **BlocksDS** on the machine that builds the game, plus the
love-nds source folder (`runtime/`), which you have if you cloned the
repository. Games without `--[[C` blocks still build without BlocksDS.

* **Windows**: BlocksDS in MSYS2, as in
  [Getting started, path B](getting-started.md#b-you-already-have-blocksds).
  lovends looks for `C:\msys64` (or the `MSYS2_ROOT` environment variable)
  and runs the build through MSYS2's bash. Then `build.bat mygame` works as
  usual.
* **Linux / macOS**: BlocksDS through Wonderful in `/opt/wonderful` (or set
  `WONDERFUL_TOOLCHAIN` / `BLOCKSDS`).

If BlocksDS is missing, the build stops with an error that says so; it
never makes a ROM where `require("c.main")` would fail.

The first build of a game with C compiles the whole runtime (a minute or
two). After that only the game's C is compiled and the runtime relinked.

## Writing C blocks

* A block starts with `--[[C` at the start of a line and ends with `]]`.
  It is a Lua comment, so the file is still valid Lua.
* If your C contains `]]` (for example `a[b[i]]`), use a longer bracket:
  `--[==[C` ... `]==]`.
* Put `export` before each function Lua should see. Other functions,
  `static` variables, `#define`s and `#include`s are private to the block.
* `#include <nds.h>` is already included on the DS (libnds), with
  `<stdint.h>`, `<stdbool.h>`, `<string.h>`, `<stdlib.h>` and `<math.h>`.
* `static` variables keep their values between calls. They are not reset
  when the game restarts (START on the error screen, or `love.event.quit("restart")`),
  so reset them yourself, for example from `love.load`.

## Calling from Lua

All blocks in one Lua file form a module named after the file:

| File | Module |
|---|---|
| `main.lua` | `require("c.main")` |
| `lib/physics.lua` | `require("c.lib.physics")` |

To choose the name, write it after the `C`: `--[[C fastmath` gives
`require("c.fastmath")`. Blocks with the same name in different files form
one module.

### Argument and return types

For these types lovends writes the conversion code for you:

| C type | From Lua | To Lua |
|---|---|---|
| `int`, `unsigned`, `short`, `char`, `int8_t` ... `uint32_t`, `size_t` | integer (a float with an integer value works too) | integer |
| `float`, `double` | number | number |
| `bool` | any value (`nil` and `false` are false) | boolean |
| `const char *` | string | string (copied) |
| `void` | | nothing |

A wrong argument raises a normal Lua error, for example
`bad argument #1 to 'c.main.length' (number expected, got string)`.

Integers are 32-bit and numbers are single-precision `float` in love-nds,
so `double` gains nothing; use `float`.

### Full control: the Lua C API

For tables, several return values, optional arguments or userdata, write the
function the way Lua's own C functions are written. It receives the Lua
state and returns how many values it pushed:

```c
export int sum(lua_State *L)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_Integer n = luaL_len(L, 1);
    lua_Number s = 0;
    for (lua_Integer i = 1; i <= n; i++)
    {
        lua_rawgeti(L, 1, i);
        s += lua_tonumber(L, -1);
        lua_pop(L, 1);
    }
    lua_pushnumber(L, s);
    return 1;
}
```

The whole Lua 5.4 C API is available
([reference manual, section 4](https://www.lua.org/manual/5.4/manual.html#4)).

### Running the same game in LÖVE on a PC

LÖVE on a PC has no `c.*` modules. To keep the game runnable there, load the
module with `pcall` and fall back to Lua:

```lua
local ok, c = pcall(require, "c.main")
if not ok then c = nil end
```

## Errors

* **Compile errors** point into your Lua file:
  `main.lua:14:12: error: expected expression before ';' token`.
* **An unsupported type** in an `export` function (pointers, structs) is
  reported before compiling; use the `lua_State *L` form for those.
* **C has no safety net.** A bad pointer, an out-of-bounds write or an
  endless loop crashes or freezes the DS instead of showing the Lua error
  screen. Test new C code often, and in melonDS before hardware.

## Limits

* The C is built into the ROM. Nothing is compiled on the DS itself.
* C code shares the 4 MB of RAM with Lua and the runtime. Large `static`
  arrays come out of the same memory as the Lua heap.
* Calling a C function costs a little (about as much as calling a Lua
  function), so move whole loops into C, not single additions.
* An exported function cannot have the same name as a C library function
  (`abs`, `sqrt`, `rand`, ...): name it differently.
* Inline C runs in the [host test build](contributing.md) too (`tools/test.sh`
  runs `tests/inlinec`), so code that touches the DS hardware should be
  inside `#ifdef __NDS__`.

## How it works

1. `lovends` finds the `--[[C` blocks and replaces them with empty lines in
   the packaged Lua (so line numbers in Lua errors stay right).
2. It generates one C file per module, with `#line` markers pointing back to
   your Lua file, a wrapper for each `export` function, and a function that
   registers the modules in `package.preload` as `c.<name>`.
3. It runs `runtime/build.sh CMOD_DIR=build/cmod/<game>`, which compiles
   those files with the runtime's own objects into
   `runtime/build/cmod/<game>/runtime.nds`. Your `runtime/runtime.nds` is
   not changed.
4. The game is packaged into that ROM as usual.
