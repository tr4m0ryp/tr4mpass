/*
 * log.c -- Levelled logging to stderr with optional ANSI color.
 *
 * All tr4mpass modules route diagnostics through log_debug / log_info /
 * log_warn / log_error so the user sees a uniform "[LEVEL]" prefix on
 * every line.  Color is auto-detected: enabled when stderr is a TTY,
 * disabled otherwise (piped, redirected, CI).
 *
 * Callers that want per-module attribution should include the module
 * tag in the format string, e.g.:
 *   log_error("[exploit] stage 2 stall failed after %d retries", n);
 * This keeps the tag visible even in non-colored / redirected output
 * so users can report which component failed.
 */

#include <stdio.h>
#include <stdarg.h>
#include <unistd.h>
#include "util/log.h"

#define ANSI_RESET  "\033[0m"
#define ANSI_WHITE  "\033[37m"
#define ANSI_GREEN  "\033[32m"
#define ANSI_YELLOW "\033[33m"
#define ANSI_RED    "\033[31m"

static log_level_t g_level   = LOG_INFO;

/*
 * g_use_color: lazy-init sentinel.
 * -1 = not yet checked; 0 = no color; 1 = color.
 * Checked once on first log call via should_use_color().
 */
static int         g_use_color = -1;

/** Return 1 if stderr is a TTY and we should emit ANSI escapes. */
static int should_use_color(void)
{
    if (g_use_color == -1)
        g_use_color = isatty(STDERR_FILENO);
    return g_use_color;
}

/**
 * log_set_level -- Set the minimum severity that gets printed.
 *
 * Messages below this level are silently dropped.  The default is
 * LOG_INFO; pass LOG_DEBUG to enable verbose output (--verbose).
 */
void log_set_level(log_level_t level)
{
    g_level = level;
}

/**
 * log_vprint -- Core formatted-print to stderr with level filtering.
 *
 * Writes: "[TAG] <formatted message>\n" to stderr.  If the terminal
 * supports color, wraps the tag in the given ANSI escape.  Messages
 * below g_level are suppressed.
 */
static void log_vprint(log_level_t level, const char *color,
                       const char *tag, const char *fmt, va_list ap)
{
    if (level < g_level)
        return;
    if (should_use_color())
        fprintf(stderr, "%s%s ", color, tag);
    else
        fprintf(stderr, "%s ", tag);
    vfprintf(stderr, fmt, ap);
    if (should_use_color())
        fprintf(stderr, "%s\n", ANSI_RESET);
    else
        fprintf(stderr, "\n");
}

void log_debug(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    log_vprint(LOG_DEBUG, ANSI_WHITE, "[DEBUG]", fmt, ap);
    va_end(ap);
}

void log_info(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    log_vprint(LOG_INFO, ANSI_GREEN, "[INFO]", fmt, ap);
    va_end(ap);
}

void log_warn(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    log_vprint(LOG_WARN, ANSI_YELLOW, "[WARN]", fmt, ap);
    va_end(ap);
}

void log_error(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    log_vprint(LOG_ERROR, ANSI_RED, "[ERROR]", fmt, ap);
    va_end(ap);
}
