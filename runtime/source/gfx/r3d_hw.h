// SPDX-License-Identifier: Zlib
//
// love-nds: hardware interface of the r3d renderer.
//
// r3d.c (portable) builds all geometry: transforms, outlines, fans, depth
// order, limits. Only the calls declared here touch the 3D hardware. On the
// DS they are thin `static inline` wrappers over the libnds geometry FIFO
// commands, so the split costs nothing per vertex. The host test build
// (runtime/host/) implements the same functions with a software rasteriser
// that follows the DS rules that matter for 2D (opaque-then-translucent
// rendering, depth test, translucent polygon-ID rule, texture formats,
// RGB555 / 5-bit alpha).
//
// Vertex coordinates are raw v16 integers in screen pixels (the projection
// maps one unit to one pixel, top-left origin). Texture coordinates are t16
// (12.4 fixed point texels).

#ifndef LNDS_GFX_R3D_HW_H
#define LNDS_GFX_R3D_HW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "gfx/cv.h"
#include "gfx/r3d_fmt.h"

#ifdef LNDS_HOST

// --- host test build: implemented in runtime/host/r3d_soft.c -------------

void r3d_hw_init(void);
void r3d_hw_flush(void);
void r3d_hw_clear_color(int r5, int g5, int b5);
void r3d_hw_poly_fmt(int alpha5, int poly_id);
void r3d_hw_color(uint16_t rgb15);
void r3d_hw_bind(int tex_name);
void r3d_hw_begin_quads(void);
void r3d_hw_begin_tris(void);
void r3d_hw_vertex_z(int16_t x, int16_t y, int16_t z);
void r3d_hw_vertex(int16_t x, int16_t y);
void r3d_hw_texcoord(int16_t u, int16_t v);
void r3d_hw_end(void);
void r3d_hw_scissor(int x, int y, int w, int h);

// Screen-only variants (see below); the host's functions check r3d_cv_on
// themselves, so they are the same calls.
#define r3d_hw_gx_texcoord(u, v)    r3d_hw_texcoord((u), (v))
#define r3d_hw_gx_vertex(x, y)      r3d_hw_vertex((x), (y))

#else

// --- Nintendo DS ------------------------------------------------------------

#include <nds.h>

// Video mode, VRAM banks, GL state and the 2D projection (r3d_hw_ds.c).
void r3d_hw_init(void);

// Restrict rendering to a screen rectangle (scissor) by re-targeting the
// viewport and the projection; see r3d_hw_ds.c. w <= 0 disables drawing.
void r3d_hw_scissor(int x, int y, int w, int h);

static inline void r3d_hw_flush(void)
{
    // Manual translucent sort keeps submission order (painter's order).
    glFlush(GL_TRANS_MANUALSORT);
}

static inline void r3d_hw_clear_color(int r5, int g5, int b5)
{
    glClearColor((uint8_t)r5, (uint8_t)g5, (uint8_t)b5, 31);
}

// While a canvas is the render target (r3d_cv_on) every call below goes to
// the software rasteriser (gfx/cv.h) instead of the 3D engine.

// Binds a canvas's texture (gfx/cv_vram_ds.c).
void cv_vram_bind(int name);

static inline void r3d_hw_poly_fmt(int alpha5, int poly_id)
{
    if (r3d_cv_on)
    {
        cv_poly_fmt(alpha5);
        return;
    }
    // 1-dot polygons (points, tiny glyphs) must not be hidden by the 1-dot
    // depth cutoff.
    glPolyFmt(POLY_ALPHA(alpha5) | POLY_CULL_NONE | POLY_ID(poly_id) |
              POLY_MODULATION | POLY_RENDER_1DOT_POLYS);
}

static inline void r3d_hw_color(uint16_t rgb15)
{
    if (r3d_cv_on)
        cv_color(rgb15);
    else
        glColor(rgb15);
}

// The texture and palette parameters of each texture name below
// CV_NAME_BASE (r3d_hw_ds.c). Name 0 is "no texture": both 0.
extern uint32_t r3d_hw_tex_param[CV_NAME_BASE];
extern uint16_t r3d_hw_tex_pal[CV_NAME_BASE];

static inline void r3d_hw_bind(int tex_name)
{
    if (r3d_cv_on)
        cv_bind(tex_name);
    else if (tex_name >= CV_NAME_BASE)
        cv_vram_bind(tex_name);
    else
    {
        GFX_TEX_FORMAT = r3d_hw_tex_param[tex_name];
        GFX_PAL_FORMAT = r3d_hw_tex_pal[tex_name];
    }
}

static inline void r3d_hw_begin_quads(void)
{
    if (r3d_cv_on)
        cv_begin_quads();
    else
        glBegin(GL_QUADS);
}

static inline void r3d_hw_begin_tris(void)
{
    if (r3d_cv_on)
        cv_begin_tris();
    else
        glBegin(GL_TRIANGLES);
}

static inline void r3d_hw_end(void)
{
    if (r3d_cv_on)
        cv_end();
    else
        glEnd();
}

static inline void r3d_hw_vertex_z(int16_t x, int16_t y, int16_t z)
{
    if (r3d_cv_on)
        cv_vertex(x, y);
    else
        glVertex3v16(x, y, z);
}

static inline void r3d_hw_vertex(int16_t x, int16_t y)
{
    if (r3d_cv_on)
        cv_vertex(x, y);
    else
        glVertex2v16(x, y);     // keeps the previous z
}

static inline void r3d_hw_texcoord(int16_t u, int16_t v)
{
    if (r3d_cv_on)
        cv_texcoord(u, v);
    else
        glTexCoord2t16(u, v);
}

// The same two commands for callers that already checked !r3d_cv_on (the
// text loop): a single register write each, no branch.
static inline void r3d_hw_gx_texcoord(int16_t u, int16_t v)
{
    glTexCoord2t16(u, v);
}

static inline void r3d_hw_gx_vertex(int16_t x, int16_t y)
{
    glVertex2v16(x, y);
}

#endif // LNDS_HOST

// --- texture memory (DS: r3d_hw_ds.c, host: r3d_soft.c) ----------------------

// Create a texture. `texels` holds w*h texels in `fmt` (row-major, the
// hardware layout); `pal` holds `npal` RGB555 colours (may be 0 for
// R3D_FMT_DIRECT). `flags` are R3D_TEX_* (colour-0 transparency for
// PAL4/PAL16/PAL256, repeat and mirror). Returns the texture name, or 0 if
// texture or palette memory is exhausted.
int r3d_hw_tex_create(r3d_fmt_t fmt, int w, int h, const void *texels,
                      const uint16_t *pal, int npal, unsigned flags);

void r3d_hw_tex_delete(int name);

// Forget every texture (used when a game restarts).
void r3d_hw_tex_reset(void);

#endif // LNDS_GFX_R3D_HW_H
