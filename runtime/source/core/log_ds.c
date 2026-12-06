// SPDX-License-Identifier: Zlib
//
// love-nds: logging for the Nintendo DS (see core/log.h).

#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include <nds.h>

#include "core/log.h"

// A single reusable formatting buffer. Logging is not reentrant and never
// happens from an interrupt, so one static buffer is enough and avoids
// fragmenting the small newlib heap.
static char log_buf[256];

static PrintConsole *log_console = NULL;
static bool log_debug_enabled = true;

void lnds_log_set_console(PrintConsole *con)
{
    log_console = con;
}

PrintConsole *lnds_log_get_console(void)
{
    return log_console;
}

void lnds_log_set_debug(bool enabled)
{
    log_debug_enabled = enabled;
}

void lnds_log(const char *fmt, ...)
{
    if (log_console == NULL)
        return;

    va_list ap;
    va_start(ap, fmt);
    vsnprintf(log_buf, sizeof(log_buf), fmt, ap);
    va_end(ap);

    // Route through the console's own stream, which is bound to log_console
    // by consoleSelect() at init time.
    fputs(log_buf, stdout);
}

void lnds_log_nocash(const char *s)
{
    // Pieces of at most 119 characters (see log.h). nocashMessage() copies
    // the string into its own buffer, so a stack buffer here is fine.
    char piece[120];
    size_t len = strlen(s);
    while (len > 0)
    {
        size_t n = len < sizeof(piece) - 1 ? len : sizeof(piece) - 1;
        memcpy(piece, s, n);
        piece[n] = '\0';
        nocashMessage(piece);
        s += n;
        len -= n;
    }
}

void lnds_log_debug(const char *fmt, ...)
{
    if (!log_debug_enabled)
        return;

    va_list ap;
    va_start(ap, fmt);
    vsnprintf(log_buf, sizeof(log_buf), fmt, ap);
    va_end(ap);

    lnds_log_nocash(log_buf);
}

void lnds_log_both(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(log_buf, sizeof(log_buf), fmt, ap);
    va_end(ap);

    if (log_console != NULL)
        fputs(log_buf, stdout);
    if (log_debug_enabled)
        lnds_log_nocash(log_buf);
}
