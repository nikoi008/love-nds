// SPDX-License-Identifier: Zlib
//
// love-nds: platform services used by the portable code.
//
// DS: core/plat_ds.c. Host test build: runtime/host/plat_host.c. Together
// with clock.h, log.h, errscreen.h, input/inp_hw.h and gfx/r3d_hw.h this is
// the complete list of what a port has to provide.

#ifndef LNDS_CORE_PLAT_H
#define LNDS_CORE_PLAT_H

#include <stdbool.h>
#include <stddef.h>

// Wait for the next vertical blank (DS: swiWaitForVBlank).
void lnds_plat_wait_vblank(void);

// Wait until the frame just handed to the 3D engine (r3d_end_frame) is on
// screen: usually the next vblank, one later when the geometry engine was
// still busy then, none when that vblank has already started. Returns early
// in the vblank in which it appeared. `empty` = the frame has no polygons.
// Otherwise like lnds_plat_wait_vblank.
void lnds_plat_wait_frame_shown(bool empty);

// Whether closing the lid puts the DS to sleep (libnds does this by itself;
// DS: enableSleep / disableSleep). Enabled by default.
void lnds_plat_set_sleep_enabled(bool enabled);

// Running in DSi mode (more RAM, faster CPU and SD access available).
bool lnds_plat_is_dsi(void);

// Hard cap for the Lua heap, in bytes (core/lheap.h). DS mode: the fixed
// LNDS_LUA_HEAP_CAP (2 MB). DSi mode: the 16 MB heap minus a reserve for
// textures, sounds, canvases and malloc slack (docs/04-memory.md).
size_t lnds_plat_lua_heap_cap(void);

// Battery state as a LÖVE PowerState string ("battery", "charging",
// "charged", "unknown"); *percent gets 0..100 or -1 if unknown.
const char *lnds_plat_power(int *percent);

// Put the main (3D) engine on the bottom screen (true) or the top screen.
void lnds_plat_set_main_screen(bool bottom);

// Write raw text (ANSI escapes allowed) to the bottom-screen console.
void lnds_plat_console(const char *s, size_t len);

// Native path prefix of the game's files ("nitro:/" on the DS). Always ends
// with a slash.
const char *lnds_plat_game_root(void);

// Native directory for save files, ending with a slash, or NULL if there is
// no writable storage (DS: "fat:/love/data/" on the SD card or flashcart,
// mounted on first use; the directory itself is created by the caller).
const char *lnds_plat_save_root(void);

// Sub-screen text console (DS: a text background in VRAM bank H, 32 KB, so
// that banks C and D stay free for canvases and dual-screen mode). Returns
// the console to print to. The host build has no console to set up.
struct PrintConsole;
struct PrintConsole *lnds_plat_console_init(void);

// --- Dual-screen mode ---------------------------------------------------------
//
// The DS has one 3D engine, and it can only feed one screen at a time. In
// dual-screen mode it alternates: one frame draws the top scene and shows it
// live on the top screen, the next draws the bottom scene and shows it live
// on the bottom screen. The 3D output of every frame is also captured to
// VRAM (display capture), and the sub engine shows the capture of the
// previous frame on the other screen. Each screen is therefore redrawn every
// second frame (30 fps at 60 Hz) and both always show a picture. The sub
// engine's text console is gone while it is on.

// Switch the mode on or off; returns the state afterwards (false if the
// platform cannot do it). Off restores the sub-screen console.
bool lnds_plat_dual_enable(bool on);
bool lnds_plat_dual_active(void);

// Call right after the vblank that put the frame of `scene` (0 = top,
// 1 = bottom) on the screen: shows the previous capture on the other
// screen, points the 3D engine at the right screen and captures this frame.
void lnds_plat_dual_flip(int scene);

#endif // LNDS_CORE_PLAT_H
