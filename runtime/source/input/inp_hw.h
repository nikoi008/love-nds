// SPDX-License-Identifier: Zlib
//
// love-nds: input hardware interface (DS: inp_hw_ds.c, host: scripted).

#ifndef LNDS_INPUT_INP_HW_H
#define LNDS_INPUT_INP_HW_H

#include <stdint.h>

typedef struct
{
    uint32_t held;          // LNDS_BTN_* bits currently down
    int touch_x, touch_y;   // valid while LNDS_BTN_TOUCH is held
} lnds_inp_raw_t;

void lnds_inp_hw_init(void);
void lnds_inp_hw_read(lnds_inp_raw_t *raw);

#endif // LNDS_INPUT_INP_HW_H
