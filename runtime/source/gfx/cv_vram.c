// SPDX-License-Identifier: Zlib
//
// love-nds: canvas texture memory allocator (portable part, see cv_vram.h).

#include "gfx/cv_vram.h"

#define MAX_BLOCKS  32

typedef struct
{
    int off, size;
} block_t;

static block_t blocks[MAX_BLOCKS];      // sorted by offset
static int nblocks;
static unsigned used_bytes;

static unsigned align8(unsigned n)
{
    return (n + 7u) & ~7u;
}

int cv_vram_alloc(unsigned bytes)
{
    unsigned size = align8(bytes);
    if (size == 0 || size > CV_VRAM_SIZE || nblocks >= MAX_BLOCKS)
        return -1;

    // First gap that fits, between consecutive blocks.
    unsigned at = 0;
    int i;
    for (i = 0; i < nblocks; i++)
    {
        if ((unsigned)blocks[i].off >= at + size)
            break;
        at = (unsigned)(blocks[i].off + blocks[i].size);
    }
    if (at + size > CV_VRAM_SIZE)
        return -1;
    for (int k = nblocks; k > i; k--)
        blocks[k] = blocks[k - 1];
    blocks[i].off = (int)at;
    blocks[i].size = (int)size;
    nblocks++;
    used_bytes += size;
    return (int)at;
}

void cv_vram_free(int off, unsigned bytes)
{
    (void)bytes;
    for (int i = 0; i < nblocks; i++)
    {
        if (blocks[i].off != off)
            continue;
        used_bytes -= (unsigned)blocks[i].size;
        for (int k = i; k + 1 < nblocks; k++)
            blocks[k] = blocks[k + 1];
        nblocks--;
        return;
    }
}

unsigned cv_vram_used(void)
{
    return used_bytes;
}

void cv_vram_alloc_reset(void)
{
    nblocks = 0;
    used_bytes = 0;
}
