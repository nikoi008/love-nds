// SPDX-License-Identifier: Zlib
//
// love-nds: float32 sine and cosine computed with integer arithmetic only.
//
// The ARM946E-S has no FPU: libm's sinf/cosf cost ~30 us per call on the DS
// (soft-float range reduction and polynomial). These take the IEEE-754 bits
// apart, reduce exactly (Payne-Hanek with 256 bits of 2/pi), evaluate the
// polynomials in 31-bit fixed point (64-bit multiplies, ARM mode) and round
// the result back to a float. Absolute error vs the exact sine/cosine is
// below 1e-8 over the whole float range (tests/c/test_fsincos.c), so they
// agree with sinf/cosf to well within 1e-6. Used for Lua's math.sin and
// math.cos on love-nds (lnds/l_math.arm.c).

#ifndef LNDS_CORE_FSINCOS_H
#define LNDS_CORE_FSINCOS_H

float lnds_sinf(float x);
float lnds_cosf(float x);

#endif // LNDS_CORE_FSINCOS_H
