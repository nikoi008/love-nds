// SPDX-License-Identifier: Zlib
//
// love-nds: monotonic clock for the Nintendo DS (see core/clock.h).

#include <nds.h>

#include "core/clock.h"

#define CLOCK_HZ    (BUS_CLOCK / 1024)

void lnds_clock_init(void)
{
    TIMER_CR(2) = 0;
    TIMER_CR(3) = 0;
    TIMER_DATA(2) = 0;
    TIMER_DATA(3) = 0;
    TIMER_CR(3) = TIMER_ENABLE | TIMER_CASCADE;
    TIMER_CR(2) = TIMER_ENABLE | TIMER_DIV_1024;
}

static uint32_t read_ticks(void)
{
    // Read high, low, high again so a carry between the reads is detected.
    uint16_t hi, lo, hi2;
    do
    {
        hi = TIMER_DATA(3);
        lo = TIMER_DATA(2);
        hi2 = TIMER_DATA(3);
    } while (hi != hi2);
    return ((uint32_t)hi << 16) | lo;
}

uint64_t lnds_clock_us(void)
{
    return (uint64_t)read_ticks() * 1000000u / CLOCK_HZ;
}

// --- high-resolution counter (profiler) --------------------------------------

void lnds_clock_hires_start(void)
{
    TIMER_CR(0) = 0;
    TIMER_CR(1) = 0;
    TIMER_DATA(0) = 0;
    TIMER_DATA(1) = 0;
    TIMER_CR(1) = TIMER_ENABLE | TIMER_CASCADE;
    TIMER_CR(0) = TIMER_ENABLE | TIMER_DIV_1;
}

uint32_t lnds_clock_hires(void)
{
    uint16_t hi, lo, hi2;
    do
    {
        hi = TIMER_DATA(1);
        lo = TIMER_DATA(0);
        hi2 = TIMER_DATA(1);
    } while (hi != hi2);
    return ((uint32_t)hi << 16) | lo;
}

uint32_t lnds_clock_hires_hz(void)
{
    return BUS_CLOCK;
}
