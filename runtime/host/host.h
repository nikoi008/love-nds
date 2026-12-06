// SPDX-License-Identifier: Zlib
//
// love-nds host test build: declarations shared by runtime/host/*.c.
//
// The host build compiles the portable runtime (bindings, renderer geometry,
// input mapping, filesystem, Lua) for the development machine, replacing the
// DS-only files (*_ds.c, main.c) with simulations. It is a test tool, not an
// emulator: it checks logic and API behaviour; timing, memory sizes (64-bit
// pointers) and DS hardware details are not representative.

#ifndef LNDS_HOST_HOST_H
#define LNDS_HOST_HOST_H

#include <stdbool.h>
#include <stdint.h>

// r3d_soft.c
typedef struct
{
    int polys;              // polygons the "hardware" received last frame
    long verts;             // vertices the "hardware" received last frame
    bool overflow;          // more than the DS could hold
} host_frame_stats_t;

const uint16_t *host_framebuffer(void);     // 256x192 RGB555, row-major
const host_frame_stats_t *host_frame_stats(void);

// plat_host.c
void host_set_game_root(const char *dir);
void host_set_save_root(const char *dir);   // simulated SD card (none by default)
bool host_main_on_bottom(void);
// Dual-screen mode: the last picture of the top (0) / bottom (1) screen, or
// NULL if that scene was never drawn.
const uint16_t *host_screen_image(int which);
unsigned long host_vblanks(void);
void host_console_reset(void);
// 32x24 text of the emulated bottom-screen console (24 lines, '\n'-separated)
const char *host_console_text(void);

// inp_host.c
bool host_input_load(const char *path);
void host_input_set_frame(int frame);

// snd7_hw_host.c: the ARM7 sound chip model. host_audio_vblank runs the real
// ARM7 driver (arm7/snd7.c) and then plays one frame of audio.
void host_audio_vblank(void);
// wav_path: stereo 32768 Hz mix of everything played; tap_prefix: raw samples
// each hardware channel consumed, as <prefix>_chN.raw (16-bit mono, no gain).
void host_audio_capture(const char *wav_path, const char *tap_prefix);
void host_audio_finish(void);

// png.c
bool host_write_png(const char *path, const uint16_t *fb, int w, int h);

#endif // LNDS_HOST_HOST_H
