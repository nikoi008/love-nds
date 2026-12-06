// SPDX-License-Identifier: Zlib
//
// love-nds: on-device profiler (measurement only, it changes nothing).
//
// When enabled it records, for every frame:
//   * where the time goes: update, draw, present (handing the geometry to the
//     hardware), and idle (waiting for vblank);
//   * the frame period, and how many frames missed their vblank;
//   * polygons / vertices / draw calls the renderer was given;
//   * the Lua heap;
//   * how long each love.graphics / love.math / love.audio / love.filesystem
//     function took, and how often it was called (the functions are wrapped
//     while the profiler is on; the time of nested calls, e.g. a Text object
//     drawn through print, is counted in both);
//   * optionally ("sampling"), a hook every PROF_HOOK_COUNT VM instructions
//     that records which Lua functions the instructions run in. Lua 5.4 runs
//     every instruction of every Lua function through a trace check while a
//     hook is installed, so sampling slows Lua code down a lot (about
//     twice): it is off unless asked for. It counts instructions, not time:
//     time inside C functions is only visible in the API list.
//
// Once per second the numbers are written to the bottom-screen console
// (or the top one if the game is on the bottom screen) and kept for
// love.nds.getProfile(). Disabled, the cost is one C call per frame phase.
//
// Phases are marked by love.run (prelude): _phase(1) after update,
// _phase(2) after draw, _phase(3) after present, _phase(4) after the vblank
// wait. _frameStart (already there) starts the frame.

#include <stdio.h>
#include <string.h>

#include "core/clock.h"
#include "core/lheap.h"
#include "core/plat.h"
#include "gfx/r3d.h"
#include "lnds/lbind.h"

#define PROF_WINDOW         60      // frames per report
#define PROF_HOOK_COUNT     1000    // VM instructions between samples
#define PROF_SLOTS          40
#define PROF_API_MAX        96      // wrapped functions
#define PROF_API_SHOW       6       // API rows in the report
#define PROF_HOT_SHOW       4       // hot-function rows in the console

typedef struct
{
    uint32_t sum, max;              // microseconds
} stat_t;

enum { S_UPDATE, S_DRAW, S_PRESENT, S_IDLE, S_FRAME, S_COUNT };

typedef struct
{
    char src[28];
    int line;
    uint32_t n;
} slot_t;

typedef struct
{
    char name[16];
    uint32_t calls, ticks;          // this window
} api_t;

typedef struct
{
    char name[16];
    uint32_t calls;                 // per window
    uint32_t us;                    // per window
} api_row_t;

static bool enabled;
static bool sampling;               // the Lua instruction sampling hook is on
static bool console_on;             // draw the report on the console
static uint64_t t_start, t_mark[5], t_prev_start;
static bool have_prev;
static unsigned frames, slow_frames;
static stat_t st[S_COUNT];
static uint32_t polys_max, verts_max, draws_max, dropped_sum;
static uint32_t samples;
static slot_t slots[PROF_SLOTS];
static uint32_t slots_other;
static api_t api[PROF_API_MAX];
static int napi;

// Last finished window (for getProfile and the console).
typedef struct
{
    bool valid;
    unsigned frames, slow;
    stat_t st[S_COUNT];
    uint32_t polys_max, verts_max, draws_max, dropped;
    size_t lua_used, lua_peak, lua_cap;
    unsigned nslots;
    slot_t top[5];
    uint32_t top_pct[5];
    unsigned napi;
    api_row_t api[PROF_API_SHOW];
} report_t;
static report_t rep;

// --- sampling hook -----------------------------------------------------------

// The end of a path names the file; slots keep at most 27 characters of it.
static const char *path_tail(const char *p)
{
    size_t l = strlen(p);
    return l > 27 ? p + (l - 27) : p;
}

static void hook(lua_State *L, lua_Debug *ar)
{
    (void)ar;
    lua_Debug d;
    if (!lua_getstack(L, 0, &d) || !lua_getinfo(L, "Sl", &d))
        return;
    samples++;
    // Group by function: the line where it starts (linedefined) is stable
    // across calls, the current line is not.
    int line = d.linedefined;
    int free_slot = -1;
    for (int i = 0; i < PROF_SLOTS; i++)
    {
        if (slots[i].n == 0)
        {
            if (free_slot < 0)
                free_slot = i;
            continue;
        }
        if (slots[i].line == line && strcmp(slots[i].src, path_tail(d.short_src)) == 0)
        {
            slots[i].n++;
            return;
        }
    }
    if (free_slot < 0)
    {
        slots_other++;
        return;
    }
    {
        const char *t = path_tail(d.short_src);
        size_t n = strlen(t) < sizeof(slots[0].src) - 1 ? strlen(t) : sizeof(slots[0].src) - 1;
        memcpy(slots[free_slot].src, t, n);
        slots[free_slot].src[n] = 0;
    }
    slots[free_slot].line = line;
    slots[free_slot].n = 1;
}

// --- API timing --------------------------------------------------------------

static int prof_call(lua_State *L)
{
    int n = lua_gettop(L);
    lua_pushvalue(L, lua_upvalueindex(1));
    lua_insert(L, 1);                       // [function, arguments...]
    uint32_t t0 = lnds_clock_hires();
    lua_call(L, n, LUA_MULTRET);
    uint32_t dt = lnds_clock_hires() - t0;
    int slot = (int)lua_tointeger(L, lua_upvalueindex(2));
    api[slot].calls++;
    api[slot].ticks += dt;
    return lua_gettop(L);
}

static int alloc_slot(const char *prefix, const char *name)
{
    if (napi >= PROF_API_MAX)
        return -1;
    snprintf(api[napi].name, sizeof(api[napi].name), "%s%s", prefix, name);
    api[napi].calls = api[napi].ticks = 0;
    return napi++;
}

// Replace (on) or restore (off) the plain C functions of the table at
// mod_idx. Functions with upvalues (the "not supported" stubs, our own
// wrappers) are left alone when wrapping.
static void wrap_module(lua_State *L, int mod_idx, const char *prefix, bool on)
{
    lua_pushnil(L);
    while (lua_next(L, mod_idx))            // [key, value]
    {
        if (lua_type(L, -2) == LUA_TSTRING && lua_iscfunction(L, -1))
        {
            if (on)
            {
                bool plain = lua_tocfunction(L, -1) != prof_call;
                if (plain && lua_getupvalue(L, -1, 1) != NULL)
                {
                    lua_pop(L, 1);
                    plain = false;
                }
                int slot = plain ? alloc_slot(prefix, lua_tostring(L, -2)) : -1;
                if (slot >= 0)
                {
                    lua_pushvalue(L, -2);   // [key, value, key]
                    lua_pushvalue(L, -2);   // [key, value, key, value]
                    lua_pushinteger(L, slot);
                    lua_pushcclosure(L, prof_call, 2);
                    lua_settable(L, mod_idx);   // module[key] = wrapper
                }
            }
            else if (lua_tocfunction(L, -1) == prof_call)
            {
                lua_getupvalue(L, -1, 1);   // [key, value, original]
                lua_pushvalue(L, -3);       // [key, value, original, key]
                lua_insert(L, -2);          // [key, value, key, original]
                lua_settable(L, mod_idx);   // module[key] = original
            }
        }
        lua_pop(L, 1);                      // value; the key stays for next
    }
}

static void wrap_all(lua_State *L, bool on)
{
    static const struct { const char *module, *prefix; } mods[] = {
        { "graphics", "" }, { "math", "m." }, { "audio", "a." }, { "filesystem", "f." },
    };
    if (on)
        napi = 0;
    lua_getglobal(L, "love");
    if (lua_istable(L, -1))
    {
        int love_idx = lua_gettop(L);
        for (size_t i = 0; i < sizeof(mods) / sizeof(mods[0]); i++)
        {
            lua_getfield(L, love_idx, mods[i].module);
            if (lua_istable(L, -1))
                wrap_module(L, lua_gettop(L), mods[i].prefix, on);
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
}

// --- accounting --------------------------------------------------------------

static void reset_window(void)
{
    frames = slow_frames = 0;
    memset(st, 0, sizeof(st));
    polys_max = verts_max = draws_max = dropped_sum = 0;
    samples = 0;
    slots_other = 0;
    memset(slots, 0, sizeof(slots));
    for (int i = 0; i < napi; i++)
        api[i].calls = api[i].ticks = 0;
}

static void add(stat_t *s, uint64_t v)
{
    uint32_t u = (uint32_t)v;
    s->sum += u;
    if (u > s->max)
        s->max = u;
}

// ms with one decimal, from microseconds: "12.3"
static void ms(char *out, size_t n, uint32_t us)
{
    snprintf(out, n, "%u.%u", (unsigned)(us / 1000), (unsigned)((us % 1000) / 100));
}

// The report is not written in one go: the console prints one character at a
// time and the whole report cost about 4 ms, a visible hitch once a second.
// It is queued and written a few lines per frame, in the idle time before
// the vblank wait. Every line is positioned and padded to the full width, so
// the screen is never cleared (no flashing) and old text is overwritten.
#define PROF_ROWS       20
#define PROF_LINES_PER_FRAME 4

static char pend[1100];
static size_t pend_len, pend_pos;

static void queue_console(const char *report)
{
    size_t o = 0;
    const char *p = report;
    for (int row = 1; row <= PROF_ROWS; row++)
    {
        char line[32];
        size_t n = 0;
        while (*p != 0 && *p != 10 && n < 32)
            line[n++] = *p++;
        while (*p != 0 && *p != 10)
            p++;                            // too long: the rest is dropped
        if (*p == 10)
            p++;
        while (n < 32)
            line[n++] = ' ';
        o += (size_t)snprintf(pend + o, sizeof(pend) - o, "\x1b[%d;1H", row);
        memcpy(pend + o, line, 32);
        o += 32;
    }
    pend_len = o;
    pend_pos = 0;
}

static void flush_console_chunk(void)
{
    if (pend_pos >= pend_len)
        return;
    size_t end = pend_pos;
    for (int n = 0; n < PROF_LINES_PER_FRAME && end < pend_len; n++)
    {
        end++;                              // skip the ESC that starts a line
        while (end < pend_len && pend[end] != 27)
            end++;
    }
    lnds_plat_console(pend + pend_pos, end - pend_pos);
    pend_pos = end;
}

static void emit_console(void)
{
    char b[900];
    char fa[12], fm[12], a1[12], a2[12], a3[12], a4[12], m4[12];
    unsigned f = rep.frames ? rep.frames : 1;
    ms(fa, sizeof(fa), rep.st[S_FRAME].sum / f);
    ms(fm, sizeof(fm), rep.st[S_FRAME].max);
    ms(a1, sizeof(a1), rep.st[S_UPDATE].sum / f);
    ms(a2, sizeof(a2), rep.st[S_DRAW].sum / f);
    ms(a3, sizeof(a3), rep.st[S_PRESENT].sum / f);
    ms(a4, sizeof(a4), rep.st[S_IDLE].sum / f);
    ms(m4, sizeof(m4), rep.st[S_IDLE].max);

    int o = snprintf(b, sizeof(b),
        "PROFILE (ms per frame)\n"
        "frame %s(%s) slow %u/%u\n"
        "upd %s draw %s sub %s\n"
        "idle %s(%s)\n"
        "poly %u vert %u draws %u\n"
        "drop %u lua %uK/%uK\n",
        fa, fm, rep.slow, rep.frames,
        a1, a2, a3,
        a4, m4,
        (unsigned)rep.polys_max, (unsigned)rep.verts_max, (unsigned)rep.draws_max,
        (unsigned)rep.dropped, (unsigned)(rep.lua_used / 1024), (unsigned)(rep.lua_cap / 1024));

    if (rep.napi > 0)
        o += snprintf(b + o, sizeof(b) - (size_t)o, "-- api: ms/frame, calls --\n");
    for (unsigned i = 0; i < rep.napi && o > 0 && (size_t)o < sizeof(b) - 40; i++)
    {
        char t[12];
        ms(t, sizeof(t), rep.api[i].us / f);
        o += snprintf(b + o, sizeof(b) - (size_t)o, "%-11.11s%6s %5u\n",
                      rep.api[i].name, t, (unsigned)(rep.api[i].calls / f));
    }

    if (sampling && rep.nslots > 0)
        o += snprintf(b + o, sizeof(b) - (size_t)o, "-- lua instr. (slows game) --\n");
    for (unsigned i = 0; sampling && i < rep.nslots && i < PROF_HOT_SHOW && o > 0 && (size_t)o < sizeof(b) - 40; i++)
    {
        // Keep the tail of the path: it is the part that names the file.
        const char *src = rep.top[i].src;
        size_t l = strlen(src);
        if (l > 17)
            src += l - 17;
        o += snprintf(b + o, sizeof(b) - (size_t)o, "%2u%% %s:%d\n",
                      (unsigned)rep.top_pct[i], src, rep.top[i].line);
    }
    b[o > 0 ? (size_t)o : 0] = 0;
    queue_console(b);
}

static void finish_window(void)
{
    rep.valid = true;
    rep.frames = frames;
    rep.slow = slow_frames;
    memcpy(rep.st, st, sizeof(st));
    rep.polys_max = polys_max;
    rep.verts_max = verts_max;
    rep.draws_max = draws_max;
    rep.dropped = dropped_sum;
    const lnds_lheap_stats_t *h = lnds_lheap_stats();
    rep.lua_used = h->used;
    rep.lua_peak = h->peak;
    rep.lua_cap = h->cap;

    // Top five sampled functions.
    rep.nslots = 0;
    bool used[PROF_SLOTS] = { false };
    for (int k = 0; k < 5; k++)
    {
        int best = -1;
        for (int i = 0; i < PROF_SLOTS; i++)
            if (!used[i] && slots[i].n > 0 && (best < 0 || slots[i].n > slots[best].n))
                best = i;
        if (best < 0)
            break;
        used[best] = true;
        rep.top[rep.nslots] = slots[best];
        rep.top_pct[rep.nslots] = samples ? (slots[best].n * 100u + samples / 2) / samples : 0;
        rep.nslots++;
    }

    // The API functions that took the most time.
    rep.napi = 0;
    bool aused[PROF_API_MAX] = { false };
    uint32_t hz = lnds_clock_hires_hz();
    for (int k = 0; k < PROF_API_SHOW; k++)
    {
        int best = -1;
        for (int i = 0; i < napi; i++)
            if (!aused[i] && api[i].calls > 0 && (best < 0 || api[i].ticks > api[best].ticks))
                best = i;
        if (best < 0)
            break;
        aused[best] = true;
        memcpy(rep.api[rep.napi].name, api[best].name, sizeof(api[best].name));
        rep.api[rep.napi].calls = api[best].calls;
        rep.api[rep.napi].us = (uint32_t)((uint64_t)api[best].ticks * 1000000u / hz);
        rep.napi++;
    }

    if (console_on)
        emit_console();
    reset_window();
}

// Called by love.run after each phase (1 update, 2 draw, 3 present, 4 idle).
static void phase(int p)
{
    if (p == 3 && console_on)
        flush_console_chunk();              // before the vblank wait: free time
    t_mark[p] = lnds_clock_us();
    if (p != 4)
        return;

    add(&st[S_UPDATE], t_mark[1] - t_start);
    add(&st[S_DRAW], t_mark[2] - t_mark[1]);
    add(&st[S_PRESENT], t_mark[3] - t_mark[2]);
    add(&st[S_IDLE], t_mark[4] - t_mark[3]);
    if (have_prev)
    {
        uint64_t period = t_start - t_prev_start;
        add(&st[S_FRAME], period);
        // One vblank is 16,667 us; allow ~1 ms of clock/loop jitter.
        uint32_t budget = (uint32_t)lnds_get_vsync() * 16667u + 1000u;
        if (period > budget)
            slow_frames++;
    }
    have_prev = true;
    t_prev_start = t_start;

    const r3d_stats_t *rs = r3d_get_stats();
    if ((uint32_t)rs->polys > polys_max) polys_max = (uint32_t)rs->polys;
    if ((uint32_t)rs->verts > verts_max) verts_max = (uint32_t)rs->verts;
    if ((uint32_t)rs->draws > draws_max) draws_max = (uint32_t)rs->draws;
    dropped_sum += (uint32_t)rs->dropped;

    if (++frames >= PROF_WINDOW)
        finish_window();
}

// --- Lua API ---------------------------------------------------------------------

static int l_phase(lua_State *L)
{
    if (!enabled)
        return 0;
    int p = (int)luaL_checkinteger(L, 1);
    if (p >= 1 && p <= 4)
        phase(p);
    return 0;
}

// Called by lnds_timer_frame_start.
void lnds_profile_frame_start(void)
{
    if (enabled)
        t_start = lnds_clock_us();
}

static void set_sampling(lua_State *L, bool on)
{
    if (on == sampling)
        return;
    sampling = on;
    if (on)
        lua_sethook(L, hook, LUA_MASKCOUNT, PROF_HOOK_COUNT);
    else
        lua_sethook(L, NULL, 0, 0);
    memset(slots, 0, sizeof(slots));
    samples = 0;
}

// setProfiler(on [, console = true [, sampling = false]])
static int l_setProfiler(lua_State *L)
{
    bool on = lua_toboolean(L, 1);
    console_on = lua_isnoneornil(L, 2) ? true : lua_toboolean(L, 2);
    if (on && !enabled)
    {
        reset_window();
        have_prev = false;
        rep.valid = false;
        enabled = true;
        t_start = lnds_clock_us();
        lnds_clock_hires_start();
        wrap_all(L, true);
        set_sampling(L, lua_toboolean(L, 3));
        pend_len = pend_pos = 0;
        if (console_on)
        {
            static const char msg[] = "\x1b[2J\x1b[1;1Hprofiler on...\n";
            lnds_plat_console(msg, sizeof(msg) - 1);
        }
    }
    else if (!on && enabled)
    {
        set_sampling(L, false);
        enabled = false;
        wrap_all(L, false);
    }
    return 0;
}

static int l_isProfiling(lua_State *L)
{
    lua_pushboolean(L, enabled);
    return 1;
}

// setProfilerSampling(on): the Lua instruction sampling (see above).
static int l_setProfilerSampling(lua_State *L)
{
    if (enabled)
        set_sampling(L, lua_toboolean(L, 1));
    return 0;
}

static int l_isProfilerSampling(lua_State *L)
{
    lua_pushboolean(L, sampling);
    return 1;
}

static void put_stat(lua_State *L, const char *name, const stat_t *s, unsigned frames_n)
{
    lua_createtable(L, 0, 2);
    lua_pushinteger(L, (lua_Integer)(s->sum / (frames_n ? frames_n : 1)));
    lua_setfield(L, -2, "avg");
    lua_pushinteger(L, (lua_Integer)s->max);
    lua_setfield(L, -2, "max");
    lua_setfield(L, -2, name);
}

// getProfile() -> table | nil. Times are microseconds, per frame, over the
// last full window (60 frames).
static int l_getProfile(lua_State *L)
{
    if (!rep.valid)
    {
        lua_pushnil(L);
        return 1;
    }
    unsigned f = rep.frames ? rep.frames : 1;
    lua_createtable(L, 0, 14);
    lua_pushinteger(L, rep.frames);
    lua_setfield(L, -2, "frames");
    lua_pushinteger(L, rep.slow);
    lua_setfield(L, -2, "slowFrames");
    put_stat(L, "frame", &rep.st[S_FRAME], rep.frames);
    put_stat(L, "update", &rep.st[S_UPDATE], rep.frames);
    put_stat(L, "draw", &rep.st[S_DRAW], rep.frames);
    put_stat(L, "submit", &rep.st[S_PRESENT], rep.frames);
    put_stat(L, "idle", &rep.st[S_IDLE], rep.frames);
    lua_pushinteger(L, (lua_Integer)rep.polys_max);
    lua_setfield(L, -2, "polygons");
    lua_pushinteger(L, (lua_Integer)rep.verts_max);
    lua_setfield(L, -2, "vertices");
    lua_pushinteger(L, (lua_Integer)rep.draws_max);
    lua_setfield(L, -2, "draws");
    lua_pushinteger(L, (lua_Integer)rep.dropped);
    lua_setfield(L, -2, "dropped");
    lua_pushinteger(L, (lua_Integer)rep.lua_used);
    lua_setfield(L, -2, "luaUsed");
    lua_pushinteger(L, (lua_Integer)rep.lua_peak);
    lua_setfield(L, -2, "luaPeak");
    lua_createtable(L, (int)rep.nslots, 0);
    for (unsigned i = 0; i < rep.nslots; i++)
    {
        lua_createtable(L, 0, 3);
        lua_pushstring(L, rep.top[i].src);
        lua_setfield(L, -2, "source");
        lua_pushinteger(L, rep.top[i].line);
        lua_setfield(L, -2, "line");
        lua_pushinteger(L, (lua_Integer)rep.top_pct[i]);
        lua_setfield(L, -2, "percent");
        lua_rawseti(L, -2, (lua_Integer)i + 1);
    }
    lua_setfield(L, -2, "hot");
    // Per frame: microseconds spent in, and calls of, the slowest functions.
    lua_createtable(L, (int)rep.napi, 0);
    for (unsigned i = 0; i < rep.napi; i++)
    {
        lua_createtable(L, 0, 3);
        lua_pushstring(L, rep.api[i].name);
        lua_setfield(L, -2, "name");
        lua_pushinteger(L, (lua_Integer)(rep.api[i].us / f));
        lua_setfield(L, -2, "us");
        lua_pushinteger(L, (lua_Integer)(rep.api[i].calls / f));
        lua_setfield(L, -2, "calls");
        lua_rawseti(L, -2, (lua_Integer)i + 1);
    }
    lua_setfield(L, -2, "api");
    return 1;
}

// A plain-text report (what the console shows, for love.filesystem.write).
static int l_profileText(lua_State *L)
{
    if (!rep.valid)
    {
        lua_pushnil(L);
        return 1;
    }
    unsigned f = rep.frames ? rep.frames : 1;
    char b[1400];
    int o = snprintf(b, sizeof(b),
        "love-nds profile, %u frames (times in microseconds per frame, avg / max)\n"
        "frame  %u / %u\nupdate %u / %u\ndraw   %u / %u\nsubmit %u / %u\nidle   %u / %u\n"
        "slow frames %u\npolygons %u  vertices %u  draws %u  dropped %u\n"
        "lua heap %u B, peak %u B, cap %u B\n",
        rep.frames,
        (unsigned)(rep.st[S_FRAME].sum / f), (unsigned)rep.st[S_FRAME].max,
        (unsigned)(rep.st[S_UPDATE].sum / f), (unsigned)rep.st[S_UPDATE].max,
        (unsigned)(rep.st[S_DRAW].sum / f), (unsigned)rep.st[S_DRAW].max,
        (unsigned)(rep.st[S_PRESENT].sum / f), (unsigned)rep.st[S_PRESENT].max,
        (unsigned)(rep.st[S_IDLE].sum / f), (unsigned)rep.st[S_IDLE].max,
        rep.slow, (unsigned)rep.polys_max, (unsigned)rep.verts_max,
        (unsigned)rep.draws_max, (unsigned)rep.dropped,
        (unsigned)rep.lua_used, (unsigned)rep.lua_peak, (unsigned)rep.lua_cap);
    for (unsigned i = 0; i < rep.napi && o > 0 && (size_t)o < sizeof(b) - 80; i++)
        o += snprintf(b + o, sizeof(b) - (size_t)o, "api %s: %u us/frame, %u calls/frame\n",
                      rep.api[i].name, (unsigned)(rep.api[i].us / f), (unsigned)(rep.api[i].calls / f));
    for (unsigned i = 0; i < rep.nslots && o > 0 && (size_t)o < sizeof(b) - 80; i++)
        o += snprintf(b + o, sizeof(b) - (size_t)o, "hot %u%% %s:%d\n",
                      (unsigned)rep.top_pct[i], rep.top[i].src, rep.top[i].line);
    lua_pushlstring(L, b, (size_t)o);
    return 1;
}

void lnds_profile_reset(void)
{
    enabled = false;
    sampling = false;
    console_on = false;
    napi = 0;
    rep.valid = false;
    reset_window();
}

static const luaL_Reg profile_fns[] = {
    { "setProfiler", l_setProfiler },
    { "isProfiling", l_isProfiling },
    { "setProfilerSampling", l_setProfilerSampling },
    { "isProfilerSampling", l_isProfilerSampling },
    { "getProfile", l_getProfile },
    { "getProfileText", l_profileText },
    { "_phase", l_phase },
    { NULL, NULL }
};

void lnds_profile_register(lua_State *L)
{
    lnds_profile_reset();
    luaL_setfuncs(L, profile_fns, 0);
}
