// SPDX-License-Identifier: Zlib
//
// love-nds: LÖVE-style error screen.
//
// The top screen leaves 3D mode: VRAM A is remapped from texture memory to a
// main-engine text background, and the error message + traceback is printed
// on a blue background (LÖVE's error colour). The bottom console shows the
// controls. The message is also sent to the no$gba debug log.
//
// Afterwards the caller must re-run r3d_init() before rendering again.

#ifndef LNDS_CORE_ERRSCREEN_H
#define LNDS_CORE_ERRSCREEN_H

// Show `title` and `msg` on the top screen and `status` (runtime/memory
// info, may be NULL) on the bottom screen, then block until START is pressed.
void lnds_errscreen_show(const char *title, const char *msg,
                         const char *status);

#endif // LNDS_CORE_ERRSCREEN_H
