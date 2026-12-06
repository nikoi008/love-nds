// SPDX-License-Identifier: Zlib
//
// love-nds: capped Lua allocator.
//
// Lua gets its memory from newlib malloc, but through a counter with a hard
// cap (LNDS_LUA_HEAP_CAP, default 2 MB, in DSi mode about 12 MB: see
// lnds_plat_lua_heap_cap and docs/04-memory.md). A refused
// allocation makes Lua raise a normal "not enough memory" error, which goes
// to the error screen instead of corrupting the rest of the runtime (VRAM
// staging buffers, audio, newlib internals).

#ifndef LNDS_CORE_LHEAP_H
#define LNDS_CORE_LHEAP_H

#include <stdbool.h>
#include <stddef.h>

#ifndef LNDS_LUA_HEAP_CAP
#define LNDS_LUA_HEAP_CAP   (2u * 1024u * 1024u)
#endif

typedef struct
{
    size_t used;        // bytes currently owned by Lua
    size_t peak;        // highest `used` since the last reset
    size_t cap;         // hard limit
    unsigned refused;   // allocations refused because of the cap or malloc
} lnds_lheap_stats_t;

// lua_Alloc-compatible allocator. `ud` is unused.
void *lnds_lheap_alloc(void *ud, void *ptr, size_t osize, size_t nsize);

// Reset counters (call before creating a new lua_State).
void lnds_lheap_reset(void);

const lnds_lheap_stats_t *lnds_lheap_stats(void);

#endif // LNDS_CORE_LHEAP_H
