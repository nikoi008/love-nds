// SPDX-License-Identifier: Zlib
//
// love-nds runtime -- boot and main loop (Nintendo DS).
//
// Top screen: 3D renderer (r3d). Bottom screen: text console.
//
// Boot: console -> NitroFS -> clock -> input -> r3d -> Lua (prelude,
// conf.lua, main.lua, love.run). The per-frame loop itself is love.run's
// returned function (prelude/boot.bin); it waits for vblank on its own.
//
// Errors take the LÖVE path: an error screen, START restarts the game with
// a fresh lua_State. love.event.quit("restart") restarts immediately.
//
// The host test build has its own main (runtime/host/main_host.c).

#include <malloc.h>
#include <stdio.h>

#include <filesystem.h>
#include <nds.h>

#include "core/clock.h"
#include "core/errscreen.h"
#include "core/lheap.h"
#include "core/log.h"
#include "core/plat.h"
#include "gfx/r3d.h"
#include "input/inp.h"
#include "lnds/vm.h"

static char status[96];

int main(int argc, char **argv)
{
    PrintConsole *con = lnds_plat_console_init();   // sub engine, VRAM H
    lnds_log_set_console(con);

    // The console is switched between screens (error screen); with a
    // buffered stdout, text written before a switch could be lost or land on
    // the wrong screen (observed: error messages cut at 128 bytes).
    setvbuf(stdout, NULL, _IONBF, 0);

    lnds_log_both("love-nds runtime\n");

    bool have_fs = nitroFSInit(argc > 0 ? argv[0] : NULL);
    if (!have_fs)
        lnds_log_both("NitroFS init failed\n");

    lnds_clock_init();

    for (unsigned run = 1;; run++)
    {
        lnds_plat_dual_enable(false);           // a new run starts in single-screen mode
        r3d_init();                             // main engine, VRAM A+B+E
        lnds_inp_init();

        lnds_vm_status_t st = have_fs ? lnds_vm_boot() : LNDS_VM_ERROR;

        while (st == LNDS_VM_RUNNING)
            st = lnds_vm_frame();

        // A game's own love.errorhandler gets to show the error first.
        if (st == LNDS_VM_ERROR && lnds_vm_errorhandler_loop())
        {
            st = LNDS_VM_RUNNING;
            while (st == LNDS_VM_RUNNING)
                st = lnds_vm_frame();
        }

        // Close the state first (the error text is already copied out), so
        // the screen can report whether lua_close returned every byte: the
        // Lua heap counter must be 0, and malloc usage must not grow from
        // one run to the next.
        size_t lua_peak = lnds_lheap_stats()->peak;
        lnds_vm_close();
        struct mallinfo mi = mallinfo();
        snprintf(status, sizeof(status),
                 "run %u  lua peak %u B\nafter close: lua %u B, malloc %u B",
                 run, (unsigned)lua_peak, (unsigned)lnds_lheap_stats()->used,
                 (unsigned)mi.uordblks);

        if (st == LNDS_VM_RESTART)
            continue;

        if (st == LNDS_VM_QUIT)
        {
            // There is no OS to return to: show a quit screen and restart.
            lnds_errscreen_show("Game quit", "love.event.quit() was called.",
                                status);
        }
        else
        {
            lnds_errscreen_show("Error", have_fs ? lnds_vm_error()
                                                 : "NitroFS could not be mounted.",
                                status);
        }
    }

    return 0;
}
