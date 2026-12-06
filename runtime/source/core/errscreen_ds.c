// SPDX-License-Identifier: Zlib
//
// love-nds: error screen for the Nintendo DS (see core/errscreen.h).

#include <stdio.h>
#include <string.h>

#include <nds.h>

#include "core/errscreen.h"
#include "core/log.h"
#include "core/plat.h"

static PrintConsole top_console;

// Print `s` wrapped to the 32-column console, replacing tabs (tracebacks are
// tab-indented) with a single space, and stopping before the screen scrolls
// the title away (24 rows).
static void print_wrapped(const char *s, int max_rows)
{
    int col = 0, row = 0;
    for (; *s && row < max_rows; s++)
    {
        char c = *s == '\t' ? ' ' : *s;
        if (c == '\n')
        {
            putchar('\n');
            col = 0;
            row++;
            continue;
        }
        putchar(c);
        if (++col == 32)
        {
            col = 0;
            row++;
        }
    }
}

void lnds_errscreen_show(const char *title, const char *msg,
                         const char *status)
{
    // A game in dual-screen mode has replaced the bottom console: bring it back.
    lnds_plat_dual_enable(false);
    lnds_plat_set_main_screen(false);       // the error text goes on the top screen

    lnds_log_debug("%s\n", title);

    // Anything the game printed to the bottom console is still buffered.
    fflush(stdout);

    // Top screen: 2D text mode, BG0 from VRAM A (was 3D texture memory).
    videoSetMode(MODE_0_2D);
    vramSetBankA(VRAM_A_MAIN_BG);
    consoleInit(&top_console, 0, BgType_Text4bpp, BgSize_T_256x256, 31, 0,
                true, true);
    BG_PALETTE[0] = RGB15(11, 19, 27);      // LÖVE error blue (89,157,220)

    consoleSelect(&top_console);
    consoleClear();
    printf("%s\n\n", title);
    print_wrapped(msg, 21);
    // stdout is buffered: flush before switching consoles, or the tail of
    // the message ends up on the bottom screen.
    fflush(stdout);
    lnds_log_nocash(msg);       // not nocashMessage(): see core/log.h

    // Bottom screen: controls.
    consoleSelect(lnds_log_get_console());
    consoleClear();
    printf("\x1b[10;0H");
    printf("  The game stopped with an\n  error (see top screen).\n\n");
    printf("  START  restart the game\n");
    if (status != NULL)
    {
        printf("\x1b[20;0H%s", status);
        lnds_log_debug("%s\n", status);
    }
    fflush(stdout);

    // Wait for START to be released (it may be held from gameplay), then
    // pressed.
    do
    {
        swiWaitForVBlank();
        scanKeys();
    } while (keysHeld() & KEY_START);
#ifdef LNDS_TEST_AUTORESTART
    // Test builds only: restart without input after N frames, so restart
    // can be checked in an emulator without key injection.
    for (int i = 0; i < LNDS_TEST_AUTORESTART; i++)
        swiWaitForVBlank();
#else
    do
    {
        swiWaitForVBlank();
        scanKeys();
    } while (!(keysDown() & KEY_START));
#endif

    consoleClear();
}
