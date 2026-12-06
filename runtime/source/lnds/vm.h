// SPDX-License-Identifier: Zlib
//
// love-nds: Lua VM host.
//
// Owns the lua_State lifecycle: create (capped allocator), open the standard
// libraries and the love modules, run the embedded prelude (which runs
// conf.lua), run main.lua, call love.run and then step the returned frame
// function.
// Every call into Lua is protected and carries a traceback.

#ifndef LNDS_LNDS_VM_H
#define LNDS_LNDS_VM_H

#include <stdbool.h>

typedef enum
{
    LNDS_VM_RUNNING,    // frame ran, keep going
    LNDS_VM_QUIT,       // love.run's loop returned (love.event.quit())
    LNDS_VM_RESTART,    // love.event.quit("restart")
    LNDS_VM_ERROR,      // an error was raised; see lnds_vm_error()
} lnds_vm_status_t;

// Create the state and run prelude + main.lua + love.run. Returns
// LNDS_VM_RUNNING on success, LNDS_VM_ERROR otherwise.
lnds_vm_status_t lnds_vm_boot(void);

// Run one iteration of the love.run frame function.
lnds_vm_status_t lnds_vm_frame(void);

// Message (with traceback) of the last error. Valid until lnds_vm_close().
const char *lnds_vm_error(void);

// After LNDS_VM_ERROR: if the game's love.errorhandler returned a loop
// function, make it the frame function and return true (keep calling
// lnds_vm_frame). Errors inside that loop go to the built-in error screen.
bool lnds_vm_errorhandler_loop(void);

void lnds_vm_close(void);

// The running state (NULL before boot / after close). For tests.
struct lua_State *lnds_vm_state(void);

#endif // LNDS_LNDS_VM_H
