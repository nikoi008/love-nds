// SPDX-License-Identifier: Zlib
//
// love-nds: DTEX texture files (docs/07-formats.md, section 7.2). Portable.

#ifndef LNDS_GFX_DTEX_H
#define LNDS_GFX_DTEX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "gfx/r3d.h"

typedef struct
{
    r3d_fmt_t fmt;
    bool color0_transparent;
    uint16_t tex_w, tex_h;
    uint16_t img_w, img_h;
    uint16_t pal_count;
    const uint16_t *pal;        // points into the file data
    const uint8_t *texels;      // points into the file data
    uint32_t texel_bytes;
} lnds_dtex_t;

// Parse a DTEX file held in memory (4-byte aligned). Returns NULL on
// success, or a static error message.
const char *lnds_dtex_parse(const uint8_t *data, size_t size, lnds_dtex_t *out);

// Upload a parsed DTEX with extra R3D_TEX_* flags (repeat/mirror). Returns
// false if VRAM is exhausted.
bool lnds_dtex_upload(const lnds_dtex_t *d, r3d_texture_t *tex, unsigned flags);

// RGB555 colour (bit 15 = visible) of texel (x, y), for CPU-side scans
// such as image-font glyph detection.
uint16_t lnds_dtex_pixel(const lnds_dtex_t *d, int x, int y);

#endif // LNDS_GFX_DTEX_H
