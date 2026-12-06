// SPDX-License-Identifier: Zlib
//
// love-nds: r3d -- the main-screen renderer.
//
// The DS 3D engine is used as a 2D compositor (the approach of libnds' gl2d):
// orthographic projection, one raw v16 unit == one pixel, top-left origin as
// in LÖVE. The hardware rasterises, blends, modulates by vertex colour and
// orders; the CPU only builds and transforms vertices.
//
// This file and r3d.c are portable. Everything that touches the hardware is
// behind gfx/r3d_hw.h, so the same geometry code runs in the host test build.
//
// Transform: a CPU-side 2x3 affine matrix stack in 16.16 fixed point.
// Vertices are transformed on the CPU and sent with an identity modelview,
// which is cheaper than pushing a matrix to the geometry FIFO per draw.
//
// Ordering: every draw call gets a depth one step closer to the camera than
// the previous one, so later draws are on top (painter's order) although
// the DS renders opaque polygons before translucent ones. Each draw also
// gets a new polygon ID (1..62), so a translucent draw blends over earlier
// draws but never over itself (overlapping parts of one draw call, such as
// the corners of a rectangle outline, are not blended twice).
//
// Hardware limits per frame (GBATEK): 2048 polygons, 6144 vertices. The
// hardware drops geometry silently beyond them; r3d refuses whole draw calls
// instead (keeping a margin for clipped polygons, see R3D_MAX_VERTS) and
// counts them in r3d_stats_t.dropped.

#ifndef LNDS_GFX_R3D_H
#define LNDS_GFX_R3D_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/fix.h"
#include "gfx/cv.h"
#include "core/trig.h"
#include "gfx/r3d_fmt.h"

#define R3D_SCREEN_W        256
#define R3D_SCREEN_H        192

// Hardware: 2048 polygons and 6144 vertices of polygon/vertex RAM per frame.
// A polygon clipped by the screen edge is stored with extra vertices (up to
// 10 for a quad), which r3d cannot know in advance, so 512 vertices are kept
// as a margin for clipped geometry.
#define R3D_MAX_POLYS       2048
#define R3D_HW_MAX_VERTS    6144
#define R3D_MAX_VERTS       (R3D_HW_MAX_VERTS - 512)
#define R3D_MAX_DRAWS       4095    // depth steps available per frame
#define R3D_MATRIX_STACK    32

// One full turn in r3d angle units (binary angle, as libnds).
#define R3D_ANGLE_TURN      LNDS_ANGLE_TURN

typedef struct
{
    int polys;              // polygons submitted this frame
    int verts;              // vertices submitted this frame
    int draws;              // draw calls accepted this frame
    int dropped;            // draw calls refused because a limit was hit
} r3d_stats_t;

// x' = a*x + c*y + tx ; y' = b*x + d*y + ty   (LÖVE's Matrix4 naming)
typedef struct
{
    lnds_fix16 a, b, c, d, tx, ty;
} r3d_affine_t;

typedef enum { R3D_JOIN_MITER, R3D_JOIN_BEVEL, R3D_JOIN_NONE } r3d_join_t;
typedef enum { R3D_ARC_PIE, R3D_ARC_OPEN, R3D_ARC_CLOSED } r3d_arc_t;

// A texture in VRAM.
typedef struct
{
    int name;               // hardware texture name, 0 = none
    uint16_t w, h;          // texture size (power of two, 8..1024)
    uint16_t img_w, img_h;  // size of the useful image area (top-left)
    uint8_t fmt;            // r3d_fmt_t
    bool translucent;       // A3I5/A5I3: drawn in the translucent pass
    uint8_t flags;          // R3D_TEX_* it was created with
    uint32_t bytes;         // VRAM used (texels + palette)
} r3d_texture_t;

// One textured quad: destination rectangle in local units, texture
// coordinates in t16 (12.4 fixed point texels).
typedef struct
{
    lnds_fix16 x, y, w, h;
    int16_t u0, v0, u1, v1;
} r3d_tquad_t;

// A text glyph quad: destination rectangle in whole local pixels
// (top-left x0, y0; bottom-right x1, y1), texture coordinates in t16.
typedef struct
{
    int16_t x0, y0, x1, y1;
    int16_t u0, v0, u1, v1;
} r3d_gquad_t;

// A quad whose four corners are already computed (SpriteBatch): corners in
// local 16.16 coordinates in the order top-left, top-right, bottom-right,
// bottom-left, texture coordinates in t16, and the sprite's own colour
// (RGB555 multiplier, 0x7FFF = none) and alpha (0..31, 31 = opaque).
typedef struct
{
    lnds_fix16 x[4], y[4];
    int16_t u0, v0, u1, v1;
    uint16_t rgb;
    uint8_t alpha5;
    uint8_t pad;
} r3d_pquad_t;

// --- setup / frame -----------------------------------------------------------

// Power up the 3D engine on the main screen. Also called when a game
// restarts: it forgets every texture of the previous game.
void r3d_init(void);

// Start a frame: resets the matrix stack, depth counter and statistics.
void r3d_begin_frame(void);

// Finish a frame: hands the geometry to the hardware. The image is shown
// after the next vertical blank.
void r3d_end_frame(void);

// Statistics of the last finished frame.
const r3d_stats_t *r3d_get_stats(void);

// --- state ---------------------------------------------------------------------

void r3d_set_clear_color(int r, int g, int b);          // 0..255
// 0..255. Alpha 0 makes draws no-ops (the DS would draw wireframe).
void r3d_set_color(int r, int g, int b, int a);
void r3d_set_line_width(lnds_fix16 w);
void r3d_set_line_join(r3d_join_t join);
void r3d_set_point_size(lnds_fix16 size);

// Wireframe: polygons are drawn as outlines (DS: polygon alpha 0).
void r3d_set_wireframe(bool on);

// --- render target ---------------------------------------------------------------

// Draw into a canvas bitmap (gfx/cv.h, drawn by the CPU) instead of the
// screen; NULL goes back to the screen. `name` is the canvas's texture name.
// Coordinates, transform and scissor then refer to the canvas; the hardware
// polygon budget is not used.
void r3d_set_target(cv_target_t *t, int name);
bool r3d_target_is_canvas(void);

// Scissor rectangle in screen pixels (not affected by the transform, as in
// LÖVE). It is clamped to the screen; an empty rectangle hides every draw.
void r3d_set_scissor(int x, int y, int w, int h);
void r3d_clear_scissor(void);

// --- transform stack -------------------------------------------------------------

// Returns false (and does nothing) on stack overflow / underflow.
bool r3d_push(void);
bool r3d_pop(void);
int r3d_stack_depth(void);
void r3d_origin(void);
void r3d_translate(lnds_fix16 tx, lnds_fix16 ty);
void r3d_rotate(int angle);                     // R3D_ANGLE_TURN units
void r3d_scale(lnds_fix16 sx, lnds_fix16 sy);
void r3d_shear(lnds_fix16 kx, lnds_fix16 ky);
// current = current * m (m applies first)
void r3d_apply(const r3d_affine_t *m);
// current = m
void r3d_replace(const r3d_affine_t *m);
const r3d_affine_t *r3d_current(void);

// LÖVE's setTransformation(x, y, angle, sx, sy, ox, oy, kx, ky):
// translate * rotate * scale * shear * translate(-ox, -oy).
void r3d_affine_set(r3d_affine_t *m, lnds_fix16 x, lnds_fix16 y, int angle,
                    lnds_fix16 sx, lnds_fix16 sy, lnds_fix16 ox,
                    lnds_fix16 oy, lnds_fix16 kx, lnds_fix16 ky);
void r3d_affine_identity(r3d_affine_t *m);
// out = l * r (r applies first). `out` may alias either input.
void r3d_affine_mul(r3d_affine_t *out, const r3d_affine_t *l,
                    const r3d_affine_t *r);
void r3d_affine_point(const r3d_affine_t *m, lnds_fix16 x, lnds_fix16 y,
                      lnds_fix16 *ox, lnds_fix16 *oy);
// Returns false if the matrix is not invertible.
bool r3d_affine_invert(r3d_affine_t *out, const r3d_affine_t *m);

// Transform a point by the current matrix.
void r3d_transform_point(lnds_fix16 x, lnds_fix16 y,
                         lnds_fix16 *ox, lnds_fix16 *oy);

// --- primitives (16.16 local coordinates) ------------------------------------------

void r3d_rect_fill(lnds_fix16 x, lnds_fix16 y, lnds_fix16 w, lnds_fix16 h);
void r3d_rect_line(lnds_fix16 x, lnds_fix16 y, lnds_fix16 w, lnds_fix16 h);

// Rounded rectangle (LÖVE's rectangle with rx, ry). Radii are clamped to
// half the size; segments <= 0 picks LÖVE's automatic count.
void r3d_rect_rounded(bool fill, lnds_fix16 x, lnds_fix16 y, lnds_fix16 w,
                      lnds_fix16 h, lnds_fix16 rx, lnds_fix16 ry,
                      int segments);

// Polyline through `n` points (xy holds 2n values); closed adds the
// segment back to the first point. Uses the line width and join.
void r3d_polyline(const lnds_fix16 *xy, int n, bool closed);
void r3d_line(lnds_fix16 x0, lnds_fix16 y0, lnds_fix16 x1, lnds_fix16 y1);

// Filled polygon (triangle fan from the first vertex: correct for convex
// polygons and star-shaped ones around vertex 0, as in LÖVE).
void r3d_polygon_fill(const lnds_fix16 *xy, int n);

// segments <= 0 picks LÖVE's automatic count (capped for the DS budget).
void r3d_ellipse_fill(lnds_fix16 cx, lnds_fix16 cy, lnds_fix16 rx,
                      lnds_fix16 ry, int segments);
void r3d_ellipse_line(lnds_fix16 cx, lnds_fix16 cy, lnds_fix16 rx,
                      lnds_fix16 ry, int segments);

// Arc from angle a1 sweeping `sweep` (both R3D_ANGLE_TURN units, sweep may
// be negative; |sweep| >= one turn draws a full circle). segments <= 0 picks
// LÖVE's count scaled by the swept fraction.
void r3d_arc(bool fill, r3d_arc_t type, lnds_fix16 cx, lnds_fix16 cy,
             lnds_fix16 r, int a1, int sweep, int segments);

// Points: squares of the point size, centred on the transformed positions
// (the size is in screen pixels, not scaled by the transform).
void r3d_points(const lnds_fix16 *xy, int n);

// --- textures ----------------------------------------------------------------------

// Upload a texture (see r3d_hw_tex_create for the data layout). Returns
// false if VRAM is exhausted or the size is invalid.
bool r3d_texture_create(r3d_texture_t *tex, r3d_fmt_t fmt, int tw, int th,
                        int img_w, int img_h, const void *texels,
                        const uint16_t *pal, int npal, unsigned flags);
void r3d_texture_destroy(r3d_texture_t *tex);

// VRAM bytes held by live textures.
uint32_t r3d_texture_memory(void);

// Draw `n` textured quads of `tex` as one draw call, through `local` (may be
// NULL) and then the current transform, tinted by the current colour.
void r3d_draw_tquads(const r3d_texture_t *tex, const r3d_tquad_t *q, int n,
                     const r3d_affine_t *local);

// The same for text glyphs (r3d_gquad_t: whole-pixel rectangles). Draws
// exactly what r3d_draw_tquads draws for the quads {x0 << 16, y0 << 16,
// (x1 - x0) << 16, (y1 - y0) << 16, u0, v0, u1, v1}; when the transform
// is a pure translation, no multiplication is done per glyph.
void r3d_draw_gquads(const r3d_texture_t *tex, const r3d_gquad_t *q, int n,
                     const r3d_affine_t *local);

// Draw `n` prepared quads (SpriteBatch) through `local` (may be NULL) and
// the current transform. Each sprite is tinted by its own colour times the
// current colour. Sprites are drawn in order, later ones on top. Runs of
// opaque sprites cost one polygon format and one Begin/End; translucent
// sprites are separate polygons, as separate draw calls would be.
void r3d_draw_pquads(const r3d_texture_t *tex, const r3d_pquad_t *q, int n,
                     const r3d_affine_t *local);

#endif // LNDS_GFX_R3D_H
