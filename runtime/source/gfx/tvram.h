// SPDX-License-Identifier: Zlib
//
// love-nds: texture VRAM allocator with compaction (portable).
//
// Images and font atlases live in two pools of 3D texture memory:
//
//   * TVRAM_TEX: texels, VRAM banks A+B mapped as texture slots 0 and 1
//     (256 KB, one contiguous texture address space);
//   * TVRAM_PAL: palettes, VRAM bank E mapped as texture palette slots 0-3
//     (64 KB).
//
// Canvases have their own 128 KB slot (gfx/cv_vram.h) and do not use this.
//
// Both pools are first-fit over a list of live blocks sorted by address.
// Freeing a block leaves a hole, so after images of different sizes have
// been loaded and released, the free space can be split into holes that are
// each too small for a new texture although together they would be enough
// (fragmentation). tvram_compact() then slides every live block down to the
// lowest address it can take, so all the free space becomes one block at
// the end. The caller moves the data (the hardware layer, through the move
// callback, in address order) and updates the texture parameters it gave
// the GPU, so texture names and Lua Image objects stay valid.

#ifndef LNDS_GFX_TVRAM_H
#define LNDS_GFX_TVRAM_H

#include <stdbool.h>
#include <stdint.h>

#define TVRAM_TEX       0
#define TVRAM_PAL       1
#define TVRAM_POOLS     2

#define TVRAM_TEX_SIZE  0x40000u            // banks A + B
#define TVRAM_PAL_SIZE  0x10000u            // bank E

// Live blocks per pool (texture names are below CV_NAME_BASE, gfx/cv.h).
#define TVRAM_MAX_BLOCKS 1000

// Called once per block that moves, lowest address first. `to` < `from`;
// the ranges may overlap, so copy forwards (lowest address first).
typedef void (*tvram_move_fn)(int pool, int name, unsigned from, unsigned to,
                              unsigned bytes, void *user);

// Reserve `bytes` (rounded up to 8) for texture `name` at an address that
// is a multiple of `align` (a power of two, at least 8). Returns the byte
// offset in the pool, or -1 if no hole is large enough. Never moves
// anything. One block per name and pool.
int tvram_alloc(int pool, int name, unsigned bytes, unsigned align);

// Free the block of `name` (nothing if it has none).
void tvram_free(int pool, int name);

// Offset of the block of `name`, or -1.
int tvram_offset(int pool, int name);

// Would compacting make room for `bytes` at `align`? True when the free
// bytes in total are enough although no single hole is.
bool tvram_compaction_helps(int pool, unsigned bytes, unsigned align);

// Slide every live block down (see above). Returns the number of bytes
// moved (0: the pool was already compact).
unsigned tvram_compact(int pool, tvram_move_fn move, void *user);

typedef struct
{
    unsigned size;          // pool size
    unsigned used;          // bytes in live blocks
    unsigned free;          // size - used (includes alignment gaps)
    unsigned largest;       // largest hole (8-byte aligned start)
    unsigned blocks;        // live blocks
    unsigned compactions;   // compactions since start-up / reset
    unsigned moved;         // bytes moved by them in total
} tvram_stats_t;

void tvram_get_stats(int pool, tvram_stats_t *out);

// Forget every block and clear the counters (game restart).
void tvram_reset(void);

#endif // LNDS_GFX_TVRAM_H
