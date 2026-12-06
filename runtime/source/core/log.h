// SPDX-License-Identifier: Zlib
//
// love-nds: logging.
//
// Two sinks:
//   * the sub-screen text console (visible on hardware and in emulators),
//   * the no$gba debug log (visible in no$gba/melonDS debug builds, and the
//     only way to capture output without a screenshot).
//
// The console is optional: when the sub screen is not used as a console the
// caller passes NULL and lnds_log_console stays silent.

#ifndef LNDS_CORE_LOG_H
#define LNDS_CORE_LOG_H

#include <stdbool.h>

// libnds text console (opaque here, so this header stays portable).
struct PrintConsole;

// Attach the text console that lnds_log/ln_* write to. May be NULL.
void lnds_log_set_console(struct PrintConsole *con);
struct PrintConsole *lnds_log_get_console(void);

// Enable or disable the no$gba debug sink (enabled by default).
void lnds_log_set_debug(bool enabled);

// printf-style logging to the console (if attached).
void lnds_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

// printf-style logging to the no$gba debug log (if enabled).
void lnds_log_debug(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

// Log to both sinks.
void lnds_log_both(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

// Send a string of any length to the no$gba debug log (DS build only).
// libnds' nocashMessage() must not get 120 or more characters: its NUL
// terminator then lands on its own `pop {r4}` instruction, which breaks
// that call and every later one (the caller's r4 is clobbered; seen as
// error messages cut at 120 characters). This sends it in shorter pieces.
void lnds_log_nocash(const char *s);

#endif // LNDS_CORE_LOG_H
