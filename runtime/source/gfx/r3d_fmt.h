// SPDX-License-Identifier: Zlib
//
// love-nds: DS texture formats (portable; no libnds include, so the
// bindings can use them without pulling <nds.h> into their namespace).

#ifndef LNDS_GFX_R3D_FMT_H
#define LNDS_GFX_R3D_FMT_H

#include <stdbool.h>

// Texture formats. The values are the DS hardware format numbers (and the
// libnds GL_TEXTURE_TYPE_ENUM values), so they can be passed straight
// through.
typedef enum
{
    R3D_FMT_A3I5   = 1,     // 8 bpp: 5-bit palette index + 3-bit alpha
    R3D_FMT_PAL4   = 2,     // 2 bpp, 4-colour palette
    R3D_FMT_PAL16  = 3,     // 4 bpp, 16-colour palette
    R3D_FMT_PAL256 = 4,     // 8 bpp, 256-colour palette
    R3D_FMT_A5I3   = 6,     // 8 bpp: 3-bit palette index + 5-bit alpha
    R3D_FMT_DIRECT = 7,     // 16 bpp RGB555, bit 15 = opaque
} r3d_fmt_t;

// Bits per texel of a format, and the palette size it addresses.
static inline int r3d_fmt_bpp(r3d_fmt_t f)
{
    switch (f)
    {
        case R3D_FMT_PAL4:   return 2;
        case R3D_FMT_PAL16:  return 4;
        case R3D_FMT_DIRECT: return 16;
        default:             return 8;
    }
}

static inline int r3d_fmt_palette_size(r3d_fmt_t f)
{
    switch (f)
    {
        case R3D_FMT_PAL4:   return 4;
        case R3D_FMT_PAL16:  return 16;
        case R3D_FMT_PAL256: return 256;
        case R3D_FMT_A3I5:   return 32;
        case R3D_FMT_A5I3:   return 8;
        default:             return 0;
    }
}

// A3I5 and A5I3 textures make a polygon translucent on the DS (it is
// rendered in the translucent pass), whatever the polygon alpha is.
static inline bool r3d_fmt_is_translucent(r3d_fmt_t f)
{
    return f == R3D_FMT_A3I5 || f == R3D_FMT_A5I3;
}

// Texture creation flags.
#define R3D_TEX_COLOR0      (1u << 0)   // palette index 0 is transparent
#define R3D_TEX_REPEAT_S    (1u << 1)   // repeat horizontally
#define R3D_TEX_REPEAT_T    (1u << 2)   // repeat vertically
#define R3D_TEX_MIRROR_S    (1u << 3)   // mirror on every horizontal repeat
#define R3D_TEX_MIRROR_T    (1u << 4)   // mirror on every vertical repeat

#endif // LNDS_GFX_R3D_FMT_H
