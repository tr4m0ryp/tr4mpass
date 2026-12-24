/*
 * log.h -- Levelled logging interface for tr4mpass.
 *
 * Four severity levels (DEBUG < INFO < WARN < ERROR).  All output goes
 * to stderr with an ANSI-colored "[LEVEL]" prefix when the terminal is
 * a TTY.  Call log_set_level(LOG_DEBUG) early to enable verbose output.
 *
 * Module attribution convention: include a "[module]" tag at the start
 * of your format string so error reports identify the failing component:
 *   log_error("[exploit] stage 2 stall failed after %d retries", n);
 */

#ifndef TR4MPASS_LOG_H
#define TR4MPASS_LOG_H

/** Severity levels, ordered lowest to highest. */
typedef enum {
    LOG_DEBUG = 0,  /**< Verbose internal state, only with --verbose */
    LOG_INFO,       /**< Normal progress milestones                  */
    LOG_WARN,       /**< Recoverable anomalies                      */
    LOG_ERROR       /**< Fatal or user-actionable failures           */
} log_level_t;

/**
 * log_set_level -- Set the minimum severity that reaches stderr.
 * Messages below this level are silently dropped.
 */
void log_set_level(log_level_t level);

/** Log at DEBUG level (white, suppressed unless --verbose). */
void log_debug(const char *fmt, ...);

/** Log at INFO level (green). */
void log_info(const char *fmt, ...);

/** Log at WARN level (yellow). */
void log_warn(const char *fmt, ...);

/** Log at ERROR level (red). */
void log_error(const char *fmt, ...);

#endif /* TR4MPASS_LOG_H */
