// SPDX-License-Identifier: Zlib
//
// love-nds host test build: software implementation of gfx/r3d_hw.h.
//
// Not an emulator. It follows the DS 3D rules that 2D drawing depends on,
// so geometry and ordering bugs show up in host screenshots:
//
// * opaque polygons are rendered first, then translucent ones in submission
//   order (manual sort), both depth-tested (larger z = closer, strict);
//   translucent pixels do not write depth;
// * a translucent pixel is not drawn over a translucent pixel with the same
//   polygon ID;
// * polygons with alpha 1..30, or an A3I5/A5I3 texture, are translucent;
//   alpha 0 polygons are drawn as wireframe;
// * texture formats PAL4/PAL16/PAL256/A3I5/A5I3/DIRECT, colour-0
//   transparency, clamped nearest sampling, GBATEK's modulation formula;
// * RGB555 output, 5-bit alpha blending.
//
// It also counts the polygons and vertices it receives, so tests can check
// that r3d's own accounting (which guards the hardware limits) is exact.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gfx/cv.h"
#include "gfx/cv_vram.h"
#include "gfx/r3d.h"
#include "gfx/r3d_hw.h"
#include "gfx/tvram.h"
#include "host.h"

#define W R3D_SCREEN_W
#define H R3D_SCREEN_H
#define MAX_TEX 1024

typedef struct
{
    int32_t x, y;
    int32_t u, v;           // t16
    uint16_t color;
} svert_t;

typedef struct
{
    svert_t v[4];
    int n;
    int16_t z;
    uint8_t alpha5, poly_id;
    int tex;
    int cx0, cy0, cx1, cy1; // clip rectangle (scissor)
} spoly_t;

typedef struct
{
    bool used;
    bool alias;             // texels belong to a canvas
    r3d_fmt_t fmt;
    int w, h;
    uint8_t *texels;        // in tex_vram (or a canvas bank)
    const uint8_t *pal;     // in pal_vram, RGB555 little-endian; NULL: none
    int npal;
    bool c0t;
    unsigned flags;
} stex_t;

static stex_t texs[MAX_TEX];

// Texture memory, modelled like the DS (gfx/tvram.h): 256 KB of texels and
// 64 KB of palettes, allocated and compacted by the same code. Textures
// sample from here, so a texture whose data or address is wrong after a
// compaction shows wrong pixels in host screenshots too.
static uint8_t tex_vram[TVRAM_TEX_SIZE];
static uint8_t pal_vram[TVRAM_PAL_SIZE];

// Polygons of the frame being built. Twice the hardware limit, so overflows
// are detected instead of overwriting memory.
static spoly_t polys[2 * R3D_MAX_POLYS];
static int npolys;
static long nverts;
static bool overflow;

static uint16_t fb[H][W];
static int16_t zb[H][W];
static uint8_t idb[H][W];
static uint16_t clear_rgb;

// current geometry state
static int cur_alpha5 = 31, cur_id = 1;
static uint16_t cur_color = 0x7FFF;
static int cur_tex;
static int16_t cur_z;
static int32_t cur_u, cur_v;
static int mode_n;              // 4 = quads, 3 = triangles, 0 = outside
static svert_t pend[4];
static int npend;
static int sc_x0, sc_y0, sc_x1 = W, sc_y1 = H;

static host_frame_stats_t last_stats;

// --- r3d_hw.h ----------------------------------------------------------------

void r3d_hw_init(void)
{
    npolys = 0;
    nverts = 0;
    overflow = false;
    clear_rgb = 0;
    cur_alpha5 = 31;
    cur_id = 1;
    cur_color = 0x7FFF;
    cur_tex = 0;
    mode_n = 0;
    npend = 0;
    sc_x0 = sc_y0 = 0;
    sc_x1 = W;
    sc_y1 = H;
    cv_vram_reset();
}

void r3d_hw_clear_color(int r5, int g5, int b5)
{
    clear_rgb = (uint16_t)(r5 | (g5 << 5) | (b5 << 10));
}

// While a canvas is the render target every call is forwarded to the software
// rasteriser in gfx/cv.arm.c, as the DS wrappers in r3d_hw.h do.

void r3d_hw_poly_fmt(int alpha5, int poly_id)
{
    if (r3d_cv_on)
    {
        cv_poly_fmt(alpha5);
        return;
    }
    cur_alpha5 = alpha5;
    cur_id = poly_id;
}

void r3d_hw_color(uint16_t rgb15)
{
    if (r3d_cv_on)
        cv_color(rgb15);
    else
        cur_color = rgb15;
}

void r3d_hw_bind(int tex_name)
{
    if (r3d_cv_on)
        cv_bind(tex_name);
    else
        cur_tex = tex_name;
}

void r3d_hw_begin_quads(void)
{
    if (r3d_cv_on)
    {
        cv_begin_quads();
        return;
    }
    mode_n = 4;
    npend = 0;
}

void r3d_hw_begin_tris(void)
{
    if (r3d_cv_on)
    {
        cv_begin_tris();
        return;
    }
    mode_n = 3;
    npend = 0;
}

void r3d_hw_texcoord(int16_t u, int16_t v)
{
    if (r3d_cv_on)
    {
        cv_texcoord(u, v);
        return;
    }
    cur_u = u;
    cur_v = v;
}

void r3d_hw_end(void)
{
    if (r3d_cv_on)
    {
        cv_end();
        return;
    }
    if (npend != 0)
        fprintf(stderr, "r3d_soft: glEnd with %d dangling vertices\n", npend);
    mode_n = 0;
    npend = 0;
}

void r3d_hw_scissor(int x, int y, int w, int h)
{
    if (r3d_cv_on)
    {
        cv_scissor(x, y, w, h);
        return;
    }
    sc_x0 = x;
    sc_y0 = y;
    sc_x1 = x + w;
    sc_y1 = y + h;
}

static void add_vertex(int16_t x, int16_t y)
{
    if (mode_n == 0)
    {
        fprintf(stderr, "r3d_soft: vertex outside glBegin/glEnd\n");
        return;
    }
    svert_t *v = &pend[npend++];
    v->x = x;
    v->y = y;
    v->u = cur_u;
    v->v = cur_v;
    v->color = cur_color;
    if (npend == mode_n)
    {
        nverts += mode_n;
        if (npolys >= (int)(sizeof(polys) / sizeof(polys[0])))
        {
            overflow = true;
        }
        else
        {
            spoly_t *p = &polys[npolys++];
            memcpy(p->v, pend, sizeof(pend));
            p->n = mode_n;
            p->z = cur_z;
            p->alpha5 = (uint8_t)cur_alpha5;
            p->poly_id = (uint8_t)cur_id;
            p->tex = cur_tex;
            p->cx0 = sc_x0; p->cy0 = sc_y0; p->cx1 = sc_x1; p->cy1 = sc_y1;
        }
        npend = 0;
    }
}

void r3d_hw_vertex_z(int16_t x, int16_t y, int16_t z)
{
    if (r3d_cv_on)
    {
        cv_vertex(x, y);
        return;
    }
    cur_z = z;
    add_vertex(x, y);
}

void r3d_hw_vertex(int16_t x, int16_t y)
{
    if (r3d_cv_on)
    {
        cv_vertex(x, y);
        return;
    }
    add_vertex(x, y);
}

// --- textures ----------------------------------------------------------------

static unsigned pal_align(r3d_fmt_t fmt)
{
    return fmt == R3D_FMT_PAL4 ? 8u : 16u;
}

static void on_move(int pool, int name, unsigned from, unsigned to, unsigned bytes,
                    void *user)
{
    (void)user;
    uint8_t *base = pool == TVRAM_PAL ? pal_vram : tex_vram;
    memmove(base + to, base + from, bytes);
    // What the DS does with its texture parameters: point at the new place.
    if (pool == TVRAM_PAL)
        texs[name].pal = pal_vram + to;
    else
        texs[name].texels = tex_vram + to;
}

static int alloc_vram(int pool, int name, unsigned bytes, unsigned align)
{
    int off = tvram_alloc(pool, name, bytes, align);
    if (off < 0 && tvram_compaction_helps(pool, bytes, align))
    {
        tvram_compact(pool, on_move, NULL);
        off = tvram_alloc(pool, name, bytes, align);
    }
    return off;
}

int r3d_hw_tex_create(r3d_fmt_t fmt, int w, int h, const void *texels,
                      const uint16_t *pal, int npal, unsigned flags)
{
    if (texels == NULL)
        return 0;
    if (npal > 256)
        npal = 256;
    if (pal == NULL)
        npal = 0;
    // Same name range as the DS (below the canvas names).
    for (int i = 1; i < CV_NAME_BASE; i++)
    {
        if (texs[i].used)
            continue;
        stex_t *t = &texs[i];
        unsigned bytes = (unsigned)w * (unsigned)h * (unsigned)r3d_fmt_bpp(fmt) / 8u;
        int toff = alloc_vram(TVRAM_TEX, i, bytes, 8);
        if (toff < 0)
            return 0;
        int poff = -1;
        if (npal > 0)
        {
            poff = alloc_vram(TVRAM_PAL, i, (unsigned)npal * 2u, pal_align(fmt));
            if (poff < 0)
            {
                tvram_free(TVRAM_TEX, i);
                return 0;
            }
        }
        memset(t, 0, sizeof(*t));
        t->texels = tex_vram + toff;
        memcpy(t->texels, texels, bytes);
        if (poff >= 0)
        {
            t->pal = pal_vram + poff;
            memcpy(pal_vram + poff, pal, (size_t)npal * 2);
        }
        t->used = true;
        t->fmt = fmt;
        t->w = w;
        t->h = h;
        t->npal = npal;
        t->c0t = (flags & R3D_TEX_COLOR0) != 0;
        t->flags = flags;
        cur_tex = i;
        cv_tex_add(i, fmt, w, h, texels, pal, npal, flags);
        return i;
    }
    return 0;
}

void r3d_hw_tex_delete(int name)
{
    if (name <= 0 || name >= MAX_TEX || !texs[name].used)
        return;
    if (!texs[name].alias)
    {
        tvram_free(TVRAM_TEX, name);
        tvram_free(TVRAM_PAL, name);
        // Freed memory keeps its old contents, as on the DS.
    }
    memset(&texs[name], 0, sizeof(texs[name]));
    cv_tex_remove(name);
}

void r3d_hw_tex_reset(void)
{
    for (int i = 1; i < MAX_TEX; i++)
        r3d_hw_tex_delete(i);
    cv_tex_reset();
    tvram_reset();
    memset(tex_vram, 0xCD, sizeof(tex_vram));   // never-written memory shows as garbage
    memset(pal_vram, 0xCD, sizeof(pal_vram));
}

// --- canvas textures (gfx/cv_vram.h) ------------------------------------------
//
// The host model works like the DS: two 128 KB banks, one that the 3D model
// samples (front) and one that uploads go to (back), swapped at vblank. A
// canvas that is not uploaded correctly shows garbage here too, so the
// stale-row bookkeeping in l_canvas.c is tested.

#define CV_SLOTS (MAX_TEX - CV_NAME_BASE)

static uint8_t cv_bank[2][CV_VRAM_SIZE];
static int cv_front;
static bool cv_pending;
static int cv_off[CV_SLOTS];
static bool cv_reg[CV_SLOTS];

static void cv_point_textures(void)
{
    for (int i = 0; i < CV_SLOTS; i++)
    {
        if (cv_reg[i])
            texs[CV_NAME_BASE + i].texels = cv_bank[cv_front] + cv_off[i];
    }
}

void cv_vram_register(int name, int tex_w, int tex_h, int off, uint16_t *px)
{
    (void)px;
    if (name < CV_NAME_BASE || name >= MAX_TEX)
        return;
    stex_t *t = &texs[name];
    memset(t, 0, sizeof(*t));
    t->used = true;
    t->alias = true;
    t->fmt = R3D_FMT_DIRECT;
    t->w = tex_w;
    t->h = tex_h;
    cv_off[name - CV_NAME_BASE] = off;
    cv_reg[name - CV_NAME_BASE] = true;
    t->texels = cv_bank[cv_front] + off;
}

void cv_vram_unregister(int name)
{
    if (name >= CV_NAME_BASE && name < MAX_TEX)
    {
        memset(&texs[name], 0, sizeof(texs[name]));
        cv_reg[name - CV_NAME_BASE] = false;
    }
}

void cv_vram_upload(int off, const uint16_t *px, int stride, int y0, int y1)
{
    if (y1 < y0)
        return;
    size_t row = (size_t)stride * 2;
    memcpy(cv_bank[cv_front ^ 1] + off + (size_t)y0 * row, (const uint8_t *)px + (size_t)y0 * row,
           (size_t)(y1 - y0 + 1) * row);
    cv_pending = true;
}

int cv_vram_back(void)
{
    return cv_front ^ 1;
}

void cv_vram_swap(void)
{
    if (!cv_pending)
        return;
    cv_front ^= 1;
    cv_pending = false;
    cv_point_textures();
}

void cv_vram_reset(void)
{
    cv_vram_alloc_reset();
    memset(cv_bank, 0xCD, sizeof(cv_bank));     // anything not uploaded shows as garbage
    memset(cv_reg, 0, sizeof(cv_reg));
    cv_front = 0;
    cv_pending = false;
}

// Texel (RGB555 + alpha5) at integer texel coordinates.
static int wrap_coord(int c, int size, bool repeat, bool mirror)
{
    if (!repeat)
        return c < 0 ? 0 : (c >= size ? size - 1 : c);
    int period = mirror ? 2 * size : size;
    int m = ((c % period) + period) % period;
    return (mirror && m >= size) ? period - 1 - m : m;
}

static void sample(const stex_t *t, int tx, int ty, uint16_t *rgb, int *a)
{
    tx = wrap_coord(tx, t->w, t->flags & R3D_TEX_REPEAT_S, t->flags & R3D_TEX_MIRROR_S);
    ty = wrap_coord(ty, t->h, t->flags & R3D_TEX_REPEAT_T, t->flags & R3D_TEX_MIRROR_T);
    size_t i = (size_t)ty * (size_t)t->w + (size_t)tx;
    int idx = 0;
    *a = 31;
    switch (t->fmt)
    {
        case R3D_FMT_PAL4:
            idx = (t->texels[i >> 2] >> ((i & 3) * 2)) & 3;
            break;
        case R3D_FMT_PAL16:
            idx = (t->texels[i >> 1] >> ((i & 1) * 4)) & 15;
            break;
        case R3D_FMT_PAL256:
            idx = t->texels[i];
            break;
        case R3D_FMT_A3I5:
        {
            int b = t->texels[i];
            idx = b & 31;
            int a3 = b >> 5;
            *a = (a3 << 2) | (a3 >> 1);
            break;
        }
        case R3D_FMT_A5I3:
        {
            int b = t->texels[i];
            idx = b & 7;
            *a = b >> 3;
            break;
        }
        case R3D_FMT_DIRECT:
        {
            uint16_t c = (uint16_t)(t->texels[2 * i] | (t->texels[2 * i + 1] << 8));
            *rgb = c & 0x7FFF;
            *a = (c & 0x8000) ? 31 : 0;
            return;
        }
    }
    if (idx == 0 && t->c0t && (t->fmt == R3D_FMT_PAL4 || t->fmt == R3D_FMT_PAL16 ||
                               t->fmt == R3D_FMT_PAL256))
        *a = 0;
    // Like the hardware, an index past the palette reads whatever follows it.
    *rgb = 0;
    if (t->pal != NULL && (size_t)(t->pal - pal_vram) + 2 * idx + 1 < TVRAM_PAL_SIZE)
        *rgb = (uint16_t)(t->pal[2 * idx] | (t->pal[2 * idx + 1] << 8)) & 0x7FFF;
}

// --- rasteriser --------------------------------------------------------------

static inline int c6(int c5)
{
    return c5 ? c5 * 2 + 1 : 0;
}

static inline int64_t edge(const svert_t *a, const svert_t *b, int64_t px, int64_t py)
{
    // Doubled coordinates: pixel centres are at odd values.
    return ((int64_t)(b->x - a->x) * 2) * (py - (int64_t)a->y * 2) -
           ((int64_t)(b->y - a->y) * 2) * (px - (int64_t)a->x * 2);
}

static void put_pixel(const spoly_t *p, int x, int y, uint16_t rgb, int a, bool trans_pass)
{
    if (a <= 0)
        return;
    if (p->z <= zb[y][x])
        return;                                 // depth test (strict)
    if (a >= 31)
    {
        fb[y][x] = rgb;
        zb[y][x] = p->z;
        idb[y][x] = 63;
        return;
    }
    if (!trans_pass)
        return;
    if (idb[y][x] == p->poly_id)
        return;                                 // same translucent polygon ID
    uint16_t d = fb[y][x];
    int r = ((rgb & 31) * a + (d & 31) * (31 - a)) / 31;
    int g = (((rgb >> 5) & 31) * a + ((d >> 5) & 31) * (31 - a)) / 31;
    int b = (((rgb >> 10) & 31) * a + ((d >> 10) & 31) * (31 - a)) / 31;
    fb[y][x] = (uint16_t)(r | (g << 5) | (b << 10));
    idb[y][x] = p->poly_id;
}

static void raster_tri(const spoly_t *p, const svert_t *a, const svert_t *b,
                       const svert_t *c, bool trans_pass)
{
    int64_t area = edge(a, b, (int64_t)c->x * 2, (int64_t)c->y * 2);
    if (area == 0)
        return;
    int minx = a->x, maxx = a->x, miny = a->y, maxy = a->y;
    const svert_t *vs[3] = { a, b, c };
    for (int i = 1; i < 3; i++)
    {
        if (vs[i]->x < minx) minx = vs[i]->x;
        if (vs[i]->x > maxx) maxx = vs[i]->x;
        if (vs[i]->y < miny) miny = vs[i]->y;
        if (vs[i]->y > maxy) maxy = vs[i]->y;
    }
    if (minx < p->cx0) minx = p->cx0;
    if (miny < p->cy0) miny = p->cy0;
    if (maxx > p->cx1) maxx = p->cx1;
    if (maxy > p->cy1) maxy = p->cy1;
    if (minx < 0) minx = 0;
    if (miny < 0) miny = 0;
    if (maxx > W) maxx = W;
    if (maxy > H) maxy = H;

    const stex_t *t = (p->tex > 0 && p->tex < MAX_TEX && texs[p->tex].used) ? &texs[p->tex] : NULL;
    for (int y = miny; y < maxy; y++)
    {
        for (int x = minx; x < maxx; x++)
        {
            int64_t px = 2 * x + 1, py = 2 * y + 1;
            int64_t w0 = edge(b, c, px, py), w1 = edge(c, a, px, py), w2 = edge(a, b, px, py);
            if (area > 0 ? (w0 < 0 || w1 < 0 || w2 < 0) : (w0 > 0 || w1 > 0 || w2 > 0))
                continue;
            // Barycentric interpolation (affine; the projection is 2D).
            double l0 = (double)w0 / (double)area, l1 = (double)w1 / (double)area;
            double l2 = 1.0 - l0 - l1;
            uint16_t vc = a->color;
            int vr = c6(vc & 31), vg = c6((vc >> 5) & 31), vb = c6((vc >> 10) & 31);
            uint16_t rgb;
            int alpha;
            if (t != NULL)
            {
                double u = l0 * a->u + l1 * b->u + l2 * c->u;
                double v = l0 * a->v + l1 * b->v + l2 * c->v;
                uint16_t tc;
                int ta;
                sample(t, (int)floor(u / 16.0), (int)floor(v / 16.0), &tc, &ta);
                if (ta == 0)
                    continue;
                int tr = c6(tc & 31), tg = c6((tc >> 5) & 31), tb = c6((tc >> 10) & 31);
                int r = (((tr + 1) * (vr + 1) - 1) >> 6) >> 1;
                int g = (((tg + 1) * (vg + 1) - 1) >> 6) >> 1;
                int bl = (((tb + 1) * (vb + 1) - 1) >> 6) >> 1;
                rgb = (uint16_t)(r | (g << 5) | (bl << 10));
                alpha = ((ta + 1) * (p->alpha5 + 1) - 1) >> 5;
            }
            else
            {
                rgb = vc & 0x7FFF;
                alpha = p->alpha5;
            }
            put_pixel(p, x, y, rgb, alpha, trans_pass);
        }
    }
}

static void wire_line(int x0, int y0, int x1, int y1, uint16_t c, const spoly_t *p)
{
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;)
    {
        if (x0 >= p->cx0 && x0 < p->cx1 && y0 >= p->cy0 && y0 < p->cy1 &&
            x0 >= 0 && x0 < W && y0 >= 0 && y0 < H && p->z > zb[y0][x0])
        {
            fb[y0][x0] = c;
            zb[y0][x0] = p->z;
        }
        if (x0 == x1 && y0 == y1)
            break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

// A 1-pixel line with the polygon's colour and alpha (degenerate polygons).
static void line_px(const spoly_t *p, int x0, int y0, int x1, int y1, bool trans_pass)
{
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;)
    {
        if (x0 >= p->cx0 && x0 < p->cx1 && y0 >= p->cy0 && y0 < p->cy1 &&
            x0 >= 0 && x0 < W && y0 >= 0 && y0 < H)
            put_pixel(p, x0, y0, p->v[0].color & 0x7FFF, p->alpha5, trans_pass);
        if (x0 == x1 && y0 == y1)
            break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

static bool is_translucent(const spoly_t *p)
{
    if (p->alpha5 > 0 && p->alpha5 < 31)
        return true;
    if (p->tex > 0 && p->tex < MAX_TEX && texs[p->tex].used)
        return r3d_fmt_is_translucent(texs[p->tex].fmt);
    return false;
}

static void raster(const spoly_t *p, bool trans_pass)
{
    if (p->alpha5 == 0)
    {
        if (trans_pass)
            return;
        for (int i = 0; i < p->n; i++)
        {
            const svert_t *a = &p->v[i], *b = &p->v[(i + 1) % p->n];
            wire_line(a->x, a->y, b->x, b->y, a->color, p);
        }
        return;
    }
    // Zero-area polygons are drawn as 1-pixel lines, like the DS does.
    int64_t a0 = edge(&p->v[0], &p->v[1], (int64_t)p->v[2].x * 2, (int64_t)p->v[2].y * 2);
    int64_t a1 = p->n == 4 ? edge(&p->v[0], &p->v[2], (int64_t)p->v[3].x * 2,
                                  (int64_t)p->v[3].y * 2) : 0;
    if (a0 == 0 && a1 == 0)
    {
        // Endpoints: the two vertices farthest apart.
        int bi = 0, bj = 0;
        long best = -1;
        for (int i = 0; i < p->n; i++)
            for (int j = i + 1; j < p->n; j++)
            {
                long dx = p->v[i].x - p->v[j].x, dy = p->v[i].y - p->v[j].y;
                if (dx * dx + dy * dy > best)
                {
                    best = dx * dx + dy * dy;
                    bi = i;
                    bj = j;
                }
            }
        bool translucent = p->alpha5 < 31;
        if (translucent != trans_pass)
            return;
        line_px(p, p->v[bi].x, p->v[bi].y, p->v[bj].x, p->v[bj].y, trans_pass);
        return;
    }
    raster_tri(p, &p->v[0], &p->v[1], &p->v[2], trans_pass);
    if (p->n == 4)
        raster_tri(p, &p->v[0], &p->v[2], &p->v[3], trans_pass);
}

void r3d_hw_flush(void)
{
    if (getenv("LNDS_HOST_DUMP"))
    {
        for (int i = 0; i < npolys; i++)
        {
            const spoly_t *p = &polys[i];
            fprintf(stderr, "poly %d n=%d z=%d a=%d id=%d tex=%d:", i, p->n, p->z,
                    p->alpha5, p->poly_id, p->tex);
            for (int k = 0; k < p->n; k++)
                fprintf(stderr, " (%d,%d)", (int)p->v[k].x, (int)p->v[k].y);
            fprintf(stderr, "\n");
        }
    }
    for (int y = 0; y < H; y++)
    {
        for (int x = 0; x < W; x++)
        {
            fb[y][x] = clear_rgb;
            zb[y][x] = INT16_MIN;
            idb[y][x] = 63;
        }
    }
    for (int i = 0; i < npolys; i++)
    {
        if (!is_translucent(&polys[i]))
            raster(&polys[i], false);
    }
    for (int i = 0; i < npolys; i++)
    {
        if (is_translucent(&polys[i]))
            raster(&polys[i], true);
    }

    last_stats.polys = npolys;
    last_stats.verts = nverts;
    last_stats.overflow = overflow || npolys > R3D_MAX_POLYS || nverts > R3D_HW_MAX_VERTS;
    npolys = 0;
    nverts = 0;
    overflow = false;
}

// --- host accessors ------------------------------------------------------------

const uint16_t *host_framebuffer(void)
{
    return &fb[0][0];
}

const host_frame_stats_t *host_frame_stats(void)
{
    return &last_stats;
}
