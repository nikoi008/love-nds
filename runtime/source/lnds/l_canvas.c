// SPDX-License-Identifier: Zlib
//
// love-nds: love.graphics Canvas.
//
// A Canvas is a bitmap in RAM (RGB555 plus one bit of alpha) that the CPU
// draws into (gfx/cv.arm.c, driven through the renderer's usual calls, so
// every love.graphics function works on it) and that the 3D engine draws as a
// texture. The bitmap is copied to texture VRAM at the end of every frame in
// which it changed (gfx/cv_vram.h), so a canvas drawn to during a frame shows
// that frame's content when it is drawn later in the same frame.
//
// Limits: size up to 1024x1024 but all canvases together have to fit 128 KB
// of texture memory (a 256x192 canvas is 96 KB); one bit of alpha;
// no multisampling, no formats, no multiple render targets. Canvases and
// dual-screen mode both need VRAM banks C and D, so they exclude each other.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/fixconv.h"
#include "core/plat.h"
#include "gfx/cv.h"
#include "gfx/cv_vram.h"
#include "gfx/r3d.h"
#include "lnds/lgfx.h"

#define CANVAS_TNAME    "Canvas"
#define MAX_CANVASES    (CV_MAX_TEX - CV_NAME_BASE)
#define MAX_SIZE        1024

// Host test build only: the bitmap sits between two guard areas that are
// checked when the canvas is freed, so a rasteriser that writes outside its
// canvas is noticed.
#ifdef LNDS_HOST
#define GUARD_BYTES     4096
#else
#define GUARD_BYTES     0
#endif

typedef struct canvas
{
    lnds_image_t img;               // first: a Canvas is drawn like an Image
    cv_target_t t;
    int index;                      // 0..MAX_CANVASES-1, texture name CV_NAME_BASE + index
    int vram_off;                   // -1: none
    unsigned vram_bytes;
    int bank_y0[2], bank_y1[2];     // rows out of date in VRAM bank C (0) and D (1)
    struct canvas *next;            // live canvases
    bool live;
} canvas_t;

const void *lnds_canvas_mt;
static bool full_upload;            // debugging: copy every canvas completely, every frame

static canvas_t *canvases;          // list of live canvases
static canvas_t *by_index[MAX_CANVASES];
static int ncanvases;
static canvas_t *target;            // the canvas being drawn to, NULL: the screen
static int target_ref = LUA_NOREF;  // keeps it alive while it is the target

int lnds_canvas_count(void)
{
    return ncanvases;
}

bool lnds_canvas_active(void)
{
    return target != NULL;
}

// --- helpers -----------------------------------------------------------------------

static canvas_t *check_canvas(lua_State *L, int idx)
{
    canvas_t *c = (canvas_t *)luaL_checkudata(L, idx, CANVAS_TNAME);
    if (!c->live)
        luaL_error(L, "Cannot use object after it has been released.");
    return c;
}

static int pow2_at_least(int n)
{
    int p = 8;
    while (p < n)
        p <<= 1;
    return p;
}

static int to255(lua_Number v)
{
#if defined(LUA_FLOAT_TYPE) && LUA_FLOAT_TYPE == LUA_FLOAT_FLOAT
    return lnds_f32_to_u8(v);
#else
    if (!(v == v) || v <= 0)
        return 0;
    if (v >= 1)
        return 255;
    return (int)(v * 255 + (lua_Number)0.5);
#endif
}

static void unlink_canvas(canvas_t *c)
{
    for (canvas_t **p = &canvases; *p != NULL; p = &(*p)->next)
    {
        if (*p == c)
        {
            *p = c->next;
            break;
        }
    }
}

// Free everything a canvas holds. Safe on a half-built one.
static void canvas_free(canvas_t *c)
{
    if (c->live)
    {
        if (target == c)
        {
            r3d_set_target(NULL, 0);
            target = NULL;
        }
        unlink_canvas(c);
        cv_tex_remove(c->img.tex.name);
        cv_vram_unregister(c->img.tex.name);
        by_index[c->index] = NULL;
        ncanvases--;
        c->live = false;
    }
    if (c->vram_off >= 0)
    {
        cv_vram_free(c->vram_off, c->vram_bytes);
        c->vram_off = -1;
    }
    if (c->t.px != NULL)
    {
#ifdef LNDS_HOST
        uint8_t *base = (uint8_t *)c->t.px - GUARD_BYTES;
        size_t bytes = (size_t)c->img.tex.w * (size_t)c->img.tex.h * 2u;
        for (size_t i = 0; i < GUARD_BYTES; i++)
        {
            if (base[i] != 0xA5 || base[GUARD_BYTES + bytes + i] != 0xA5)
            {
                fprintf(stderr, "[host] canvas %d: the rasteriser wrote outside the bitmap!\n", c->index);
                break;
            }
        }
        free(base);
#else
        free(c->t.px);
#endif
    }
    c->t.px = NULL;
    c->img.released = true;
}

// --- creation ----------------------------------------------------------------------

static canvas_t *create_canvas(lua_State *L, int w, int h);

// newCanvas([width, height [, settings]])
static int l_newCanvas(lua_State *L)
{
    if (lnds_plat_dual_active())
        return luaL_error(L, "love.graphics.newCanvas: canvases are not available in dual-screen "
                             "mode (both use VRAM banks C and D)");
    int w = lua_isnoneornil(L, 1) ? R3D_SCREEN_W : lnds_checkint_clamped(L, 1);
    int h = lua_isnoneornil(L, 2) ? R3D_SCREEN_H : lnds_checkint_clamped(L, 2);
    if (w < 1 || h < 1 || w > MAX_SIZE || h > MAX_SIZE)
        return luaL_error(L, "Invalid canvas size: %d x %d (love-nds: 1 to %d)", w, h, MAX_SIZE);
    if (lua_gettop(L) >= 1 && lua_istable(L, lua_gettop(L)))
    {
        // settings: format, msaa, dpiscale, readable: nothing to choose on the DS.
        lua_getfield(L, lua_gettop(L), "msaa");
        if (lua_isnumber(L, -1) && lua_tointeger(L, -1) > 1)
            lnds_warn_once(LNDS_WARN_CANVAS_MSAA, "canvas multisampling is not supported (ignored)");
        lua_pop(L, 1);
    }
    create_canvas(L, w, h);
    return 1;
}

// Pushes a new w x h canvas (raises a Lua error if it cannot be made).
static canvas_t *create_canvas(lua_State *L, int w, int h)
{
    if (lnds_plat_dual_active())
        luaL_error(L, "canvases are not available in dual-screen mode (both use VRAM banks C and D)");
    int index = 0;
    while (index < MAX_CANVASES && by_index[index] != NULL)
        index++;
    if (index == MAX_CANVASES)
        luaL_error(L, "Too many canvases (love-nds: %d at a time)", MAX_CANVASES);

    int tex_w = pow2_at_least((int)w), tex_h = pow2_at_least((int)h);
    unsigned vbytes = (unsigned)tex_w * (unsigned)h * 2u;

    canvas_t *c = (canvas_t *)lua_newuserdatauv(L, sizeof(canvas_t), 0);
    memset(c, 0, sizeof(*c));
    c->vram_off = -1;
    c->img.released = true;             // until it is built
    luaL_setmetatable(L, CANVAS_TNAME);

    c->vram_off = cv_vram_alloc(vbytes);
    if (c->vram_off < 0)
    {
        luaL_error(L, "Out of canvas memory: a %dx%d canvas needs %d KB of the %d KB texture "
                      "slot canvases share (%d KB in use)", (int)w, (int)h, (int)((vbytes + 1023) / 1024),
                   (int)(CV_VRAM_SIZE / 1024), (int)(cv_vram_used() / 1024));
    }
    c->vram_bytes = vbytes;
    size_t bytes = (size_t)tex_w * (size_t)tex_h * 2u;
    uint8_t *mem = (uint8_t *)calloc(1, bytes + 2 * GUARD_BYTES);   // all zero: transparent black
    if (mem == NULL)
    {
        canvas_free(c);
        luaL_error(L, "Out of memory for a %dx%d canvas", (int)w, (int)h);
    }
#ifdef LNDS_HOST
    memset(mem, 0xA5, GUARD_BYTES);
    memset(mem + GUARD_BYTES + bytes, 0xA5, GUARD_BYTES);
#endif
    c->t.px = (uint16_t *)(mem + GUARD_BYTES);

    c->index = index;
    int name = CV_NAME_BASE + index;
    c->t.w = (int)w;
    c->t.h = (int)h;
    c->t.stride = tex_w;
    c->t.dirty_y0 = (int)h;
    c->t.dirty_y1 = -1;
    for (int b = 0; b < 2; b++)
    {
        c->bank_y0[b] = 0;              // everything has to be uploaded to both banks
        c->bank_y1[b] = (int)h - 1;
    }

    r3d_texture_t *tx = &c->img.tex;
    tx->name = name;
    tx->w = (uint16_t)tex_w;
    tx->h = (uint16_t)tex_h;
    tx->img_w = (uint16_t)w;
    tx->img_h = (uint16_t)h;
    tx->fmt = R3D_FMT_DIRECT;
    tx->translucent = false;
    tx->flags = 0;
    tx->bytes = 0;
    lnds_gfx_default_filter(&c->img.filter_min, &c->img.filter_mag);

    cv_tex_alias(name, tex_w, tex_h, c->t.px);
    cv_vram_register(name, tex_w, tex_h, c->vram_off, c->t.px);

    c->next = canvases;
    canvases = c;
    by_index[index] = c;
    ncanvases++;
    c->live = true;
    c->img.released = false;
    return c;
}

cv_target_t *lnds_canvas_new(lua_State *L, int w, int h)
{
    return &create_canvas(L, w, h)->t;
}

static int m_gc(lua_State *L)
{
    canvas_free((canvas_t *)luaL_checkudata(L, 1, CANVAS_TNAME));
    return 0;
}

static int m_release(lua_State *L)
{
    canvas_t *c = (canvas_t *)luaL_checkudata(L, 1, CANVAS_TNAME);
    bool was = c->live;
    canvas_free(c);
    lua_pushboolean(L, was);
    return 1;
}

// --- render target -----------------------------------------------------------------

static void set_target(lua_State *L, canvas_t *c, int obj_idx)
{
    if (c == target)
        return;
    luaL_unref(L, LUA_REGISTRYINDEX, target_ref);
    target_ref = LUA_NOREF;
    target = c;
    if (c != NULL)
    {
        lua_pushvalue(L, obj_idx);
        target_ref = luaL_ref(L, LUA_REGISTRYINDEX);
        r3d_set_target(&c->t, c->img.tex.name);
    }
    else
    {
        r3d_set_target(NULL, 0);
    }
}

// setCanvas() / setCanvas(canvas) / setCanvas({canvas, ...})
static int l_setCanvas(lua_State *L)
{
    if (lua_isnoneornil(L, 1))
    {
        set_target(L, NULL, 0);
        return 0;
    }
    int idx = 1;
    if (lua_istable(L, 1))
    {
        if (lua_rawlen(L, 1) > 1)
            return luaL_error(L, "love.graphics.setCanvas: multiple render targets are not supported on love-nds");
        lua_rawgeti(L, 1, 1);
        if (lua_isnil(L, -1))
        {
            set_target(L, NULL, 0);
            return 0;
        }
        idx = lua_gettop(L);
    }
    canvas_t *c = check_canvas(L, idx);
    set_target(L, c, idx);
    return 0;
}

// love.graphics._canvasFullUpload(on): debugging aid, copies whole canvases
// to texture memory every frame instead of only the changed rows.
static int l_fullUpload(lua_State *L)
{
    full_upload = lua_toboolean(L, 1);
    return 0;
}

static int l_getCanvas(lua_State *L)
{
    if (target == NULL || target_ref == LUA_NOREF)
        lua_pushnil(L);
    else
        lua_rawgeti(L, LUA_REGISTRYINDEX, target_ref);
    return 1;
}

// canvas:renderTo(function, ...): draw into the canvas inside the function,
// then go back to the previous target (also when the function raises an error).
static int m_renderTo(lua_State *L)
{
    canvas_t *c = check_canvas(L, 1);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    int nargs = lua_gettop(L) - 2;

    // Remember the previous target as an object on the stack.
    if (target != NULL && target_ref != LUA_NOREF)
        lua_rawgeti(L, LUA_REGISTRYINDEX, target_ref);
    else
        lua_pushnil(L);
    int prev = lua_gettop(L);

    set_target(L, c, 1);
    lua_pushvalue(L, 2);
    for (int i = 0; i < nargs; i++)
        lua_pushvalue(L, 3 + i);
    int rc = lua_pcall(L, nargs, 0, 0);

    if (lua_isnil(L, prev))
        set_target(L, NULL, 0);
    else
        set_target(L, (canvas_t *)lua_touserdata(L, prev), prev);
    if (rc != LUA_OK)
        return lua_error(L);                // the error message is on top
    return 0;
}

// --- drawing hooks for love.graphics ---------------------------------------------------

// clear() while a canvas is the target: transparent black unless a colour is
// given (alpha 0.5 or more is opaque). Respects the scissor.
void lnds_canvas_clear(const lua_Number c[4])
{
    if (target == NULL)
        return;
    uint16_t rgb = (uint16_t)((to255(c[0]) >> 3) | ((to255(c[1]) >> 3) << 5) | ((to255(c[2]) >> 3) << 10));
    cv_clear(to255(c[3]) >= 128 ? (uint16_t)(rgb | 0x8000) : (uint16_t)0);
}

// End of the frame: a canvas left as the target goes back to the screen.
void lnds_canvas_end_frame(lua_State *L)
{
    if (target == NULL)
        return;
    lnds_warn_once(LNDS_WARN_CANVAS_ACTIVE, "a canvas was still the render target at the end of "
                                            "the frame: back to the screen");
    set_target(L, NULL, 0);
}

// love.graphics.reset(): back to the screen, quietly.
void lnds_canvas_unset(lua_State *L)
{
    if (target != NULL)
        set_target(L, NULL, 0);
}

static void merge_rows(canvas_t *c, int bank, int y0, int y1)
{
    if (c->bank_y1[bank] < c->bank_y0[bank])
    {
        c->bank_y0[bank] = y0;
        c->bank_y1[bank] = y1;
        return;
    }
    if (y0 < c->bank_y0[bank])
        c->bank_y0[bank] = y0;
    if (y1 > c->bank_y1[bank])
        c->bank_y1[bank] = y1;
}

// Copy what changed to the texture memory the next frame will read. A canvas
// that changed is out of date in both banks; each bank is brought up to date
// when it is the back bank.
void lnds_canvas_flush(void)
{
    int back = cv_vram_back();
    for (canvas_t *c = canvases; c != NULL; c = c->next)
    {
        int h = c->img.tex.img_h;
        if (full_upload)
        {
            c->t.dirty_y0 = 0;
            c->t.dirty_y1 = h - 1;
        }
        if (c->t.dirty_y1 >= c->t.dirty_y0)
        {
            merge_rows(c, 0, c->t.dirty_y0, c->t.dirty_y1);
            merge_rows(c, 1, c->t.dirty_y0, c->t.dirty_y1);
            c->t.dirty_y0 = h;
            c->t.dirty_y1 = -1;
        }
        if (c->bank_y1[back] >= c->bank_y0[back])
        {
            cv_vram_upload(c->vram_off, c->t.px, c->t.stride, c->bank_y0[back], c->bank_y1[back]);
            c->bank_y0[back] = h;
            c->bank_y1[back] = -1;
        }
    }
}

// --- methods -----------------------------------------------------------------------

static int m_getWidth(lua_State *L)
{
    lua_pushinteger(L, check_canvas(L, 1)->img.tex.img_w);
    return 1;
}

static int m_getHeight(lua_State *L)
{
    lua_pushinteger(L, check_canvas(L, 1)->img.tex.img_h);
    return 1;
}

static int m_getDimensions(lua_State *L)
{
    canvas_t *c = check_canvas(L, 1);
    lua_pushinteger(L, c->img.tex.img_w);
    lua_pushinteger(L, c->img.tex.img_h);
    return 2;
}

static int m_one(lua_State *L)
{
    check_canvas(L, 1);
    lua_pushinteger(L, 1);
    return 1;
}

static int m_zero(lua_State *L)
{
    check_canvas(L, 1);
    lua_pushinteger(L, 0);
    return 1;
}

static int m_true(lua_State *L)
{
    check_canvas(L, 1);
    lua_pushboolean(L, 1);
    return 1;
}

static int m_false(lua_State *L)
{
    check_canvas(L, 1);
    lua_pushboolean(L, 0);
    return 1;
}

static int m_getFormat(lua_State *L)
{
    check_canvas(L, 1);
    lua_pushliteral(L, "normal");
    return 1;
}

static int m_getTextureType(lua_State *L)
{
    check_canvas(L, 1);
    lua_pushliteral(L, "2d");
    return 1;
}

static int m_getMipmapMode(lua_State *L)
{
    check_canvas(L, 1);
    lua_pushliteral(L, "none");
    return 1;
}

static const char *const filter_names[] = { "nearest", "linear", NULL };

static int m_setFilter(lua_State *L)
{
    canvas_t *c = check_canvas(L, 1);
    c->img.filter_min = (uint8_t)luaL_checkoption(L, 2, NULL, filter_names);
    c->img.filter_mag = (uint8_t)luaL_checkoption(L, 3, filter_names[c->img.filter_min], filter_names);
    if (c->img.filter_min || c->img.filter_mag)
        lnds_warn_once(LNDS_WARN_LINEAR_FILTER, "the DS samples textures with \"nearest\" filtering only");
    return 0;
}

static int m_getFilter(lua_State *L)
{
    canvas_t *c = check_canvas(L, 1);
    lua_pushstring(L, filter_names[c->img.filter_min]);
    lua_pushstring(L, filter_names[c->img.filter_mag]);
    lua_pushinteger(L, 1);
    return 3;
}

static int m_setWrap(lua_State *L)
{
    check_canvas(L, 1);
    static const char *const wraps[] = { "clamp", "repeat", "mirroredrepeat", "clampzero", NULL };
    int ws = luaL_checkoption(L, 2, NULL, wraps);
    int wt = luaL_checkoption(L, 3, wraps[ws], wraps);
    if (ws != 0 || wt != 0)
        return luaL_error(L, "Canvas:setWrap: canvases only clamp on love-nds");
    return 0;
}

static int m_getWrap(lua_State *L)
{
    check_canvas(L, 1);
    lua_pushliteral(L, "clamp");
    lua_pushliteral(L, "clamp");
    return 2;
}

// getPixel(x, y) -> r, g, b, a (0..1). Not in LÖVE (there it is ImageData's):
// the canvas is the only place the pixels exist on the DS. The colour has 5
// bits per channel and the alpha is 0 or 1.
static int m_getPixel(lua_State *L)
{
    canvas_t *c = check_canvas(L, 1);
    int x = lnds_checkint_clamped(L, 2), y = lnds_checkint_clamped(L, 3);
    if (x < 0 || y < 0 || x >= c->t.w || y >= c->t.h)
        return luaL_error(L, "Attempt to get out-of-range pixel!");
    uint16_t v = c->t.px[(size_t)y * (size_t)c->t.stride + (size_t)x];
    lua_pushnumber(L, (lua_Number)(v & 31) / 31);
    lua_pushnumber(L, (lua_Number)((v >> 5) & 31) / 31);
    lua_pushnumber(L, (lua_Number)((v >> 10) & 31) / 31);
    lua_pushnumber(L, (v & 0x8000) ? 1 : 0);
    return 4;
}

static int m_nothing(lua_State *L)
{
    check_canvas(L, 1);
    return 0;
}

static const luaL_Reg canvas_methods[] = {
    { "__gc", m_gc },
    { "release", m_release },
    { "renderTo", m_renderTo },
    { "getPixel", m_getPixel },
    { "getWidth", m_getWidth },
    { "getHeight", m_getHeight },
    { "getDimensions", m_getDimensions },
    { "getPixelWidth", m_getWidth },
    { "getPixelHeight", m_getHeight },
    { "getPixelDimensions", m_getDimensions },
    { "getDPIScale", m_one },
    { "getMSAA", m_zero },
    { "getMipmapCount", m_one },
    { "getLayerCount", m_one },
    { "getDepth", m_one },
    { "isReadable", m_true },
    { "isCompressed", m_false },
    { "isFormatLinear", m_false },
    { "getFormat", m_getFormat },
    { "getTextureType", m_getTextureType },
    { "getMipmapMode", m_getMipmapMode },
    { "setFilter", m_setFilter },
    { "getFilter", m_getFilter },
    { "setWrap", m_setWrap },
    { "getWrap", m_getWrap },
    { "setMipmapFilter", m_nothing },
    { "getMipmapFilter", m_nothing },
    { NULL, NULL }
};
static const char *const canvas_unsupported[] = {
    "newImageData", "generateMipmaps", "getDepthSampleMode", "setDepthSampleMode", NULL
};
static const char *const canvas_parents[] = { "Texture", "Drawable", NULL };

void lnds_canvas_register(lua_State *L)
{
    // A new Lua state: nothing from the previous run is left.
    canvases = NULL;
    memset(by_index, 0, sizeof(by_index));
    ncanvases = 0;
    target = NULL;
    target_ref = LUA_NOREF;

    lnds_new_class(L, CANVAS_TNAME, canvas_methods, canvas_parents);
    lnds_canvas_mt = lua_topointer(L, -1);
    lnds_register_unsupported(L, "Canvas:", canvas_unsupported);
    lua_pop(L, 1);

    static const luaL_Reg fns[] = {
        { "newCanvas", l_newCanvas },
        { "setCanvas", l_setCanvas },
        { "getCanvas", l_getCanvas },
        { "_canvasFullUpload", l_fullUpload },
        { NULL, NULL }
    };
    luaL_setfuncs(L, fns, 0);
}
