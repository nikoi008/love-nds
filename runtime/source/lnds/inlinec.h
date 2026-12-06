// SPDX-License-Identifier: Zlib
//
// love-nds: included by the C that lovends generates from the --[[C blocks
// in a game's Lua files (docs/inline-c.md). Everything here can be used in
// those blocks.

#ifndef LNDS_LNDS_INLINEC_H
#define LNDS_LNDS_INLINEC_H

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "lua/lauxlib.h"
#include "lua/lua.h"
#include "lua/lualib.h"

// libnds on the DS. The host test build (LNDS_HOST) has no libnds, so code
// that touches the hardware should be inside #ifdef __NDS__.
#ifdef __NDS__
#include <nds.h>
#endif

// Called by the runtime when the Lua state is created; defined by the
// generated lnds_cmods.c. Puts every module into package.preload as c.<name>.
void lnds_open_cmods(lua_State *L);

#endif // LNDS_LNDS_INLINEC_H
