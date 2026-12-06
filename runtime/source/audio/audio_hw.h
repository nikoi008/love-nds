// SPDX-License-Identifier: Zlib
//
// love-nds ARM9: what the audio core needs from the platform. The DS
// implementation (audio_hw_ds.c) sends the shared structure's address to the
// ARM7 and does the data cache maintenance; the host test build
// (runtime/host/audio_hw_host.c) runs the ARM7 driver in the same process.

#ifndef LNDS_AUDIO_AUDIO_HW_H
#define LNDS_AUDIO_AUDIO_HW_H

#include <stdbool.h>
#include <stddef.h>

#include "audio_ipc.h"

// Hand the shared structure to the ARM7 driver and wait until it answers.
// Returns false if it never does.
bool lnds_audio_hw_start(lnds_ipc_t *ipc);

// Write the data cache lines of [p, p + n) to RAM (before the ARM7 reads them).
void lnds_audio_hw_flush(const void *p, size_t n);

// Drop the data cache lines of [p, p + n) (before reading what the ARM7 wrote).
void lnds_audio_hw_invalidate(const void *p, size_t n);

// Aligned allocation for buffers the ARM7 reads or writes.
void *lnds_audio_hw_alloc(size_t n);

#endif // LNDS_AUDIO_AUDIO_HW_H
