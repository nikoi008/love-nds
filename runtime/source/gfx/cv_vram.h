// SPDX-License-Identifier: Zlib
//
// love-nds: texture memory for canvases.
//
// A canvas is drawn by the CPU into a bitmap in RAM (gfx/cv.h) and drawn
// to the screen by the 3D engine as a texture, so the bitmap has to be in
// texture VRAM. The 3D engine reads textures all through the frame it is
// displaying, and the CPU cannot write a bank that is mapped as texture
// memory, so a canvas could not be updated while a frame that uses it is
// being rendered. The canvases therefore live in one texture slot (128 KB,
// slot 2) that is backed by two VRAM banks, C and D, taking turns:
//
//   * the front bank is mapped as texture slot 2: the frame being displayed
//     reads it;
//   * the back bank is mapped as LCD memory: the CPU copies changed canvases
//     into it while the next frame is built;
//   * right after the vblank that starts the next frame, the banks swap.
//
// So a canvas drawn into during a frame shows that frame's content when it is
// drawn later in the same frame, with no flicker. All canvases share the
// 128 KB. The host build keeps the same limits but needs no VRAM.

#ifndef LNDS_GFX_CV_VRAM_H
#define LNDS_GFX_CV_VRAM_H

#include <stdbool.h>
#include <stdint.h>

#define CV_VRAM_SIZE    0x20000

// Reserve `bytes` in the slot; returns the byte offset (8-byte aligned) or
// -1 if there is no room. The slot is shared by every canvas.
int cv_vram_alloc(unsigned bytes);
void cv_vram_free(int off, unsigned bytes);
unsigned cv_vram_used(void);

// Tell the hardware layer about a canvas texture: its name (>= CV_NAME_BASE),
// the texture size (powers of two), where it is in the slot and its bitmap
// (the host build samples the bitmap directly).
void cv_vram_register(int name, int tex_w, int tex_h, int off, uint16_t *px);
void cv_vram_unregister(int name);

// Copy rows y0..y1 of a bitmap (`stride` pixels per row) to its place in the
// back bank. Call for every canvas that changed since the back bank was last
// updated, then the banks swap at the next vblank (cv_vram_swap).
void cv_vram_upload(int off, const uint16_t *px, int stride, int y0, int y1);

// Index (0 or 1) of the bank the next upload goes to, so callers can track
// which canvases are out of date in which bank.
int cv_vram_back(void);

// Swap the banks if anything was uploaded since the last swap. Call right
// after the vblank that displays the frame.
void cv_vram_swap(void);

// Forget everything (game restart).
void cv_vram_reset(void);
void cv_vram_alloc_reset(void);     // the allocator only (cv_vram.c)

#endif // LNDS_GFX_CV_VRAM_H
