// SPDX-License-Identifier: Zlib
//
// love-nds: shared helpers for the Lua bindings (source/lnds/l_*.c).
//
// Bindings check arguments, convert numbers and own Lua objects; they
// contain no hardware code (that lives behind core/plat.h, gfx/r3d_hw.h and
// input/inp_hw.h), so they run unchanged in the host test build.

#ifndef LNDS_LNDS_LBIND_H
#define LNDS_LNDS_LBIND_H

#include <stdbool.h>
#include <stdint.h>

#include "lua/lauxlib.h"
#include "lua/lua.h"
#include "lua/lualib.h"

#include "core/fix.h"

// Lua number -> 16.16. Integers take a shift-only fast path; floats cost one
// soft-float multiply. Values outside +-32767 are clamped (the renderer's
// coordinate range); NaN becomes 0.
lnds_fix16 lnds_checkfix(lua_State *L, int idx);
lnds_fix16 lnds_optfix(lua_State *L, int idx, lnds_fix16 def);
// lnds_checkfix for the n (<= 8) arguments idx .. idx+n-1, in one Lua API
// call when they are all numbers.
void lnds_checkfixn(lua_State *L, int idx, int n, lnds_fix16 *out);
lnds_fix16 lnds_tofix(lua_Number v);

// Lua number -> int, clamped to +-1e9 (for pixel rectangles and counts).
int lnds_checkint_clamped(lua_State *L, int idx);

// Sets t[name] = module table built from `fns`, where t is at the top of
// the stack. `unsupported` is a NULL-terminated list of LÖVE function names
// that are registered as functions raising a descriptive error.
void lnds_register(lua_State *L, const char *name, const luaL_Reg *fns,
                   const char *const *unsupported);

// Adds functions raising "<what> is not supported on love-nds" to the table
// at the top of the stack (used for object methods).
void lnds_register_unsupported(lua_State *L, const char *what_prefix,
                               const char *const *names);

// Creates (or fetches) a metatable for an object type: __index = itself,
// __name = tname, methods from `fns`, plus type()/typeOf() as in LÖVE's
// Object. `parents` lists LÖVE supertypes for typeOf (NULL-terminated, may
// be NULL). Leaves the metatable on the stack.
void lnds_new_class(lua_State *L, const char *tname, const luaL_Reg *fns,
                    const char *const *parents);

// Module openers. Each adds its module to the `love` table at the top of
// the stack.
void lnds_open_graphics(lua_State *L);
void lnds_open_keyboard(lua_State *L);
void lnds_open_mouse(lua_State *L);
void lnds_open_touch(lua_State *L);
void lnds_open_event(lua_State *L);
void lnds_open_timer(lua_State *L);
void lnds_open_system(lua_State *L);
void lnds_open_window(lua_State *L);
void lnds_open_math(lua_State *L);
void lnds_open_filesystem(lua_State *L);
void lnds_open_audio(lua_State *L);
void lnds_open_nds(lua_State *L);

void lnds_open_sound(lua_State *L);

// love.nds.audioStats() and love.nds.getMicLevel() (implemented in l_audio.c).
int lnds_l_audioStats(lua_State *L);
int lnds_l_getMicLevel(lua_State *L);

// love.sound's SoundData (l_sound.c): mono PCM held inside the userdata, so
// it counts against the Lua heap. 16-bit samples are int16_t, 8-bit samples
// are signed bytes (the DS sound hardware's format).
#define LNDS_SOUNDDATA_TNAME    "SoundData"

typedef struct
{
    uint32_t count;             // samples
    uint32_t rate;              // Hz
    uint8_t bits;               // 8 or 16
    uint8_t channels;           // always 1
    uint8_t released;
    uint8_t _pad;
    int16_t data[];             // count samples (count bytes when bits == 8)
} lnds_sounddata_t;

// Push a new zeroed SoundData (raises a Lua error if it cannot be allocated).
lnds_sounddata_t *lnds_sounddata_push(lua_State *L, uint32_t count, uint32_t rate, int bits);
// The SoundData at idx, or NULL if the value is not one (raises an error if
// it has been released).
lnds_sounddata_t *lnds_sounddata_test(lua_State *L, int idx);

// love.event state shared with love.mouse / love.touch (l_event.c).
bool lnds_event_mouse(int *x, int *y);
void lnds_event_set_mouse(int x, int y);
void *lnds_event_stylus_id(void);

// love.timer state shared with love.nds (l_timer.c).
void lnds_timer_frame_start(void);
void lnds_timer_frame_end(void);
unsigned lnds_timer_work_us(void);

// Profiler (l_profile.c). Registers its functions into the table on top of
// the stack (love.nds).
void lnds_profile_register(lua_State *L);
void lnds_profile_frame_start(void);
int lnds_get_vsync(void);               // 1 or 2 (l_system.c)

#endif // LNDS_LNDS_LBIND_H
