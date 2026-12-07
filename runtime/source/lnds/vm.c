// SPDX-License-Identifier: Zlib
//
// love-nds: Lua VM host implementation.

#include <stdio.h>
#include <string.h>

#include "boot_bin.h"           // prelude/boot.bin, embedded by bin2c

#include "audio/audio.h"
#include "core/lheap.h"
#include "core/log.h"
#include "core/plat.h"
#include "fs/fs.h"
#include "lnds/lbind.h"
#include "lnds/lgfx.h"
#include "lnds/vm.h"

static lua_State *L;

// The game's inline C modules (lnds/inlinec.h). Only defined when lovends
// built this runtime with a game's --[[C blocks; otherwise this weak
// reference is NULL.
extern void lnds_open_cmods(lua_State *Ls) __attribute__((weak));
static int frame_ref = LUA_NOREF;

// love.errorhandler support: the loop function it returned (registry ref),
// and whether that loop is already running (errors then go to the built-in
// error screen).
static int eh_loop_ref = LUA_NOREF;
static bool in_eh, eh_running;

// Error text is copied out of the Lua state so it survives lua_close().
static char err_buf[1536];

static void set_error(const char *msg)
{
    snprintf(err_buf, sizeof(err_buf), "%s", msg ? msg : "(error object is not a string)");
}

// Call love.errorhandler (or love.errhand) with the message, as LÖVE does,
// while the failing stack is still there (so debug.traceback inside it
// shows the error). A function it returns becomes the new main loop.
static void call_user_errorhandler(lua_State *Ls, int msg_idx)
{
    if (in_eh || eh_running)
        return;
    lua_getglobal(Ls, "love");
    if (!lua_istable(Ls, -1))
    {
        lua_pop(Ls, 1);
        return;
    }
    lua_getfield(Ls, -1, "errorhandler");
    if (!lua_isfunction(Ls, -1))
    {
        lua_pop(Ls, 1);
        lua_getfield(Ls, -1, "errhand");
    }
    lua_remove(Ls, -2);
    if (!lua_isfunction(Ls, -1))
    {
        lua_pop(Ls, 1);
        return;
    }
    lua_pushvalue(Ls, msg_idx);
    in_eh = true;
    int rc = lua_pcall(Ls, 1, 1, 0);
    in_eh = false;
    if (rc == LUA_OK && lua_isfunction(Ls, -1))
    {
        luaL_unref(Ls, LUA_REGISTRYINDEX, eh_loop_ref);
        eh_loop_ref = luaL_ref(Ls, LUA_REGISTRYINDEX);
        return;
    }
    if (rc != LUA_OK)
        lnds_log_both("Error in love.errorhandler: %s\n", lua_tostring(Ls, -1));
    lua_pop(Ls, 1);
}

// Message handler: append a traceback, like LÖVE's default error handler.
static int msgh(lua_State *Ls)
{
    const char *msg = lua_tostring(Ls, 1);
    if (msg == NULL)
    {
        if (luaL_callmeta(Ls, 1, "__tostring") && lua_type(Ls, -1) == LUA_TSTRING)
        {
            call_user_errorhandler(Ls, lua_gettop(Ls));
            return 1;
        }
        msg = lua_pushfstring(Ls, "(error object is a %s value)", luaL_typename(Ls, 1));
    }
    else
    {
        lua_pushvalue(Ls, 1);
    }
    call_user_errorhandler(Ls, lua_gettop(Ls));
    luaL_traceback(Ls, Ls, msg, 1);
    return 1;
}

// Call the function at the top of the stack (with nargs below it) under
// msgh. On failure stores the message and returns false.
static bool pcall(int nargs, int nres)
{
    int base = lua_gettop(L) - nargs;
    lua_pushcfunction(L, msgh);
    lua_insert(L, base);
    int rc = lua_pcall(L, nargs, nres, base);
    lua_remove(L, base);
    if (rc != LUA_OK)
    {
        if (rc == LUA_ERRMEM)
            set_error("out of memory (Lua heap cap reached, see love.nds.getMemory)");
        else if (eh_running)
        {
            snprintf(err_buf, sizeof(err_buf), "Error in love.errorhandler:\n%s",
                     lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
        }
        else
            set_error(lua_tostring(L, -1));
        lua_pop(L, 1);
        return false;
    }
    return true;
}

static void open_love(void)
{
    lua_newtable(L);
    lnds_open_filesystem(L);
    lnds_open_graphics(L);
    lnds_open_keyboard(L);
    lnds_open_mouse(L);
    lnds_open_touch(L);
    lnds_open_event(L);
    lnds_open_timer(L);
    lnds_open_math(L);
    lnds_open_system(L);
    lnds_open_window(L);
    lnds_open_sound(L);
    lnds_open_audio(L);
    lnds_open_nds(L);

    // love._version*: the LÖVE version whose API this runtime follows.
    lua_pushliteral(L, "11.5");
    lua_setfield(L, -2, "_version");
    lua_pushinteger(L, 11);
    lua_setfield(L, -2, "_version_major");
    lua_pushinteger(L, 5);
    lua_setfield(L, -2, "_version_minor");
    lua_pushinteger(L, 0);
    lua_setfield(L, -2, "_version_revision");
    lua_pushliteral(L, "Mysterious Mysteries");
    lua_setfield(L, -2, "_version_codename");
    lua_pushliteral(L, "NDS");
    lua_setfield(L, -2, "_os");

    lua_setglobal(L, "love");

    lua_createtable(L, 0, 0);   // arg = {}
    lua_setglobal(L, "arg");
}

// Run love.filesystem.load(name) and call the chunk.
static bool run_file(const char *name)
{
    lua_getglobal(L, "love");
    lua_getfield(L, -1, "filesystem");
    lua_getfield(L, -1, "load");
    lua_remove(L, -2);
    lua_remove(L, -2);
    lua_pushstring(L, name);
    if (!pcall(1, 2))
        return false;
    if (lua_isnil(L, -2))
    {
        set_error(lua_tostring(L, -1));
        lua_pop(L, 2);
        return false;
    }
    lua_pop(L, 1);
    return pcall(0, 0);
}

lnds_vm_status_t lnds_vm_boot(void)
{
    err_buf[0] = '\0';

    // lovends build --dsi-only writes this marker (docs/getting-started.md).
    lnds_fs_info_t dsi_info;
    if (!lnds_plat_is_dsi() && lnds_fs_info(".lovends/dsi-only", &dsi_info))
    {
        set_error("This game needs DSi mode.\n\n"
                  "It uses the DSi's extra memory, so it does not run on a DS "
                  "or from a DS-mode flashcart (R4 and similar). Start it on a "
                  "DSi or 3DS from the SD card, for example with TWiLight "
                  "Menu++ with DSi mode on.");
        return LNDS_VM_ERROR;
    }
    lnds_lheap_reset();
    L = lua_newstate(lnds_lheap_alloc, NULL);
    if (L == NULL)
    {
        set_error("cannot create Lua state (out of memory)");
        return LNDS_VM_ERROR;
    }

    // Incremental GC with small steps to spread the work across frames.
    lua_gc(L, LUA_GCINC, 150, 200, 0);

    luaL_openlibs(L);
    open_love();
    if (lnds_open_cmods != NULL)
        lnds_open_cmods(L);

    if (luaL_loadbufferx(L, (const char *)boot_bin, boot_bin_size, "=boot", "t") != LUA_OK)
    {
        set_error(lua_tostring(L, -1));
        return LNDS_VM_ERROR;
    }
    if (!pcall(0, 0))
        return LNDS_VM_ERROR;

    lnds_fs_info_t info;
    if (!lnds_fs_info("main.lua", &info) || info.type != LNDS_FS_FILE)
    {
        set_error("No game: main.lua was not found.\n\n"
                  "Package a game directory with lovends (tools/lovends), "
                  "or build the runtime with GAME=<dir>.");
        return LNDS_VM_ERROR;
    }
    if (!run_file("main.lua"))
        return LNDS_VM_ERROR;

    // frame = love.run()
    lua_getglobal(L, "love");
    lua_getfield(L, -1, "run");
    lua_remove(L, -2);
    if (!lua_isfunction(L, -1))
    {
        set_error("love.run is not a function");
        return LNDS_VM_ERROR;
    }
    if (!pcall(0, 1))
        return LNDS_VM_ERROR;
    if (!lua_isfunction(L, -1))
    {
        set_error("love.run must return the main loop function (LÖVE 11 style)");
        return LNDS_VM_ERROR;
    }
    frame_ref = luaL_ref(L, LUA_REGISTRYINDEX);
    return LNDS_VM_RUNNING;
}

lnds_vm_status_t lnds_vm_frame(void)
{
    lua_rawgeti(L, LUA_REGISTRYINDEX, frame_ref);
    if (!pcall(0, 1))
        return LNDS_VM_ERROR;
    lnds_vm_status_t st = LNDS_VM_RUNNING;
    if (!lua_isnil(L, -1))
    {
        const char *s = lua_tostring(L, -1);
        st = (s != NULL && strcmp(s, "restart") == 0) ? LNDS_VM_RESTART : LNDS_VM_QUIT;
    }
    lua_pop(L, 1);
    return st;
}

const char *lnds_vm_error(void)
{
    return err_buf;
}

bool lnds_vm_errorhandler_loop(void)
{
    if (L == NULL || eh_loop_ref == LUA_NOREF || eh_running)
        return false;
    luaL_unref(L, LUA_REGISTRYINDEX, frame_ref);
    frame_ref = eh_loop_ref;
    eh_loop_ref = LUA_NOREF;
    eh_running = true;
    return true;
}

lua_State *lnds_vm_state(void)
{
    return L;
}

void lnds_vm_close(void)
{
    lnds_camera_shutdown();         // no camera DMA into the canvas lua_close frees
    if (L != NULL)
        lua_close(L);               // collects the Sources: their voices stop
    L = NULL;
    lnds_audio_shutdown();          // silence the ARM7 and free what it may still read
    frame_ref = LUA_NOREF;
    eh_loop_ref = LUA_NOREF;
    in_eh = eh_running = false;
}
