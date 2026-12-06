// SPDX-License-Identifier: Zlib
//
// love-nds: love.graphics.SpriteBatch.
//
// A batch keeps, for every sprite, its four corners (already transformed by
// the sprite's own x, y, r, sx, sy, ox, oy, kx, ky), its texture coordinates
// and its colour, as integers. Drawing the batch then costs a few integer
// multiplications per sprite and no Lua at all: love.graphics.draw(batch)
// hands the whole array to r3d_draw_pquads in one call. Compared with one
// love.graphics.draw per sprite this removes the Lua call, the argument
// parsing and the matrix set-up for every sprite.
//
// The sprites live in a Lua userdata (uservalue 2) so that the garbage
// collector owns them; the Image is kept alive by uservalue 1.
//
// Differences from LÖVE: array textures and vertex attributes are not
// supported, set() only accepts an existing index (or the next one), and the
// batch is capped at SB_MAX sprites (the DS draws at most 2048 polygons a
// frame anyway).

#include <string.h>

#include "core/fixconv.h"
#include "gfx/r3d.h"
#include "lnds/lgfx.h"

#define SB_TNAME    "SpriteBatch"
#define SB_MAX      8192
#define SB_UV_IMAGE 1
#define SB_UV_DATA  2

typedef struct
{
    lnds_image_t *im;               // the texture (kept alive by uservalue 1)
    r3d_pquad_t *spr;               // sprites (kept alive by uservalue 2)
    int size;                       // buffer size as LÖVE reports it
    int cap;                        // sprites allocated
    int count;                      // sprites added
    int range_start, range_count;   // setDrawRange; range_count < 0: all
    uint16_t rgb;                   // colour of sprites added from now on
    uint8_t alpha5;
    lua_Number color[4];            // as given to setColor, for getColor
} batch_t;

static batch_t *check_batch(lua_State *L, int idx)
{
    return (batch_t *)luaL_checkudata(L, idx, SB_TNAME);
}

static int to255(lua_Number v)
{
#if defined(LUA_FLOAT_TYPE) && LUA_FLOAT_TYPE == LUA_FLOAT_FLOAT
    return lnds_f32_to_u8(v);           // integer-only (core/fixconv.h)
#else
    if (!(v == v) || v <= 0)
        return 0;
    if (v >= 1)
        return 255;
    return (int)(v * 255 + (lua_Number)0.5);
#endif
}

// --- sprites ---------------------------------------------------------------------

// (a*x + c*y) >> 16 + t, saturated to the coordinate range.
static lnds_fix16 corner(lnds_fix16 a, lnds_fix16 c, lnds_fix16 t, lnds_fix16 x,
                         lnds_fix16 y)
{
    int64_t v = (((int64_t)a * x + (int64_t)c * y) >> 16) + t;
    const int64_t lim = (int64_t)LNDS_FIX_MAX_COORD * LNDS_FIX16_ONE;
    if (v > lim)
        v = lim;
    if (v < -lim)
        v = -lim;
    return (lnds_fix16)v;
}

static void make_sprite(const batch_t *b, r3d_pquad_t *o, lnds_quad_t *quad,
                        const r3d_affine_t *m)
{
    lnds_fix16 w, h;
    if (quad != NULL)
    {
        lnds_quad_prepare(quad, b->im);
        w = quad->fw;
        h = quad->fh;
        o->u0 = quad->u0;
        o->v0 = quad->v0;
        o->u1 = quad->u1;
        o->v1 = quad->v1;
    }
    else
    {
        w = (lnds_fix16)b->im->tex.img_w * LNDS_FIX16_ONE;
        h = (lnds_fix16)b->im->tex.img_h * LNDS_FIX16_ONE;
        o->u0 = o->v0 = 0;
        o->u1 = (int16_t)(b->im->tex.img_w * 16);
        o->v1 = (int16_t)(b->im->tex.img_h * 16);
    }
    static const struct { uint8_t fx, fy; } order[4] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
    for (int k = 0; k < 4; k++)
    {
        lnds_fix16 lx = order[k].fx ? w : 0, ly = order[k].fy ? h : 0;
        o->x[k] = corner(m->a, m->c, m->tx, lx, ly);
        o->y[k] = corner(m->b, m->d, m->ty, lx, ly);
    }
    o->rgb = b->rgb;
    o->alpha5 = b->alpha5;
    o->pad = 0;
}

// Make room for `need` sprites in the userdata at stack index `bi`.
static void ensure_cap(lua_State *L, int bi, batch_t *b, int need)
{
    if (need <= b->cap)
        return;
    int cap = b->cap > 0 ? b->cap * 2 : 32;
    if (cap < need)
        cap = need;
    if (cap > b->size)
        cap = b->size;
    if (cap < need)
        cap = need;
    r3d_pquad_t *n = (r3d_pquad_t *)lua_newuserdatauv(L, (size_t)cap * sizeof(r3d_pquad_t), 0);
    if (b->count > 0)
        memcpy(n, b->spr, (size_t)b->count * sizeof(r3d_pquad_t));
    lua_setiuservalue(L, bi, SB_UV_DATA);       // the old block becomes garbage
    b->spr = n;
    b->cap = cap;
}

// --- API --------------------------------------------------------------------------

// newSpriteBatch(texture [, maxsprites [, usage]])
static int l_newSpriteBatch(lua_State *L)
{
    lnds_image_t *im = lnds_test_image(L, 1);
    if (im == NULL)
        return luaL_argerror(L, 1, "Texture expected (only Images are supported on love-nds)");
    lua_Integer size = luaL_optinteger(L, 2, 1000);
    if (size < 1)
        return luaL_error(L, "Invalid SpriteBatch size.");
    if (size > SB_MAX)
        size = SB_MAX;
    // 3rd argument ("dynamic", "static", "stream"): nothing to tune here.

    batch_t *b = (batch_t *)lua_newuserdatauv(L, sizeof(batch_t), 2);
    memset(b, 0, sizeof(*b));
    luaL_setmetatable(L, SB_TNAME);
    b->im = im;
    b->size = (int)size;
    b->range_count = -1;
    b->rgb = 0x7FFF;
    b->alpha5 = 31;
    for (int i = 0; i < 4; i++)
        b->color[i] = 1;
    lua_pushvalue(L, 1);
    lua_setiuservalue(L, -2, SB_UV_IMAGE);
    return 1;
}

// The arguments of add() and set(): [quad,] x, y, r, sx, sy, ox, oy, kx, ky.
// Read before the batch is changed, so a bad argument leaves it untouched.
typedef struct
{
    lnds_quad_t *quad;
    r3d_affine_t m;
} sprite_args_t;

static void read_sprite_args(lua_State *L, int first_arg, sprite_args_t *a)
{
    a->quad = lnds_test_quad(L, first_arg);
    int xi = a->quad != NULL ? first_arg + 1 : first_arg;
    lnds_read_transform(L, xi, xi + 2, &a->m);
}

static void grow_size(batch_t *b)
{
    if (b->count >= b->size)
    {
        b->size *= 2;                       // LÖVE grows the buffer by itself
        if (b->size > SB_MAX)
            b->size = SB_MAX;
    }
}

static int l_add(lua_State *L)
{
    batch_t *b = check_batch(L, 1);
    if (b->count >= SB_MAX)
        return luaL_error(L, "Sprite Batch is full (love-nds limit: %d sprites).", SB_MAX);
    sprite_args_t a;
    read_sprite_args(L, 2, &a);
    grow_size(b);
    ensure_cap(L, 1, b, b->count + 1);
    make_sprite(b, &b->spr[b->count], a.quad, &a.m);
    b->count++;
    lua_pushinteger(L, b->count);
    return 1;
}

// set(index, [quad,] x, y, r, sx, sy, ox, oy, kx, ky)
static int l_set(lua_State *L)
{
    batch_t *b = check_batch(L, 1);
    lua_Integer id = luaL_checkinteger(L, 2);
    if (id < 1 || id > b->count + 1 || id > SB_MAX)
        return luaL_error(L, "Invalid sprite index: %d (love-nds: set() only accepts "
                             "indices of sprites already added, or the next one)", (int)id);
    sprite_args_t a;
    read_sprite_args(L, 3, &a);
    if (id == b->count + 1)
    {
        grow_size(b);
        ensure_cap(L, 1, b, b->count + 1);
        b->count++;
    }
    make_sprite(b, &b->spr[id - 1], a.quad, &a.m);
    return 0;
}

static int l_clear(lua_State *L)
{
    batch_t *b = check_batch(L, 1);
    b->count = 0;
    return 0;
}

static int l_flush(lua_State *L)
{
    check_batch(L, 1);
    return 0;
}

// setColor(r, g, b [, a]) / setColor({r, g, b [, a]}) / setColor()
static int l_setColor(lua_State *L)
{
    batch_t *b = check_batch(L, 1);
    lua_Number c[4] = { 1, 1, 1, 1 };
    if (lua_gettop(L) < 2 || lua_isnil(L, 2))
    {
        b->rgb = 0x7FFF;
        b->alpha5 = 31;
        memcpy(b->color, c, sizeof(c));
        return 0;
    }
    if (lua_istable(L, 2))
    {
        for (int i = 0; i < 4; i++)
        {
            lua_rawgeti(L, 2, i + 1);
            c[i] = (i == 3) ? luaL_optnumber(L, -1, 1) : luaL_checknumber(L, -1);
            lua_pop(L, 1);
        }
    }
    else
    {
        c[0] = luaL_checknumber(L, 2);
        c[1] = luaL_checknumber(L, 3);
        c[2] = luaL_checknumber(L, 4);
        c[3] = luaL_optnumber(L, 5, 1);
    }
    memcpy(b->color, c, sizeof(c));
    b->rgb = (uint16_t)((to255(c[0]) >> 3) | ((to255(c[1]) >> 3) << 5) | ((to255(c[2]) >> 3) << 10));
    b->alpha5 = (uint8_t)(to255(c[3]) >> 3);
    return 0;
}

static int l_getColor(lua_State *L)
{
    batch_t *b = check_batch(L, 1);
    for (int i = 0; i < 4; i++)
        lua_pushnumber(L, b->color[i]);
    return 4;
}

static int l_getCount(lua_State *L)
{
    lua_pushinteger(L, check_batch(L, 1)->count);
    return 1;
}

static int l_getBufferSize(lua_State *L)
{
    lua_pushinteger(L, check_batch(L, 1)->size);
    return 1;
}

static int l_setBufferSize(lua_State *L)
{
    batch_t *b = check_batch(L, 1);
    lua_Integer n = luaL_checkinteger(L, 2);
    if (n < 1)
        return luaL_error(L, "Invalid SpriteBatch size.");
    if (n > SB_MAX)
        n = SB_MAX;
    b->size = (int)n;
    if (b->count > b->size)
        b->count = b->size;
    return 0;
}

static int l_getTexture(lua_State *L)
{
    check_batch(L, 1);
    lua_getiuservalue(L, 1, SB_UV_IMAGE);
    return 1;
}

// setTexture(image): the sprites keep their shape; texture coordinates are
// rescaled when the new image has another size, as LÖVE's normalised
// coordinates would be.
static int l_setTexture(lua_State *L)
{
    batch_t *b = check_batch(L, 1);
    lnds_image_t *im = lnds_test_image(L, 2);
    if (im == NULL)
        return luaL_argerror(L, 2, "Texture expected (only Images are supported on love-nds)");
    int ow = b->im->tex.img_w, oh = b->im->tex.img_h;
    int nw = im->tex.img_w, nh = im->tex.img_h;
    if (ow != nw || oh != nh)
    {
        for (int i = 0; i < b->count; i++)
        {
            r3d_pquad_t *s = &b->spr[i];
            s->u0 = (int16_t)((int)s->u0 * nw / ow);
            s->u1 = (int16_t)((int)s->u1 * nw / ow);
            s->v0 = (int16_t)((int)s->v0 * nh / oh);
            s->v1 = (int16_t)((int)s->v1 * nh / oh);
        }
    }
    b->im = im;
    lua_pushvalue(L, 2);
    lua_setiuservalue(L, 1, SB_UV_IMAGE);
    return 0;
}

// setDrawRange(start, count) / setDrawRange(): draw only some sprites.
static int l_setDrawRange(lua_State *L)
{
    batch_t *b = check_batch(L, 1);
    if (lua_gettop(L) < 2 || lua_isnil(L, 2))
    {
        b->range_start = 0;
        b->range_count = -1;
        return 0;
    }
    lua_Integer start = luaL_checkinteger(L, 2);
    lua_Integer count = luaL_checkinteger(L, 3);
    if (start < 1 || count < 0)
        return luaL_error(L, "Invalid draw range.");
    b->range_start = (int)start - 1;
    b->range_count = (int)count;
    return 0;
}

static int l_release(lua_State *L)
{
    batch_t *b = check_batch(L, 1);
    b->count = 0;
    b->cap = 0;
    b->spr = NULL;
    lua_pushnil(L);
    lua_setiuservalue(L, 1, SB_UV_DATA);
    return 0;
}

// Called by love.graphics.draw: __lnds_draw(batch, x, y, r, sx, sy, ox, oy, kx, ky)
static int l_draw(lua_State *L)
{
    batch_t *b = check_batch(L, 1);
    if (b->im->released)
        return luaL_error(L, "Cannot use object after it has been released.");
    int start = b->range_start;
    int n = b->count - start;
    if (b->range_count >= 0 && b->range_count < n)
        n = b->range_count;
    r3d_affine_t m;
    lnds_read_draw_transform(L, 2, &m);
    if (n > 0 && b->spr != NULL)
    {
        lnds_gfx_mark_draw();
        r3d_draw_pquads(&b->im->tex, b->spr + start, n, &m);
    }
    return 0;
}

static const luaL_Reg sb_methods[] = {
    { "add", l_add },
    { "set", l_set },
    { "clear", l_clear },
    { "flush", l_flush },
    { "setColor", l_setColor },
    { "getColor", l_getColor },
    { "getCount", l_getCount },
    { "getBufferSize", l_getBufferSize },
    { "setBufferSize", l_setBufferSize },
    { "getTexture", l_getTexture },
    { "setTexture", l_setTexture },
    { "setDrawRange", l_setDrawRange },
    { "release", l_release },
    { "__lnds_draw", l_draw },
    { NULL, NULL }
};

static const char *const sb_unsupported[] = { "addLayer", "setLayer", "attachAttribute", NULL };
static const char *const sb_parents[] = { "Drawable", NULL };

void lnds_spritebatch_register(lua_State *L)
{
    lnds_new_class(L, SB_TNAME, sb_methods, sb_parents);
    lnds_register_unsupported(L, "SpriteBatch:", sb_unsupported);
    lua_pop(L, 1);

    static const luaL_Reg fns[] = {
        { "newSpriteBatch", l_newSpriteBatch },
        { NULL, NULL }
    };
    luaL_setfuncs(L, fns, 0);
}
