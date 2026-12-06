// SPDX-License-Identifier: Zlib
//
// love-nds: monotonic clock.
//
// Hardware timers 2+3 run cascaded at BUS_CLOCK/1024 (~32.7 kHz, ~30.6 us
// per tick) and form a 32-bit counter that wraps after ~36 hours. Timers 0+1
// stay free for cpuStartTiming() profiling.
//
// Time is kept in integer microseconds; it is only converted to a Lua
// float (32-bit with LUA_32BITS) at the API boundary, as seconds since boot.

#ifndef LNDS_CORE_CLOCK_H
#define LNDS_CORE_CLOCK_H

#include <stdint.h>

void lnds_clock_init(void);

// Microseconds since lnds_clock_init().
uint64_t lnds_clock_us(void);

// High-resolution free-running counter for the profiler. DS: timers 0 and 1
// cascaded at the bus clock (33.5 MHz, wraps after ~128 s); host: real
// microseconds. Only differences are meaningful.
void lnds_clock_hires_start(void);
uint32_t lnds_clock_hires(void);
uint32_t lnds_clock_hires_hz(void);

#endif // LNDS_CORE_CLOCK_H
