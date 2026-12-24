#ifndef TR4MPASS_CLI_DOCTOR_INTERNAL_H
#define TR4MPASS_CLI_DOCTOR_INTERNAL_H

/*
 * doctor_internal.h -- shared types and declarations for doctor split.
 *
 * doctor.c owns the entry point, counters and utility functions;
 * doctor_checks.c owns the individual check routines. This header
 * glues them together.  Not part of the public API.
 */

#include <stddef.h>

/* ------------------------------------------------------------------ */
/* Shared types                                                       */
/* ------------------------------------------------------------------ */

typedef enum { CHK_OK, CHK_WARN, CHK_FAIL } chk_status_t;

/* Global counters -- defined in doctor.c, used by doctor_checks.c
 * via doctor_report(). */
extern int g_doctor_warn_count;
extern int g_doctor_fail_count;

/* ------------------------------------------------------------------ */
/* Utilities defined in doctor.c, used by doctor_checks.c             */
/* ------------------------------------------------------------------ */

/* Print a tagged report line to stdout and bump g_warn/fail counters. */
void doctor_report(chk_status_t status, const char *fmt, ...);

/*
 * Run a fixed shell command via popen(), capture its first line of
 * stdout (trimmed) into `out` (may be NULL/0 to discard output), and
 * return the command's exit status (-1 on failure).
 */
int doctor_run_capture(const char *cmd, char *out, size_t outsz);

/* ------------------------------------------------------------------ */
/* Check functions defined in doctor_checks.c                         */
/* ------------------------------------------------------------------ */

void doctor_check_pkgconfig(void);
void doctor_check_libplist_compat(void);
void doctor_check_libirecovery_compat(void);
void doctor_check_build_flags(int verbose);
void doctor_check_usbmuxd(void);
void doctor_check_usb_visibility(void);
void doctor_check_wsl(void);
void doctor_check_binary_shadow(void);

#endif /* TR4MPASS_CLI_DOCTOR_INTERNAL_H */
