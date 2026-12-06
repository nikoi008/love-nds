// SPDX-License-Identifier: Zlib
//
// love-nds: float32 sine and cosine in integer arithmetic (see fsincos.h).
//
// x = m * 2^E (m the 24-bit significand). For |x| < pi/4 the argument is
// used as it is; otherwise x * 2/pi is computed exactly enough with a window
// of a 256-bit 2/pi (Payne-Hanek), giving the quadrant q and the remainder
// r in [-pi/4, pi/4]. sin(r) and cos(r) are Taylor polynomials (truncation
// error < 2e-9 on that interval) evaluated in Q31 fixed point; sin keeps r
// itself in Q62 so small results keep their precision. ARM mode: the
// 32x32->64 multiplies are single instructions.

#include <stdint.h>
#include <string.h>

#include "core/fsincos.h"
#include "core/hot.h"

// floor(2/pi * 2^256), most significant word first.
static const uint32_t two_over_pi[8] = {
    0xA2F9836E, 0x4E441529, 0xFC2757D1, 0xF534DDC0,
    0xDB629599, 0x3C439041, 0xFE5163AB, 0xDEBBC561,
};

// pi/2 * 2^62, split into 32-bit halves.
#define PIO2_HI     0x6487ED51u
#define PIO2_LO     0x10B4611Au

// Taylor coefficients in Q31.
#define S3  (-357913941)        // -1/3!
#define S5  17895697            // 1/5!
#define S7  (-426088)           // -1/7!
#define S9  5918                // 1/9!
#define C2  (-1073741824)       // -1/2!
#define C4  89478485            // 1/4!
#define C6  (-2982616)          // -1/6!
#define C8  53261               // 1/8!
#define C10 (-592)              // -1/10!

#define PIO4_BITS   0x3F490FDBu  // float(pi/4)
#define SMALL_BITS  0x39800000u  // 2^-12

static inline int32_t mul31(int32_t a, int32_t b)
{
    return (int32_t)(((int64_t)a * b) >> 31);
}

static inline float from_bits(uint32_t u)
{
    float f;
    memcpy(&f, &u, sizeof(f));
    return f;
}

// v * 2^-frac rounded to the nearest float (ties to even), negated if neg
// (on the bits: no soft-float call). |v| >= 1 or 0.
static float fix_to_float(int64_t v, int frac, int neg)
{
    if (v == 0)
        return 0.0f;
    uint32_t sign = neg ? 0x80000000u : 0;
    uint64_t m = (uint64_t)v;
    if (v < 0)
    {
        sign ^= 0x80000000u;
        m = -m;
    }
    int msb = 63 - __builtin_clzll(m);
    int sh = msb - 23;
    uint32_t mant;
    if (sh > 0)
    {
        uint64_t rem = m & (((uint64_t)1 << sh) - 1);
        uint64_t half = (uint64_t)1 << (sh - 1);
        mant = (uint32_t)(m >> sh);
        if (rem > half || (rem == half && (mant & 1)))
        {
            mant++;
            if (mant == (1u << 24))
            {
                mant >>= 1;
                msb++;
            }
        }
    }
    else
    {
        mant = (uint32_t)m << -sh;
    }
    return from_bits(sign | ((uint32_t)(msb - frac + 127) << 23) | (mant & 0x7FFFFFu));
}

// Add p * 2^sh (sh in (-64, 98)) to the 128-bit number hi:lo.
static inline void add_shifted(uint64_t *hi, uint64_t *lo, uint64_t p, int sh)
{
    uint64_t h, l;
    if (sh >= 64)
    {
        h = p << (sh - 64);
        l = 0;
    }
    else if (sh > 0)
    {
        h = p >> (64 - sh);
        l = p << sh;
    }
    else
    {
        h = 0;
        l = p >> -sh;
    }
    *lo += l;
    *hi += h + (*lo < l);
}

// |x| (bits u, |x| >= pi/4, finite) -> quadrant (0..3) and the remainder
// r in [-pi/4, pi/4] as Q62.
static int reduce(uint32_t u, int64_t *r62)
{
    uint64_t m = (u & 0x7FFFFFu) | 0x800000u;
    int e = (int)(u >> 23) - 150;               // |x| = m * 2^e, e in [-24, 104]

    // x * 2/pi * 2^96 mod 2^98: 2 quadrant bits and 96 fraction bits. Word
    // j of 2/pi contributes m * w[j] * 2^(e + 64 - 32j); words above the
    // window only add multiples of 4 quarter turns, words below it less
    // than 2^-96.
    uint64_t hi = 0, lo = 0;
    for (int j = 0; j < 8; j++)
    {
        int sh = e + 64 - 32 * j;
        if (sh >= 98)
            continue;
        if (sh <= -56)
            break;
        add_shifted(&hi, &lo, m * two_over_pi[j], sh);
    }
    int q = (int)(hi >> 32) & 3;
    uint64_t f = (hi << 32) | (lo >> 32);       // fraction of a quarter turn, Q64
    if (f >> 63)
        q = (q + 1) & 3;                        // nearest quadrant: f - 1
    int64_t s = (int64_t)f;                     // signed fraction in [-0.5, 0.5)

    // r = s * pi/2 / 2^64, in Q62.
    int32_t s_hi = (int32_t)(s >> 32);
    uint32_t s_lo = (uint32_t)s;
    int64_t a = (int64_t)s_hi * (int64_t)PIO2_HI;
    int64_t b = ((int64_t)s_hi * (int64_t)PIO2_LO) >> 32;
    int64_t c = (int64_t)(((uint64_t)s_lo * PIO2_HI) >> 32);
    *r62 = a + b + c;
    return q;
}

// sin(r) as Q62, r62 in [-pi/4, pi/4].
static int64_t sin_q62(int64_t r62)
{
    int32_t r = (int32_t)(r62 >> 31);
    int32_t z = mul31(r, r);
    int32_t p = S9;
    p = S7 + mul31(z, p);
    p = S5 + mul31(z, p);
    p = S3 + mul31(z, p);
    int32_t corr = mul31(r, mul31(z, p));       // r^3 * (-1/6 + ...)
    return r62 + ((int64_t)corr << 31);
}

// cos(r) as Q31 (up to 2^31), r62 in [-pi/4, pi/4].
static int64_t cos_q31(int64_t r62)
{
    int32_t r = (int32_t)(r62 >> 31);
    int32_t z = mul31(r, r);
    int32_t p = C10;
    p = C8 + mul31(z, p);
    p = C6 + mul31(z, p);
    p = C4 + mul31(z, p);
    p = C2 + mul31(z, p);
    return ((int64_t)1 << 31) + mul31(z, p);
}

// sin (want_cos = 0) or cos (1) of x.
LNDS_HOT(fsincos) static float fsincos(float x, int want_cos)
{
    uint32_t u;
    memcpy(&u, &x, sizeof(u));
    uint32_t sign = u & 0x80000000u;
    uint32_t a = u & 0x7FFFFFFFu;

    if (a >= 0x7F800000u)
        return x - x;                           // inf, NaN -> NaN (as libm)
    if (a < SMALL_BITS)
        return want_cos ? 1.0f : x;             // exact after rounding (and +-0)

    int64_t r62;
    int q = 0;
    if (a < PIO4_BITS)
    {
        int e = (int)(a >> 23) - 150;           // in [-36, -24]: r = m * 2^e
        r62 = (int64_t)((a & 0x7FFFFFu) | 0x800000u) << (e + 62);
    }
    else
    {
        q = reduce(a, &r62);
    }

    // sin(|x|) = sin r, cos r, -sin r, -cos r for q = 0..3; cos(|x|) is the
    // same one quadrant later. sin is odd, cos even.
    int k = (q + want_cos) & 3;
    int neg = (k >> 1) ^ (want_cos ? 0 : (sign != 0));
    if (k & 1)
        return fix_to_float(cos_q31(r62), 31, neg);
    return fix_to_float(sin_q62(r62), 62, neg);
}

float lnds_sinf(float x)
{
    return fsincos(x, 0);
}

float lnds_cosf(float x)
{
    return fsincos(x, 1);
}
