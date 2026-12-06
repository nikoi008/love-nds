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

// One microphone sample (signed 16 bit), from the timer interrupt of
// snd7_hw_mic_start(). Stores it into the ARM9's ring.
void snd7_mic_sample(int16_t s);

#endif // LNDS_ARM7_SND7_H
