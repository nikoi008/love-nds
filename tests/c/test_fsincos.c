// SPDX-License-Identifier: Zlib
//
// Accuracy test for core/fsincos.arm.c (math.sin / math.cos on love-nds):
// compares lnds_sinf / lnds_cosf with libm's double sin / cos (the exact
// value, rounded) and with sinf / cosf.
//
//   cc -O2 -I runtime/source tests/c/test_fsincos.c runtime/source/core/fsincos.arm.c -lm
//   ./a.out [all]     "all": every float with 2^-12 <= |x| < 2^16 (slow)
//
// Limit: |result - exact| <= 1e-6 (it is ~1e-8 in practice). The exact
// value: for |x| < 2^16 libm's double sin / cos; above, libm may reduce huge
// arguments badly (MinGW's sin(1e10) is 0), so x is reduced here with a
// plain long multiplication of the significand by 2/pi (big-number limbs,
// independent of the windowed reduction in fsincos.arm.c), then the double
// sin / cos of the remainder is taken.

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/fsincos.h"

#define LIMIT 1e-6

static double max_err_s, max_err_c, max_vs_sinf, max_vs_cosf;
static float worst_s, worst_c;
static long n_checked, n_fail, n_ulp0, n_ulp1;

// 2/pi * 2^256 (checked against a 400-bit pi computed with Machin's formula).
static const uint32_t ref_2pi[8] = {
    0xA2F9836E, 0x4E441529, 0xFC2757D1, 0xF534DDC0,
    0xDB629599, 0x3C439041, 0xFE5163AB, 0xDEBBC561,
};

// sin / cos of |x| for |x| >= 2^16 (finite).
static void ref_large(float x, double *rs, double *rc)
{
    uint32_t u;
    memcpy(&u, &x, sizeof(u));
    uint32_t m = (u & 0x7FFFFFu) | 0x800000u;
    int e = (int)((u >> 23) & 0xFF) - 150;          // |x| = m * 2^e
    // prod = m * ref_2pi as 9 limbs, least significant first: |x| * 2/pi =
    // prod * 2^(e - 256).
    uint32_t prod[9] = { 0 };
    uint64_t carry = 0;
    for (int i = 0; i < 8; i++)
    {
        uint64_t t = (uint64_t)m * ref_2pi[7 - i] + carry;
        prod[i] = (uint32_t)t;
        carry = t >> 32;
    }
    prod[8] = (uint32_t)carry;
    // bit b of prod has weight 2^(b + e - 256); the units bit is b0 = 256 - e.
    int b0 = 256 - e;
    int q = 0;
    for (int k = 0; k < 2; k++)
    {
        int b = b0 + k;
        if (b >= 0 && b < 288)
            q |= (int)((prod[b >> 5] >> (b & 31)) & 1) << k;
    }
    double frac = 0, w = 0.5;
    for (int b = b0 - 1; b >= 0 && b >= b0 - 80; b--, w *= 0.5)
    {
        if (b < 288 && ((prod[b >> 5] >> (b & 31)) & 1))
            frac += w;
    }
    double r = frac * 1.57079632679489661923;       // in [0, pi/2)
    double s = sin(r), c = cos(r);
    switch (q)
    {
        case 0: *rs = s; *rc = c; break;
        case 1: *rs = c; *rc = -s; break;
        case 2: *rs = -s; *rc = -c; break;
        default: *rs = -c; *rc = s; break;
    }
    if (u >> 31)
        *rs = -*rs;
}

static float from_bits(uint32_t u)
{
    float f;
    memcpy(&f, &u, sizeof(f));
    return f;
}

static uint32_t bits(float f)
{
    uint32_t u;
    memcpy(&u, &f, sizeof(u));
    return u;
}

static void check(float x)
{
    float s = lnds_sinf(x), c = lnds_cosf(x);
    double rs, rc;
    if (fabsf(x) < 65536.0f)
    {
        rs = sin((double)x);
        rc = cos((double)x);
    }
    else
    {
        ref_large(x, &rs, &rc);
    }
    double es = fabs((double)s - rs), ec = fabs((double)c - rc);
    if (es > max_err_s) { max_err_s = es; worst_s = x; }
    if (ec > max_err_c) { max_err_c = ec; worst_c = x; }
    if (fabsf(x) < 65536.0f)
    {
        // libm's float functions (only where its double ones are reliable)
        double vs = fabs((double)s - (double)sinf(x)), vc = fabs((double)c - (double)cosf(x));
        if (vs > max_vs_sinf) max_vs_sinf = vs;
        if (vc > max_vs_cosf) max_vs_cosf = vc;
    }
    // distance in float steps from the correctly rounded result
    uint32_t a = bits(s), b = bits((float)rs);
    long d = labs((long)(int32_t)a - (long)(int32_t)b);
    if (d == 0) n_ulp0++; else if (d == 1) n_ulp1++;
    if (es > LIMIT || ec > LIMIT || s != s || c != c)
    {
        if (n_fail++ < 10)
            printf("FAIL x=%.9g (0x%08x): sin %.9g vs %.9g, cos %.9g vs %.9g\n",
                   x, (unsigned)bits(x), s, rs, c, rc);
    }
    n_checked++;
}

int main(int argc, char **argv)
{
    int all = argc > 1 && strcmp(argv[1], "all") == 0;

    // special values
    float specials[] = { 0.0f, -0.0f, 1e-30f, -1e-30f, 1e-45f, 0.5f, 1.0f, -1.0f,
                         0.78539816f, 0.78539819f, 1.5707964f, 3.1415927f, -3.1415927f,
                         6.2831855f, 100.0f, 1000.0f, 12345.678f, 1e6f, 1e10f, 1e20f,
                         3.4028235e38f, -3.4028235e38f };
    for (size_t i = 0; i < sizeof(specials) / sizeof(specials[0]); i++)
        check(specials[i]);
    if (bits(lnds_sinf(-0.0f)) != 0x80000000u || lnds_cosf(0.0f) != 1.0f)
    {
        printf("FAIL: sin(-0) or cos(0)\n");
        n_fail++;
    }
    if (!isnan(lnds_sinf(INFINITY)) || !isnan(lnds_cosf(-INFINITY)) || !isnan(lnds_sinf(NAN)))
    {
        printf("FAIL: inf/nan\n");
        n_fail++;
    }

    // random bit patterns over the whole finite range, and random values in
    // the ranges games use
    srand(12345);
    for (long i = 0; i < 2000000; i++)
    {
        uint32_t u = ((uint32_t)rand() << 17) ^ ((uint32_t)rand() << 3) ^ (uint32_t)rand();
        if ((u & 0x7F800000u) == 0x7F800000u)
            continue;
        check(from_bits(u));
        check((float)rand() / RAND_MAX * 20.0f - 10.0f);
        check((float)rand() / RAND_MAX * 2000.0f - 1000.0f);
    }

    if (all)
    {
        // every float with 2^-12 <= |x| < 2^16
        for (uint32_t u = 0x39800000u; u < 0x47800000u; u++)
        {
            check(from_bits(u));
            check(from_bits(u | 0x80000000u));
        }
    }

    printf("fsincos: %ld values, max |error| sin %.3g (x=%.9g) cos %.3g (x=%.9g)\n",
           n_checked, max_err_s, worst_s, max_err_c, worst_c);
    printf("fsincos: max |difference| to sinf %.3g, to cosf %.3g (|x| < 2^16); sin correctly rounded "
           "%.2f%%, within 1 step %.2f%%\n", max_vs_sinf, max_vs_cosf,
           100.0 * n_ulp0 / n_checked, 100.0 * (n_ulp0 + n_ulp1) / n_checked);
    printf("fsincos: %s\n", n_fail ? "FAILED" : "ok");
    return n_fail ? 1 : 0;
}
