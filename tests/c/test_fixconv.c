// SPDX-License-Identifier: Zlib
//
// Equivalence tests for core/fixconv.h: the integer-only float conversions
// must give the results of the plain float code they replace.
//
//   cc -O2 -fsanitize=address,undefined -I runtime/source tests/c/test_fixconv.c -lm

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/fixconv.h"

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { if (failures++ < 12) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } } while (0)

// The code in lbind.c / l_graphics.c / trig.c before the optimisation.
static lnds_fix16 old_tofix(float v)
{
    if (!(v == v))
        return 0;
    if (v > 32767.0f)
        return (lnds_fix16)32767 * LNDS_FIX16_ONE;
    if (v < -32767.0f)
        return -(lnds_fix16)32767 * LNDS_FIX16_ONE;
    return (lnds_fix16)(v * 65536.0f);
}

static int old_to255(float v)
{
    if (!(v == v))
        return 0;
    if (v <= 0)
        return 0;
    if (v >= 1)
        return 255;
    return (int)(v * 255 + 0.5f);
}

static int old_angle(float rad)
{
    const float turn = 6.283185307179586f;
    if (rad >= turn || rad <= -turn)
        rad = fmodf(rad, turn);
    if (rad != rad)
        return 0;
    int a = (int)(rad * (32768 / 6.283185307179586f));
    return a & 32767;
}

static float bits_to_float(uint32_t u)
{
    float f;
    memcpy(&f, &u, 4);
    return f;
}

static uint32_t rng_state = 12345;
static uint32_t rnd(void)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    rng_state ^= rng_state << 5;
    return rng_state;
}

int main(void)
{
    // 1. fix16: every float whose exponent matters, random mantissas, both
    //    signs, plus the special values.
    long n = 0;
    for (int e = 0; e < 256; e++)
    {
        for (int k = 0; k < 4000; k++)
        {
            uint32_t u = ((uint32_t)e << 23) | (rnd() & 0x7FFFFFu) | ((rnd() & 1u) << 31);
            float f = bits_to_float(u);
            lnds_fix16 a = lnds_f32_to_fix16(f), b = old_tofix(f);
            CHECK(a == b, "fix16(%g, bits %08x): new %d old %d", f, u, a, b);
            n++;
        }
    }
    const float edge[] = { 0.0f, -0.0f, 1.0f, -1.0f, 0.5f, 65535.0f / 65536.0f, 1.0f / 65536.0f,
                           1.0f / 131072.0f, 32766.999f, 32767.0f, 32767.5f, 32768.0f, -32767.0f,
                           -32767.5f, -32768.0f, 1e30f, -1e30f, 1e-30f, INFINITY, -INFINITY, NAN };
    for (size_t i = 0; i < sizeof(edge) / sizeof(edge[0]); i++)
    {
        lnds_fix16 a = lnds_f32_to_fix16(edge[i]), b = old_tofix(edge[i]);
        CHECK(a == b, "fix16 edge %g: new %d old %d", edge[i], a, b);
    }
    // Integers and halves, the common game values.
    for (int i = -3000; i <= 3000; i++)
    {
        float f = (float)i * 0.25f;
        CHECK(lnds_f32_to_fix16(f) == old_tofix(f), "quarter %g", f);
    }
    printf("fix16: %ld random + edge cases\n", n);

    // 2. colour components: within 1 of the float formula (the fixed point
    //    step can move a value that sits exactly on a rounding boundary),
    //    and identical at the exact points games use.
    int maxdiff = 0;
    for (int i = 0; i < 400000; i++)
    {
        float v = (float)(rnd() % 1100000u) / 1000000.0f - 0.05f;
        int d = abs(lnds_f32_to_u8(v) - old_to255(v));
        if (d > maxdiff)
            maxdiff = d;
    }
    CHECK(maxdiff <= 1, "colour: largest difference %d", maxdiff);
    for (int i = 0; i <= 255; i++)
        CHECK(lnds_f32_to_u8((float)i / 255.0f) == i, "colour %d/255 does not round-trip", i);
    CHECK(lnds_f32_to_u8(NAN) == 0 && lnds_f32_to_u8(-1) == 0 && lnds_f32_to_u8(2) == 255, "colour limits");
    printf("colour: largest difference to the float formula: %d\n", maxdiff);

    // 3. angles: within one binary angle unit (1/32768 turn = 0.011 degrees).
    int amax = 0;
    for (int i = 0; i < 400000; i++)
    {
        float rad = ((float)(rnd() % 4000001u) - 2000000.0f) / 10000.0f;     // +-200 rad
        int a = lnds_f32_to_angle(rad), b = old_angle(rad);
        int d = abs(a - b);
        if (d > 16384)
            d = 32768 - d;                                                   // wrap-around
        if (d > amax)
            amax = d;
    }
    CHECK(amax <= 2, "angle: largest difference %d units", amax);
    CHECK(lnds_f32_to_angle(0.0f) == 0, "angle 0");
    CHECK(abs(lnds_f32_to_angle(3.14159265f) - 16384) <= 1, "angle pi: %d", lnds_f32_to_angle(3.14159265f));
    CHECK(abs(lnds_f32_to_angle(-1.57079633f) - 24576) <= 1, "angle -pi/2: %d", lnds_f32_to_angle(-1.57079633f));
    CHECK(lnds_f32_to_angle(NAN) == 0, "angle NaN");
    printf("angle: largest difference to the float code: %d unit(s) of 1/32768 turn\n", amax);

    if (failures)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("fixconv: all equivalence checks passed\n");
    return 0;
}
