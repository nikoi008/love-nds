// SPDX-License-Identifier: Zlib
//
// love-nds: capped Lua allocator implementation.

#include <stdlib.h>

#include "core/lheap.h"
#include "core/plat.h"

static lnds_lheap_stats_t st = { 0, 0, LNDS_LUA_HEAP_CAP, 0 };

void lnds_lheap_reset(void)
{
    st.used = 0;
    st.peak = 0;
    st.refused = 0;
    st.cap = lnds_plat_lua_heap_cap();     // 2 MB, more in DSi mode
}

const lnds_lheap_stats_t *lnds_lheap_stats(void)
{
    return &st;
}

void *lnds_lheap_alloc(void *ud, void *ptr, size_t osize, size_t nsize)
{
    (void)ud;

    // When ptr is NULL, osize encodes the object type, not a size.
    if (ptr == NULL)
        osize = 0;

    if (nsize == 0)
    {
        free(ptr);
        st.used -= osize;
        return NULL;
    }

    // Growing past the cap is refused; shrinking always succeeds.
    if (nsize > osize && st.used - osize + nsize > st.cap)
    {
        st.refused++;
        return NULL;
    }

    void *p = realloc(ptr, nsize);
    if (p == NULL)
    {
        st.refused++;
        return NULL;
    }

    st.used = st.used - osize + nsize;
    if (st.used > st.peak)
        st.peak = st.used;
    return p;
}
