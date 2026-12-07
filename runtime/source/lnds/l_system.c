// SPDX-License-Identifier: Zlib
//
// love-nds: love.system, love.window and love.nds (DS extensions).

#include <stdio.h>
#include <string.h>

#include "core/lheap.h"
#include "core/plat.h"
#include "gfx/r3d.h"
#include "input/inp.h"
#include "lnds/lbind.h"
#include "lnds/lgfx.h"

// --- love.system -----------------------------------------------------------

static int l_getOS(lua_State *L)
{
    lua_pushliteral(L, "NDS");
    return 1;
}

static int l_getProcessorCount(lua_State *L)
{
    lua_pushinteger(L, 1);      // the ARM7 is not available to Lua
    return 1;
}

static int l_getPowerInfo(lua_State *L)
{
    int percent;
    const char *state = lnds_plat_power(&percent);
    lua_pushstring(L, state);
    if (percent < 0)
        lua_pushnil(L);
    else
        lua_pushinteger(L, percent);
    lua_pushnil(L);             // seconds left: unknown
    return 3;
}

// The clipboard is local to the running game.
static int clip_ref = LUA_NOREF;

static int l_setClipboardText(lua_State *L)
{
    luaL_checkstring(L, 1);
    lua_settop(L, 1);
    luaL_unref(L, LUA_REGISTRYINDEX, clip_ref);
    clip_ref = luaL_ref(L, LUA_REGISTRYINDEX);
    return 0;
}

static int l_getClipboardText(lua_State *L)
{
    if (clip_ref == LUA_NOREF)
        lua_pushliteral(L, "");
    else
        lua_rawgeti(L, LUA_REGISTRYINDEX, clip_ref);
    return 1;
}

static int l_openURL(lua_State *L)
{
    luaL_checkstring(L, 1);
    lua_pushboolean(L, 0);      // LÖVE's result when no URL handler exists
    return 1;
}

static int l_vibrate(lua_State *L)
{
    (void)L;
    return 0;                   // no vibration motor (as on desktops)
}

static int l_false(lua_State *L)
{
    lua_pushboolean(L, 0);
    return 1;
}

static int l_true(lua_State *L)
{
    lua_pushboolean(L, 1);
    return 1;
}

static int l_nothing(lua_State *L)
{
    (void)L;
    return 0;
}

static const luaL_Reg system_fns[] = {
    { "getOS", l_getOS },
    { "getProcessorCount", l_getProcessorCount },
    { "getPowerInfo", l_getPowerInfo },
    { "setClipboardText", l_setClipboardText },
    { "getClipboardText", l_getClipboardText },
    { "openURL", l_openURL },
    { "vibrate", l_vibrate },
    { "hasBackgroundMusic", l_false },
    { NULL, NULL }
};

// --- love.window -------------------------------------------------------------

static int title_ref = LUA_NOREF;
static int vsync = 1;           // 1 = 60 Hz, 2 = 30 Hz (frame pacing)

static void push_flags(lua_State *L)
{
    lua_createtable(L, 0, 12);
    lua_pushboolean(L, 1); lua_setfield(L, -2, "fullscreen");
    lua_pushliteral(L, "exclusive"); lua_setfield(L, -2, "fullscreentype");
    lua_pushinteger(L, vsync); lua_setfield(L, -2, "vsync");
    lua_pushinteger(L, 0); lua_setfield(L, -2, "msaa");
    lua_pushinteger(L, 0); lua_setfield(L, -2, "stencil");
    lua_pushinteger(L, 16); lua_setfield(L, -2, "depth");
    lua_pushboolean(L, 0); lua_setfield(L, -2, "resizable");
    lua_pushboolean(L, 1); lua_setfield(L, -2, "borderless");
    lua_pushboolean(L, 1); lua_setfield(L, -2, "centered");
    lua_pushinteger(L, 1); lua_setfield(L, -2, "display");
    lua_pushboolean(L, 0); lua_setfield(L, -2, "highdpi");
    lua_pushinteger(L, 60); lua_setfield(L, -2, "refreshrate");
    lua_pushinteger(L, 0); lua_setfield(L, -2, "x");
    lua_pushinteger(L, 0); lua_setfield(L, -2, "y");
}

static int l_getMode(lua_State *L)
{
    lua_pushinteger(L, R3D_SCREEN_W);
    lua_pushinteger(L, R3D_SCREEN_H);
    push_flags(L);
    return 3;
}

static void apply_vsync_flag(lua_State *L, int idx)
{
    if (lua_istable(L, idx))
    {
        lua_getfield(L, idx, "vsync");
        if (lua_isnumber(L, -1))
            vsync = lua_tointeger(L, -1) >= 2 ? 2 : 1;
        else if (lua_isboolean(L, -1))
            vsync = 1;
        lua_pop(L, 1);
    }
}

// The screen is 256x192; any other size is an error (it cannot be honoured).
static int l_setMode(lua_State *L)
{
    lua_Integer w = luaL_checkinteger(L, 1), h = luaL_checkinteger(L, 2);
    if ((w != R3D_SCREEN_W || h != R3D_SCREEN_H) && !(w == 0 && h == 0))
        return luaL_error(L, "love.window.setMode(%d, %d): the Nintendo DS screen is %dx%d",
                          (int)w, (int)h, R3D_SCREEN_W, R3D_SCREEN_H);
    apply_vsync_flag(L, 3);
    lua_pushboolean(L, 1);
    return 1;
}

static int l_setTitle(lua_State *L)
{
    luaL_checkstring(L, 1);
    lua_settop(L, 1);
    luaL_unref(L, LUA_REGISTRYINDEX, title_ref);
    title_ref = luaL_ref(L, LUA_REGISTRYINDEX);
    return 0;
}

static int l_getTitle(lua_State *L)
{
    if (title_ref == LUA_NOREF)
        lua_pushliteral(L, "");
    else
        lua_rawgeti(L, LUA_REGISTRYINDEX, title_ref);
    return 1;
}

static int l_setVSync(lua_State *L)
{
    lua_Integer v = luaL_checkinteger(L, 1);
    vsync = v >= 2 ? 2 : 1;
    return 0;
}

static int l_getVSync(lua_State *L)
{
    lua_pushinteger(L, vsync);
    return 1;
}

static int l_getDimensions(lua_State *L)
{
    lua_pushinteger(L, R3D_SCREEN_W);
    lua_pushinteger(L, R3D_SCREEN_H);
    return 2;
}

static int l_getSafeArea(lua_State *L)
{
    lua_pushinteger(L, 0);
    lua_pushinteger(L, 0);
    lua_pushinteger(L, R3D_SCREEN_W);
    lua_pushinteger(L, R3D_SCREEN_H);
    return 4;
}

static int l_getPosition(lua_State *L)
{
    lua_pushinteger(L, 0);
    lua_pushinteger(L, 0);
    lua_pushinteger(L, 1);
    return 3;
}

static int l_getFullscreen(lua_State *L)
{
    lua_pushboolean(L, 1);
    lua_pushliteral(L, "exclusive");
    return 2;
}

static int l_one(lua_State *L)
{
    lua_pushinteger(L, 1);
    return 1;
}

static int l_identity(lua_State *L)
{
    lua_settop(L, 2);
    return lua_isnil(L, 2) ? 1 : 2;
}

static int l_getDisplayOrientation(lua_State *L)
{
    lua_pushliteral(L, "landscape");
    return 1;
}

static int l_getDisplayName(lua_State *L)
{
    lua_pushliteral(L, "Nintendo DS");
    return 1;
}

static int l_getFullscreenModes(lua_State *L)
{
    lua_createtable(L, 1, 0);
    lua_createtable(L, 0, 2);
    lua_pushinteger(L, R3D_SCREEN_W);
    lua_setfield(L, -2, "width");
    lua_pushinteger(L, R3D_SCREEN_H);
    lua_setfield(L, -2, "height");
    lua_rawseti(L, -2, 1);
    return 1;
}

static int l_hasFocus(lua_State *L)
{
    lua_pushboolean(L, !lnds_inp_lid_closed());
    return 1;
}

static const luaL_Reg window_fns[] = {
    { "getMode", l_getMode },
    { "setMode", l_setMode },
    { "updateMode", l_setMode },
    { "setTitle", l_setTitle },
    { "getTitle", l_getTitle },
    { "setVSync", l_setVSync },
    { "getVSync", l_getVSync },
    { "getDesktopDimensions", l_getDimensions },
    { "getSafeArea", l_getSafeArea },
    { "getPosition", l_getPosition },
    { "setPosition", l_nothing },
    { "getFullscreen", l_getFullscreen },
    { "setFullscreen", l_true },
    { "getFullscreenModes", l_getFullscreenModes },
    { "getDisplayCount", l_one },
    { "getDisplayName", l_getDisplayName },
    { "getDisplayOrientation", l_getDisplayOrientation },
    { "getDPIScale", l_one },
    { "getNativeDPIScale", l_one },
    { "toPixels", l_identity },
    { "fromPixels", l_identity },
    { "isOpen", l_true },
    { "isVisible", l_true },
    { "hasFocus", l_hasFocus },
    { "hasMouseFocus", l_true },
    { "isMinimized", l_false },
    { "isMaximized", l_false },
    { "minimize", l_nothing },
    { "maximize", l_nothing },
    { "restore", l_nothing },
    { "requestAttention", l_nothing },
    { "setIcon", l_false },
    { "isDisplaySleepEnabled", l_false },
    { "setDisplaySleepEnabled", l_nothing },
    { NULL, NULL }
};
static const char *const window_unsupported[] = {
    "showMessageBox", "close", "getIcon", NULL
};

// --- love.nds (DS-specific extension) ----------------------------------------

static bool main_bottom;

// Lua heap: used, peak, cap (bytes)
static int l_getMemory(lua_State *L)
{
    const lnds_lheap_stats_t *s = lnds_lheap_stats();
    lua_pushinteger(L, (lua_Integer)s->used);
    lua_pushinteger(L, (lua_Integer)s->peak);
    lua_pushinteger(L, (lua_Integer)s->cap);
    return 3;
}

// Microseconds spent in the last frame's update + draw.
static int l_getCPU(lua_State *L)
{
    lua_pushinteger(L, (lua_Integer)lnds_timer_work_us());
    return 1;
}

static int l_frameStart(lua_State *L)
{
    (void)L;
    lnds_timer_frame_start();
    return 0;
}

static int l_frameEnd(lua_State *L)
{
    (void)L;
    lnds_timer_frame_end();
    return 0;
}

// Set when dual-screen mode was switched off: the main screen is chosen
// again once the next frame is on screen.
static bool screen_pending;

// Wait for the next frame: one vblank at vsync 1, two at vsync 2. In
// dual-screen mode the argument says which scene (0 top, 1 bottom) the frame
// that just ended was. The screens are flipped and the capture started in
// the vblank that actually shows that frame, which is not always the next
// one (see lnds_plat_wait_frame_shown).
static int l_waitVBlank(lua_State *L)
{
    int scene = (int)luaL_optinteger(L, 1, 0);
    bool sync = lnds_plat_dual_active() || screen_pending;
    for (int i = 0; i < vsync; i++)
    {
        if (i == 0 && sync)
        {
            lnds_plat_wait_frame_shown(r3d_get_stats()->polys == 0);
            lnds_plat_dual_flip(scene);
            if (screen_pending && !lnds_plat_dual_active())
                lnds_plat_set_main_screen(main_bottom);
            screen_pending = false;
        }
        else
        {
            lnds_plat_wait_vblank();
        }
    }
    return 0;
}

// setDualScreen(on): see core/plat.h. Off (the default) leaves the bottom
// screen as the text console; on makes love.run draw love.draw() on the top
// screen and love.draw_screen_1() on the bottom one, alternating frames.
static int l_setDualScreen(lua_State *L)
{
    bool want = lua_toboolean(L, 1);
    if (want && lnds_canvas_count() > 0)
        return luaL_error(L, "love.nds.setDualScreen: not while canvases exist (both use VRAM banks C and D)");
    bool was = lnds_plat_dual_active();
    bool now = lnds_plat_dual_enable(want);
    if (was && !now)
        screen_pending = true;      // back to the chosen screen with the next frame
    if (want && !now)
        return luaL_error(L, "love.nds.setDualScreen: not available on this platform");
    return 0;
}

static int l_isDualScreen(lua_State *L)
{
    lua_pushboolean(L, lnds_plat_dual_active());
    return 1;
}

// Write text to the bottom-screen console (raw stdout, ANSI escapes work).
static int l_console(lua_State *L)
{
    size_t len;
    const char *s = luaL_checklstring(L, 1, &len);
    lnds_plat_console(s, len);
    return 0;
}

// isDown("a", "start", ...): physical buttons, independent of the key map.
static int l_isDown(lua_State *L)
{
    int n = lua_gettop(L);
    luaL_checkstring(L, 1);
    uint32_t mask = 0;
    for (int i = 1; i <= n; i++)
    {
        const char *b = luaL_checkstring(L, i);
        uint32_t m = lnds_inp_button_mask(b);
        if (m == 0)
            return luaL_error(L, "love.nds.isDown: unknown button '%s' (a b x y l r start select up down left right touch lid)", b);
        mask |= m;
    }
    lua_pushboolean(L, (lnds_inp_held() & mask) != 0);
    return 1;
}

// map(button, key): remap a DS button to a LÖVE key ("" unmaps it).
static int l_map(lua_State *L)
{
    const char *b = luaL_checkstring(L, 1);
    const char *k = luaL_checkstring(L, 2);
    if (!lnds_inp_map(b, k))
        return luaL_error(L, "love.nds.map: invalid button '%s' or key '%s'", b, k);
    return 0;
}

static int l_getKey(lua_State *L)
{
    const char *k = lnds_inp_mapped_key(luaL_checkstring(L, 1));
    if (k == NULL)
        lua_pushnil(L);
    else
        lua_pushstring(L, k);
    return 1;
}

static int l_isDSi(lua_State *L)
{
    lua_pushboolean(L, lnds_plat_is_dsi());
    return 1;
}

// setSleepOnLid(false) keeps the game running with the lid closed.
static int l_setSleepOnLid(lua_State *L)
{
    lnds_plat_set_sleep_enabled(lua_toboolean(L, 1));
    return 0;
}

// setMainScreen("top" | "bottom"): which LCD shows love.graphics. "bottom"
// puts the game on the touch screen (mouse/touch coordinates then match
// what is drawn) and the console on top.
static int l_setMainScreen(lua_State *L)
{
    static const char *const screens[] = { "top", "bottom", NULL };
    main_bottom = luaL_checkoption(L, 1, NULL, screens) == 1;
    if (!lnds_plat_dual_active() && !screen_pending)   // else chosen with the next frame
        lnds_plat_set_main_screen(main_bottom);
    return 0;
}

static int l_getMainScreen(lua_State *L)
{
    lua_pushstring(L, main_bottom ? "bottom" : "top");
    return 1;
}

static const luaL_Reg nds_fns[] = {
    { "getMemory", l_getMemory },
    { "audioStats", lnds_l_audioStats },
    { "getMicLevel", lnds_l_getMicLevel },
    { "getCPU", l_getCPU },
    { "console", l_console },
    { "isDown", l_isDown },
    { "map", l_map },
    { "getKey", l_getKey },
    { "isDSi", l_isDSi },
    { "setSleepOnLid", l_setSleepOnLid },
    { "setDualScreen", l_setDualScreen },
    { "isDualScreen", l_isDualScreen },
    { "setMainScreen", l_setMainScreen },
    { "getMainScreen", l_getMainScreen },
    { "_frameStart", l_frameStart },
    { "_frameEnd", l_frameEnd },
    { "_waitVBlank", l_waitVBlank },
    { NULL, NULL }
};

void lnds_open_system(lua_State *L)
{
    clip_ref = LUA_NOREF;
    lnds_register(L, "system", system_fns, NULL);
}

void lnds_open_window(lua_State *L)
{
    title_ref = LUA_NOREF;
    vsync = 1;
    lnds_register(L, "window", window_fns, window_unsupported);
}

void lnds_open_nds(lua_State *L)
{
    main_bottom = false;
    screen_pending = false;
    lnds_plat_set_main_screen(false);
    lnds_register(L, "nds", nds_fns, NULL);
    lua_getfield(L, -1, "nds");
    lnds_profile_register(L);
    lnds_camera_register(L);
    lua_pop(L, 1);
}

int lnds_get_vsync(void)
{
    return vsync;
}
