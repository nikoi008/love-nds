// SPDX-License-Identifier: Zlib
//
// love-nds: fixed-point helpers.
//
// The Nintendo DS has no FPU, so every floating point operation costs a
// libgcc soft-float call. The renderer therefore keeps its whole transform
// pipeline in fixed point.
//
// Two formats are used:
//
//   lnds_fix16  16.16 signed fixed point, used for the CPU-side transform
//               matrix (translate/rotate/scale accumulation).
//   libnds f32  20.12 signed fixed point, the format the 3D hardware takes
//               for vertex positions and matrices.
//
// lnds_fix16 keeps enough fractional bits that a 256x192 game never loses
// sub-pixel accuracy after a handful of matrix multiplications.

#ifndef LNDS_CORE_FIX_H
#define LNDS_CORE_FIX_H

#include <stdint.h>

typedef int32_t lnds_fix16;

#define LNDS_FIX16_ONE      (1 << 16)
#define LNDS_FIX16_HALF     (1 << 15)

// int -> 16.16
static inline lnds_fix16 lnds_fix_from_int(int v)
{
    return (lnds_fix16)(v * LNDS_FIX16_ONE);
}

// 16.16 -> int, truncated toward zero
static inline int lnds_fix_to_int(lnds_fix16 v)
{
    return (int)(v >> 16);
}

// 16.16 -> int, rounded to the nearest integer
static inline int lnds_fix_round(lnds_fix16 v)
{
    return (int)((v + LNDS_FIX16_HALF) >> 16);
}

// 16.16 multiply. The intermediate is 64-bit; the ARM946E-S has a 32x32->64
// multiplier, so this is a single `smull`, not a software routine.
static inline lnds_fix16 lnds_fix_mul(lnds_fix16 a, lnds_fix16 b)
{
    return (lnds_fix16)(((int64_t)a * (int64_t)b) >> 16);
}

// 16.16 divide. Callers must not pass a zero divisor.
static inline lnds_fix16 lnds_fix_div(lnds_fix16 a, lnds_fix16 b)
{
    return (lnds_fix16)(((int64_t)a * LNDS_FIX16_ONE) / b);
}

// 16.16 -> libnds 20.12 (f32), the format glVertex*/glTranslate expect.
static inline int lnds_fix_to_f32(lnds_fix16 v)
{
    return v >> 4;
}

// libnds 20.12 (f32) -> 16.16
static inline lnds_fix16 lnds_fix_from_f32(int v)
{
    return (lnds_fix16)(v * 16);
}

// Integer square root, used by the rasteriser helpers (circle radii,
// line widths). No floating point, no libm.
static inline uint32_t lnds_isqrt(uint32_t n)
{
    uint32_t root = 0;
    uint32_t bit = 1u << 30;

    while (bit > n)
        bit >>= 2;

    while (bit != 0)
    {
        if (n >= root + bit)
        {
            n -= root + bit;
            root = (root >> 1) + bit;
        }
        else
        {
            root >>= 1;
        }
        bit >>= 2;
    }
    return root;
}

#endif // LNDS_CORE_FIX_H
