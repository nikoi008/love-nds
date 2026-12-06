// SPDX-License-Identifier: Zlib
//
// love-nds: love.keyboard, love.mouse and love.touch.
//
// Keys: DS buttons mapped to LÖVE key names (input/inp.c). Scancodes use the
// same names. Mouse = the stylus on the bottom screen, button 1 only; touch
// = the stylus as a single touch with a light userdata id.

#include <string.h>

#include "input/inp.h"
#include "lnds/lbind.h"

// --- love.keyboard ---------------------------------------------------------

// isDown(key, ...): any of the keys. Invalid key names raise an error, as
// in LÖVE ("Invalid key constant").
static int l_isDown(lua_State *L)
{
    int n = lua_gettop(L);
    luaL_checkstring(L, 1);
    bool down = false;
    for (int i = 1; i <= n; i++)
    {
        const char *k = luaL_checkstring(L, i);
        if (!lnds_inp_is_love_key(k))
            return luaL_error(L, "Invalid key constant: %s", k);
        down = down || lnds_inp_key_down(k);
    }
    lua_pushboolean(L, down);
    return 1;
}

static int l_isScancodeDown(lua_State *L)
{
    int n = lua_gettop(L);
    luaL_checkstring(L, 1);
    bool down = false;
    for (int i = 1; i <= n; i++)
        down = down || lnds_inp_key_down(luaL_checkstring(L, i));
    lua_pushboolean(L, down);
    return 1;
}

static int l_identity(lua_State *L)
{
    luaL_checkstring(L, 1);
    lua_settop(L, 1);
    return 1;
}

static int l_setKeyRepeat(lua_State *L)
{
    lnds_inp_set_key_repeat(lua_toboolean(L, 1));
    return 0;
}

static int l_hasKeyRepeat(lua_State *L)
{
    lua_pushboolean(L, lnds_inp_get_key_repeat());
    return 1;
}

// There is no keyboard to type on: text input never produces textinput
// events. The flag is kept so hasTextInput() reports what was set.
static bool text_input;

static int l_setTextInput(lua_State *L)
{
    text_input = lua_toboolean(L, 1);
    return 0;
}

static int l_hasTextInput(lua_State *L)
{
    lua_pushboolean(L, text_input);
    return 1;
}

static int l_false(lua_State *L)
{
    lua_pushboolean(L, 0);
    return 1;
}

static const luaL_Reg keyboard_fns[] = {
    { "isDown", l_isDown },
    { "isScancodeDown", l_isScancodeDown },
    { "getKeyFromScancode", l_identity },
    { "getScancodeFromKey", l_identity },
    { "setKeyRepeat", l_setKeyRepeat },
    { "hasKeyRepeat", l_hasKeyRepeat },
    { "setTextInput", l_setTextInput },
    { "hasTextInput", l_hasTextInput },
    { "hasScreenKeyboard", l_false },
    { "isModifierActive", l_false },
    { NULL, NULL }
};

// --- love.mouse ------------------------------------------------------------

static bool mouse_visible = true;

static int l_mouse_getPosition(lua_State *L)
{
    int x, y;
    lnds_event_mouse(&x, &y);
    lua_pushinteger(L, x);
    lua_pushinteger(L, y);
    return 2;
}

static int l_mouse_getX(lua_State *L)
{
    int x;
    lnds_event_mouse(&x, NULL);
    lua_pushinteger(L, x);
    return 1;
}

static int l_mouse_getY(lua_State *L)
{
    int y;
    lnds_event_mouse(NULL, &y);
    lua_pushinteger(L, y);
    return 1;
}

// The reported position changes until the stylus touches the screen again.
static int l_mouse_setPosition(lua_State *L)
{
    lnds_event_set_mouse((int)luaL_checknumber(L, 1), (int)luaL_checknumber(L, 2));
    return 0;
}

static int l_mouse_setX(lua_State *L)
{
    int y;
    lnds_event_mouse(NULL, &y);
    lnds_event_set_mouse((int)luaL_checknumber(L, 1), y);
    return 0;
}

static int l_mouse_setY(lua_State *L)
{
    int x;
    lnds_event_mouse(&x, NULL);
    lnds_event_set_mouse(x, (int)luaL_checknumber(L, 1));
    return 0;
}

static int l_mouse_isDown(lua_State *L)
{
    int n = lua_gettop(L);
    luaL_checkinteger(L, 1);
    bool down = lnds_event_mouse(NULL, NULL);
    bool r = false;
    for (int i = 1; i <= n; i++)
        r = r || (luaL_checkinteger(L, i) == 1 && down);
    lua_pushboolean(L, r);
    return 1;
}

static int l_mouse_setVisible(lua_State *L)
{
    mouse_visible = lua_toboolean(L, 1);
    return 0;
}

static int l_mouse_isVisible(lua_State *L)
{
    lua_pushboolean(L, mouse_visible);
    return 1;
}

static int l_mouse_setGrabbed(lua_State *L)
{
    (void)L;
    return 0;                   // the stylus cannot leave the screen
}

static int l_mouse_setRelativeMode(lua_State *L)
{
    if (lua_toboolean(L, 1))
        return luaL_error(L, "love.mouse.setRelativeMode(true) is not supported on love-nds: the stylus reports absolute positions");
    return 0;
}

static const luaL_Reg mouse_fns[] = {
    { "getPosition", l_mouse_getPosition },
    { "getX", l_mouse_getX },
    { "getY", l_mouse_getY },
    { "setPosition", l_mouse_setPosition },
    { "setX", l_mouse_setX },
    { "setY", l_mouse_setY },
    { "isDown", l_mouse_isDown },
    { "setVisible", l_mouse_setVisible },
    { "isVisible", l_mouse_isVisible },
    { "setGrabbed", l_mouse_setGrabbed },
    { "isGrabbed", l_false },
    { "setRelativeMode", l_mouse_setRelativeMode },
    { "getRelativeMode", l_false },
    { "isCursorSupported", l_false },
    { NULL, NULL }
};
static const char *const mouse_unsupported[] = {
    "newCursor", "setCursor", "getCursor", "getSystemCursor", NULL
};

// --- love.touch ------------------------------------------------------------

static int l_getTouches(lua_State *L)
{
    bool down = lnds_inp_touch(NULL, NULL);
    lua_createtable(L, down ? 1 : 0, 0);
    if (down)
    {
        lua_pushlightuserdata(L, lnds_event_stylus_id());
        lua_rawseti(L, -2, 1);
    }
    return 1;
}

static void check_touch(lua_State *L)
{
    if (lua_touserdata(L, 1) != lnds_event_stylus_id() ||
        !lnds_inp_touch(NULL, NULL))
        luaL_error(L, "Invalid active touch ID: %p", lua_touserdata(L, 1));
}

static int l_touch_getPosition(lua_State *L)
{
    check_touch(L);
    int x, y;
    lnds_inp_touch(&x, &y);
    lua_pushinteger(L, x);
    lua_pushinteger(L, y);
    return 2;
}

static int l_touch_getPressure(lua_State *L)
{
    check_touch(L);
    lua_pushinteger(L, 1);
    return 1;
}

static const luaL_Reg touch_fns[] = {
    { "getTouches", l_getTouches },
    { "getPosition", l_touch_getPosition },
    { "getPressure", l_touch_getPressure },
    { NULL, NULL }
};

void lnds_open_keyboard(lua_State *L)
{
    text_input = false;
    lnds_register(L, "keyboard", keyboard_fns, NULL);
}

void lnds_open_mouse(lua_State *L)
{
    mouse_visible = true;
    lnds_register(L, "mouse", mouse_fns, mouse_unsupported);
}

void lnds_open_touch(lua_State *L)
{
    lnds_register(L, "touch", touch_fns, NULL);
}
