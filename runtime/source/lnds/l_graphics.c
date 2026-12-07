// SPDX-License-Identifier: Zlib
//
// love-nds: love.graphics -- state, primitives, transforms, scissor.
//
// Images, quads and fonts are in l_image.c / l_font.c and register their
// functions into the same table. This file owns the graphics state and its
// push("all") stack.

#include <stdio.h>
#include <string.h>

#include "audio/audio.h"
#include "core/hot.h"
#include "core/log.h"
#include "core/fixconv.h"
#include "gfx/r3d.h"
#include "gfx/tvram.h"
#include "lnds/lbind.h"
#include "lnds/lgfx.h"

#define MAX_POINTS  512         // vertices per line/polygon/points call

enum { GB_ALPHA, GB_REPLACE, GB_ADD };

static const char *const blend_names[] = { "alpha", "replace", "add", NULL };
static const char *const join_names[] = { "miter", "bevel", "none", NULL };

typedef struct
{
    lua_Number color[4];
    lua_Number bg[4];
    lua_Number line_width;
    lua_Number point_size;
    uint8_t line_join;          // r3d_join_t
    uint8_t blend;
    bool line_smooth;
    bool wireframe;
    bool scissor_on;
    int sc_x, sc_y, sc_w, sc_h;
    int font_ref;               // registry ref of the current Font
} gstate_t;

static gstate_t gs;
static gstate_t gstack[R3D_MATRIX_STACK];
static bool gstack_all[R3D_MATRIX_STACK];
static int gdepth;

static bool drew_this_frame;    // for clear() after draws
static uint8_t default_min, default_mag;    // 0 nearest, 1 linear (reported)
static lnds_fix16 pts[2 * MAX_POINTS];

// --- warnings ----------------------------------------------------------------

static unsigned warned;         // bit per warning already shown

void lnds_warn_once(unsigned bit, const char *msg)
{
    if (warned & bit)
        return;
    warned |= bit;
    lnds_log_both("love-nds warning: %s\n", msg);
}

// --- state helpers -----------------------------------------------------------

static int to255(lua_Number v)
{
#if defined(LUA_FLOAT_TYPE) && LUA_FLOAT_TYPE == LUA_FLOAT_FLOAT
    return lnds_f32_to_u8(v);           // integer-only (core/fixconv.h)
#else
    if (!(v == v))
        return 0;
    if (v <= 0)
        return 0;
    if (v >= 1)
        return 255;
    return (int)(v * 255 + (lua_Number)0.5);
#endif
}

static void apply_color(void)
{
    int a = gs.blend == GB_REPLACE ? 255 : to255(gs.color[3]);
    r3d_set_color(to255(gs.color[0]), to255(gs.color[1]), to255(gs.color[2]), a);
}

void lnds_gfx_tint(const lua_Number c[4])
{
    if (c == NULL)
    {
        apply_color();
        return;
    }
    int a = gs.blend == GB_REPLACE ? 255 : to255(gs.color[3] * c[3]);
    r3d_set_color(to255(gs.color[0] * c[0]), to255(gs.color[1] * c[1]),
                  to255(gs.color[2] * c[2]), a);
}

static void apply_all(void)
{
    apply_color();
    r3d_set_line_width(lnds_tofix(gs.line_width));
    r3d_set_line_join((r3d_join_t)gs.line_join);
    r3d_set_point_size(lnds_tofix(gs.point_size));
    r3d_set_wireframe(gs.wireframe);
    if (gs.scissor_on)
        r3d_set_scissor(gs.sc_x, gs.sc_y, gs.sc_w, gs.sc_h);
    else
        r3d_clear_scissor();
}

static void reset_state(lua_State *L)
{
    if (L != NULL)
        luaL_unref(L, LUA_REGISTRYINDEX, gs.font_ref);
    memset(&gs, 0, sizeof(gs));
    for (int i = 0; i < 4; i++)
        gs.color[i] = 1;
    gs.bg[3] = 1;
    gs.line_width = 1;
    gs.point_size = 1;
    gs.line_join = R3D_JOIN_MITER;
    gs.line_smooth = true;
    gs.blend = GB_ALPHA;
    gs.font_ref = LUA_NOREF;
}

static inline void mark_draw(void)
{
    drew_this_frame = true;
}

void lnds_gfx_mark_draw(void)
{
    drew_this_frame = true;
}

int lnds_gfx_font_ref(void)
{
    return gs.font_ref;
}

void lnds_gfx_set_font_ref(lua_State *L, int ref)
{
    luaL_unref(L, LUA_REGISTRYINDEX, gs.font_ref);
    gs.font_ref = ref;
}

// Reads (r, g, b [, a]) or ({r, g, b [, a]}) starting at `idx`.
LNDS_HOT(read_color) static void read_color(lua_State *L, int idx, lua_Number out[4])
{
    // Common case first: three or four numbers, read in one API call.
    lua_LndsNumber v[4];
    unsigned isint;
    int stop;
    int k = lua_lnds_tonumbers(L, idx, 4, v, &isint, &stop);
    if (k >= 3)
    {
        for (int i = 0; i < k; i++)
            out[i] = ((isint >> i) & 1) ? (lua_Number)v[i].i : v[i].n;
        if (k == 3)
            out[3] = luaL_optnumber(L, idx + 3, 1);
        return;
    }
    if (k == 0 && stop == LUA_TTABLE)
    {
        // {r, g, b [, a]}: the four fields pushed, then read in one call.
        int base = lua_gettop(L);
        for (int i = 1; i <= 4; i++)
            lua_rawgeti(L, idx, i);
        k = lua_lnds_tonumbers(L, base + 1, 4, v, &isint, &stop);
        if (k == 4 || (k == 3 && stop == LUA_TNIL))
        {
            for (int i = 0; i < k; i++)
                out[i] = ((isint >> i) & 1) ? (lua_Number)v[i].i : v[i].n;
            if (k == 3)
                out[3] = 1;
            lua_settop(L, base);
            return;
        }
        lua_settop(L, base);        // strings or errors: field by field
        for (int i = 0; i < 4; i++)
        {
            lua_rawgeti(L, idx, i + 1);
            out[i] = (i == 3) ? luaL_optnumber(L, -1, 1) : luaL_checknumber(L, -1);
            lua_pop(L, 1);
        }
        return;
    }
    out[0] = luaL_checknumber(L, idx);
    out[1] = luaL_checknumber(L, idx + 1);
    out[2] = luaL_checknumber(L, idx + 2);
    out[3] = luaL_optnumber(L, idx + 3, 1);
}

static int push4(lua_State *L, const lua_Number c[4])
{
    for (int i = 0; i < 4; i++)
        lua_pushnumber(L, c[i]);
    return 4;
}

// --- colour ------------------------------------------------------------------

LNDS_HOT(l_setColor) static int l_setColor(lua_State *L)
{
    read_color(L, 1, gs.color);
    apply_color();
    return 0;
}

static int l_getColor(lua_State *L) { return push4(L, gs.color); }
static int l_getBackgroundColor(lua_State *L) { return push4(L, gs.bg); }

static int l_setBackgroundColor(lua_State *L)
{
    read_color(L, 1, gs.bg);
    return 0;
}

// clear() / clear(r, g, b [, a]) / clear({r, g, b, a}). Alpha is ignored
// (the screen has none). The DS clear colour is a per-frame register, so a
// clear() after something was drawn this frame covers the earlier draws
// with an opaque full-screen rectangle instead, which is what LÖVE's
// semantics require.
static int l_clear(lua_State *L)
{
    lua_Number c[4] = { 0, 0, 0, 0 };
    if (lua_gettop(L) > 0 && !lua_isnil(L, 1))
        read_color(L, 1, c);
    if (lnds_canvas_active())
    {
        lnds_canvas_clear(c);
        return 0;
    }
    if (!drew_this_frame)
    {
        r3d_set_clear_color(to255(c[0]), to255(c[1]), to255(c[2]));
        return 0;
    }
    // Like LÖVE's clear, this respects the scissor rectangle.
    r3d_set_color(to255(c[0]), to255(c[1]), to255(c[2]), 255);
    r3d_push();
    r3d_origin();
    r3d_rect_fill(0, 0, R3D_SCREEN_W * LNDS_FIX16_ONE, R3D_SCREEN_H * LNDS_FIX16_ONE);
    r3d_pop();
    apply_color();
    return 0;
}

// --- primitives --------------------------------------------------------------

// The interned "fill" and "line" strings of this lua_State (kept alive by a
// registry reference): Lua has one copy of each short string, so a mode
// passed as "fill" is this exact pointer and no string compare is needed.
static const char *fill_str, *line_str;

static const char *intern_forever(lua_State *L, const char *s)
{
    lua_pushstring(L, s);
    const char *p = lua_tostring(L, -1);
    luaL_ref(L, LUA_REGISTRYINDEX);
    return p;
}

LNDS_HOT(check_fill) static bool check_fill(lua_State *L, int idx)
{
    const char *s = lua_tolstring(L, idx, NULL);
    if (s == fill_str)
        return true;
    if (s == line_str)
        return false;
    static const char *const modes[] = { "fill", "line", NULL };
    return luaL_checkoption(L, idx, NULL, modes) == 0;
}

LNDS_HOT(l_rectangle) static int l_rectangle(lua_State *L)
{
    bool fill = check_fill(L, 1);
    lnds_fix16 r[4];
    lnds_checkfixn(L, 2, 4, r);
    lnds_fix16 x = r[0], y = r[1], w = r[2], h = r[3];
    mark_draw();
    if (!lua_isnoneornil(L, 6))
    {
        lnds_fix16 rx = lnds_checkfix(L, 6);
        lnds_fix16 ry = lnds_optfix(L, 7, rx);
        int seg = (int)luaL_optinteger(L, 8, 0);
        r3d_rect_rounded(fill, x, y, w, h, rx, ry, seg);
        return 0;
    }
    if (fill)
        r3d_rect_fill(x, y, w, h);
    else
        r3d_rect_line(x, y, w, h);
    return 0;
}

static int l_circle(lua_State *L)
{
    bool fill = check_fill(L, 1);
    lnds_fix16 a[3];
    lnds_checkfixn(L, 2, 3, a);
    lnds_fix16 x = a[0], y = a[1], r = a[2];
    int seg = (int)luaL_optinteger(L, 5, 0);
    mark_draw();
    if (fill)
        r3d_ellipse_fill(x, y, r, r, seg);
    else
        r3d_ellipse_line(x, y, r, r, seg);
    return 0;
}

static int l_ellipse(lua_State *L)
{
    bool fill = check_fill(L, 1);
    lnds_fix16 a[4];
    lnds_checkfixn(L, 2, 4, a);
    lnds_fix16 x = a[0], y = a[1], rx = a[2], ry = a[3];
    int seg = (int)luaL_optinteger(L, 6, 0);
    mark_draw();
    if (fill)
        r3d_ellipse_fill(x, y, rx, ry, seg);
    else
        r3d_ellipse_line(x, y, rx, ry, seg);
    return 0;
}

// arc(mode, [arctype,] x, y, radius, angle1, angle2 [, segments])
static int l_arc(lua_State *L)
{
    bool fill = check_fill(L, 1);
    int i = 2;
    r3d_arc_t type = R3D_ARC_PIE;
    if (lua_type(L, 2) == LUA_TSTRING)
    {
        static const char *const types[] = { "pie", "open", "closed", NULL };
        type = (r3d_arc_t)luaL_checkoption(L, 2, NULL, types);
        i = 3;
    }
    lnds_fix16 x = lnds_checkfix(L, i), y = lnds_checkfix(L, i + 1);
    lnds_fix16 r = lnds_checkfix(L, i + 2);
    lua_Number a1 = luaL_checknumber(L, i + 3), a2 = luaL_checknumber(L, i + 4);
    int seg = (int)luaL_optinteger(L, i + 5, 0);

    lua_Number sweep_rad = a2 - a1;
    int sweep;
    if (sweep_rad >= (lua_Number)6.2831853 || sweep_rad <= (lua_Number)-6.2831853)
        sweep = sweep_rad > 0 ? R3D_ANGLE_TURN : -R3D_ANGLE_TURN;
    else
        sweep = (int)(((int64_t)lnds_tofix(sweep_rad) * LNDS_ANGLE_PER_RAD_16) >> 32);
    mark_draw();
    r3d_arc(fill, type, x, y, r, lnds_angle_from_radians(a1), sweep, seg);
    return 0;
}

// Collect coordinates from (x1, y1, x2, y2, ...) or ({x1, y1, ...}) starting
// at stack index `idx` into pts. Returns the number of points.
static int read_points(lua_State *L, int idx, const char *fname, int minpts)
{
    bool tbl = lua_istable(L, idx);
    int n = tbl ? (int)luaL_len(L, idx) : lua_gettop(L) - idx + 1;
    if (n & 1)
        luaL_error(L, "love.graphics.%s: need an even number of coordinates", fname);
    if (n / 2 < minpts)
        luaL_error(L, "love.graphics.%s: need at least %d points", fname, minpts);
    if (n / 2 > MAX_POINTS)
        luaL_error(L, "love.graphics.%s: at most %d points per call on love-nds", fname, MAX_POINTS);
    for (int i = 0; i < n; i++)
    {
        if (tbl)
        {
            lua_rawgeti(L, idx, i + 1);
            pts[i] = lnds_checkfix(L, -1);
            lua_pop(L, 1);
        }
        else
        {
            pts[i] = lnds_checkfix(L, idx + i);
        }
    }
    return n / 2;
}

static int l_line(lua_State *L)
{
    int n = read_points(L, 1, "line", 2);
    mark_draw();
    r3d_polyline(pts, n, false);
    return 0;
}

static int l_polygon(lua_State *L)
{
    bool fill = check_fill(L, 1);
    int n = read_points(L, 2, "polygon", 3);
    // LÖVE accepts a closing point equal to the first one.
    if (n > 3 && pts[0] == pts[2 * n - 2] && pts[1] == pts[2 * n - 1])
        n--;
    mark_draw();
    if (fill)
        r3d_polygon_fill(pts, n);
    else
        r3d_polyline(pts, n, true);
    return 0;
}

// points(x, y, ...) / points({x, y, ...}) / points({{x, y [, r, g, b, a]}, ...})
static int l_points(lua_State *L)
{
    if (lua_istable(L, 1) && lua_rawgeti(L, 1, 1) == LUA_TTABLE)
    {
        lua_pop(L, 1);
        int n = (int)luaL_len(L, 1);
        mark_draw();
        for (int i = 1; i <= n; i++)
        {
            lua_rawgeti(L, 1, i);
            int t = lua_gettop(L);
            luaL_checktype(L, t, LUA_TTABLE);
            lua_rawgeti(L, t, 1);
            lua_rawgeti(L, t, 2);
            lnds_fix16 p[2] = { lnds_checkfix(L, -2), lnds_checkfix(L, -1) };
            lua_pop(L, 2);
            bool coloured = lua_rawgeti(L, t, 3) != LUA_TNIL;
            lua_pop(L, 1);
            if (coloured)
            {
                lua_Number c[4];
                for (int k = 0; k < 4; k++)
                {
                    lua_rawgeti(L, t, 3 + k);
                    c[k] = k == 3 ? luaL_optnumber(L, -1, 1) : luaL_checknumber(L, -1);
                    lua_pop(L, 1);
                }
                r3d_set_color(to255(c[0]), to255(c[1]), to255(c[2]), to255(c[3]));
            }
            r3d_points(p, 1);
            if (coloured)
                apply_color();
            lua_settop(L, t - 1);
        }
        return 0;
    }
    if (lua_istable(L, 1))
        lua_pop(L, 1);
    int n = read_points(L, 1, "points", 1);
    mark_draw();
    r3d_points(pts, n);
    return 0;
}

// --- line / point state ------------------------------------------------------

static int l_setLineWidth(lua_State *L)
{
    gs.line_width = luaL_checknumber(L, 1);
    r3d_set_line_width(lnds_tofix(gs.line_width));
    return 0;
}

static int l_getLineWidth(lua_State *L)
{
    lua_pushnumber(L, gs.line_width);
    return 1;
}

static int l_setLineJoin(lua_State *L)
{
    gs.line_join = (uint8_t)luaL_checkoption(L, 1, NULL, join_names);
    r3d_set_line_join((r3d_join_t)gs.line_join);
    return 0;
}

static int l_getLineJoin(lua_State *L)
{
    lua_pushstring(L, join_names[gs.line_join]);
    return 1;
}

// "smooth" (LÖVE's default) is accepted, but the DS draws rough lines.
static int l_setLineStyle(lua_State *L)
{
    static const char *const styles[] = { "rough", "smooth", NULL };
    gs.line_smooth = luaL_checkoption(L, 1, NULL, styles) == 1;
    return 0;
}

static int l_getLineStyle(lua_State *L)
{
    lua_pushstring(L, gs.line_smooth ? "smooth" : "rough");
    return 1;
}

static int l_setPointSize(lua_State *L)
{
    gs.point_size = luaL_checknumber(L, 1);
    r3d_set_point_size(lnds_tofix(gs.point_size));
    return 0;
}

static int l_getPointSize(lua_State *L)
{
    lua_pushnumber(L, gs.point_size);
    return 1;
}

static int l_setWireframe(lua_State *L)
{
    gs.wireframe = lua_toboolean(L, 1);
    r3d_set_wireframe(gs.wireframe);
    return 0;
}

static int l_isWireframe(lua_State *L)
{
    lua_pushboolean(L, gs.wireframe);
    return 1;
}

// setBlendMode(mode [, alphamode]). "alpha" and "replace" are exact; "add"
// is approximated with alpha blending (warned once): the DS 3D engine only
// blends with alpha. Other modes raise an error.
static int l_setBlendMode(lua_State *L)
{
    const char *m = luaL_checkstring(L, 1);
    int b = -1;
    for (int i = 0; blend_names[i] != NULL; i++)
    {
        if (strcmp(m, blend_names[i]) == 0)
            b = i;
    }
    if (b < 0)
        return luaL_error(L, "love.graphics.setBlendMode: '%s' is not supported on love-nds "
                             "(the DS 3D engine can only alpha-blend; use \"alpha\", \"replace\" or \"add\")", m);
    if (b == GB_ADD)
        lnds_warn_once(LNDS_WARN_BLEND_ADD,
                       "blend mode \"add\" is drawn as \"alpha\" on the DS");
    if (lua_isstring(L, 2) && strcmp(lua_tostring(L, 2), "premultiplied") == 0)
        lnds_warn_once(LNDS_WARN_PREMULTIPLIED,
                       "\"premultiplied\" alpha is drawn as \"alphamultiply\"");
    gs.blend = (uint8_t)b;
    apply_color();
    return 0;
}

static int l_getBlendMode(lua_State *L)
{
    lua_pushstring(L, blend_names[gs.blend]);
    lua_pushliteral(L, "alphamultiply");
    return 2;
}

// Colour masks other than all-true cannot be honoured.
static int l_setColorMask(lua_State *L)
{
    if (lua_gettop(L) == 0)
        return 0;
    for (int i = 1; i <= 4; i++)
    {
        if (!lua_toboolean(L, i))
            return luaL_error(L, "love.graphics.setColorMask: masking colour channels is not supported on love-nds");
    }
    return 0;
}

static int l_getColorMask(lua_State *L)
{
    for (int i = 0; i < 4; i++)
        lua_pushboolean(L, 1);
    return 4;
}

// --- scissor -----------------------------------------------------------------

static int l_setScissor(lua_State *L)
{
    if (lua_gettop(L) == 0 || lua_isnil(L, 1))
    {
        gs.scissor_on = false;
        r3d_clear_scissor();
        return 0;
    }
    gs.scissor_on = true;
    gs.sc_x = lnds_checkint_clamped(L, 1);
    gs.sc_y = lnds_checkint_clamped(L, 2);
    gs.sc_w = lnds_checkint_clamped(L, 3);
    gs.sc_h = lnds_checkint_clamped(L, 4);
    if (gs.sc_w < 0 || gs.sc_h < 0)
        return luaL_error(L, "love.graphics.setScissor: width and height must be >= 0");
    r3d_set_scissor(gs.sc_x, gs.sc_y, gs.sc_w, gs.sc_h);
    return 0;
}

static int l_intersectScissor(lua_State *L)
{
    int x = lnds_checkint_clamped(L, 1), y = lnds_checkint_clamped(L, 2);
    int w = lnds_checkint_clamped(L, 3), h = lnds_checkint_clamped(L, 4);
    if (gs.scissor_on)
    {
        int x0 = x > gs.sc_x ? x : gs.sc_x;
        int y0 = y > gs.sc_y ? y : gs.sc_y;
        int x1 = (x + w < gs.sc_x + gs.sc_w) ? x + w : gs.sc_x + gs.sc_w;
        int y1 = (y + h < gs.sc_y + gs.sc_h) ? y + h : gs.sc_y + gs.sc_h;
        x = x0; y = y0;
        w = x1 > x0 ? x1 - x0 : 0;
        h = y1 > y0 ? y1 - y0 : 0;
    }
    gs.scissor_on = true;
    gs.sc_x = x; gs.sc_y = y; gs.sc_w = w; gs.sc_h = h;
    r3d_set_scissor(x, y, w, h);
    return 0;
}

static int l_getScissor(lua_State *L)
{
    if (!gs.scissor_on)
        return 0;
    lua_pushinteger(L, gs.sc_x);
    lua_pushinteger(L, gs.sc_y);
    lua_pushinteger(L, gs.sc_w);
    lua_pushinteger(L, gs.sc_h);
    return 4;
}

// --- transforms --------------------------------------------------------------

static int l_push(lua_State *L)
{
    static const char *const kinds[] = { "transform", "all", NULL };
    bool all = luaL_checkoption(L, 1, "transform", kinds) == 1;
    if (!r3d_push())
        return luaL_error(L, "love.graphics.push: maximum stack depth reached (%d on love-nds)",
                          R3D_MATRIX_STACK - 1);
    gstack_all[gdepth] = all;
    if (all)
    {
        gstack[gdepth] = gs;
        // The saved state keeps its own reference to the font.
        if (gs.font_ref != LUA_NOREF)
        {
            lua_rawgeti(L, LUA_REGISTRYINDEX, gs.font_ref);
            gstack[gdepth].font_ref = luaL_ref(L, LUA_REGISTRYINDEX);
        }
    }
    gdepth++;
    return 0;
}

static int l_pop(lua_State *L)
{
    if (gdepth == 0 || !r3d_pop())
        return luaL_error(L, "love.graphics.pop: minimum stack depth reached (more pops than pushes?)");
    gdepth--;
    if (gstack_all[gdepth])
    {
        luaL_unref(L, LUA_REGISTRYINDEX, gs.font_ref);
        gs = gstack[gdepth];
        apply_all();
    }
    return 0;
}

static int l_origin(lua_State *L)
{
    (void)L;
    r3d_origin();
    return 0;
}

static int l_translate(lua_State *L)
{
    r3d_translate(lnds_checkfix(L, 1), lnds_checkfix(L, 2));
    return 0;
}

static int l_rotate(lua_State *L)
{
    r3d_rotate(lnds_angle_from_radians(luaL_checknumber(L, 1)));
    return 0;
}

static int l_scale(lua_State *L)
{
    lnds_fix16 sx = lnds_checkfix(L, 1);
    r3d_scale(sx, lnds_optfix(L, 2, sx));
    return 0;
}

static int l_shear(lua_State *L)
{
    r3d_shear(lnds_checkfix(L, 1), lnds_checkfix(L, 2));
    return 0;
}

static int l_transformPoint(lua_State *L)
{
    lnds_fix16 x, y;
    r3d_transform_point(lnds_checkfix(L, 1), lnds_checkfix(L, 2), &x, &y);
    lua_pushnumber(L, (lua_Number)x / LNDS_FIX16_ONE);
    lua_pushnumber(L, (lua_Number)y / LNDS_FIX16_ONE);
    return 2;
}

static int l_inverseTransformPoint(lua_State *L)
{
    r3d_affine_t inv;
    if (!r3d_affine_invert(&inv, r3d_current()))
        return luaL_error(L, "love.graphics.inverseTransformPoint: the transform is not invertible");
    lnds_fix16 x, y;
    r3d_affine_point(&inv, lnds_checkfix(L, 1), lnds_checkfix(L, 2), &x, &y);
    lua_pushnumber(L, (lua_Number)x / LNDS_FIX16_ONE);
    lua_pushnumber(L, (lua_Number)y / LNDS_FIX16_ONE);
    return 2;
}

// --- screen / frame / info ---------------------------------------------------

static int l_getWidth(lua_State *L)
{
    lua_pushinteger(L, R3D_SCREEN_W);
    return 1;
}

static int l_getHeight(lua_State *L)
{
    lua_pushinteger(L, R3D_SCREEN_H);
    return 1;
}

static int l_getDimensions(lua_State *L)
{
    lua_pushinteger(L, R3D_SCREEN_W);
    lua_pushinteger(L, R3D_SCREEN_H);
    return 2;
}

static int l_one(lua_State *L)
{
    lua_pushinteger(L, 1);
    return 1;
}

static int l_true(lua_State *L)
{
    lua_pushboolean(L, 1);
    return 1;
}

static int l_false(lua_State *L)
{
    lua_pushboolean(L, 0);
    return 1;
}

// present(): hand the frame to the hardware and open the next one. Frames
// are always open, so drawing outside love.draw (love.load, love.update,
// custom love.run loops) is accounted for like any other draw; as in LÖVE
// it is covered by the next clear().
static int l_present(lua_State *L)
{
    lnds_audio_update();            // once per frame, whatever love.run does
    lnds_canvas_end_frame(L);       // a canvas must not stay the target
    lnds_camera_update();           // a new camera frame goes into its canvas
    lnds_canvas_flush();            // changed canvases go to texture memory before the swap
    r3d_end_frame();
    r3d_begin_frame();
    gdepth = 0;
    drew_this_frame = false;
    return 0;
}

static int l_reset(lua_State *L)
{
    lnds_canvas_unset(L);
    reset_state(L);
    r3d_origin();
    apply_all();
    r3d_set_clear_color(0, 0, 0);
    return 0;
}

static int l_getStats(lua_State *L)
{
    const r3d_stats_t *s = r3d_get_stats();
    lua_createtable(L, 0, 18);
    lua_pushinteger(L, s->draws);   lua_setfield(L, -2, "drawcalls");
    lua_pushinteger(L, 0);          lua_setfield(L, -2, "drawcallsbatched");
    lua_pushinteger(L, 0);          lua_setfield(L, -2, "canvasswitches");
    lua_pushinteger(L, 0);          lua_setfield(L, -2, "shaderswitches");
    lua_pushinteger(L, lnds_canvas_count());    lua_setfield(L, -2, "canvases");
    lua_pushinteger(L, (lua_Integer)r3d_texture_memory());
    lua_setfield(L, -2, "texturememory");
    lua_pushinteger(L, lnds_image_count()); lua_setfield(L, -2, "images");
    lua_pushinteger(L, lnds_font_count());  lua_setfield(L, -2, "fonts");
    // love-nds extras: hardware budget use of the last frame.
    lua_pushinteger(L, s->polys);   lua_setfield(L, -2, "polygons");
    lua_pushinteger(L, s->verts);   lua_setfield(L, -2, "vertices");
    lua_pushinteger(L, s->dropped); lua_setfield(L, -2, "dropped");
    // love-nds extras: texture memory (gfx/tvram.h). "largest" is the
    // biggest texture that fits without a compaction.
    tvram_stats_t t, p;
    tvram_get_stats(TVRAM_TEX, &t);
    tvram_get_stats(TVRAM_PAL, &p);
    lua_pushinteger(L, t.free);     lua_setfield(L, -2, "texturefree");
    lua_pushinteger(L, t.largest);  lua_setfield(L, -2, "texturelargest");
    lua_pushinteger(L, p.free);     lua_setfield(L, -2, "palettefree");
    lua_pushinteger(L, p.largest);  lua_setfield(L, -2, "palettelargest");
    lua_pushinteger(L, t.compactions + p.compactions);
    lua_setfield(L, -2, "compactions");
    lua_pushinteger(L, t.moved + p.moved);
    lua_setfield(L, -2, "compactedbytes");
    return 1;
}

static int l_getRendererInfo(lua_State *L)
{
    lua_pushliteral(L, "love-nds r3d");
    lua_pushliteral(L, "1.0");
    lua_pushliteral(L, "Nintendo");
    lua_pushliteral(L, "DS 3D engine");
    return 4;
}

static int l_getSystemLimits(lua_State *L)
{
    lua_createtable(L, 0, 8);
    lua_pushinteger(L, 64);   lua_setfield(L, -2, "pointsize");
    lua_pushinteger(L, 1024); lua_setfield(L, -2, "texturesize");
    lua_pushinteger(L, 1);    lua_setfield(L, -2, "texturelayers");
    lua_pushinteger(L, 1);    lua_setfield(L, -2, "volumetexturesize");
    lua_pushinteger(L, 1);    lua_setfield(L, -2, "cubetexturesize");
    lua_pushinteger(L, 0);    lua_setfield(L, -2, "multicanvas");
    lua_pushinteger(L, 0);    lua_setfield(L, -2, "canvasmsaa");
    lua_pushinteger(L, 1);    lua_setfield(L, -2, "anisotropy");
    return 1;
}

static int l_getSupported(lua_State *L)
{
    static const char *const feats[] = {
        "clampzero", "lighten", "multicanvasformats", "glsl3", "instancing",
        "fullnpot", "pixelshaderhighp", "shaderderivatives", NULL
    };
    lua_createtable(L, 0, 8);
    for (int i = 0; feats[i] != NULL; i++)
    {
        lua_pushboolean(L, 0);
        lua_setfield(L, -2, feats[i]);
    }
    return 1;
}

// Shaders and the stencil are not supported: these accept the "no shader /
// no stencil" forms and reject the rest.
static int l_setShader(lua_State *L)
{
    if (!lua_isnoneornil(L, 1))
        return luaL_error(L, "love.graphics.setShader: shaders are not supported on love-nds");
    return 0;
}

static int l_setStencilTest(lua_State *L)
{
    if (!lua_isnoneornil(L, 1))
        return luaL_error(L, "love.graphics.setStencilTest: stencils are not supported on love-nds");
    return 0;
}

static int l_nil(lua_State *L)
{
    lua_pushnil(L);
    return 1;
}

// --- defaults and queries LÖVE games call at startup -----------------------

static const char *const filter_names[] = { "nearest", "linear", NULL };

void lnds_gfx_default_filter(uint8_t *min, uint8_t *mag)
{
    *min = default_min;
    *mag = default_mag;
}

// setDefaultFilter(min [, mag [, anisotropy]]): stored for new Images and
// Fonts; the DS always samples "nearest".
static int l_setDefaultFilter(lua_State *L)
{
    default_min = (uint8_t)luaL_checkoption(L, 1, NULL, filter_names);
    default_mag = (uint8_t)luaL_checkoption(L, 2, filter_names[default_min], filter_names);
    if (default_min || default_mag)
        lnds_warn_once(LNDS_WARN_LINEAR_FILTER,
                       "the DS samples textures with \"nearest\" filtering only");
    return 0;
}

static int l_getDefaultFilter(lua_State *L)
{
    lua_pushstring(L, filter_names[default_min]);
    lua_pushstring(L, filter_names[default_mag]);
    lua_pushinteger(L, 1);
    return 3;
}

static int l_getStackDepth(lua_State *L)
{
    lua_pushinteger(L, gdepth);
    return 1;
}

static int l_nothing(lua_State *L)
{
    (void)L;
    return 0;
}

static int l_getStencilTest(lua_State *L)
{
    lua_pushliteral(L, "always");
    lua_pushinteger(L, 0);
    return 2;
}

static int l_getDepthMode(lua_State *L)
{
    lua_pushliteral(L, "always");
    lua_pushboolean(L, 0);
    return 2;
}

static int l_getFrontFaceWinding(lua_State *L)
{
    lua_pushliteral(L, "ccw");
    return 1;
}

static int l_getMeshCullMode(lua_State *L)
{
    lua_pushliteral(L, "none");
    return 1;
}

// Format tables: only what the DS can really do is true.
static int push_flags(lua_State *L, const char *const *names, const char *const *yes)
{
    lua_newtable(L);
    for (; *names != NULL; names++)
    {
        bool v = false;
        for (const char *const *y = yes; *y != NULL; y++)
            v = v || strcmp(*y, *names) == 0;
        lua_pushboolean(L, v);
        lua_setfield(L, -2, *names);
    }
    return 1;
}

static int l_getCanvasFormats(lua_State *L)
{
    static const char *const names[] = { "normal", "hdr", "rgba8", "srgba8", "rgba16f",
                                         "rgba32f", "depth16", "depth24", NULL };
    static const char *const yes[] = { "normal", "rgba8", NULL };
    return push_flags(L, names, yes);
}

static int l_getImageFormats(lua_State *L)
{
    static const char *const names[] = { "rgba8", "srgba8", "rgba4", "rgb5a1", "rgb565",
                                         "DXT1", "DXT5", "ETC1", "PVR1rgba4", "ASTC4x4", NULL };
    static const char *const yes[] = { "rgba8", NULL };
    return push_flags(L, names, yes);
}

static int l_getTextureTypes(lua_State *L)
{
    static const char *const names[] = { "2d", "array", "cube", "volume", NULL };
    static const char *const yes[] = { "2d", NULL };
    return push_flags(L, names, yes);
}

static const luaL_Reg fns[] = {
    { "setDefaultFilter", l_setDefaultFilter },
    { "getDefaultFilter", l_getDefaultFilter },
    { "getStackDepth", l_getStackDepth },
    { "flushBatch", l_nothing },
    { "discard", l_nothing },
    { "getStencilTest", l_getStencilTest },
    { "getDepthMode", l_getDepthMode },
    { "getFrontFaceWinding", l_getFrontFaceWinding },
    { "getMeshCullMode", l_getMeshCullMode },
    { "getCanvasFormats", l_getCanvasFormats },
    { "getImageFormats", l_getImageFormats },
    { "getTextureTypes", l_getTextureTypes },
    { "setColor", l_setColor },
    { "getColor", l_getColor },
    { "setBackgroundColor", l_setBackgroundColor },
    { "getBackgroundColor", l_getBackgroundColor },
    { "clear", l_clear },
    { "rectangle", l_rectangle },
    { "circle", l_circle },
    { "ellipse", l_ellipse },
    { "arc", l_arc },
    { "line", l_line },
    { "polygon", l_polygon },
    { "points", l_points },
    { "setLineWidth", l_setLineWidth },
    { "getLineWidth", l_getLineWidth },
    { "setLineJoin", l_setLineJoin },
    { "getLineJoin", l_getLineJoin },
    { "setLineStyle", l_setLineStyle },
    { "getLineStyle", l_getLineStyle },
    { "setPointSize", l_setPointSize },
    { "getPointSize", l_getPointSize },
    { "setWireframe", l_setWireframe },
    { "isWireframe", l_isWireframe },
    { "setBlendMode", l_setBlendMode },
    { "getBlendMode", l_getBlendMode },
    { "setColorMask", l_setColorMask },
    { "getColorMask", l_getColorMask },
    { "setScissor", l_setScissor },
    { "intersectScissor", l_intersectScissor },
    { "getScissor", l_getScissor },
    { "push", l_push },
    { "pop", l_pop },
    { "origin", l_origin },
    { "translate", l_translate },
    { "rotate", l_rotate },
    { "scale", l_scale },
    { "shear", l_shear },
    { "transformPoint", l_transformPoint },
    { "inverseTransformPoint", l_inverseTransformPoint },
    { "getWidth", l_getWidth },
    { "getHeight", l_getHeight },
    { "getDimensions", l_getDimensions },
    { "getPixelWidth", l_getWidth },
    { "getPixelHeight", l_getHeight },
    { "getPixelDimensions", l_getDimensions },
    { "getDPIScale", l_one },
    { "isActive", l_true },
    { "isGammaCorrect", l_false },
    { "getStats", l_getStats },
    { "getRendererInfo", l_getRendererInfo },
    { "getSystemLimits", l_getSystemLimits },
    { "getSupported", l_getSupported },
    { "setShader", l_setShader },
    { "getShader", l_nil },
    { "setStencilTest", l_setStencilTest },
    { "reset", l_reset },
    { "present", l_present },
    { NULL, NULL }
};

// LÖVE functions that cannot be provided. Calling one raises an error
// naming it instead of silently doing nothing.
static const char *const unsupported[] = {
    "newShader", "newMesh", "newParticleSystem", "newVideo",
    "newArrayImage", "newCubeImage", "newVolumeImage", "stencil",
    "captureScreenshot", "setDepthMode", "setMeshCullMode",
    "setFrontFaceWinding", "applyTransform", "replaceTransform",
    "validateShader", "drawInstanced", "drawLayer",
    NULL
};

void lnds_open_graphics(lua_State *L)
{
    warned = 0;
    default_min = default_mag = 0;
    reset_state(NULL);
    gdepth = 0;
    drew_this_frame = false;
    apply_all();

    fill_str = intern_forever(L, "fill");
    line_str = intern_forever(L, "line");
    lnds_register(L, "graphics", fns, unsupported);
    lua_getfield(L, -1, "graphics");
    lnds_image_register(L);
    lnds_canvas_register(L);
    lnds_spritebatch_register(L);
    lnds_font_register(L);
    lua_pop(L, 1);
}
