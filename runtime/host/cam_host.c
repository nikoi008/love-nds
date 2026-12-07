// SPDX-License-Identifier: Zlib
//
// love-nds host test build: a simulated DSi camera (see core/cam.h).
//
// No real camera is used. A frame completes at the first call to
// lnds_cam_hw_done after a start, so one per frame (the DSi delivers about
// 15-30 frames per second): eight
// colour bars, a white square that moves one pixel per frame, and a
// different hue for the inner and the outer camera, so a test can tell
// frames and cameras apart. LNDS_HOST_CAMERA=none makes the camera
// unavailable.

#include <stdlib.h>
#include <string.h>

#include "core/cam.h"

static bool open_, busy;
static int which_, polls;
static unsigned frames;
static uint16_t *frame;

bool lnds_cam_hw_available(void)
{
    const char *e = getenv("LNDS_HOST_CAMERA");
    return !(e != NULL && strcmp(e, "none") == 0);
}

bool lnds_cam_hw_open(int which)
{
    if (!lnds_cam_hw_available())
        return false;
    open_ = true;
    which_ = which;
    return true;
}

void lnds_cam_hw_close(void)
{
    open_ = busy = false;
}

bool lnds_cam_hw_start(uint16_t *buf)
{
    if (!open_ || busy)
        return false;
    frame = buf;
    busy = true;
    polls = 0;
    return true;
}

static uint16_t rgb(int r, int g, int b)
{
    return (uint16_t)(0x8000 | (r & 31) | ((g & 31) << 5) | ((b & 31) << 10));
}

bool lnds_cam_hw_done(void)
{
    if (!busy || ++polls < 1)
        return false;
    static const uint8_t bars[8][3] = {
        { 31, 31, 31 }, { 31, 31, 0 }, { 0, 31, 31 }, { 0, 31, 0 },
        { 31, 0, 31 }, { 31, 0, 0 }, { 0, 0, 31 }, { 0, 0, 0 },
    };
    int sq = (int)(frames % 224);
    for (int y = 0; y < LNDS_CAM_H; y++)
    {
        for (int x = 0; x < LNDS_CAM_W; x++)
        {
            const uint8_t *c = bars[x / 32];
            uint16_t px = which_ == LNDS_CAM_INNER ? rgb(c[0], c[1], c[2])
                                                   : rgb(c[2], c[0], c[1]);
            if (x >= sq && x < sq + 32 && y >= 80 && y < 112)
                px = rgb(31, 31, 31);
            frame[y * LNDS_CAM_W + x] = px;
        }
    }
    frames++;
    busy = false;
    return true;
}

void lnds_cam_hw_abort(void)
{
    busy = false;
}
