// SPDX-License-Identifier: Zlib
//
// love-nds ARM7: sound driver core (portable; hardware is in snd7_hw.h).

#ifndef LNDS_ARM7_SND7_H
#define LNDS_ARM7_SND7_H

#include "audio_ipc.h"

// Called once, with the address the ARM9 sent over the FIFO.
void snd7_init(lnds_ipc_t *ipc);

// Called once per vertical blank: applies the ARM9's commands, keeps the
// music stream filled, and publishes the status.
void snd7_vblank(void);

#endif // LNDS_ARM7_SND7_H
