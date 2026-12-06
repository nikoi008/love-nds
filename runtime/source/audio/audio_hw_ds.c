// SPDX-License-Identifier: Zlib
//
// love-nds ARM9: audio platform layer for the Nintendo DS (audio_hw.h).

#include <malloc.h>
#include <string.h>

#include <nds.h>

#include "audio/audio_hw.h"

bool lnds_audio_hw_start(lnds_ipc_t *ipc)
{
    // Zero-initialised BSS may still sit dirty in the data cache: write it
    // out now, so that it cannot be written back over what the ARM7 stores
    // later, and drop the lines the ARM7 owns.
    DC_FlushRange(ipc, sizeof(*ipc));
    DC_InvalidateRange(&ipc->stat, sizeof(ipc->stat));
    DC_InvalidateRange(&ipc->mstat, sizeof(ipc->mstat));

    if (!fifoSendValue32(LNDS_FIFO_CHANNEL, (u32)ipc))
        return false;

    // The ARM7 answers within a vblank or two.
    for (int i = 0; i < 120; i++)
    {
        swiWaitForVBlank();
        DC_InvalidateRange(&ipc->stat, sizeof(ipc->stat));
        if (ipc->stat.magic == LNDS_IPC_MAGIC && ipc->stat.version == LNDS_IPC_VERSION)
            return true;
    }
    return false;
}

void lnds_audio_hw_flush(const void *p, size_t n)
{
    DC_FlushRange(p, n);
}

void lnds_audio_hw_invalidate(const void *p, size_t n)
{
    DC_InvalidateRange(p, n);
}

void *lnds_audio_hw_alloc(size_t n)
{
    void *p = memalign(32, (n + 31) & ~(size_t)31);
    if (p != NULL)
    {
        memset(p, 0, n);
        // The zeros must reach RAM: dirty lines written back later would
        // overwrite what the ARM7 stores into the buffer.
        DC_FlushRange(p, n);
    }
    return p;
}
