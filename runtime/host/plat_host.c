// SPDX-License-Identifier: Zlib
//
// love-nds host test build: core/plat.h, core/clock.h, core/log.h and
// core/errscreen.h for the development machine.
//
// Time is simulated: every vblank advances the clock by one DS frame
// (1/59.8261 s), so runs are deterministic and dt matches the DS.

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "core/clock.h"
#include "core/errscreen.h"
#include "core/lheap.h"
#include "core/log.h"
#include "core/plat.h"
#include "gfx/cv_vram.h"
#include "host.h"

#define DS_FRAME_US 16715u          // 1e6 / 59.8261

static uint64_t sim_us;
static unsigned long vblanks;
static char game_root[512] = "./";
static char save_root[512] = "";
static bool main_bottom;

// --- clock -------------------------------------------------------------------

void lnds_clock_init(void)
{
    sim_us = 0;
}

uint64_t lnds_clock_us(void)
{
    return sim_us;
}

// Real time, so the profiler shows where the host spends its time.
void lnds_clock_hires_start(void)
{
}

uint32_t lnds_clock_hires(void)
{
    return (uint32_t)((uint64_t)clock() * 1000000u / CLOCKS_PER_SEC);
}

uint32_t lnds_clock_hires_hz(void)
{
    return 1000000u;
}

// --- dual-screen mode: the host keeps the last picture of each screen ---------

static bool dual_on;
static uint16_t dual_image[2][256 * 192];
static bool dual_valid[2];

bool lnds_plat_dual_enable(bool on)
{
    dual_on = on;
    dual_valid[0] = dual_valid[1] = false;
    return dual_on;
}

bool lnds_plat_dual_active(void)
{
    return dual_on;
}

void lnds_plat_dual_flip(int scene)
{
    if (!dual_on || scene < 0 || scene > 1)
        return;
    memcpy(dual_image[scene], host_framebuffer(), sizeof(dual_image[scene]));
    dual_valid[scene] = true;
}

const uint16_t *host_screen_image(int which)
{
    return (which >= 0 && which <= 1 && dual_valid[which]) ? dual_image[which] : NULL;
}

// --- plat --------------------------------------------------------------------

void lnds_plat_wait_vblank(void)
{
    sim_us += DS_FRAME_US;
    vblanks++;
    host_audio_vblank();
    cv_vram_swap();             // canvases changed this frame show from now on
}

void lnds_plat_wait_frame_shown(bool empty)
{
    (void)empty;                // the host swaps at once
    lnds_plat_wait_vblank();
}

static bool sleep_enabled = true;

void lnds_plat_set_sleep_enabled(bool enabled)
{
    sleep_enabled = enabled;
}

// LNDS_HOST_DSI=1 in the environment simulates DSi mode (DSi-only games,
// the larger Lua heap). The host has no DS memory map: the DSi cap is the
// value a DSi build reports for the current program image, roughly.
bool lnds_plat_is_dsi(void)
{
    const char *e = getenv("LNDS_HOST_DSI");
    return e != NULL && e[0] == '1';
}

size_t lnds_plat_lua_heap_cap(void)
{
    return lnds_plat_is_dsi() ? (size_t)12u * 1024u * 1024u : LNDS_LUA_HEAP_CAP;
}

const char *lnds_plat_power(int *percent)
{
    *percent = 100;
    return "battery";
}

void lnds_plat_set_main_screen(bool bottom)
{
    main_bottom = bottom;
}

const char *lnds_plat_game_root(void)
{
    return game_root;
}

void host_set_game_root(const char *dir)
{
    size_t n = strlen(dir);
    snprintf(game_root, sizeof(game_root), "%s%s", dir,
             (n > 0 && dir[n - 1] == '/') ? "" : "/");
}

const char *lnds_plat_save_root(void)
{
    return save_root[0] != '\0' ? save_root : NULL;
}

void host_set_save_root(const char *dir)
{
    size_t n = strlen(dir);
    snprintf(save_root, sizeof(save_root), "%s%s", dir,
             (n > 0 && dir[n - 1] == '/') ? "" : "/");
}

bool host_main_on_bottom(void)
{
    return main_bottom;
}

unsigned long host_vblanks(void)
{
    return vblanks;
}

// --- console emulation (32x24, the subset of ANSI the libnds console uses) ---

#define CON_W 32
#define CON_H 24

static char con[CON_H][CON_W];
static int con_x, con_y;
static char con_text[CON_H * (CON_W + 1) + 1];

void host_console_reset(void)
{
    memset(con, ' ', sizeof(con));
    con_x = con_y = 0;
}

static void con_newline(void)
{
    con_x = 0;
    if (++con_y >= CON_H)
    {
        memmove(con[0], con[1], (CON_H - 1) * CON_W);
        memset(con[CON_H - 1], ' ', CON_W);
        con_y = CON_H - 1;
    }
}

void lnds_plat_console(const char *s, size_t len)
{
    for (size_t i = 0; i < len; i++)
    {
        char c = s[i];
        if (c == '\x1b' && i + 1 < len && s[i + 1] == '[')
        {
            // ESC [ n ; m H   |   ESC [ 2 J   |   ESC [ K
            size_t j = i + 2;
            int a = 0, b = 0, which = 0;
            while (j < len && ((s[j] >= '0' && s[j] <= '9') || s[j] == ';'))
            {
                if (s[j] == ';')
                    which = 1;
                else if (which == 0)
                    a = a * 10 + (s[j] - '0');
                else
                    b = b * 10 + (s[j] - '0');
                j++;
            }
            if (j < len)
            {
                if (s[j] == 'H' || s[j] == 'f')
                {
                    con_y = a < CON_H ? a : CON_H - 1;
                    con_x = b < CON_W ? b : CON_W - 1;
                }
                else if (s[j] == 'J' && a == 2)
                {
                    host_console_reset();
                }
                else if (s[j] == 'K')
                {
                    memset(&con[con_y][con_x], ' ', (size_t)(CON_W - con_x));
                }
            }
            i = j;
            continue;
        }
        if (c == '\n')
        {
            con_newline();
            continue;
        }
        if (c == '\r')
        {
            con_x = 0;
            continue;
        }
        con[con_y][con_x] = (c >= 32 && c < 127) ? c : '?';
        if (++con_x >= CON_W)
            con_newline();
    }
}

const char *host_console_text(void)
{
    size_t o = 0;
    for (int y = 0; y < CON_H; y++)
    {
        int end = CON_W;
        while (end > 0 && con[y][end - 1] == ' ')
            end--;
        memcpy(con_text + o, con[y], (size_t)end);
        o += (size_t)end;
        con_text[o++] = '\n';
    }
    con_text[o] = '\0';
    return con_text;
}

// --- log ---------------------------------------------------------------------

static struct PrintConsole *log_console;
static bool log_debug = true;

void lnds_log_set_console(struct PrintConsole *c) { log_console = c; }
struct PrintConsole *lnds_log_get_console(void) { return log_console; }
void lnds_log_set_debug(bool enabled) { log_debug = enabled; }

void lnds_log(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
}

void lnds_log_debug(const char *fmt, ...)
{
    if (!log_debug)
        return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

void lnds_log_both(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
}

// --- error screen ----------------------------------------------------------------

void lnds_errscreen_show(const char *title, const char *msg, const char *status)
{
    fprintf(stderr, "=== %s ===\n%s\n", title, msg);
    if (status != NULL)
        fprintf(stderr, "%s\n", status);
}
