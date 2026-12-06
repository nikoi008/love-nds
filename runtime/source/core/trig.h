// SPDX-License-Identifier: Zlib
//
// love-nds: portable fixed-point sine/cosine.
//
// Angles are binary angles: LNDS_ANGLE_TURN units per full turn (the same
// unit libnds uses). Results are 16.16 fixed point. The implementation is a
// 257-entry quarter-wave table with linear interpolation (max error ~5e-6),
// shared by the DS build and the host test build so both produce identical
// geometry.

#ifndef LNDS_CORE_TRIG_H
#define LNDS_CORE_TRIG_H

#include "core/fix.h"

#define LNDS_ANGLE_TURN     32768
#define LNDS_ANGLE_QUARTER  (LNDS_ANGLE_TURN / 4)

lnds_fix16 lnds_sin(int angle);
lnds_fix16 lnds_cos(int angle);

// Radians (Lua number) -> binary angle, wrapped to [0, LNDS_ANGLE_TURN).
int lnds_angle_from_radians(float rad);

#endif // LNDS_CORE_TRIG_H
