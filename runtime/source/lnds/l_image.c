// SPDX-License-Identifier: Zlib
//
// love-nds: love.graphics Image, Quad and draw().
//
// newImage("gfx/a.png") loads the texture lovends converted from it,
// "gfx/a.png.dtex" (docs/07-formats.md), straight into VRAM. The Image
// userdata owns the texture: release() or garbage collection frees the
// VRAM; using a released Image raises an error.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fs/fs.h"
#include "gfx/cv.h"
#include "gfx/dtex.h"
#include "gfx/r3d.h"
#include "lnds/lgfx.h"

#define IMAGE_TNAME "Image"
#define QUAD_TNAME  "Quad"

typedef lnds_image_t image_t;           // the struct lives in lgfx.h (SpriteBatch uses it too)

static const char *const filter_names[] = { "nearest", "linear", NULL };
static const char *const wrap_names[] = { "clamp", "repeat", "mirroredrepeat",
                                          "clampzero", NULL };

static int live_images;

int lnds_image_count(void)
{
    return live_images;
}

// --- loading -------------------------------------------------------------------

// Load "<path>.dtex" into tex. On failure pushes nothing and raises an error.
static void load_texture(lua_State *L, const char *path, r3d_texture_t *tex,
                         unsigned flags)
{
    char dpath[LNDS_FS_PATH_MAX];
    size_t n = strlen(path);
    bool is_dtex = n >= 5 && strcmp(path + n - 5, ".dtex") == 0;
    if (snprintf(dpath, sizeof(dpath), is_dtex ? "%s" : "%s.dtex", path) >= (int)sizeof(dpath))
        luaL_error(L, "Could not load image %s: path too long", path);

    size_t size;
    uint8_t *data = lnds_fs_read_all(dpath, &size);
    if (data == NULL)
    {
        lnds_fs_info_t info;
        if (lnds_fs_info(path, &info))
            luaL_error(L, "Could not load image %s: it was not converted for the DS. "
                          "Package the game with lovends (tools/lovends).", path);
        luaL_error(L, "Could not open file %s. Does not exist.", path);
    }
    lnds_dtex_t d;
    const char *err = lnds_dtex_parse(data, size, &d);
    if (err != NULL)
    {
        free(data);
        luaL_error(L, "Could not load image %s: %s", path, err);
    }
    bool ok = lnds_dtex_upload(&d, tex, flags);
    if (!ok)
    {
        // Unreachable Images and Fonts may still hold VRAM: collect them
        // and try once more.
        lua_gc(L, LUA_GCCOLLECT, 0);
        ok = lnds_dtex_upload(&d, tex, flags);
    }
    free(data);
    if (!ok)
        luaL_error(L, "Could not load image %s: out of texture memory "
                      "(%d KB in use of 256 KB; release images you no longer draw)",
                   path, (int)(r3d_texture_memory() / 1024));
}

static image_t *check_image(lua_State *L, int idx)
{
    image_t *im = (image_t *)luaL_checkudata(L, idx, IMAGE_TNAME);
    if (im->released)
        luaL_error(L, "Cannot use object after it has been released.");
    return im;
}

// Identity (address) of the Image and Quad metatables of the current state.
// Checking a userdata against them is three cheap API calls; luaL_testudata
// would look the metatable up by name in the registry on every draw.
static const void *image_mt, *quad_mt;

static inline void *test_ud(lua_State *L, int idx, const void *mt)
{
    void *p = lua_touserdata(L, idx);
    if (p == NULL || !lua_getmetatable(L, idx))
        return NULL;
    const void *got = lua_topointer(L, -1);
    lua_pop(L, 1);
    return got == mt ? p : NULL;
}

lnds_image_t *lnds_test_image(lua_State *L, int idx)
{
    // An Image or a Canvas (whose userdata starts with the same struct).
    void *p = lua_touserdata(L, idx);
    if (p == NULL || !lua_getmetatable(L, idx))
        return NULL;
    const void *mt = lua_topointer(L, -1);
    lua_pop(L, 1);
    if (mt != image_mt && mt != lnds_canvas_mt)
        return NULL;
    image_t *im = (image_t *)p;
    if (im->released)
        luaL_error(L, "Cannot use object after it has been released.");
    return im;
}

lnds_quad_t *lnds_test_quad(lua_State *L, int idx)
{
    return (lnds_quad_t *)test_ud(L, idx, quad_mt);
}

static image_t *test_image(lua_State *L, int idx)
{
    return lnds_test_image(L, idx);
}

// newImage(filename [, settings])
static int l_newImage(lua_State *L)
{
    if (lua_type(L, 1) != LUA_TSTRING)
        return luaL_error(L, "love.graphics.newImage: only file names are supported on love-nds "
                             "(ImageData, FileData and CompressedImageData are not)");
    const char *path = lua_tostring(L, 1);
    if (lua_istable(L, 2))
    {
        lua_getfield(L, 2, "mipmaps");
        if (lua_toboolean(L, -1))
            lnds_warn_once(LNDS_WARN_MIPMAPS, "mipmaps are not supported on the DS (ignored)");
        lua_pop(L, 1);
    }

    image_t *im = (image_t *)lua_newuserdatauv(L, sizeof(image_t), 1);
    memset(im, 0, sizeof(*im));
    im->released = true;            // until the texture exists
    luaL_setmetatable(L, IMAGE_TNAME);
    lnds_gfx_default_filter(&im->filter_min, &im->filter_mag);
    load_texture(L, path, &im->tex, 0);
    im->released = false;
    live_images++;
    // Keep the path: setWrap re-creates the texture from the file.
    lua_pushvalue(L, 1);
    lua_setiuservalue(L, -2, 1);
    return 1;
}

static int m_gc(lua_State *L)
{
    image_t *im = (image_t *)luaL_checkudata(L, 1, IMAGE_TNAME);
    if (!im->released)
    {
        r3d_texture_destroy(&im->tex);
        im->released = true;
        live_images--;
    }
    return 0;
}

static int m_release(lua_State *L)
{
    image_t *im = (image_t *)luaL_checkudata(L, 1, IMAGE_TNAME);
    bool was = !im->released;
    m_gc(L);
    lua_pushboolean(L, was);
    return 1;
}

static int m_getWidth(lua_State *L)
{
    lua_pushinteger(L, check_image(L, 1)->tex.img_w);
    return 1;
}

static int m_getHeight(lua_State *L)
{
    lua_pushinteger(L, check_image(L, 1)->tex.img_h);
    return 1;
}

static int m_getDimensions(lua_State *L)
{
    image_t *im = check_image(L, 1);
    lua_pushinteger(L, im->tex.img_w);
    lua_pushinteger(L, im->tex.img_h);
    return 2;
}

static int m_one(lua_State *L)
{
    lua_pushinteger(L, 1);
    return 1;
}

static int m_false(lua_State *L)
{
    lua_pushboolean(L, 0);
    return 1;
}

// The DS samples textures with nearest filtering only. "linear" is kept as
// the reported value, with a one-time warning.
static int m_setFilter(lua_State *L)
{
    image_t *im = check_image(L, 1);
    im->filter_min = (uint8_t)luaL_checkoption(L, 2, NULL, filter_names);
    im->filter_mag = (uint8_t)luaL_checkoption(L, 3, filter_names[im->filter_min], filter_names);
    if (im->filter_min || im->filter_mag)
        lnds_warn_once(LNDS_WARN_LINEAR_FILTER,
                       "the DS samples textures with \"nearest\" filtering only");
    return 0;
}

static int m_getFilter(lua_State *L)
{
    image_t *im = check_image(L, 1);
    lua_pushstring(L, filter_names[im->filter_min]);
    lua_pushstring(L, filter_names[im->filter_mag]);
    lua_pushinteger(L, 1);
    return 3;
}

// setWrap(horiz [, vert]). Repeating needs an image that fills its power of
// two texture exactly; the texture is re-created with the hardware repeat /
// mirror flags.
static int m_setWrap(lua_State *L)
{
    image_t *im = check_image(L, 1);
    int ws = luaL_checkoption(L, 2, NULL, wrap_names);
    int wt = luaL_checkoption(L, 3, wrap_names[ws], wrap_names);
    if (ws == 3 || wt == 3)
        return luaL_error(L, "Image:setWrap: \"clampzero\" is not supported on love-nds");
    if ((ws && im->tex.img_w != im->tex.w) || (wt && im->tex.img_h != im->tex.h))
        return luaL_error(L, "Image:setWrap: repeating needs power-of-two image sizes on the DS "
                             "(this image is %dx%d)", im->tex.img_w, im->tex.img_h);
    if (ws == im->wrap_s && wt == im->wrap_t)
        return 0;
    unsigned flags = 0;
    if (ws) flags |= R3D_TEX_REPEAT_S;
    if (wt) flags |= R3D_TEX_REPEAT_T;
    if (ws == 2) flags |= R3D_TEX_MIRROR_S;
    if (wt == 2) flags |= R3D_TEX_MIRROR_T;

    lua_getiuservalue(L, 1, 1);
    const char *path = lua_tostring(L, -1);
    r3d_texture_t fresh;
    // Load first, then swap: the old texture stays valid if loading fails.
    load_texture(L, path, &fresh, flags);
    r3d_texture_destroy(&im->tex);
    im->tex = fresh;
    im->wrap_s = (uint8_t)ws;
    im->wrap_t = (uint8_t)wt;
    return 0;
}

static int m_getWrap(lua_State *L)
{
    image_t *im = check_image(L, 1);
    lua_pushstring(L, wrap_names[im->wrap_s]);
    lua_pushstring(L, wrap_names[im->wrap_t]);
    return 2;
}

static int m_getFormat(lua_State *L)
{
    check_image(L, 1);
    lua_pushliteral(L, "rgba8");
    return 1;
}

static int m_getTextureType(lua_State *L)
{
    check_image(L, 1);
    lua_pushliteral(L, "2d");
    return 1;
}

static int m_setMipmapFilter(lua_State *L)
{
    check_image(L, 1);
    if (!lua_isnoneornil(L, 2))
        lnds_warn_once(LNDS_WARN_MIPMAPS, "mipmaps are not supported on the DS (ignored)");
    return 0;
}

static int m_getMipmapFilter(lua_State *L)
{
    check_image(L, 1);
    return 0;
}

static const luaL_Reg image_methods[] = {
    { "__gc", m_gc },
    { "release", m_release },
    { "getWidth", m_getWidth },
    { "getHeight", m_getHeight },
    { "getDimensions", m_getDimensions },
    { "getPixelWidth", m_getWidth },
    { "getPixelHeight", m_getHeight },
    { "getPixelDimensions", m_getDimensions },
    { "getDPIScale", m_one },
    { "getMipmapCount", m_one },
    { "getLayerCount", m_one },
    { "getDepth", m_one },
    { "isCompressed", m_false },
    { "isReadable", m_false },
    { "isFormatLinear", m_false },
    { "setFilter", m_setFilter },
    { "getFilter", m_getFilter },
    { "setWrap", m_setWrap },
    { "getWrap", m_getWrap },
    { "getFormat", m_getFormat },
    { "getTextureType", m_getTextureType },
    { "setMipmapFilter", m_setMipmapFilter },
    { "getMipmapFilter", m_getMipmapFilter },
    { NULL, NULL }
};
static const char *const image_unsupported[] = {
    "replacePixels", "generateMipmaps", "getDepthSampleMode",
    "setDepthSampleMode", NULL
};
static const char *const image_parents[] = { "Texture", "Drawable", NULL };

// --- Quad -------------------------------------------------------------------------

static lnds_quad_t *check_quad(lua_State *L, int idx)
{
    return (lnds_quad_t *)luaL_checkudata(L, idx, QUAD_TNAME);
}

// newQuad(x, y, w, h, sw, sh) / newQuad(x, y, w, h, texture)
static int l_newQuad(lua_State *L)
{
    lnds_quad_t q;
    memset(&q, 0, sizeof(q));
    q.x = luaL_checknumber(L, 1);
    q.y = luaL_checknumber(L, 2);
    q.w = luaL_checknumber(L, 3);
    q.h = luaL_checknumber(L, 4);
    image_t *im = test_image(L, 5);
    if (im != NULL)
    {
        q.sw = im->tex.img_w;
        q.sh = im->tex.img_h;
    }
    else
    {
        q.sw = luaL_checknumber(L, 5);
        q.sh = luaL_checknumber(L, 6);
    }
    if (q.sw <= 0 || q.sh <= 0)
        return luaL_error(L, "love.graphics.newQuad: reference dimensions must be > 0");
    q.cache_iw = q.cache_ih = 0;
    lnds_quad_t *u = (lnds_quad_t *)lua_newuserdatauv(L, sizeof(lnds_quad_t), 0);
    *u = q;
    luaL_setmetatable(L, QUAD_TNAME);
    return 1;
}

static int q_getViewport(lua_State *L)
{
    lnds_quad_t *q = check_quad(L, 1);
    lua_pushnumber(L, q->x);
    lua_pushnumber(L, q->y);
    lua_pushnumber(L, q->w);
    lua_pushnumber(L, q->h);
    return 4;
}

static int q_setViewport(lua_State *L)
{
    lnds_quad_t *q = check_quad(L, 1);
    q->x = luaL_checknumber(L, 2);
    q->y = luaL_checknumber(L, 3);
    q->w = luaL_checknumber(L, 4);
    q->h = luaL_checknumber(L, 5);
    q->sw = luaL_optnumber(L, 6, q->sw);
    q->sh = luaL_optnumber(L, 7, q->sh);
    q->cache_iw = q->cache_ih = 0;
    return 0;
}

static int q_getTextureDimensions(lua_State *L)
{
    lnds_quad_t *q = check_quad(L, 1);
    lua_pushnumber(L, q->sw);
    lua_pushnumber(L, q->sh);
    return 2;
}

static int q_getLayer(lua_State *L)
{
    check_quad(L, 1);
    lua_pushinteger(L, 1);
    return 1;
}

static int q_setLayer(lua_State *L)
{
    check_quad(L, 1);
    if (luaL_checkinteger(L, 2) != 1)
        return luaL_error(L, "Quad:setLayer: array textures are not supported on love-nds");
    return 0;
}

static int q_release(lua_State *L)
{
    check_quad(L, 1);
    lua_pushboolean(L, 0);      // memory is owned by the garbage collector
    return 1;
}

static const luaL_Reg quad_methods[] = {
    { "getViewport", q_getViewport },
    { "setViewport", q_setViewport },
    { "getTextureDimensions", q_getTextureDimensions },
    { "getLayer", q_getLayer },
    { "setLayer", q_setLayer },
    { "release", q_release },
    { NULL, NULL }
};

// --- draw ---------------------------------------------------------------------------

// Texel coordinate (Lua number) -> t16, clamped to the hardware range.
static int16_t to_t16(lua_Number v)
{
    lua_Number t = v * 16;
    if (!(t == t))
        return 0;
    if (t > 32767) return 32767;
    if (t < -32768) return -32768;
    return (int16_t)(t < 0 ? t - (lua_Number)0.5 : t + (lua_Number)0.5);
}

void lnds_read_transform(lua_State *L, int xi, int ri, r3d_affine_t *m)
{
    // Every Lua API call costs tens of cycles on the ARM9, so arguments that
    // were not passed at all (index > top) are never asked for.
    int top = lua_gettop(L);
    if (xi <= top)
    {
        int t = lua_type(L, xi);
        if (t == LUA_TUSERDATA || t == LUA_TTABLE)
            luaL_error(L, "Transform objects are not supported on love-nds "
                          "(pass x, y, r, sx, sy, ox, oy, kx, ky)");
    }
    lnds_fix16 x = xi <= top ? lnds_optfix(L, xi, 0) : 0;
    lnds_fix16 y = xi + 1 <= top ? lnds_optfix(L, xi + 1, 0) : 0;
    if (ri > top)
    {
        // Position only: no rotation, scale, origin or shear to read.
        m->a = LNDS_FIX16_ONE; m->b = 0;
        m->c = 0;              m->d = LNDS_FIX16_ONE;
        m->tx = x;             m->ty = y;
        return;
    }
    int angle = lua_isnil(L, ri) ? 0 : lnds_angle_from_radians(luaL_checknumber(L, ri));
    lnds_fix16 sx = ri + 1 <= top ? lnds_optfix(L, ri + 1, LNDS_FIX16_ONE) : LNDS_FIX16_ONE;
    lnds_fix16 sy = ri + 2 <= top ? lnds_optfix(L, ri + 2, sx) : sx;
    lnds_fix16 ox = ri + 3 <= top ? lnds_optfix(L, ri + 3, 0) : 0;
    lnds_fix16 oy = ri + 4 <= top ? lnds_optfix(L, ri + 4, 0) : 0;
    lnds_fix16 kx = ri + 5 <= top ? lnds_optfix(L, ri + 5, 0) : 0;
    lnds_fix16 ky = ri + 6 <= top ? lnds_optfix(L, ri + 6, 0) : 0;
    r3d_affine_set(m, x, y, angle, sx, sy, ox, oy, kx, ky);
}

// Read x, y, r, sx, sy, ox, oy, kx, ky from `idx` into a local transform.
void lnds_read_draw_transform(lua_State *L, int idx, r3d_affine_t *m)
{
    lnds_read_transform(L, idx, idx + 2, m);
}

void lnds_quad_prepare(lnds_quad_t *quad, const lnds_image_t *im)
{
    if (quad->cache_iw == im->tex.img_w && quad->cache_ih == im->tex.img_h)
        return;
    // Once per quad and image size (not per draw): soft-float work.
    lua_Number kx = (lua_Number)im->tex.img_w / quad->sw;
    lua_Number ky = (lua_Number)im->tex.img_h / quad->sh;
    quad->fw = lnds_tofix(quad->w);
    quad->fh = lnds_tofix(quad->h);
    quad->u0 = to_t16(quad->x * kx);
    quad->v0 = to_t16(quad->y * ky);
    quad->u1 = to_t16((quad->x + quad->w) * kx);
    quad->v1 = to_t16((quad->y + quad->h) * ky);
    quad->cache_iw = im->tex.img_w;
    quad->cache_ih = im->tex.img_h;
}

// draw(drawable, [quad,] x, y, r, sx, sy, ox, oy, kx, ky)
static int l_draw(lua_State *L)
{
    image_t *im = test_image(L, 1);
    if (im == NULL)
    {
        // Drawables implemented in Lua (Text, in the prelude) or in C
        // (SpriteBatch) provide __lnds_draw(self, x, y, r, sx, sy, ox, oy, kx, ky).
        if (luaL_getmetafield(L, 1, "__lnds_draw") != LUA_TNIL)
        {
            lua_insert(L, 1);
            lua_call(L, lua_gettop(L) - 1, 0);
            return 0;
        }
        const char *t = luaL_typename(L, 1);
        if (luaL_getmetafield(L, 1, "__name") == LUA_TSTRING)
            t = lua_tostring(L, -1);
        return luaL_error(L, "love.graphics.draw: cannot draw a %s on love-nds "
                             "(Images are supported)", t);
    }
    if (r3d_cv_on && im->tex.name == cv_target_name())
        return luaL_error(L, "Cannot render a Canvas to itself");
    r3d_tquad_t q;
    lnds_quad_t *quad = lnds_test_quad(L, 2);
    int a = 2;
    q.x = q.y = 0;
    if (quad != NULL)
    {
        lnds_quad_prepare(quad, im);
        q.w = quad->fw;
        q.h = quad->fh;
        q.u0 = quad->u0;
        q.v0 = quad->v0;
        q.u1 = quad->u1;
        q.v1 = quad->v1;
        a = 3;
    }
    else
    {
        q.w = (lnds_fix16)im->tex.img_w * LNDS_FIX16_ONE;
        q.h = (lnds_fix16)im->tex.img_h * LNDS_FIX16_ONE;
        q.u0 = q.v0 = 0;
        q.u1 = (int16_t)(im->tex.img_w * 16);
        q.v1 = (int16_t)(im->tex.img_h * 16);
    }
    r3d_affine_t m;
    lnds_read_draw_transform(L, a, &m);
    lnds_gfx_mark_draw();
    r3d_draw_tquads(&im->tex, &q, 1, &m);
    return 0;
}

void lnds_image_register(lua_State *L)
{
    live_images = 0;
    lnds_new_class(L, IMAGE_TNAME, image_methods, image_parents);
    image_mt = lua_topointer(L, -1);
    lnds_register_unsupported(L, "Image:", image_unsupported);
    lua_pop(L, 1);
    lnds_new_class(L, QUAD_TNAME, quad_methods, NULL);
    quad_mt = lua_topointer(L, -1);
    lua_pop(L, 1);

    static const luaL_Reg fns[] = {
        { "newImage", l_newImage },
        { "newQuad", l_newQuad },
        { "draw", l_draw },
        { NULL, NULL }
    };
    luaL_setfuncs(L, fns, 0);
}
