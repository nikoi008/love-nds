// SPDX-License-Identifier: Zlib
//
// love-nds: love.nds.camera, the DSi cameras (a love-nds extension: LÖVE
// has no camera API).
//
//   camera.isAvailable()              -> true in DSi mode
//   camera.open([which])              -> Canvas, or nil + message ("inner" | "outer", default "outer")
//   camera.select(which)              -> bool: switch cameras while open
//   camera.start(), camera.stop()     -> start / stop updating the canvas
//   camera.isOpen(), camera.isRunning(), camera.getCamera()
//   camera.getCanvas()                -> the canvas (nil when closed)
//   camera.getFrameCount()            -> frames received since open
//   camera.close()                    -> power the camera off (the canvas stays usable)
//
// open() makes one 256 x 192 Canvas (96 KB of the 128 KB texture slot that
// canvases share). While the camera runs, every new frame is copied into it,
// so love.graphics.draw(canvas) shows the live picture. stop() freezes the
// last frame: the canvas then belongs to the game, which can draw on it with
// love.graphics.setCanvas like on any other canvas.

#include <stdlib.h>
#include <string.h>

#include "core/cam.h"
#include "lnds/lgfx.h"

static struct
{
    bool open, running;
    int which;
    int canvas_ref;             // registry reference keeping the canvas alive
    cv_target_t *target;        // its bitmap
    uint16_t *frame;            // DMA buffer, LNDS_CAM_W * LNDS_CAM_H
    bool frame_pending;         // a transfer into `frame` is in progress
    uint32_t frames;
} cam = { .canvas_ref = LUA_NOREF };

static const char *const which_names[] = { "inner", "outer", NULL };

static void stop_transfer(void)
{
    if (cam.frame_pending)
    {
        lnds_cam_hw_abort();
        cam.frame_pending = false;
    }
}

static void free_frame(void)
{
    stop_transfer();
    free(cam.frame);
    cam.frame = NULL;
}

// Copy a finished frame into the canvas: opaque (bit 15) whatever the camera
// delivered, and mark the rows for upload.
static void deliver(void)
{
    cv_target_t *t = cam.target;
    const uint32_t *src = (const uint32_t *)(const void *)cam.frame;
    for (int y = 0; y < LNDS_CAM_H; y++)
    {
        uint32_t *dst = (uint32_t *)(void *)(t->px + (size_t)y * (size_t)t->stride);
        for (int x = 0; x < LNDS_CAM_W / 2; x++)
            dst[x] = src[x] | 0x80008000u;
        src += LNDS_CAM_W / 2;
    }
    if (t->dirty_y0 > 0)
        t->dirty_y0 = 0;
    if (t->dirty_y1 < LNDS_CAM_H - 1)
        t->dirty_y1 = LNDS_CAM_H - 1;
    cam.frames++;
}

void lnds_camera_update(void)
{
    if (!cam.open || !cam.running)
        return;
    if (cam.target->px == NULL)
    {
        // The game released the canvas (Canvas:release): nothing to fill.
        stop_transfer();
        cam.running = false;
        return;
    }
    if (cam.frame_pending && lnds_cam_hw_done())
    {
        cam.frame_pending = false;
        deliver();
    }
    if (!cam.frame_pending)
        cam.frame_pending = lnds_cam_hw_start(cam.frame);
}

static void close_camera(lua_State *L)
{
    free_frame();
    if (cam.open)
        lnds_cam_hw_close();
    cam.open = cam.running = false;
    cam.target = NULL;
    if (cam.canvas_ref != LUA_NOREF && L != NULL)
        luaL_unref(L, LUA_REGISTRYINDEX, cam.canvas_ref);
    cam.canvas_ref = LUA_NOREF;
}

void lnds_camera_shutdown(void)
{
    // Before lua_close: no DMA may write into memory that is about to go.
    free_frame();
    if (cam.open)
        lnds_cam_hw_close();
    cam.open = cam.running = false;
    cam.target = NULL;
    cam.canvas_ref = LUA_NOREF;         // the registry goes with the lua_State
}

// --- Lua -------------------------------------------------------------------------------

static int c_isAvailable(lua_State *L)
{
    lua_pushboolean(L, lnds_cam_hw_available());
    return 1;
}

static int c_open(lua_State *L)
{
    int which = luaL_checkoption(L, 1, "outer", which_names);
    if (!lnds_cam_hw_available())
    {
        lua_pushnil(L);
        lua_pushliteral(L, "the cameras need DSi mode (build the game with --dsi-only)");
        return 2;
    }
    if (cam.open)
        close_camera(L);
    cv_target_t *t = lnds_canvas_new(L, LNDS_CAM_W, LNDS_CAM_H);   // raises an error if no VRAM
    cam.frame = (uint16_t *)aligned_alloc(32, LNDS_CAM_W * LNDS_CAM_H * 2);
    if (cam.frame == NULL)
    {
        lua_pop(L, 1);
        lua_pushnil(L);
        lua_pushliteral(L, "out of memory for the camera frame buffer (96 KB)");
        return 2;
    }
    cam.target = t;
    if (!lnds_cam_hw_open(which))
    {
        free_frame();
        cam.target = NULL;
        lua_pop(L, 1);
        lua_pushnil(L);
        lua_pushliteral(L, "the camera did not start");
        return 2;
    }
    lua_pushvalue(L, -1);
    cam.canvas_ref = luaL_ref(L, LUA_REGISTRYINDEX);
    cam.open = cam.running = true;
    cam.which = which;
    cam.frames = 0;
    return 1;
}

static int c_close(lua_State *L)
{
    close_camera(L);
    return 0;
}

static int c_select(lua_State *L)
{
    int which = luaL_checkoption(L, 1, NULL, which_names);
    if (!cam.open)
    {
        lua_pushboolean(L, 0);
        return 1;
    }
    stop_transfer();
    bool ok = lnds_cam_hw_open(which);
    if (ok)
        cam.which = which;
    lua_pushboolean(L, ok);
    return 1;
}

static int c_start(lua_State *L)
{
    bool ok = cam.open && cam.target->px != NULL;
    if (ok)
        cam.running = true;
    lua_pushboolean(L, ok);
    return 1;
}

static int c_stop(lua_State *L)
{
    (void)L;
    stop_transfer();
    cam.running = false;
    return 0;
}

static int c_isOpen(lua_State *L)
{
    lua_pushboolean(L, cam.open);
    return 1;
}

static int c_isRunning(lua_State *L)
{
    lua_pushboolean(L, cam.open && cam.running);
    return 1;
}

static int c_getCamera(lua_State *L)
{
    if (!cam.open)
        return 0;
    lua_pushstring(L, which_names[cam.which]);
    return 1;
}

static int c_getCanvas(lua_State *L)
{
    if (cam.canvas_ref == LUA_NOREF)
        return 0;
    lua_rawgeti(L, LUA_REGISTRYINDEX, cam.canvas_ref);
    return 1;
}

static int c_getFrameCount(lua_State *L)
{
    lua_pushinteger(L, cam.frames);
    return 1;
}

static const luaL_Reg camera_fns[] = {
    { "isAvailable", c_isAvailable },
    { "open", c_open },
    { "close", c_close },
    { "select", c_select },
    { "start", c_start },
    { "stop", c_stop },
    { "isOpen", c_isOpen },
    { "isRunning", c_isRunning },
    { "getCamera", c_getCamera },
    { "getCanvas", c_getCanvas },
    { "getFrameCount", c_getFrameCount },
    { NULL, NULL }
};

void lnds_camera_register(lua_State *L)
{
    lnds_camera_shutdown();             // a new lua_State
    luaL_newlib(L, camera_fns);
    lua_setfield(L, -2, "camera");
}
