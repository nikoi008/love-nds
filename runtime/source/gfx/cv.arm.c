// SPDX-License-Identifier: Zlib
//
// love-nds: software rasteriser for canvases. See gfx/cv.h.
//
// Built in ARM mode (the .arm.c name): the inner loops are short, and Thumb
// would turn every 64-bit multiplication into a library call.
//
// Numbers: vertices are integer pixels, texture coordinates are 16.16
// fixed-point texels (the renderer's 12.4 values shifted left by 12), edge
// positions are 16.16 pixels. No floating point anywhere.

#include <stdlib.h>
#include <string.h>

#include "gfx/cv.h"

bool r3d_cv_on;

// Pairs of pixels are written as one 32-bit store: the pointer may alias the
// 16-bit pixels without breaking the compiler's aliasing assumptions.
typedef uint32_t __attribute__((may_alias)) u32_alias_t;

typedef struct
{
    r3d_fmt_t fmt;
    int w, h;                   // sampled size: power of two (canvases: w x rows)
    unsigned flags;             // R3D_TEX_*
    const uint8_t *texels;
    const uint16_t *pal;
    bool owned;                 // texels were copied by cv_tex_add
} cv_tex_t;

static cv_tex_t *tex_table[CV_MAX_TEX];

typedef struct
{
    int x, y;
    int32_t u, v;
} cvv_t;

static cv_target_t *tgt;
static int tgt_name;
static int sc_x0, sc_y0, sc_x1, sc_y1;      // clip rectangle, inside the target

static int cur_a5 = 31;
static uint16_t cur_color = 0x7FFF;
static const cv_tex_t *cur_tex;
static bool tex_missing;                    // bound a texture that has no copy: draw nothing
static int32_t cur_u, cur_v;
static int mode_n, npend;
static cvv_t pend[4];

// --- small helpers -----------------------------------------------------------------

// n / 31 for n <= 976 without a division (checked over the whole range).
static inline unsigned div31(unsigned n)
{
    return (n * 2115u) >> 16;
}

static inline int imin(int a, int b) { return a < b ? a : b; }
static inline int imax(int a, int b) { return a > b ? a : b; }

static inline void mark_rows(int y0, int y1)
{
    if (y0 < tgt->dirty_y0)
        tgt->dirty_y0 = y0;
    if (y1 > tgt->dirty_y1)
        tgt->dirty_y1 = y1;
}

// A 5-bit colour channel as the 3D engine's 6-bit value, plus one (for the
// modulation formula).
static inline int c6p(int c5)
{
    return c5 ? c5 * 2 + 2 : 1;
}

// Source over destination. `rgb` has bit 15 clear, `a` is 1..31.
static inline void put(uint16_t *d, uint16_t rgb, int a)
{
    if (a >= 31)
    {
        *d = (uint16_t)(rgb | 0x8000);
        return;
    }
    uint16_t dv = *d;
    if (!(dv & 0x8000))
    {
        // Onto a transparent pixel: the bitmap has one bit of alpha, so a
        // mostly transparent source stays transparent.
        if (a >= 16)
            *d = (uint16_t)(rgb | 0x8000);
        return;
    }
    unsigned ia = (unsigned)(31 - a), ua = (unsigned)a;
    unsigned r = div31((rgb & 31u) * ua + (dv & 31u) * ia);
    unsigned g = div31(((rgb >> 5) & 31u) * ua + ((dv >> 5) & 31u) * ia);
    unsigned b = div31(((rgb >> 10) & 31u) * ua + ((dv >> 10) & 31u) * ia);
    *d = (uint16_t)(r | (g << 5) | (b << 10) | 0x8000u);
}

static void span_flat(uint16_t *d, int n, uint16_t rgb, int a)
{
    if (n <= 0 || a <= 0)
        return;
    if (a >= 31)
    {
        uint16_t v = (uint16_t)(rgb | 0x8000);
        // 32-bit stores for the aligned middle
        if (((uintptr_t)d & 2) && n > 0)
        {
            *d++ = v;
            n--;
        }
        uint32_t v2 = ((uint32_t)v << 16) | v;
        u32_alias_t *w = (u32_alias_t *)d;
        for (; n >= 2; n -= 2)
            *w++ = v2;
        if (n > 0)
            *(uint16_t *)w = v;
        return;
    }
    for (; n > 0; n--, d++)
        put(d, rgb, a);
}

// --- texture sampling --------------------------------------------------------------

// Texel at (tx, ty) after applying the wrap mode. Returns its alpha (0..31).
static inline __attribute__((always_inline)) int fetch(const cv_tex_t *t, r3d_fmt_t fmt, int tx, int ty, uint16_t *rgb)
{
    unsigned fl = t->flags;
    if (tx < 0 || tx >= t->w)
    {
        if (fl & R3D_TEX_REPEAT_S)
        {
            int period = (fl & R3D_TEX_MIRROR_S) ? 2 * t->w : t->w;
            int m = tx % period;
            if (m < 0)
                m += period;
            tx = ((fl & R3D_TEX_MIRROR_S) && m >= t->w) ? period - 1 - m : m;
        }
        else
        {
            tx = tx < 0 ? 0 : t->w - 1;
        }
    }
    if (ty < 0 || ty >= t->h)
    {
        if (fl & R3D_TEX_REPEAT_T)
        {
            int period = (fl & R3D_TEX_MIRROR_T) ? 2 * t->h : t->h;
            int m = ty % period;
            if (m < 0)
                m += period;
            ty = ((fl & R3D_TEX_MIRROR_T) && m >= t->h) ? period - 1 - m : m;
        }
        else
        {
            ty = ty < 0 ? 0 : t->h - 1;
        }
    }
    size_t i = (size_t)ty * (size_t)t->w + (size_t)tx;
    int idx;
    switch (fmt)
    {
        case R3D_FMT_DIRECT:
        {
            uint16_t c = ((const uint16_t *)t->texels)[i];
            *rgb = c & 0x7FFF;
            return (c & 0x8000) ? 31 : 0;
        }
        case R3D_FMT_PAL16:
            idx = (t->texels[i >> 1] >> ((i & 1) * 4)) & 15;
            *rgb = t->pal[idx] & 0x7FFF;
            return (idx == 0 && (fl & R3D_TEX_COLOR0)) ? 0 : 31;
        case R3D_FMT_PAL256:
            idx = t->texels[i];
            *rgb = t->pal[idx] & 0x7FFF;
            return (idx == 0 && (fl & R3D_TEX_COLOR0)) ? 0 : 31;
        case R3D_FMT_PAL4:
            idx = (t->texels[i >> 2] >> ((i & 3) * 2)) & 3;
            *rgb = t->pal[idx] & 0x7FFF;
            return (idx == 0 && (fl & R3D_TEX_COLOR0)) ? 0 : 31;
        case R3D_FMT_A3I5:
        {
            int b = t->texels[i];
            *rgb = t->pal[b & 31] & 0x7FFF;
            int a3 = b >> 5;
            return (a3 << 2) | (a3 >> 1);
        }
        case R3D_FMT_A5I3:
        {
            int b = t->texels[i];
            *rgb = t->pal[b & 7] & 0x7FFF;
            return b >> 3;
        }
    }
    *rgb = 0;
    return 0;
}

// One horizontal run of a textured polygon. u, v are the 16.16 texel
// coordinates at the first pixel centre, du, dv the change per pixel. `fmt`
// is a constant at every call site, so each format gets its own loop.
static inline __attribute__((always_inline))
void span_tex_fmt(uint16_t *d, int n, const cv_tex_t *t, r3d_fmt_t fmt, int32_t u, int32_t v,
                  int32_t du, int32_t dv, uint16_t vc, int a5)
{
    const bool modulate = vc != 0x7FFF;
    const int vr = c6p(vc & 31), vg = c6p((vc >> 5) & 31), vb = c6p((vc >> 10) & 31);
    for (; n > 0; n--, d++, u += du, v += dv)
    {
        uint16_t rgb;
        int a = fetch(t, fmt, u >> 16, v >> 16, &rgb);
        if (a == 0)
            continue;
        if (modulate)
        {
            int r = (((c6p(rgb & 31)) * vr - 1) >> 6) >> 1;
            int g = (((c6p((rgb >> 5) & 31)) * vg - 1) >> 6) >> 1;
            int b = (((c6p((rgb >> 10) & 31)) * vb - 1) >> 6) >> 1;
            rgb = (uint16_t)(r | (g << 5) | (b << 10));
        }
        if (a5 != 31)
            a = ((a + 1) * (a5 + 1) - 1) >> 5;
        put(d, rgb, a);
    }
}

// An unscaled, untinted, opaque-polygon blit (the usual sprite, or a canvas
// copied 1:1) never leaves the texture and needs no blending: texels are
// copied or skipped. Returns false if the span does not qualify.
static bool span_copy(uint16_t *d, int n, const cv_tex_t *t, int32_t u, int32_t v)
{
    int tx = u >> 16, ty = v >> 16;
    if (tx < 0 || tx + n > t->w || ty < 0 || ty >= t->h)
        return false;
    size_t row = (size_t)ty * (size_t)t->w;
    switch (t->fmt)
    {
        case R3D_FMT_DIRECT:
        {
            const uint16_t *src = (const uint16_t *)t->texels + row + (size_t)tx;
            for (int i = 0; i < n; i++)
            {
                uint16_t c = src[i];
                if (c & 0x8000)
                    d[i] = c;
            }
            return true;
        }
        case R3D_FMT_PAL16:
        {
            const bool c0 = (t->flags & R3D_TEX_COLOR0) != 0;
            const uint8_t *src = t->texels + ((row + (size_t)tx) >> 1);
            int odd = (int)((row + (size_t)tx) & 1);
            for (int i = 0; i < n; i++)
            {
                int idx = (src[(i + odd) >> 1] >> (((i + odd) & 1) * 4)) & 15;
                if (idx != 0 || !c0)
                    d[i] = (uint16_t)(t->pal[idx] | 0x8000);
            }
            return true;
        }
        case R3D_FMT_PAL256:
        {
            const bool c0 = (t->flags & R3D_TEX_COLOR0) != 0;
            const uint8_t *src = t->texels + row + (size_t)tx;
            for (int i = 0; i < n; i++)
            {
                int idx = src[i];
                if (idx != 0 || !c0)
                    d[i] = (uint16_t)(t->pal[idx] | 0x8000);
            }
            return true;
        }
        default:
            return false;       // translucent formats blend: the general loop
    }
}

static void span_tex(uint16_t *d, int n, const cv_tex_t *t, int32_t u, int32_t v,
                     int32_t du, int32_t dv, uint16_t vc, int a5)
{
    if (vc == 0x7FFF && a5 == 31 && du == 0x10000 && dv == 0 && span_copy(d, n, t, u, v))
        return;
    switch (t->fmt)
    {
        case R3D_FMT_DIRECT:
            span_tex_fmt(d, n, t, R3D_FMT_DIRECT, u, v, du, dv, vc, a5);
            break;
        case R3D_FMT_PAL16:
            span_tex_fmt(d, n, t, R3D_FMT_PAL16, u, v, du, dv, vc, a5);
            break;
        case R3D_FMT_PAL256:
            span_tex_fmt(d, n, t, R3D_FMT_PAL256, u, v, du, dv, vc, a5);
            break;
        case R3D_FMT_PAL4:
            span_tex_fmt(d, n, t, R3D_FMT_PAL4, u, v, du, dv, vc, a5);
            break;
        case R3D_FMT_A3I5:
            span_tex_fmt(d, n, t, R3D_FMT_A3I5, u, v, du, dv, vc, a5);
            break;
        case R3D_FMT_A5I3:
            span_tex_fmt(d, n, t, R3D_FMT_A5I3, u, v, du, dv, vc, a5);
            break;
    }
}

// --- polygons ----------------------------------------------------------------------------

// Axis-aligned rectangle given as the quad top-left, top-right, bottom-right,
// bottom-left (what the renderer emits for sprites, rectangles and glyphs).
static void rect(const cvv_t *v0, const cvv_t *v1, const cvv_t *v3, uint16_t vc)
{
    int xa = v0->x, xb = v1->x, ya = v0->y, yb = v3->y;
    int cx0 = imax(imin(xa, xb), sc_x0), cx1 = imin(imax(xa, xb), sc_x1);
    int cy0 = imax(imin(ya, yb), sc_y0), cy1 = imin(imax(ya, yb), sc_y1);
    if (cx0 >= cx1 || cy0 >= cy1)
        return;
    mark_rows(cy0, cy1 - 1);

    uint16_t *row = tgt->px + (size_t)cy0 * (size_t)tgt->stride + cx0;
    if (cur_tex == NULL)
    {
        for (int y = cy0; y < cy1; y++, row += tgt->stride)
            span_flat(row, cx1 - cx0, vc & 0x7FFF, cur_a5);
        return;
    }

    // u depends on x only, v on y only: linear between the corners, sampled
    // at pixel centres.
    int32_t ustep = (v1->u - v0->u) / (xb - xa);
    int32_t vstep = (v3->v - v0->v) / (yb - ya);
    int64_t u = (int64_t)v0->u + (((int64_t)ustep * (2 * (cx0 - xa) + 1)) >> 1);
    int64_t v = (int64_t)v0->v + (((int64_t)vstep * (2 * (cy0 - ya) + 1)) >> 1);
    for (int y = cy0; y < cy1; y++, row += tgt->stride, v += vstep)
        span_tex(row, cx1 - cx0, cur_tex, (int32_t)u, (int32_t)v, ustep, 0, vc, cur_a5);
}

static void tri(const cvv_t *p0, const cvv_t *p1, const cvv_t *p2, uint16_t vc)
{
    const cvv_t *t = p0, *m = p1, *b = p2, *s;
    if (t->y > m->y) { s = t; t = m; m = s; }
    if (m->y > b->y) { s = m; m = b; b = s; }
    if (t->y > m->y) { s = t; t = m; m = s; }

    int ys = imax(t->y, sc_y0), ye = imin(b->y, sc_y1);
    if (ys >= ye)
        return;
    mark_rows(ys, ye - 1);

    int32_t dudx = 0, dudy = 0, dvdx = 0, dvdy = 0;
    if (cur_tex != NULL)
    {
        int64_t ex1 = m->x - t->x, ey1 = m->y - t->y;
        int64_t ex2 = b->x - t->x, ey2 = b->y - t->y;
        int64_t det = ex1 * ey2 - ex2 * ey1;
        int64_t eu1 = (int64_t)m->u - t->u, eu2 = (int64_t)b->u - t->u;
        int64_t ev1 = (int64_t)m->v - t->v, ev2 = (int64_t)b->v - t->v;
        dudx = (int32_t)((eu1 * ey2 - eu2 * ey1) / det);
        dudy = (int32_t)((ex1 * eu2 - ex2 * eu1) / det);
        dvdx = (int32_t)((ev1 * ey2 - ev2 * ey1) / det);
        dvdy = (int32_t)((ex1 * ev2 - ex2 * ev1) / det);
    }

    int64_t slope_l = ((int64_t)(b->x - t->x) << 16) / (b->y - t->y);
    int64_t slope_tm = m->y > t->y ? ((int64_t)(m->x - t->x) << 16) / (m->y - t->y) : 0;
    int64_t slope_mb = b->y > m->y ? ((int64_t)(b->x - m->x) << 16) / (b->y - m->y) : 0;

    for (int y = ys; y < ye; y++)
    {
        int64_t xl = ((int64_t)t->x << 16) + ((slope_l * (2 * (y - t->y) + 1)) >> 1);
        int64_t xs;
        if (y < m->y)
            xs = ((int64_t)t->x << 16) + ((slope_tm * (2 * (y - t->y) + 1)) >> 1);
        else
            xs = ((int64_t)m->x << 16) + ((slope_mb * (2 * (y - m->y) + 1)) >> 1);
        int64_t lo = xl < xs ? xl : xs, hi = xl < xs ? xs : xl;
        // pixel x is covered when its centre x + 0.5 is in [lo, hi)
        int x0 = (int)((lo + 0x7FFF) >> 16), x1 = (int)((hi + 0x7FFF) >> 16);
        if (x0 < sc_x0)
            x0 = sc_x0;
        if (x1 > sc_x1)
            x1 = sc_x1;
        if (x0 >= x1)
            continue;
        uint16_t *d = tgt->px + (size_t)y * (size_t)tgt->stride + x0;
        if (cur_tex == NULL)
        {
            span_flat(d, x1 - x0, vc & 0x7FFF, cur_a5);
            continue;
        }
        int64_t cx = 2 * (x0 - t->x) + 1, cy = 2 * (y - t->y) + 1;
        int32_t u = (int32_t)((int64_t)t->u + (((int64_t)dudx * cx) >> 1) + (((int64_t)dudy * cy) >> 1));
        int32_t v = (int32_t)((int64_t)t->v + (((int64_t)dvdx * cx) >> 1) + (((int64_t)dvdy * cy) >> 1));
        span_tex(d, x1 - x0, cur_tex, u, v, dudx, dvdx, vc, cur_a5);
    }
}

// A zero-area polygon is drawn by the 3D engine as a 1-pixel line between
// its two farthest vertices, in the polygon's colour and alpha (this is how
// the renderer draws thin lines).
static void line_poly(const cvv_t *v, int n, uint16_t vc)
{
    int bi = 0, bj = 0;
    long best = -1;
    for (int i = 0; i < n; i++)
    {
        for (int j = i + 1; j < n; j++)
        {
            long dx = v[i].x - v[j].x, dy = v[i].y - v[j].y;
            if (dx * dx + dy * dy > best)
            {
                best = dx * dx + dy * dy;
                bi = i;
                bj = j;
            }
        }
    }
    int x0 = v[bi].x, y0 = v[bi].y, x1 = v[bj].x, y1 = v[bj].y;
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x0 < x1 ? 1 : -1;
    int dy = y1 > y0 ? y0 - y1 : y1 - y0, sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    uint16_t rgb = vc & 0x7FFF;
    for (;;)
    {
        if (x0 >= sc_x0 && x0 < sc_x1 && y0 >= sc_y0 && y0 < sc_y1)
        {
            put(tgt->px + (size_t)y0 * (size_t)tgt->stride + x0, rgb, cur_a5);
            mark_rows(y0, y0);
        }
        if (x0 == x1 && y0 == y1)
            break;
        int e2 = 2 * err;
        if (e2 >= dy)
        {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx)
        {
            err += dx;
            y0 += sy;
        }
    }
}

static inline int64_t area(const cvv_t *a, const cvv_t *b, const cvv_t *c)
{
    return (int64_t)(b->x - a->x) * (c->y - a->y) - (int64_t)(c->x - a->x) * (b->y - a->y);
}

static void poly(uint16_t vc)
{
    if (tgt == NULL || cur_a5 == 0 || tex_missing)
        return;
    if (sc_x1 <= sc_x0 || sc_y1 <= sc_y0)
        return;
    const cvv_t *v = pend;
    int64_t a0 = area(&v[0], &v[1], &v[2]);
    int64_t a1 = mode_n == 4 ? area(&v[0], &v[2], &v[3]) : 0;
    if (a0 == 0 && a1 == 0)
    {
        line_poly(v, mode_n, vc);
        return;
    }
    if (mode_n == 4 && v[0].y == v[1].y && v[1].x == v[2].x && v[2].y == v[3].y &&
        v[3].x == v[0].x)
    {
        rect(&v[0], &v[1], &v[3], vc);
        return;
    }
    if (a0 != 0)
        tri(&v[0], &v[1], &v[2], vc);
    if (mode_n == 4 && a1 != 0)
        tri(&v[0], &v[2], &v[3], vc);
}

// --- hardware-call equivalents -----------------------------------------------------

void cv_set_target(cv_target_t *t, int name)
{
    tgt = t;
    tgt_name = name;
    r3d_cv_on = t != NULL;
    mode_n = npend = 0;
    cur_tex = NULL;
    tex_missing = false;
    cur_a5 = 31;
    if (t != NULL)
    {
        sc_x0 = sc_y0 = 0;
        sc_x1 = t->w;
        sc_y1 = t->h;
    }
}

int cv_target_name(void)
{
    return tgt != NULL ? tgt_name : 0;
}

void cv_poly_fmt(int alpha5)
{
    cur_a5 = alpha5;
}

void cv_color(uint16_t rgb15)
{
    cur_color = rgb15;
}

void cv_bind(int name)
{
    tex_missing = false;
    cur_tex = NULL;
    if (name <= 0)
        return;
    if (name < CV_MAX_TEX && tex_table[name] != NULL)
        cur_tex = tex_table[name];
    else
        tex_missing = true;
}

void cv_begin_quads(void)
{
    mode_n = 4;
    npend = 0;
}

void cv_begin_tris(void)
{
    mode_n = 3;
    npend = 0;
}

void cv_texcoord(int16_t u, int16_t v)
{
    cur_u = (int32_t)u << 12;           // 12.4 texels -> 16.16 texels
    cur_v = (int32_t)v << 12;
}

// The colour of a polygon is the one current when its first vertex is added
// (the renderer never changes it inside a polygon).
static uint16_t poly_color;

void cv_vertex(int16_t x, int16_t y)
{
    if (mode_n == 0)
        return;
    if (npend == 0)
        poly_color = cur_color;
    cvv_t *v = &pend[npend++];
    v->x = x;
    v->y = y;
    v->u = cur_u;
    v->v = cur_v;
    if (npend == mode_n)
    {
        poly(poly_color);
        npend = 0;
    }
}

void cv_end(void)
{
    mode_n = npend = 0;
}

void cv_scissor(int x, int y, int w, int h)
{
    if (tgt == NULL)
        return;
    sc_x0 = imax(x, 0);
    sc_y0 = imax(y, 0);
    sc_x1 = imin(x + w, tgt->w);
    sc_y1 = imin(y + h, tgt->h);
}

void cv_clear(uint16_t rgba)
{
    if (tgt == NULL || sc_x1 <= sc_x0 || sc_y1 <= sc_y0)
        return;
    mark_rows(sc_y0, sc_y1 - 1);
    uint16_t *row = tgt->px + (size_t)sc_y0 * (size_t)tgt->stride + sc_x0;
    for (int y = sc_y0; y < sc_y1; y++, row += tgt->stride)
    {
        int n = sc_x1 - sc_x0;
        uint16_t *d = row;
        if (((uintptr_t)d & 2) && n > 0)
        {
            *d++ = rgba;
            n--;
        }
        uint32_t v2 = ((uint32_t)rgba << 16) | rgba;
        u32_alias_t *w = (u32_alias_t *)d;
        for (; n >= 2; n -= 2)
            *w++ = v2;
        if (n > 0)
            *(uint16_t *)w = rgba;
    }
}

// --- textures ----------------------------------------------------------------------

void cv_tex_add(int name, r3d_fmt_t fmt, int w, int h, const void *texels,
                const uint16_t *pal, int npal, unsigned flags)
{
    if (name <= 0 || name >= CV_NAME_BASE || texels == NULL)
        return;
    cv_tex_remove(name);
    size_t bytes = (size_t)w * (size_t)h * (size_t)r3d_fmt_bpp(fmt) / 8;
    size_t palbytes = 256 * sizeof(uint16_t);       // always room for 256 entries
    cv_tex_t *t = malloc(sizeof(cv_tex_t) + palbytes + bytes + 8);
    if (t == NULL)
        return;
    uint16_t *pcopy = (uint16_t *)(t + 1);
    uint8_t *tcopy = (uint8_t *)pcopy + palbytes;
    memset(pcopy, 0, palbytes);
    if (pal != NULL && npal > 0)
        memcpy(pcopy, pal, (size_t)(npal > 256 ? 256 : npal) * sizeof(uint16_t));
    memcpy(tcopy, texels, bytes);
    t->fmt = fmt;
    t->w = w;
    t->h = h;
    t->flags = flags;
    t->texels = tcopy;
    t->pal = pcopy;
    t->owned = true;
    tex_table[name] = t;
}

void cv_tex_alias(int name, int w, int h, const uint16_t *px)
{
    if (name < CV_NAME_BASE || name >= CV_MAX_TEX)
        return;
    cv_tex_remove(name);
    cv_tex_t *t = malloc(sizeof(cv_tex_t));
    if (t == NULL)
        return;
    t->fmt = R3D_FMT_DIRECT;
    t->w = w;
    t->h = h;
    t->flags = 0;
    t->texels = (const uint8_t *)px;
    t->pal = NULL;
    t->owned = false;
    tex_table[name] = t;
}

void cv_tex_remove(int name)
{
    if (name <= 0 || name >= CV_MAX_TEX || tex_table[name] == NULL)
        return;
    if (cur_tex == tex_table[name])
    {
        cur_tex = NULL;
        tex_missing = true;
    }
    free(tex_table[name]);
    tex_table[name] = NULL;
}

void cv_tex_reset(void)
{
    for (int i = 0; i < CV_MAX_TEX; i++)
        cv_tex_remove(i);
}
