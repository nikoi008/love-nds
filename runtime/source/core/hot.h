// SPDX-License-Identifier: Zlib
//
// love-nds: LNDS_HOT(name) puts a function in ITCM, the ARM9's zero-wait
// instruction memory, as ARM code. For the short functions that run on every
// call from Lua into love.* (argument checks, table lookups, the call
// itself, the per-draw renderer path): in main RAM they compete with
// everything else for the 8 KB instruction cache. Calls from main RAM reach
// them through linker veneers. ITCM is 32 KB in total (luaV_execute uses
// about 14 KB): keep this for small, hot functions. Same definition as in
// lua/luaconf.h; does nothing on the host or with LNDS_NO_ITCM.

#ifndef LNDS_HOT
#if defined(__NDS__) && defined(ARM9) && !defined(__INTELLISENSE__) && !defined(LNDS_NO_ITCM)
#define LNDS_HOT(name) __attribute__((__section__(".itcm.text." #name), __target__("arm"), __noinline__))
#else
#define LNDS_HOT(name)
#endif
#endif
