// SPDX-License-Identifier: Zlib
//
// love-nds: love.timer.
//
// All bookkeeping is integer microseconds from core/clock (hardware timers
// 2+3 on the DS); only values handed to Lua become float seconds. Timers 0
// and 1 stay free (maxmod streaming needs one).

#include "core/clock.h"
#include "core/plat.h"
#include "lnds/lbind.h"

#define DT_MAX_US   250000u     // dt is clamped to 0.25 s, as documented

static uint64_t last_step_us;
static bool first_step;
static uint32_t dt_us;

static uint64_t fps_window_us;
static unsigned fps_frames;
static unsigned fps;
static uint32_t avg_dt_us;

// Time spent in update + draw, measured by love.run (love.nds.getCPU).
static uint64_t work_start_us;
static uint32_t work_us;

static lua_Number us_to_s(uint64_t us)
{
    // Split to keep float32 precision: whole seconds + fraction.
    return (lua_Number)(us / 1000000u) + (lua_Number)(us % 1000000u) / (lua_Number)1e6;
}

static int l_step(lua_State *L)
{
    uint64_t now = lnds_clock_us();
    uint64_t d = now - last_step_us;
    last_step_us = now;
    dt_us = d > DT_MAX_US ? DT_MAX_US : (uint32_t)d;

    // The first step (love.run, before the first frame) starts the FPS
    // window instead of counting as a frame.
    if (first_step)
    {
        first_step = false;
        fps_window_us = now;
        fps_frames = 0;
        lua_pushnumber(L, (lua_Number)dt_us / (lua_Number)1e6);
        return 1;
    }
    fps_frames++;
    if (now - fps_window_us >= 1000000u)
    {
        uint64_t win = now - fps_window_us;
        fps = (unsigned)((fps_frames * 1000000ull + win / 2) / win);
        avg_dt_us = (uint32_t)(win / fps_frames);
        fps_frames = 0;
        fps_window_us = now;
    }
    lua_pushnumber(L, (lua_Number)dt_us / (lua_Number)1e6);
    return 1;
}

static int l_getDelta(lua_State *L)
{
    lua_pushnumber(L, (lua_Number)dt_us / (lua_Number)1e6);
    return 1;
}

static int l_getTime(lua_State *L)
{
    lua_pushnumber(L, us_to_s(lnds_clock_us()));
    return 1;
}

static int l_getFPS(lua_State *L)
{
    lua_pushinteger(L, (lua_Integer)fps);
    return 1;
}

static int l_getAverageDelta(lua_State *L)
{
    lua_pushnumber(L, (lua_Number)avg_dt_us / (lua_Number)1e6);
    return 1;
}

// sleep(s) waits whole vblanks (the DS has nothing better to do meanwhile).
static int l_sleep(lua_State *L)
{
    lua_Number s = luaL_checknumber(L, 1);
    int frames = (int)(s * 60 + (lua_Number)0.5);
    while (frames-- > 0)
        lnds_plat_wait_vblank();
    return 0;
}

static const luaL_Reg timer_fns[] = {
    { "step", l_step },
    { "getDelta", l_getDelta },
    { "getTime", l_getTime },
    { "getFPS", l_getFPS },
    { "getAverageDelta", l_getAverageDelta },
    { "sleep", l_sleep },
    { NULL, NULL }
};

void lnds_timer_frame_start(void)
{
    work_start_us = lnds_clock_us();
    lnds_profile_frame_start();
}

void lnds_timer_frame_end(void)
{
    work_us = (uint32_t)(lnds_clock_us() - work_start_us);
}

unsigned lnds_timer_work_us(void)
{
    return work_us;
}

void lnds_open_timer(lua_State *L)
{
    last_step_us = lnds_clock_us();
    fps_window_us = last_step_us;
    fps_frames = 0;
    fps = 0;
    avg_dt_us = 0;
    dt_us = 0;
    work_us = 0;
    first_step = true;
    lnds_register(L, "timer", timer_fns, NULL);
}
