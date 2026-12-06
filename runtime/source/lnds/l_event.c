// SPDX-License-Identifier: Zlib
//
// love-nds: love.event.
//
// One FIFO for everything: input events produced by pump() and events added
// with love.event.push(). Values live in a fixed ring of slots inside a Lua
// table held in the registry (64 events x 7 values), so queueing an event
// never allocates. C-side event names are static strings; pushing them to
// Lua hits the short-string cache.
//
// pump() turns the stylus into both touch* and mouse* events (button 1,
// istouch = true), as LÖVE does on touch screens. A closed lid is reported
// as focus(false) and an opened one as focus(true) whenever pump() sees the
// change. With sleep enabled (the default), libnds puts the DS to sleep by
// itself when the lid closes, so the game may not get to see it closed.

#include <string.h>

#include "core/plat.h"
#include "input/inp.h"
#include "lnds/lbind.h"

#define EV_MAX      64
#define EV_SLOTS    7           // name + up to 6 arguments

static int ring_ref = LUA_NOREF;
static unsigned ev_head, ev_tail;       // head = next read, tail = next write
static uint8_t ev_nvals[EV_MAX];
static unsigned ev_lost;

static bool mouse_down;
static int mouse_x, mouse_y;
static bool lid_was_closed;

// The stylus' touch id: a light userdata, like LÖVE's touch ids.
#define STYLUS_ID   ((void *)1)

// Move the top `n` stack values (name first) into the ring.
static void ev_store(lua_State *L, int n)
{
    int first = lua_gettop(L) - n + 1;
    if (ev_tail - ev_head >= EV_MAX)
    {
        ev_lost++;
        lua_settop(L, first - 1);
        return;
    }
    unsigned slot = ev_tail++ % EV_MAX;
    ev_nvals[slot] = (uint8_t)n;
    lua_rawgeti(L, LUA_REGISTRYINDEX, ring_ref);
    int ring = lua_gettop(L);
    for (int i = 0; i < EV_SLOTS; i++)
    {
        if (i < n)
            lua_pushvalue(L, first + i);
        else
            lua_pushnil(L);
        lua_rawseti(L, ring, (lua_Integer)(slot * EV_SLOTS + (unsigned)i + 1));
    }
    lua_settop(L, first - 1);
}

static void push_key_event(lua_State *L, const lnds_key_event_t *e)
{
    lua_pushstring(L, e->pressed ? "keypressed" : "keyreleased");
    lua_pushstring(L, e->key);          // key
    lua_pushstring(L, e->key);          // scancode (same names on the DS)
    if (e->pressed)
    {
        lua_pushboolean(L, e->repeat);
        ev_store(L, 4);
    }
    else
    {
        ev_store(L, 3);
    }
}

static void push_touch_event(lua_State *L, const char *name, int x, int y,
                             int dx, int dy)
{
    lua_pushstring(L, name);
    lua_pushlightuserdata(L, STYLUS_ID);
    lua_pushinteger(L, x);
    lua_pushinteger(L, y);
    lua_pushinteger(L, dx);
    lua_pushinteger(L, dy);
    lua_pushinteger(L, 1);              // pressure
    ev_store(L, 7);
}

static void push_mouse_button(lua_State *L, const char *name, int x, int y)
{
    lua_pushstring(L, name);
    lua_pushinteger(L, x);
    lua_pushinteger(L, y);
    lua_pushinteger(L, 1);              // button
    lua_pushboolean(L, 1);              // istouch
    lua_pushinteger(L, 1);              // presses
    ev_store(L, 6);
}

static void push_focus(lua_State *L, bool focus)
{
    lua_pushstring(L, "focus");
    lua_pushboolean(L, focus);
    ev_store(L, 2);
}

static int l_pump(lua_State *L)
{
    lnds_inp_scan();

    const lnds_key_event_t *ke;
    int nk = lnds_inp_key_events(&ke);
    for (int i = 0; i < nk; i++)
        push_key_event(L, &ke[i]);

    int x, y;
    bool down = lnds_inp_touch(&x, &y);
    if (down && !mouse_down)
    {
        push_touch_event(L, "touchpressed", x, y, 0, 0);
        push_mouse_button(L, "mousepressed", x, y);
    }
    else if (down && (x != mouse_x || y != mouse_y))
    {
        push_touch_event(L, "touchmoved", x, y, x - mouse_x, y - mouse_y);
        lua_pushstring(L, "mousemoved");
        lua_pushinteger(L, x);
        lua_pushinteger(L, y);
        lua_pushinteger(L, x - mouse_x);
        lua_pushinteger(L, y - mouse_y);
        lua_pushboolean(L, 1);
        ev_store(L, 6);
    }
    else if (!down && mouse_down)
    {
        // The release position is the last touched point.
        push_touch_event(L, "touchreleased", mouse_x, mouse_y, 0, 0);
        push_mouse_button(L, "mousereleased", mouse_x, mouse_y);
    }
    if (down)
    {
        mouse_x = x;
        mouse_y = y;
    }
    mouse_down = down;

    bool lid = lnds_inp_lid_closed();
    if (lid != lid_was_closed)
    {
        push_focus(L, !lid);
        lid_was_closed = lid;
    }
    return 0;
}

// Iterator body: name, args... or nothing when the queue is empty.
static int l_poll_next(lua_State *L)
{
    if (ev_head == ev_tail)
        return 0;
    unsigned slot = ev_head++ % EV_MAX;
    int n = ev_nvals[slot];
    lua_rawgeti(L, LUA_REGISTRYINDEX, ring_ref);
    int ring = lua_gettop(L);
    for (int i = 0; i < n; i++)
    {
        lua_Integer k = (lua_Integer)(slot * EV_SLOTS + (unsigned)i + 1);
        lua_rawgeti(L, ring, k);
        // Drop the ring's reference so pushed tables can be collected.
        lua_pushnil(L);
        lua_rawseti(L, ring, k);
    }
    lua_remove(L, ring);
    return n;
}

static int l_poll(lua_State *L)
{
    lua_pushcfunction(L, l_poll_next);
    return 1;
}

// love.event.push(name, a, b, c, d, e, f)
static int l_push(lua_State *L)
{
    luaL_checkstring(L, 1);
    int n = lua_gettop(L);
    if (n > EV_SLOTS)
        return luaL_error(L, "love.event.push: at most 6 arguments");
    unsigned before = ev_lost;
    ev_store(L, n);
    lua_pushboolean(L, ev_lost == before);
    return 1;
}

// love.event.quit([exitstatus | "restart"])
static int l_quit(lua_State *L)
{
    lua_settop(L, 1);
    if (lua_isnil(L, 1))
    {
        lua_pop(L, 1);
        lua_pushinteger(L, 0);
    }
    lua_pushstring(L, "quit");
    lua_insert(L, 1);
    ev_store(L, 2);
    return 0;
}

static int l_clear(lua_State *L)
{
    while (l_poll_next(L) > 0)
        lua_settop(L, 0);
    return 0;
}

// love.event.wait: the DS has nothing else to do, so wait for vblanks
// until an event arrives.
static int l_wait(lua_State *L)
{
    while (ev_head == ev_tail)
    {
        lnds_plat_wait_vblank();
        l_pump(L);
    }
    return l_poll_next(L);
}

static const luaL_Reg event_fns[] = {
    { "pump", l_pump },
    { "poll", l_poll },
    { "push", l_push },
    { "quit", l_quit },
    { "clear", l_clear },
    { "wait", l_wait },
    { NULL, NULL }
};

bool lnds_event_mouse(int *x, int *y)
{
    if (x) *x = mouse_x;
    if (y) *y = mouse_y;
    return mouse_down;
}

void lnds_event_set_mouse(int x, int y)
{
    mouse_x = x;
    mouse_y = y;
}

void *lnds_event_stylus_id(void)
{
    return STYLUS_ID;
}

void lnds_open_event(lua_State *L)
{
    ev_head = ev_tail = 0;
    ev_lost = 0;
    mouse_down = false;
    mouse_x = mouse_y = 0;
    lid_was_closed = false;
    lnds_plat_set_sleep_enabled(true);

    lua_createtable(L, EV_MAX * EV_SLOTS, 0);
    ring_ref = luaL_ref(L, LUA_REGISTRYINDEX);

    lnds_register(L, "event", event_fns, NULL);
}
