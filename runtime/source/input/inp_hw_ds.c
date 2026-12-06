// SPDX-License-Identifier: Zlib
//
// love-nds: input hardware layer for the Nintendo DS.

#include <nds.h>

#include "input/inp.h"
#include "input/inp_hw.h"

// The portable LNDS_BTN_* masks are defined to match libnds.
_Static_assert(LNDS_BTN_A == KEY_A && LNDS_BTN_START == KEY_START &&
               LNDS_BTN_Y == KEY_Y && LNDS_BTN_TOUCH == KEY_TOUCH &&
               LNDS_BTN_LID == KEY_LID, "LNDS_BTN_* must match libnds KEY_*");

void lnds_inp_hw_init(void)
{
    scanKeys();
}

void lnds_inp_hw_read(lnds_inp_raw_t *raw)
{
    scanKeys();
    raw->held = keysHeld();
    if (raw->held & KEY_TOUCH)
    {
        touchPosition tp;
        touchRead(&tp);
        raw->touch_x = tp.px;
        raw->touch_y = tp.py;
    }
}
