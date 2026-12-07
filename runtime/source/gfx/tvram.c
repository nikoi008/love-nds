// SPDX-License-Identifier: Zlib
//
// love-nds: texture VRAM allocator with compaction (portable, see tvram.h).

#include <stddef.h>

#include "gfx/tvram.h"

typedef struct
{
    uint32_t off, size;
    uint16_t align;
    uint16_t name;
} block_t;

typedef struct
{
    block_t b[TVRAM_MAX_BLOCKS];        // sorted by offset
    int n;
    unsigned size, used;
    unsigned compactions, moved;
} pool_t;

// Zero-initialised (bss, not 24 KB of initialised data in the binary): the
// sizes are filled in by get_pool.
static pool_t pools[TVRAM_POOLS];
static const unsigned pool_size[TVRAM_POOLS] = { TVRAM_TEX_SIZE, TVRAM_PAL_SIZE };

static unsigned round_up(unsigned v, unsigned a)
{
    return (v + a - 1u) & ~(a - 1u);
}

static pool_t *get_pool(int pool)
{
    if (pool < 0 || pool >= TVRAM_POOLS)
        return NULL;
    pools[pool].size = pool_size[pool];
    return &pools[pool];
}

static int find(const pool_t *p, int name)
{
    for (int i = 0; i < p->n; i++)
        if (p->b[i].name == name)
            return i;
    return -1;
}

int tvram_alloc(int pool, int name, unsigned bytes, unsigned align)
{
    pool_t *p = get_pool(pool);
    if (p == NULL || name <= 0 || name > 0xFFFF || bytes == 0 || p->n >= TVRAM_MAX_BLOCKS)
        return -1;
    if (align < 8u || (align & (align - 1u)) != 0)
        align = 8u;
    unsigned size = round_up(bytes, 8u);
    if (size > p->size || find(p, name) >= 0)
        return -1;

    // First hole that fits: before block i, after block i - 1.
    unsigned at = 0;
    int i;
    for (i = 0; i < p->n; i++)
    {
        at = round_up(at, align);
        if (at + size <= p->b[i].off)
            break;
        at = p->b[i].off + p->b[i].size;
    }
    at = round_up(at, align);
    if (at + size > p->size)
        return -1;

    for (int k = p->n; k > i; k--)
        p->b[k] = p->b[k - 1];
    p->b[i].off = at;
    p->b[i].size = size;
    p->b[i].align = (uint16_t)align;
    p->b[i].name = (uint16_t)name;
    p->n++;
    p->used += size;
    return (int)at;
}

void tvram_free(int pool, int name)
{
    pool_t *p = get_pool(pool);
    if (p == NULL)
        return;
    int i = find(p, name);
    if (i < 0)
        return;
    p->used -= p->b[i].size;
    for (int k = i; k + 1 < p->n; k++)
        p->b[k] = p->b[k + 1];
    p->n--;
}

int tvram_offset(int pool, int name)
{
    pool_t *p = get_pool(pool);
    if (p == NULL)
        return -1;
    int i = find(p, name);
    return i < 0 ? -1 : (int)p->b[i].off;
}

// Where the blocks would end if they were compacted.
static unsigned compact_end(const pool_t *p)
{
    unsigned at = 0;
    for (int i = 0; i < p->n; i++)
        at = round_up(at, p->b[i].align) + p->b[i].size;
    return at;
}

bool tvram_compaction_helps(int pool, unsigned bytes, unsigned align)
{
    pool_t *p = get_pool(pool);
    if (p == NULL || bytes == 0 || p->n >= TVRAM_MAX_BLOCKS)
        return false;
    if (align < 8u || (align & (align - 1u)) != 0)
        align = 8u;
    return round_up(compact_end(p), align) + round_up(bytes, 8u) <= p->size;
}

unsigned tvram_compact(int pool, tvram_move_fn move, void *user)
{
    pool_t *p = get_pool(pool);
    if (p == NULL)
        return 0;
    unsigned at = 0, moved = 0;
    for (int i = 0; i < p->n; i++)
    {
        block_t *b = &p->b[i];
        unsigned to = round_up(at, b->align);
        if (to < b->off)
        {
            // Blocks move in address order and only down, so a block's new
            // place never covers data that has not moved yet.
            if (move != NULL)
                move(pool, b->name, b->off, to, b->size, user);
            moved += b->size;
            b->off = to;
        }
        at = b->off + b->size;
    }
    if (moved != 0)
    {
        p->compactions++;
        p->moved += moved;
    }
    return moved;
}

void tvram_get_stats(int pool, tvram_stats_t *out)
{
    pool_t *p = get_pool(pool);
    if (p == NULL || out == NULL)
        return;
    unsigned largest = 0, at = 0;
    for (int i = 0; i <= p->n; i++)
    {
        unsigned end = i < p->n ? p->b[i].off : p->size;
        if (end > at && end - at > largest)
            largest = end - at;
        if (i < p->n)
            at = round_up(p->b[i].off + p->b[i].size, 8u);
    }
    out->size = p->size;
    out->used = p->used;
    out->free = p->size - p->used;
    out->largest = largest;
    out->blocks = (unsigned)p->n;
    out->compactions = p->compactions;
    out->moved = p->moved;
}

void tvram_reset(void)
{
    for (int i = 0; i < TVRAM_POOLS; i++)
    {
        pools[i].n = 0;
        pools[i].used = 0;
        pools[i].compactions = 0;
        pools[i].moved = 0;
    }
}
