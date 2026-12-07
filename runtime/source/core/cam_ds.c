// SPDX-License-Identifier: Zlib
//
// love-nds: the DSi cameras on the hardware (see core/cam.h).
//
// libnds' camera driver: cameraInit/cameraSelect talk to the ARM7 over
// FIFO_CAMERA (the ARM7 runs installCameraFIFO in DSi mode, arm7/main.c);
// cameraStartTransfer has NDMA copy one preview frame (256 x 192, RGB555)
// from the camera interface into main RAM.

#include <nds.h>

#include "core/cam.h"

#define CAM_NDMA        1               // NDMA channel (no other user in the runtime)
#define FRAME_BYTES     (LNDS_CAM_W * LNDS_CAM_H * 2)

static bool inited;
static bool busy;
static uint16_t *frame;

bool lnds_cam_hw_available(void)
{
    return isDSiMode();
}

bool lnds_cam_hw_open(int which)
{
    if (!isDSiMode())
        return false;
    if (!inited)
    {
        if (!cameraInit())
            return false;
        inited = true;
    }
    return cameraSelect(which == LNDS_CAM_INNER ? CAMERA_INNER : CAMERA_OUTER);
}

void lnds_cam_hw_abort(void)
{
    if (!busy)
        return;
    cameraStopTransfer();
    REG_NDMA_CR(CAM_NDMA) &= ~NDMA_ENABLE;
    busy = false;
}

void lnds_cam_hw_close(void)
{
    lnds_cam_hw_abort();
    if (inited)
    {
        cameraSelect(CAMERA_NONE);
        cameraDeinit();
        inited = false;
    }
}

bool lnds_cam_hw_start(uint16_t *buf)
{
    if (!inited || busy)
        return false;
    // No dirty cache line may be written back over what the DMA stores.
    DC_FlushRange(buf, FRAME_BYTES);
    frame = buf;
    busy = cameraStartTransfer(buf, MCUREG_APT_SEQ_CMD_PREVIEW, CAM_NDMA);
    return busy;
}

bool lnds_cam_hw_done(void)
{
    if (!busy)
        return false;
    if (ndmaBusy(CAM_NDMA) || cameraTransferActive())
        return false;
    cameraStopTransfer();
    DC_InvalidateRange(frame, FRAME_BYTES);
    busy = false;
    return true;
}
