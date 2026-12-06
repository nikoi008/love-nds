// SPDX-License-Identifier: Zlib
//
// love-nds: r3d implementation (portable). See r3d.h for the design and
// gfx/r3d_hw.h for the hardware interface.

#include <string.h>

#include "core/hot.h"
#include "gfx/cv.h"
#include "gfx/r3d.h"
#include "gfx/r3d_hw.h"

// Depth range used by draws: one step per draw call, later = closer.
#define DEPTH_FIRST     (-2047)
#define DEPTH_LAST      (2047)

// Segment count limits for circles, ellipses and arcs.
#define SEG_MIN         8
#define SEG_MAX         64
#define SEG_AUTO_MAX    48

static r3d_affine_t mstack[R3D_MATRIX_STACK];
static int mtop;                    // index of the current matrix

static int depth;
static int cur_poly_id;
static int bound_tex = -1;          // texture name bound in hardware, 0 = none
static bool vfirst;                 // next vertex is the first of the draw

static uint16_t cur_rgb = 0x7FFF;
static int cur_alpha5 = 31;         // 0..31, 0 means "draw nothing"
static lnds_fix16 line_width = LNDS_FIX16_ONE;
static r3d_join_t line_join = R3D_JOIN_MITER;
static lnds_fix16 point_size = LNDS_FIX16_ONE;

static bool scissor_empty;          // scissor rectangle has no area

// Render target: the screen, or a canvas drawn by the CPU (gfx/cv.h). While a
// canvas is the target nothing reaches the 3D engine, so the frame's polygon
// and depth budget is saved and restored around it.
static cv_target_t *canvas_tgt;
static int tgt_w = R3D_SCREEN_W, tgt_h = R3D_SCREEN_H;
static int req_x, req_y, req_w, req_h;      // the scissor the game asked for
static bool req_on;
static bool wireframe;

static r3d_stats_t stats, last_stats;
static uint32_t tex_bytes;

// --- helpers -----------------------------------------------------------------

static inline lnds_fix16 fmul(lnds_fix16 a, lnds_fix16 b)
{
    return lnds_fix_mul(a, b);
}

// 16.16 (held in 64 bits) -> v16 pixel, rounded and clamped.
static inline int16_t to_v16(int64_t v)
{
    int64_t r = (v + LNDS_FIX16_HALF) >> 16;
    if (r < -32768)
        return -32768;
    if (r > 32767)
        return 32767;
    return (int16_t)r;
}

// 64-bit accumulation: large local coordinates times a scale must not wrap.
static inline void xform(const r3d_affine_t *m, lnds_fix16 x, lnds_fix16 y,
                         int16_t *ox, int16_t *oy)
{
    int64_t rx = (((int64_t)m->a * x + (int64_t)m->c * y) >> 16) + m->tx;
    int64_t ry = (((int64_t)m->b * x + (int64_t)m->d * y) >> 16) + m->ty;
    *ox = to_v16(rx);
    *oy = to_v16(ry);
}

static uint32_t isqrt64(uint64_t n)
{
    uint64_t root = 0, bit = (uint64_t)1 << 62;
    while (bit > n)
        bit >>= 2;
    while (bit != 0)
    {
        if (n >= root + bit)
        {
            n -= root + bit;
            root = (root >> 1) + bit;
        }
        else
        {
            root >>= 1;
        }
        bit >>= 2;
    }
    return (uint32_t)root;
}

static inline void bind(int name)
{
    if (bound_tex != name)
    {
        r3d_hw_bind(name);
        bound_tex = name;
    }
}

// Reserve room for one draw call and set its polygon format. Returns false
// if the draw must be skipped (invisible) or dropped (limits).
LNDS_HOT(begin_draw_ex) static bool begin_draw_ex(int polys, int verts, int alpha5, uint16_t rgb)
{
    if (alpha5 == 0 || scissor_empty || polys <= 0)
        return false;               // invisible; not an error
    if (!r3d_cv_on)
    {
        if (stats.polys + polys > R3D_MAX_POLYS ||
            stats.verts + verts > R3D_MAX_VERTS || depth > DEPTH_LAST)
        {
            stats.dropped++;
            return false;
        }
        stats.polys += polys;
        stats.verts += verts;
        stats.draws++;

        // A new polygon ID per draw (1..62; 63 is the clear plane), see r3d.h.
        cur_poly_id = (cur_poly_id % 62) + 1;
    }
    r3d_hw_poly_fmt(wireframe ? 0 : alpha5, cur_poly_id);
    r3d_hw_color(rgb);
    vfirst = true;
    return true;
}

static inline bool begin_draw(int polys, int verts)
{
    return begin_draw_ex(polys, verts, cur_alpha5, cur_rgb);
}

static inline void end_draw(void)
{
    depth++;
}

// Emit a vertex; the first vertex of a draw carries its depth.
static inline void put(int16_t x, int16_t y)
{
    if (vfirst)
    {
        r3d_hw_vertex_z(x, y, (int16_t)depth);
        vfirst = false;
    }
    else
    {
        r3d_hw_vertex(x, y);
    }
}

static inline void put_local(const r3d_affine_t *m, lnds_fix16 x, lnds_fix16 y)
{
    int16_t vx, vy;
    xform(m, x, y, &vx, &vy);
    put(vx, vy);
}

static inline const r3d_affine_t *cur(void)
{
    return &mstack[mtop];
}

// --- setup / frame -------------------------------------------------------------

void r3d_init(void)
{
    r3d_hw_init();
    // Also runs when a game restarts: forget the previous game's textures.
    r3d_hw_tex_reset();
    tex_bytes = 0;
    bound_tex = -1;
    bind(0);

    cur_rgb = 0x7FFF;
    cur_alpha5 = 31;
    line_width = LNDS_FIX16_ONE;
    line_join = R3D_JOIN_MITER;
    point_size = LNDS_FIX16_ONE;
    wireframe = false;
    r3d_clear_scissor();
    memset(&last_stats, 0, sizeof(last_stats));
    r3d_begin_frame();
}

void r3d_begin_frame(void)
{
    mtop = 0;
    r3d_origin();
    depth = DEPTH_FIRST;
    cur_poly_id = 0;
    memset(&stats, 0, sizeof(stats));
}

void r3d_end_frame(void)
{
    last_stats = stats;
    r3d_hw_flush();
}

const r3d_stats_t *r3d_get_stats(void)
{
    return &last_stats;
}

// --- state -----------------------------------------------------------------------

static inline int clamp255(int v)
{
    return v < 0 ? 0 : (v > 255 ? 255 : v);
}

void r3d_set_clear_color(int r, int g, int b)
{
    r3d_hw_clear_color(clamp255(r) >> 3, clamp255(g) >> 3, clamp255(b) >> 3);
}

LNDS_HOT(r3d_set_color) void r3d_set_color(int r, int g, int b, int a)
{
    cur_rgb = (uint16_t)((clamp255(r) >> 3) | ((clamp255(g) >> 3) << 5) |
                         ((clamp255(b) >> 3) << 10));
    cur_alpha5 = clamp255(a) >> 3;
}

void r3d_set_line_width(lnds_fix16 w)
{
    line_width = w > 0 ? w : LNDS_FIX16_ONE;
}

void r3d_set_line_join(r3d_join_t join)
{
    line_join = join;
}

void r3d_set_point_size(lnds_fix16 size)
{
    point_size = size > 0 ? size : LNDS_FIX16_ONE;
}

void r3d_set_wireframe(bool on)
{
    wireframe = on;
}

// Send the requested scissor to whichever target is active, clamped to it.
static void apply_scissor(void)
{
    if (!req_on)
    {
        scissor_empty = false;
        r3d_hw_scissor(0, 0, tgt_w, tgt_h);
        return;
    }
    int64_t x0 = req_x, y0 = req_y, x1 = (int64_t)req_x + req_w, y1 = (int64_t)req_y + req_h;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > tgt_w) x1 = tgt_w;
    if (y1 > tgt_h) y1 = tgt_h;
    if (x1 <= x0 || y1 <= y0)
    {
        scissor_empty = true;
        return;
    }
    scissor_empty = false;
    r3d_hw_scissor((int)x0, (int)y0, (int)(x1 - x0), (int)(y1 - y0));
}

void r3d_set_scissor(int x, int y, int w, int h)
{
    req_x = x;
    req_y = y;
    req_w = w;
    req_h = h;
    req_on = true;
    apply_scissor();
}

void r3d_clear_scissor(void)
{
    req_on = false;
    apply_scissor();
}

static r3d_stats_t saved_stats;
static int saved_depth, saved_poly_id;

void r3d_set_target(cv_target_t *t, int name)
{
    if (t != NULL && canvas_tgt == NULL)
    {
        saved_stats = stats;
        saved_depth = depth;
        saved_poly_id = cur_poly_id;
    }
    else if (t == NULL && canvas_tgt != NULL)
    {
        stats = saved_stats;
        depth = saved_depth;
        cur_poly_id = saved_poly_id;
    }
    canvas_tgt = t;
    cv_set_target(t, name);
    tgt_w = t != NULL ? t->w : R3D_SCREEN_W;
    tgt_h = t != NULL ? t->h : R3D_SCREEN_H;
    bound_tex = -1;                 // the new target has its own bound texture
    apply_scissor();
}

bool r3d_target_is_canvas(void)
{
    return canvas_tgt != NULL;
}

// --- transforms ------------------------------------------------------------------

void r3d_affine_identity(r3d_affine_t *m)
{
    m->a = LNDS_FIX16_ONE; m->b = 0;
    m->c = 0;              m->d = LNDS_FIX16_ONE;
    m->tx = 0;             m->ty = 0;
}

void r3d_affine_mul(r3d_affine_t *out, const r3d_affine_t *l,
                    const r3d_affine_t *r)
{
    r3d_affine_t t;
    t.a  = fmul(l->a, r->a) + fmul(l->c, r->b);
    t.b  = fmul(l->b, r->a) + fmul(l->d, r->b);
    t.c  = fmul(l->a, r->c) + fmul(l->c, r->d);
    t.d  = fmul(l->b, r->c) + fmul(l->d, r->d);
    t.tx = fmul(l->a, r->tx) + fmul(l->c, r->ty) + l->tx;
    t.ty = fmul(l->b, r->tx) + fmul(l->d, r->ty) + l->ty;
    *out = t;
}

void r3d_affine_point(const r3d_affine_t *m, lnds_fix16 x, lnds_fix16 y,
                      lnds_fix16 *ox, lnds_fix16 *oy)
{
    *ox = (lnds_fix16)((((int64_t)m->a * x + (int64_t)m->c * y) >> 16) + m->tx);
    *oy = (lnds_fix16)((((int64_t)m->b * x + (int64_t)m->d * y) >> 16) + m->ty);
}

bool r3d_affine_invert(r3d_affine_t *out, const r3d_affine_t *m)
{
    int64_t det = ((int64_t)m->a * m->d - (int64_t)m->b * m->c) >> 16;
    if (det == 0)
        return false;
    r3d_affine_t t;
    t.a = (lnds_fix16)(((int64_t)m->d * LNDS_FIX16_ONE) / det);
    t.b = (lnds_fix16)((-(int64_t)m->b * LNDS_FIX16_ONE) / det);
    t.c = (lnds_fix16)((-(int64_t)m->c * LNDS_FIX16_ONE) / det);
    t.d = (lnds_fix16)(((int64_t)m->a * LNDS_FIX16_ONE) / det);
    t.tx = -(fmul(t.a, m->tx) + fmul(t.c, m->ty));
    t.ty = -(fmul(t.b, m->tx) + fmul(t.d, m->ty));
    *out = t;
    return true;
}

void r3d_affine_set(r3d_affine_t *m, lnds_fix16 x, lnds_fix16 y, int angle,
                    lnds_fix16 sx, lnds_fix16 sy, lnds_fix16 ox,
                    lnds_fix16 oy, lnds_fix16 kx, lnds_fix16 ky)
{
    if (angle == 0 && kx == 0 && ky == 0)
    {
        // Common case: no rotation or shear.
        m->a = sx; m->b = 0;
        m->c = 0;  m->d = sy;
    }
    else
    {
        // LÖVE Matrix4::setTransformation, carried out in 16.16.
        lnds_fix16 c = lnds_cos(angle), s = lnds_sin(angle);
        m->a = fmul(c, sx) - fmul(fmul(ky, s), sy);
        m->b = fmul(s, sx) + fmul(fmul(ky, c), sy);
        m->c = fmul(fmul(kx, c), sx) - fmul(s, sy);
        m->d = fmul(fmul(kx, s), sx) + fmul(c, sy);
    }
    m->tx = x - fmul(ox, m->a) - fmul(oy, m->c);
    m->ty = y - fmul(ox, m->b) - fmul(oy, m->d);
}

bool r3d_push(void)
{
    if (mtop + 1 >= R3D_MATRIX_STACK)
        return false;
    mstack[mtop + 1] = mstack[mtop];
    mtop++;
    return true;
}

bool r3d_pop(void)
{
    if (mtop == 0)
        return false;
    mtop--;
    return true;
}

int r3d_stack_depth(void)
{
    return mtop;
}

void r3d_origin(void)
{
    r3d_affine_identity(&mstack[mtop]);
}

void r3d_apply(const r3d_affine_t *m)
{
    r3d_affine_mul(&mstack[mtop], &mstack[mtop], m);
}

void r3d_replace(const r3d_affine_t *m)
{
    mstack[mtop] = *m;
}

const r3d_affine_t *r3d_current(void)
{
    return &mstack[mtop];
}

void r3d_translate(lnds_fix16 tx, lnds_fix16 ty)
{
    r3d_affine_t *m = &mstack[mtop];
    m->tx += fmul(m->a, tx) + fmul(m->c, ty);
    m->ty += fmul(m->b, tx) + fmul(m->d, ty);
}

void r3d_rotate(int angle)
{
    // Screen y points down, so a positive angle is clockwise, as in LÖVE.
    lnds_fix16 s = lnds_sin(angle), c = lnds_cos(angle);
    r3d_affine_t r = { c, s, -s, c, 0, 0 };
    r3d_apply(&r);
}

void r3d_scale(lnds_fix16 sx, lnds_fix16 sy)
{
    r3d_affine_t *m = &mstack[mtop];
    m->a = fmul(m->a, sx);
    m->b = fmul(m->b, sx);
    m->c = fmul(m->c, sy);
    m->d = fmul(m->d, sy);
}

void r3d_shear(lnds_fix16 kx, lnds_fix16 ky)
{
    r3d_affine_t k = { LNDS_FIX16_ONE, ky, kx, LNDS_FIX16_ONE, 0, 0 };
    r3d_apply(&k);
}

void r3d_transform_point(lnds_fix16 x, lnds_fix16 y,
                         lnds_fix16 *ox, lnds_fix16 *oy)
{
    r3d_affine_point(cur(), x, y, ox, oy);
}

// --- rectangles ------------------------------------------------------------------

LNDS_HOT(r3d_rect_fill) void r3d_rect_fill(lnds_fix16 x, lnds_fix16 y, lnds_fix16 w, lnds_fix16 h)
{
    if (!begin_draw(1, 4))
        return;
    bind(0);
    const r3d_affine_t *m = cur();
    r3d_hw_begin_quads();
    put_local(m, x, y);
    put_local(m, x + w, y);
    put_local(m, x + w, y + h);
    put_local(m, x, y + h);
    r3d_hw_end();
    end_draw();
}

void r3d_rect_line(lnds_fix16 x, lnds_fix16 y, lnds_fix16 w, lnds_fix16 h)
{
    lnds_fix16 pts[8] = { x, y, x + w, y, x + w, y + h, x, y + h };
    r3d_polyline(pts, 4, true);
}

// --- thin lines ---------------------------------------------------------------

// Lines at most 1 px wide on screen are sent as degenerate triangles
// (a, b, b): the DS draws polygons whose vertices are collinear as 1-pixel
// line segments (libnds' gl2d draws its lines the same way). That is exact,
// whereas 1 px wide quads round to slivers or nothing depending on the
// sub-pixel position, and it costs 3 vertices per segment instead of 4.
static lnds_fix16 cur_scale(void);

static bool thin_line(void)
{
    return fmul(line_width, cur_scale()) <= LNDS_FIX16_ONE;
}

static inline void put_segment(const r3d_affine_t *m, lnds_fix16 ax, lnds_fix16 ay,
                               lnds_fix16 bx, lnds_fix16 by)
{
    int16_t x0, y0, x1, y1;
    xform(m, ax, ay, &x0, &y0);
    xform(m, bx, by, &x1, &y1);
    put(x0, y0);
    put(x1, y1);
    put(x1, y1);
}

// --- polylines -------------------------------------------------------------------

// Unit normal (16.16) of segment p->q: perpendicular, pointing to the left
// in screen space. Returns false for a zero-length segment.
static bool seg_normal(lnds_fix16 px, lnds_fix16 py, lnds_fix16 qx,
                       lnds_fix16 qy, lnds_fix16 *nx, lnds_fix16 *ny)
{
    int64_t dx = (int64_t)qx - px, dy = (int64_t)qy - py;
    if (dx == 0 && dy == 0)
        return false;
    // Pre-shift long vectors so dx*dx + dy*dy cannot overflow.
    while (dx > (1 << 30) || dx < -(1 << 30) || dy > (1 << 30) || dy < -(1 << 30))
    {
        dx /= 2;
        dy /= 2;
    }
    int64_t l = isqrt64((uint64_t)(dx * dx + dy * dy));
    if (l == 0)
        return false;
    *nx = (lnds_fix16)((-dy * LNDS_FIX16_ONE) / l);
    *ny = (lnds_fix16)((dx * LNDS_FIX16_ONE) / l);
    return true;
}

// Miter direction at a joint between unit normals u0 and u1, as a 16.16
// vector to be scaled by the half width. Falls back to u1 when the miter
// would be longer than 4 half widths (very sharp turns).
static void miter(lnds_fix16 u0x, lnds_fix16 u0y, lnds_fix16 u1x,
                  lnds_fix16 u1y, lnds_fix16 *ox, lnds_fix16 *oy)
{
    // s = u0 + u1, |s| = 2 cos(theta/2); miter = s * 2 / |s|^2.
    int64_t sx = (int64_t)u0x + u1x, sy = (int64_t)u0y + u1y;
    int64_t ss = sx * sx + sy * sy;                 // 32.32
    if (ss * 4 < ((int64_t)1 << 32))                // |s|^2 < 1/4
    {
        *ox = u1x;
        *oy = u1y;
        return;
    }
    // Multiply, not shift: shifting a negative value left is undefined.
    *ox = (lnds_fix16)((sx * ((int64_t)1 << 33)) / ss);
    *oy = (lnds_fix16)((sy * ((int64_t)1 << 33)) / ss);
}

static inline bool same_pt(const lnds_fix16 *xy, int i, int j)
{
    return xy[2 * i] == xy[2 * j] && xy[2 * i + 1] == xy[2 * j + 1];
}

// Unit normal of segment j (from point j to point (j + 1) % n).
static inline bool seg_n(const lnds_fix16 *xy, int n, int j, lnds_fix16 *nx,
                         lnds_fix16 *ny)
{
    int k = (j + 1) % n;
    return seg_normal(xy[2 * j], xy[2 * j + 1], xy[2 * k], xy[2 * k + 1],
                      nx, ny);
}

void r3d_polyline(const lnds_fix16 *xy, int n, bool closed)
{
    if (n < 2)
        return;
    int nseg = closed ? n : n - 1;

    // Count non-degenerate segments: exactly the quads that are emitted.
    int quads = 0;
    for (int j = 0; j < nseg; j++)
        quads += !same_pt(xy, j, (j + 1) % n);
    if (quads == 0)
        return;

    if (thin_line())
    {
        if (!begin_draw(quads, quads * 3))
            return;
        bind(0);
        const r3d_affine_t *m = cur();
        r3d_hw_begin_tris();
        for (int j = 0; j < nseg; j++)
        {
            int k = (j + 1) % n;
            if (!same_pt(xy, j, k))
                put_segment(m, xy[2 * j], xy[2 * j + 1], xy[2 * k], xy[2 * k + 1]);
        }
        r3d_hw_end();
        end_draw();
        return;
    }

    int joints = closed ? n : n - 2;
    int tris = (line_join == R3D_JOIN_BEVEL && joints > 0) ? 2 * joints : 0;
    if (!begin_draw(quads + tris, quads * 4 + tris * 3))
        return;
    bind(0);

    const r3d_affine_t *m = cur();
    lnds_fix16 hw = line_width / 2;
    bool mit = line_join == R3D_JOIN_MITER;

    // First valid normal: used for degenerate leading segments.
    lnds_fix16 fx = 0, fy = 0;
    for (int j = 0; j < nseg && !seg_n(xy, n, j, &fx, &fy); j++)
        ;

    // Normal of segment 0 and the offset direction at vertex 0.
    lnds_fix16 ujx = fx, ujy = fy;
    bool dj = !seg_n(xy, n, 0, &ujx, &ujy);
    if (dj)
    {
        ujx = fx;
        ujy = fy;
    }
    lnds_fix16 o0x = ujx, o0y = ujy;
    if (mit && closed)
    {
        // Joint with the last valid segment.
        lnds_fix16 lx = fx, ly = fy;
        for (int j = nseg - 1; j >= 0 && !seg_n(xy, n, j, &lx, &ly); j--)
            ;
        miter(lx, ly, ujx, ujy, &o0x, &o0y);
    }

    r3d_hw_begin_quads();
    for (int j = 0; j < nseg; j++)
    {
        bool has_next = closed || j + 1 < nseg;
        lnds_fix16 unx = ujx, uny = ujy;
        bool dn = true;
        if (has_next)
        {
            dn = !seg_n(xy, n, (j + 1) % nseg, &unx, &uny);
            if (dn)
            {
                unx = ujx;
                uny = ujy;
            }
        }

        lnds_fix16 o1x = ujx, o1y = ujy;
        if (mit && has_next)
            miter(ujx, ujy, unx, uny, &o1x, &o1y);

        if (!dj)
        {
            int i0 = j, i1 = (j + 1) % n;
            // Without miter, each segment uses its own normal at both ends.
            lnds_fix16 s0x = mit ? o0x : ujx, s0y = mit ? o0y : ujy;
            lnds_fix16 s1x = mit ? o1x : ujx, s1y = mit ? o1y : ujy;
            s0x = fmul(s0x, hw); s0y = fmul(s0y, hw);
            s1x = fmul(s1x, hw); s1y = fmul(s1y, hw);
            lnds_fix16 ax = xy[2 * i0], ay = xy[2 * i0 + 1];
            lnds_fix16 bx = xy[2 * i1], by = xy[2 * i1 + 1];
            put_local(m, ax + s0x, ay + s0y);
            put_local(m, bx + s1x, by + s1y);
            put_local(m, bx - s1x, by - s1y);
            put_local(m, ax - s0x, ay - s0y);
        }

        o0x = o1x;
        o0y = o1y;
        ujx = unx;
        ujy = uny;
        dj = dn;
    }
    r3d_hw_end();

    if (tris > 0)
    {
        // Bevel: fill the gap at every joint with two triangles (one of
        // them lies inside the line; the shared polygon ID keeps it from
        // blending twice).
        r3d_hw_begin_tris();
        int first = closed ? 0 : 1;
        for (int c = 0; c < joints; c++)
        {
            int i = first + c;
            int ip = (i + n - 1) % n;
            lnds_fix16 ax = fx, ay = fy, bx = fx, by = fy;
            seg_n(xy, n, ip, &ax, &ay);
            seg_n(xy, n, i, &bx, &by);
            ax = fmul(ax, hw); ay = fmul(ay, hw);
            bx = fmul(bx, hw); by = fmul(by, hw);
            lnds_fix16 px = xy[2 * i], py = xy[2 * i + 1];
            put_local(m, px, py);
            put_local(m, px + ax, py + ay);
            put_local(m, px + bx, py + by);
            put_local(m, px, py);
            put_local(m, px - ax, py - ay);
            put_local(m, px - bx, py - by);
        }
        r3d_hw_end();
    }
    end_draw();
}

void r3d_line(lnds_fix16 x0, lnds_fix16 y0, lnds_fix16 x1, lnds_fix16 y1)
{
    lnds_fix16 pts[4] = { x0, y0, x1, y1 };
    r3d_polyline(pts, 2, false);
}

// --- polygons --------------------------------------------------------------------

void r3d_polygon_fill(const lnds_fix16 *xy, int n)
{
    if (n < 3)
        return;
    int tris = n - 2;
    int quads = tris / 2, rest = tris & 1;
    if (!begin_draw(quads + rest, quads * 4 + rest * 3))
        return;
    bind(0);
    const r3d_affine_t *m = cur();

    // Fan from vertex 0, two triangles per quad: (0, i, i+1, i+2).
    if (quads > 0)
    {
        r3d_hw_begin_quads();
        for (int q = 0, i = 1; q < quads; q++, i += 2)
        {
            put_local(m, xy[0], xy[1]);
            put_local(m, xy[2 * i], xy[2 * i + 1]);
            put_local(m, xy[2 * i + 2], xy[2 * i + 3]);
            put_local(m, xy[2 * i + 4], xy[2 * i + 5]);
        }
        r3d_hw_end();
    }
    if (rest)
    {
        r3d_hw_begin_tris();
        put_local(m, xy[0], xy[1]);
        put_local(m, xy[2 * (n - 2)], xy[2 * (n - 2) + 1]);
        put_local(m, xy[2 * (n - 1)], xy[2 * (n - 1) + 1]);
        r3d_hw_end();
    }
    end_draw();
}

// --- circles, ellipses, arcs --------------------------------------------------------

// Largest scale factor of the current transform (16.16), for picking a
// segment count from the on-screen size.
static lnds_fix16 cur_scale(void)
{
    const r3d_affine_t *m = cur();
    lnds_fix16 sx = (m->a < 0 ? -m->a : m->a) + (m->b < 0 ? -m->b : m->b);
    lnds_fix16 sy = (m->c < 0 ? -m->c : m->c) + (m->d < 0 ? -m->d : m->d);
    return sx > sy ? sx : sy;
}

// LÖVE: points = max(8, sqrt((rx + ry) / 2 * 20 * pixelScale)), using the
// on-screen radius. Capped at SEG_AUTO_MAX for the polygon budget.
static int auto_segments(lnds_fix16 rx, lnds_fix16 ry)
{
    if (rx < 0) rx = -rx;
    if (ry < 0) ry = -ry;
    int64_t r = (((int64_t)rx + ry) / 2 * cur_scale()) >> 16;   // 16.16
    int rpx = (int)(r >> 16);
    int n = (int)isqrt64((uint64_t)rpx * 20u);
    if (n < SEG_MIN) n = SEG_MIN;
    if (n > SEG_AUTO_MAX) n = SEG_AUTO_MAX;
    return n;
}

static int clamp_segments(int s)
{
    if (s < 3) s = 3;
    if (s > SEG_MAX) s = SEG_MAX;
    return s;
}

static inline void ellipse_pt(lnds_fix16 cx, lnds_fix16 cy, lnds_fix16 rx,
                              lnds_fix16 ry, int angle, lnds_fix16 *x,
                              lnds_fix16 *y)
{
    *x = cx + fmul(rx, lnds_cos(angle));
    *y = cy + fmul(ry, lnds_sin(angle));
}

void r3d_ellipse_fill(lnds_fix16 cx, lnds_fix16 cy, lnds_fix16 rx,
                      lnds_fix16 ry, int segments)
{
    int n = segments > 0 ? clamp_segments(segments) : auto_segments(rx, ry);
    n = (n + 1) & ~1;                   // even: two rim segments per quad
    if (n > SEG_MAX) n = SEG_MAX;
    if (!begin_draw(n / 2, n * 2))
        return;
    bind(0);
    const r3d_affine_t *m = cur();

    int16_t ccx, ccy;
    xform(m, cx, cy, &ccx, &ccy);
    r3d_hw_begin_quads();
    for (int i = 0; i < n; i += 2)
    {
        lnds_fix16 x, y;
        put(ccx, ccy);
        for (int k = 0; k < 3; k++)
        {
            ellipse_pt(cx, cy, rx, ry, (int)((i + k) % n * R3D_ANGLE_TURN / n), &x, &y);
            put_local(m, x, y);
        }
    }
    r3d_hw_end();
    end_draw();
}

void r3d_ellipse_line(lnds_fix16 cx, lnds_fix16 cy, lnds_fix16 rx,
                      lnds_fix16 ry, int segments)
{
    int n = segments > 0 ? clamp_segments(segments) : auto_segments(rx, ry);
    bool thin = thin_line();
    if (!begin_draw(n, n * (thin ? 3 : 4)))
        return;
    bind(0);
    const r3d_affine_t *m = cur();

    if (thin)
    {
        r3d_hw_begin_tris();
        lnds_fix16 px, py, qx, qy;
        ellipse_pt(cx, cy, rx, ry, 0, &px, &py);
        for (int i = 1; i <= n; i++)
        {
            ellipse_pt(cx, cy, rx, ry, (int)(i % n * R3D_ANGLE_TURN / n), &qx, &qy);
            put_segment(m, px, py, qx, qy);
            px = qx;
            py = qy;
        }
        r3d_hw_end();
        end_draw();
        return;
    }

    // A ring of quads between the inner and outer outline.
    lnds_fix16 hw = line_width / 2;
    lnds_fix16 irx = rx - hw, iry = ry - hw, orx = rx + hw, ory = ry + hw;
    if (irx < 0) irx = 0;
    if (iry < 0) iry = 0;

    r3d_hw_begin_quads();
    for (int i = 0; i < n; i++)
    {
        int a0 = (int)(i * R3D_ANGLE_TURN / n);
        int a1 = (int)((i + 1) % n * R3D_ANGLE_TURN / n);
        lnds_fix16 x, y;
        ellipse_pt(cx, cy, irx, iry, a0, &x, &y); put_local(m, x, y);
        ellipse_pt(cx, cy, orx, ory, a0, &x, &y); put_local(m, x, y);
        ellipse_pt(cx, cy, orx, ory, a1, &x, &y); put_local(m, x, y);
        ellipse_pt(cx, cy, irx, iry, a1, &x, &y); put_local(m, x, y);
    }
    r3d_hw_end();
    end_draw();
}

void r3d_arc(bool fill, r3d_arc_t type, lnds_fix16 cx, lnds_fix16 cy,
             lnds_fix16 r, int a1, int sweep, int segments)
{
    if (sweep == 0)
        return;
    if (sweep >= R3D_ANGLE_TURN || sweep <= -R3D_ANGLE_TURN)
    {
        if (fill)
            r3d_ellipse_fill(cx, cy, r, r, segments);
        else
            r3d_ellipse_line(cx, cy, r, r, segments);
        return;
    }

    int n = segments;
    if (n <= 0)
    {
        // LÖVE scales the automatic count by the swept fraction.
        int full = auto_segments(r, r);
        int s = sweep < 0 ? -sweep : sweep;
        n = (full * s + R3D_ANGLE_TURN / 2) / R3D_ANGLE_TURN;
    }
    if (n < 1) n = 1;
    if (n > SEG_MAX) n = SEG_MAX;

    // LÖVE: a filled "open" arc is drawn as "closed"; a thin closed line
    // arc (< 4 degrees) as "open".
    if (fill && type == R3D_ARC_OPEN)
        type = R3D_ARC_CLOSED;
    if (!fill && type == R3D_ARC_CLOSED &&
        (sweep < 0 ? -sweep : sweep) < R3D_ANGLE_TURN * 4 / 360)
        type = R3D_ARC_OPEN;

    static lnds_fix16 pts[2 * (SEG_MAX + 2)];
    int k = 0;
    if (type == R3D_ARC_PIE)
    {
        pts[k++] = cx;
        pts[k++] = cy;
    }
    for (int i = 0; i <= n; i++)
    {
        int a = a1 + (int)((int64_t)sweep * i / n);
        ellipse_pt(cx, cy, r, r, a, &pts[k], &pts[k + 1]);
        k += 2;
    }
    int np = k / 2;
    if (fill)
        r3d_polygon_fill(pts, np);
    else
        r3d_polyline(pts, np, type != R3D_ARC_OPEN);
}

void r3d_rect_rounded(bool fill, lnds_fix16 x, lnds_fix16 y, lnds_fix16 w,
                      lnds_fix16 h, lnds_fix16 rx, lnds_fix16 ry,
                      int segments)
{
    if (rx < 0) rx = 0;
    if (ry < 0) ry = 0;
    lnds_fix16 hw = (w < 0 ? -w : w) / 2, hh = (h < 0 ? -h : h) / 2;
    if (rx > hw) rx = hw;
    if (ry > hh) ry = hh;
    if (rx == 0 || ry == 0)
    {
        if (fill)
            r3d_rect_fill(x, y, w, h);
        else
            r3d_rect_line(x, y, w, h);
        return;
    }

    // LÖVE: points = segments / 4 per corner (at least 1).
    int n = segments > 0 ? segments : auto_segments(rx, ry);
    int k = n / 4;
    if (k < 1) k = 1;
    if (k > SEG_MAX / 4 - 1) k = SEG_MAX / 4 - 1;

    // Corner centres, clockwise from top-left, each sweeping 90 degrees in
    // screen space (y down): 180..270, 270..360, 0..90, 90..180.
    static lnds_fix16 pts[2 * (SEG_MAX + 4)];
    const lnds_fix16 cx[4] = { x + rx, x + w - rx, x + w - rx, x + rx };
    const lnds_fix16 cy[4] = { y + ry, y + ry, y + h - ry, y + h - ry };
    const int a0[4] = { R3D_ANGLE_TURN / 2, R3D_ANGLE_TURN * 3 / 4, 0,
                        R3D_ANGLE_TURN / 4 };
    int np = 0;
    for (int c = 0; c < 4; c++)
    {
        for (int i = 0; i <= k; i++)
        {
            int a = a0[c] + (R3D_ANGLE_TURN / 4) * i / k;
            ellipse_pt(cx[c], cy[c], rx, ry, a, &pts[2 * np], &pts[2 * np + 1]);
            np++;
        }
    }
    if (fill)
        r3d_polygon_fill(pts, np);
    else
        r3d_polyline(pts, np, true);
}

// --- points ------------------------------------------------------------------------

void r3d_points(const lnds_fix16 *xy, int n)
{
    if (n <= 0 || !begin_draw(n, n * 4))
        return;
    bind(0);
    const r3d_affine_t *m = cur();
    // Screen-space squares; a 1 px point covers exactly one pixel.
    lnds_fix16 h = point_size / 2;
    r3d_hw_begin_quads();
    for (int i = 0; i < n; i++)
    {
        lnds_fix16 px, py;
        r3d_affine_point(m, xy[2 * i], xy[2 * i + 1], &px, &py);
        int16_t x0 = to_v16((int64_t)px - h), y0 = to_v16((int64_t)py - h);
        int16_t x1 = to_v16((int64_t)px - h + point_size);
        int16_t y1 = to_v16((int64_t)py - h + point_size);
        if (x1 == x0) x1++;
        if (y1 == y0) y1++;
        put(x0, y0);
        put(x1, y0);
        put(x1, y1);
        put(x0, y1);
    }
    r3d_hw_end();
    end_draw();
}

// --- textures ----------------------------------------------------------------------

static bool valid_tex_size(int s)
{
    return s >= 8 && s <= 1024 && (s & (s - 1)) == 0;
}

bool r3d_texture_create(r3d_texture_t *tex, r3d_fmt_t fmt, int tw, int th,
                        int img_w, int img_h, const void *texels,
                        const uint16_t *pal, int npal, unsigned flags)
{
    memset(tex, 0, sizeof(*tex));
    if (!valid_tex_size(tw) || !valid_tex_size(th))
        return false;
    int name = r3d_hw_tex_create(fmt, tw, th, texels, pal, npal, flags);
    // Creating a texture binds it in hardware.
    bound_tex = -1;
    if (name == 0)
        return false;
    tex->name = name;
    tex->w = (uint16_t)tw;
    tex->h = (uint16_t)th;
    tex->img_w = (uint16_t)img_w;
    tex->img_h = (uint16_t)img_h;
    tex->fmt = (uint8_t)fmt;
    tex->translucent = r3d_fmt_is_translucent(fmt);
    tex->flags = (uint8_t)flags;
    tex->bytes = (uint32_t)tw * (uint32_t)th * (uint32_t)r3d_fmt_bpp(fmt) / 8u +
                 (uint32_t)npal * 2u;
    tex_bytes += tex->bytes;
    return true;
}

void r3d_texture_destroy(r3d_texture_t *tex)
{
    if (tex->name == 0)
        return;
    if (bound_tex == tex->name)
        bound_tex = -1;
    r3d_hw_tex_delete(tex->name);
    tex_bytes -= tex->bytes;
    memset(tex, 0, sizeof(*tex));
}

uint32_t r3d_texture_memory(void)
{
    return tex_bytes;
}

LNDS_HOT(r3d_draw_tquads) void r3d_draw_tquads(const r3d_texture_t *tex, const r3d_tquad_t *q, int n,
                     const r3d_affine_t *local)
{
    if (tex->name == 0 || n <= 0)
        return;
    if (!begin_draw(n, n * 4))
        return;
    bind(tex->name);

    r3d_affine_t m;
    if (local != NULL)
        r3d_affine_mul(&m, cur(), local);
    else
        m = *cur();

    r3d_hw_begin_quads();
    if (m.b == 0 && m.c == 0)
    {
        // No rotation or shear (the usual sprite): the four corners share two
        // x and two y values, so 4 multiplications instead of 16. Same
        // result as the general path below.
        for (int i = 0; i < n; i++)
        {
            const r3d_tquad_t *g = &q[i];
            int16_t x0 = to_v16((((int64_t)m.a * g->x) >> 16) + m.tx);
            int16_t x1 = to_v16((((int64_t)m.a * (g->x + g->w)) >> 16) + m.tx);
            int16_t y0 = to_v16((((int64_t)m.d * g->y) >> 16) + m.ty);
            int16_t y1 = to_v16((((int64_t)m.d * (g->y + g->h)) >> 16) + m.ty);
            r3d_hw_texcoord(g->u0, g->v0);
            put(x0, y0);
            r3d_hw_texcoord(g->u1, g->v0);
            put(x1, y0);
            r3d_hw_texcoord(g->u1, g->v1);
            put(x1, y1);
            r3d_hw_texcoord(g->u0, g->v1);
            put(x0, y1);
        }
    }
    else
    {
        for (int i = 0; i < n; i++)
        {
            const r3d_tquad_t *g = &q[i];
            // Texture coordinates must precede the vertex they belong to.
            r3d_hw_texcoord(g->u0, g->v0);
            put_local(&m, g->x, g->y);
            r3d_hw_texcoord(g->u1, g->v0);
            put_local(&m, g->x + g->w, g->y);
            r3d_hw_texcoord(g->u1, g->v1);
            put_local(&m, g->x + g->w, g->y + g->h);
            r3d_hw_texcoord(g->u0, g->v1);
            put_local(&m, g->x, g->y + g->h);
        }
    }
    r3d_hw_end();
    end_draw();
}

// --- text glyphs ---------------------------------------------------------------------

static inline int16_t clamp16(int32_t v)
{
    if (v < -32768)
        return -32768;
    if (v > 32767)
        return 32767;
    return (int16_t)v;
}

// Glyph quads through any other transform (scaled, rotated) or into a
// canvas: as r3d_draw_tquads. Kept out of ITCM (out of line), the common
// case below is the one that has to be fast.
__attribute__((__noinline__))
static void gquads_general(const r3d_affine_t *mp, const r3d_gquad_t *q, int n)
{
    r3d_affine_t m = *mp;
    if (m.b == 0 && m.c == 0)
    {
        for (int i = 0; i < n; i++)
        {
            const r3d_gquad_t *g = &q[i];
            int16_t x0 = to_v16((((int64_t)m.a * ((lnds_fix16)g->x0 * LNDS_FIX16_ONE)) >> 16) + m.tx);
            int16_t x1 = to_v16((((int64_t)m.a * ((lnds_fix16)g->x1 * LNDS_FIX16_ONE)) >> 16) + m.tx);
            int16_t y0 = to_v16((((int64_t)m.d * ((lnds_fix16)g->y0 * LNDS_FIX16_ONE)) >> 16) + m.ty);
            int16_t y1 = to_v16((((int64_t)m.d * ((lnds_fix16)g->y1 * LNDS_FIX16_ONE)) >> 16) + m.ty);
            r3d_hw_texcoord(g->u0, g->v0);
            put(x0, y0);
            r3d_hw_texcoord(g->u1, g->v0);
            put(x1, y0);
            r3d_hw_texcoord(g->u1, g->v1);
            put(x1, y1);
            r3d_hw_texcoord(g->u0, g->v1);
            put(x0, y1);
        }
        return;
    }
    for (int i = 0; i < n; i++)
    {
        const r3d_gquad_t *g = &q[i];
        lnds_fix16 x0 = (lnds_fix16)g->x0 * LNDS_FIX16_ONE, x1 = (lnds_fix16)g->x1 * LNDS_FIX16_ONE;
        lnds_fix16 y0 = (lnds_fix16)g->y0 * LNDS_FIX16_ONE, y1 = (lnds_fix16)g->y1 * LNDS_FIX16_ONE;
        r3d_hw_texcoord(g->u0, g->v0);
        put_local(&m, x0, y0);
        r3d_hw_texcoord(g->u1, g->v0);
        put_local(&m, x1, y0);
        r3d_hw_texcoord(g->u1, g->v1);
        put_local(&m, x1, y1);
        r3d_hw_texcoord(g->u0, g->v1);
        put_local(&m, x0, y1);
    }
}

// See r3d.h. With a translation-only transform (print with x, y and no
// scale, the usual case) the corners are whole pixels plus the translation,
// and to_v16((x << 16) + tx) == x + ((tx + 0.5) >> 16) exactly, so each
// glyph costs four additions, four clamps and eight register writes.
LNDS_HOT(r3d_draw_gquads) void r3d_draw_gquads(const r3d_texture_t *tex, const r3d_gquad_t *q, int n,
                     const r3d_affine_t *local)
{
    if (tex->name == 0 || n <= 0)
        return;
    if (!begin_draw(n, n * 4))
        return;
    bind(tex->name);

    r3d_affine_t m;
    if (local != NULL)
        r3d_affine_mul(&m, cur(), local);
    else
        m = *cur();

    r3d_hw_begin_quads();
    if (m.a == LNDS_FIX16_ONE && m.d == LNDS_FIX16_ONE && m.b == 0 && m.c == 0 && !r3d_cv_on)
    {
        int32_t bx = (int32_t)(((int64_t)m.tx + LNDS_FIX16_HALF) >> 16);
        int32_t by = (int32_t)(((int64_t)m.ty + LNDS_FIX16_HALF) >> 16);
        for (int i = 0; i < n; i++)
        {
            const r3d_gquad_t *g = &q[i];
            int16_t x0 = clamp16(g->x0 + bx), x1 = clamp16(g->x1 + bx);
            int16_t y0 = clamp16(g->y0 + by), y1 = clamp16(g->y1 + by);
            r3d_hw_gx_texcoord(g->u0, g->v0);
            if (i == 0)
                r3d_hw_vertex_z(x0, y0, (int16_t)depth);    // the draw's depth
            else
                r3d_hw_gx_vertex(x0, y0);
            r3d_hw_gx_texcoord(g->u1, g->v0);
            r3d_hw_gx_vertex(x1, y0);
            r3d_hw_gx_texcoord(g->u1, g->v1);
            r3d_hw_gx_vertex(x1, y1);
            r3d_hw_gx_texcoord(g->u0, g->v1);
            r3d_hw_gx_vertex(x0, y1);
        }
        vfirst = false;
    }
    else
    {
        gquads_general(&m, q, n);
    }
    r3d_hw_end();
    end_draw();
}

// --- prepared quads (SpriteBatch) -------------------------------------------------

// a * b / 31 rounded, for 0..31 values, without a division (no hardware
// divide on the ARM9): n/31 == (n * 2115) >> 16 for n <= 976.
static inline unsigned div31(unsigned n)
{
    return (n * 2115u) >> 16;
}

static inline int mul_a5(int a, int b)
{
    if (a == 31)
        return b;
    if (b == 31)
        return a;
    return (int)div31((unsigned)(a * b + 15));
}

static inline uint16_t mul_rgb(uint16_t a, uint16_t b)
{
    if (b == 0x7FFF)
        return a;
    if (a == 0x7FFF)
        return b;
    unsigned r = div31((a & 31u) * (b & 31u) + 15);
    unsigned g = div31(((a >> 5) & 31u) * ((b >> 5) & 31u) + 15);
    unsigned bl = div31(((a >> 10) & 31u) * ((b >> 10) & 31u) + 15);
    return (uint16_t)(r | (g << 5) | (bl << 10));
}

// One corner of a prepared quad through the draw matrix. `mode` is a
// compile-time constant at every call site, so each variant below is its own
// tight loop: 0 = translation only (no multiplication at all), 1 = scale and
// translation, 2 = any matrix. All three give the same result as xform().
#define PQ_TRANSLATE    0
#define PQ_SCALE        1
#define PQ_GENERAL      2

static inline void put_corner(const r3d_affine_t *m, const r3d_pquad_t *g, int k,
                              int mode, int16_t *vx, int16_t *vy)
{
    if (mode == PQ_TRANSLATE)
    {
        *vx = to_v16((int64_t)g->x[k] + m->tx);
        *vy = to_v16((int64_t)g->y[k] + m->ty);
    }
    else if (mode == PQ_SCALE)
    {
        *vx = to_v16((((int64_t)m->a * g->x[k]) >> 16) + m->tx);
        *vy = to_v16((((int64_t)m->d * g->y[k]) >> 16) + m->ty);
    }
    else
    {
        xform(m, g->x[k], g->y[k], vx, vy);
    }
}

// Emit `take` sprites as one Begin/End: each sprite gets its own depth step
// and, if its colour differs from the previous one, a colour command.
static inline void emit_opaque_run(const r3d_pquad_t *q, int take,
                                   const r3d_affine_t *m, uint16_t sent, int mode)
{
    for (int k = 0; k < take; k++)
    {
        const r3d_pquad_t *g = &q[k];
        uint16_t c = mul_rgb(cur_rgb, g->rgb);
        if (c != sent)
        {
            r3d_hw_color(c);
            sent = c;
        }
        int16_t vx, vy;
        r3d_hw_texcoord(g->u0, g->v0);
        put_corner(m, g, 0, mode, &vx, &vy);
        r3d_hw_vertex_z(vx, vy, (int16_t)depth);
        r3d_hw_texcoord(g->u1, g->v0);
        put_corner(m, g, 1, mode, &vx, &vy);
        r3d_hw_vertex(vx, vy);
        r3d_hw_texcoord(g->u1, g->v1);
        put_corner(m, g, 2, mode, &vx, &vy);
        r3d_hw_vertex(vx, vy);
        r3d_hw_texcoord(g->u0, g->v1);
        put_corner(m, g, 3, mode, &vx, &vy);
        r3d_hw_vertex(vx, vy);
        depth++;
    }
}

void r3d_draw_pquads(const r3d_texture_t *tex, const r3d_pquad_t *q, int n,
                     const r3d_affine_t *local)
{
    if (tex->name == 0 || n <= 0 || cur_alpha5 == 0 || scissor_empty)
        return;
    bind(tex->name);

    r3d_affine_t m;
    if (local != NULL)
        r3d_affine_mul(&m, cur(), local);
    else
        m = *cur();

    int i = 0;
    while (i < n)
    {
        int a5 = mul_a5(cur_alpha5, q[i].alpha5);
        if (a5 == 0)
        {
            i++;
            continue;
        }

        if (a5 == 31 && !tex->translucent)
        {
            // A run of opaque sprites shares one polygon format and one
            // Begin/End. Every sprite still gets its own depth step, so
            // later sprites draw over earlier ones as in LÖVE.
            int run = 1;
            while (i + run < n && mul_a5(cur_alpha5, q[i + run].alpha5) == 31)
                run++;

            int take = run;
            if (!r3d_cv_on)             // a canvas has no hardware budget
            {
                int room = R3D_MAX_POLYS - stats.polys;
                if (take > room)
                    take = room;
                room = (R3D_MAX_VERTS - stats.verts) / 4;
                if (take > room)
                    take = room;
                room = DEPTH_LAST - depth + 1;
                if (take > room)
                    take = room;
                if (take <= 0)
                {
                    stats.dropped++;
                    return;             // limits only get tighter
                }
            }

            uint16_t rgb = mul_rgb(cur_rgb, q[i].rgb);
            if (!begin_draw_ex(take, take * 4, 31, rgb))
                return;
            r3d_hw_begin_quads();
            if (m.b != 0 || m.c != 0)
                emit_opaque_run(&q[i], take, &m, rgb, PQ_GENERAL);
            else if (m.a != LNDS_FIX16_ONE || m.d != LNDS_FIX16_ONE)
                emit_opaque_run(&q[i], take, &m, rgb, PQ_SCALE);
            else
                emit_opaque_run(&q[i], take, &m, rgb, PQ_TRANSLATE);
            r3d_hw_end();
            if (take < run)
            {
                stats.dropped++;
                return;
            }
            i += run;
        }
        else
        {
            // Translucent sprite (alpha < 1, or a texture with alpha): the
            // DS draws a translucent pixel only once per polygon ID, so each
            // sprite is its own polygon with its own ID, like separate draws.
            if (begin_draw_ex(1, 4, a5, mul_rgb(cur_rgb, q[i].rgb)))
            {
                const r3d_pquad_t *g = &q[i];
                int16_t vx, vy;
                r3d_hw_begin_quads();
                r3d_hw_texcoord(g->u0, g->v0);
                put_corner(&m, g, 0, PQ_GENERAL, &vx, &vy);
                put(vx, vy);
                r3d_hw_texcoord(g->u1, g->v0);
                put_corner(&m, g, 1, PQ_GENERAL, &vx, &vy);
                put(vx, vy);
                r3d_hw_texcoord(g->u1, g->v1);
                put_corner(&m, g, 2, PQ_GENERAL, &vx, &vy);
                put(vx, vy);
                r3d_hw_texcoord(g->u0, g->v1);
                put_corner(&m, g, 3, PQ_GENERAL, &vx, &vy);
                put(vx, vy);
                r3d_hw_end();
                end_draw();
            }
            i++;
        }
    }
}
