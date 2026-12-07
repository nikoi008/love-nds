// SPDX-License-Identifier: Zlib
//
// love-nds: the DSi cameras (platform layer; DS implementation cam_ds.c,
// host test build: runtime/host/cam_host.c, a moving test pattern).
//
// One frame is 256 x 192 pixels, RGB555 with bit 15 set (the canvas and
// direct-colour texture format), written by DMA into a buffer in main RAM.

#ifndef LNDS_CORE_CAM_H
#define LNDS_CORE_CAM_H

#include <stdbool.h>
#include <stdint.h>

#define LNDS_CAM_W      256
#define LNDS_CAM_H      192

enum { LNDS_CAM_INNER = 0, LNDS_CAM_OUTER = 1 };

// A camera can be used at all (DSi mode).
bool lnds_cam_hw_available(void);

// Power the camera system on (once) and select a camera.
bool lnds_cam_hw_open(int which);
// Power everything off.
void lnds_cam_hw_close(void);

// Start transferring one frame into `buf` (LNDS_CAM_W * LNDS_CAM_H pixels,
// 32-byte aligned). The CPU must not touch buf until the frame is done.
bool lnds_cam_hw_start(uint16_t *buf);
// True once the frame started by lnds_cam_hw_start is complete (and its
// cache lines dropped, so the CPU sees what the DMA wrote).
bool lnds_cam_hw_done(void);
// Abandon a frame in progress.
void lnds_cam_hw_abort(void);

#endif // LNDS_CORE_CAM_H
