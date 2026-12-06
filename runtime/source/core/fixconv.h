// SPDX-License-Identifier: Zlib
//
// love-nds: float32 -> fixed point conversions without floating point.
//
// The ARM946E-S has no FPU, so every float multiply, add or compare is a call
// into a software library (tens of cycles each). Lua numbers are float32 in
// this runtime (LUA_32BITS), and the bindings convert several of them for
// every draw call: coordinates, scales, colours, angles. These functions do
// the conversions by reading the IEEE-754 bits directly, using integer
// instructions only. 16.16 conversion is identical to the straightforward
// float code; colours may differ by 1/255 and angles by 2/32768 of a turn
// (tests/c/test_fixconv.c checks that over millions of values).

#ifndef LNDS_CORE_FIXCONV_H
#define LNDS_CORE_FIXCONV_H

#include <stdint.h>
#include <string.h>

#include "core/fix.h"

// Largest coordinate magnitude, in pixels, that survives the conversion.
#define LNDS_FIX_MAX_COORD  32767

// float32 -> 16.16, truncated toward zero, saturating at +-32767.0. NaN -> 0.
static inline lnds_fix16 lnds_f32_to_fix16(float f)
{
    uint32_t u;
    memcpy(&u, &f, sizeof(u));
    int exp = (int)((u >> 23) & 0xFFu) - 127;       // unbiased exponent
    uint32_t mant = (u & 0x7FFFFFu) | 0x800000u;    // 1.xxx as a 24-bit integer
    const uint32_t max = (uint32_t)LNDS_FIX_MAX_COORD * 65536u;
    uint32_t mag;

    if (exp >= 15)                                  // |f| >= 32768, inf, NaN
    {
        if (exp == 128 && (u & 0x7FFFFFu))
            return 0;                               // NaN
        mag = max;
    }
    else if (exp >= 7)                              // value * 65536 = mant << (exp - 7)
    {
        mag = mant << (exp - 7);
        if (mag > max)
            mag = max;
    }
    else if (exp >= -24)                            // value * 65536 = mant >> (7 - exp)
    {
        mag = mant >> (7 - exp);
    }
    else
    {
        mag = 0;                                    // below 2^-16 (and denormals)
    }
    return (u >> 31) ? -(lnds_fix16)mag : (lnds_fix16)mag;
}

// A colour component in 0..1 -> 0..255, rounded to nearest, clamped.
static inline int lnds_f32_to_u8(float v)
{
    lnds_fix16 f = lnds_f32_to_fix16(v);
    if (f <= 0)
        return 0;
    if (f >= LNDS_FIX16_ONE)
        return 255;
    return (int)(((uint32_t)f * 255u + 32768u) >> 16);
}

// 32768 / (2 pi) in 16.16: binary angle units per radian.
#define LNDS_ANGLE_PER_RAD_16   341782638LL

// Radians -> binary angle in [0, 32768) (see core/trig.h). Angles beyond
// +-32767 rad saturate; float32 has no fraction of a turn left there anyway.
static inline int lnds_f32_to_angle(float rad)
{
    int64_t r = lnds_f32_to_fix16(rad);
    return (int)((r * LNDS_ANGLE_PER_RAD_16) >> 32) & 0x7FFF;
}

#endif // LNDS_CORE_FIXCONV_H
