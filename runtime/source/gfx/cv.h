// SPDX-License-Identifier: Zlib
//
// love-nds: software rasteriser for canvases (portable, integer only).
//
// The 3D engine can only draw to the screen, not into a texture, so a Canvas
// is drawn by the CPU: while a canvas is the render target, the renderer's
// hardware calls (gfx/r3d_hw.h: polygon format, colour, bind, begin, texture
// coordinate, vertex, end, scissor) are sent here instead of to the 3D
// engine, and this file draws the polygons into a bitmap in RAM. The canvas
// is then used as a texture like any image.
//
// Pixels are RGB555 with bit 15 set when opaque, which is also the DS direct
// colour texture format (so a canvas can be a texture without conversion) and
// the capture format.
//
// It follows the same rules as the DS 3D engine for 2D drawing (and as the
// host test build's model of it, runtime/host/r3d_soft.c): pixel centres,
// colour modulation, texture alpha times polygon alpha, 5-bit alpha blending,
// colour-0 transparency, clamp / repeat / mirror. Differences: polygons are
// drawn in submission order (no depth buffer, there is no need for one) and
// translucent polygons blend on every pixel they cover (no polygon-ID rule).

#ifndef LNDS_GFX_CV_H
#define LNDS_GFX_CV_H

#include <stdbool.h>
#include <stdint.h>

#include "gfx/r3d_fmt.h"

// Texture names at and above this belong to canvases.
#define CV_NAME_BASE    1000
#define CV_MAX_TEX      1024

typedef struct
{
    uint16_t *px;               // RGB555 + bit 15 opaque
    int w, h;                   // size in pixels
    int stride;                 // pixels per row (>= w)
    int dirty_y0, dirty_y1;     // rows drawn to since the last reset (y0 > y1: none)
} cv_target_t;

// True while a canvas is the render target: the r3d_hw_* calls then go to
// the cv_* functions below.
extern bool r3d_cv_on;

// Select the render target (NULL: back to the screen). `name` is the canvas's
// own texture name (0 if none), so drawing a canvas onto itself can be caught.
void cv_set_target(cv_target_t *t, int name);
int cv_target_name(void);

// Hardware-call equivalents (see gfx/r3d_hw.h).
void cv_poly_fmt(int alpha5);
void cv_color(uint16_t rgb15);
void cv_bind(int name);
void cv_begin_quads(void);
void cv_begin_tris(void);
void cv_texcoord(int16_t u, int16_t v);
void cv_vertex(int16_t x, int16_t y);
void cv_end(void);
void cv_scissor(int x, int y, int w, int h);

// Fill the target inside the scissor rectangle with `rgba` (RGB555 + bit 15).
void cv_clear(uint16_t rgba);

// --- textures the rasteriser can sample ----------------------------------------------

// Register a copy of a texture (the same arguments as r3d_hw_tex_create).
// Does nothing if memory runs out: such a texture is then not drawn into
// canvases.
void cv_tex_add(int name, r3d_fmt_t fmt, int w, int h, const void *texels,
                const uint16_t *pal, int npal, unsigned flags);
// Register a canvas's bitmap (stride == w, direct colour, clamped) under
// its texture name. The bitmap stays owned by the caller.
void cv_tex_alias(int name, int w, int h, const uint16_t *px);
void cv_tex_remove(int name);
void cv_tex_reset(void);

#endif // LNDS_GFX_CV_H
