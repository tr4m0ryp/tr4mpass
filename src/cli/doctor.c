/*
 * doctor.c -- `tr4mpass doctor` preflight diagnostic subcommand.
 *
 * Entry point, counters and utility functions.  Individual check
 * routines live in doctor_checks.c (split for the 300-line cap).
 */

static const char *LOG_TAG = "[doctor]";

#include "cli/doctor.h"
#include "cli/doctor_internal.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>

/* Suppress unused-variable warning for LOG_TAG in this translation unit. */
static void doctor_use_tag_(void) { (void)LOG_TAG; }

/* ------------------------------------------------------------------ */
/* Global counters -- shared with doctor_checks.c via extern in .h    */
/* ------------------------------------------------------------------ */

int g_doctor_warn_count;
int g_doctor_fail_count;

/* ------------------------------------------------------------------ */
/* Report line helper                                                 */
/* ------------------------------------------------------------------ */

void doctor_report(chk_status_t status, const char *fmt, ...)
{
    const char *tag;

    switch (status) {
    case CHK_WARN: tag = "[WARN]"; g_doctor_warn_count++; break;
    case CHK_FAIL: tag = "[FAIL]"; g_doctor_fail_count++; break;
    case CHK_OK:
    default:       tag = "[OK]  "; break;
    }

    printf("  %s ", tag);
    {
        va_list ap;
        va_start(ap, fmt);
        vprintf(fmt, ap);
        va_end(ap);
    }
    printf("\n");
}

/* ------------------------------------------------------------------ */
/* Shell-out helper                                                   */
/* ------------------------------------------------------------------ */

int doctor_run_capture(const char *cmd, char *out, size_t outsz)
{
    if (out && outsz)
        out[0] = '\0';

    FILE *fp = popen(cmd, "r"); /* NOLINT: cmd is always a fixed literal */
    if (!fp)
        return -1;

    if (out && outsz && fgets(out, (int)outsz, fp) != NULL) {
        size_t len = strlen(out);
        while (len > 0 && (out[len - 1] == '\n' || out[len - 1] == '\r'))
            out[--len] = '\0';
    }

    int rc = pclose(fp);
    if (rc == -1)
        return -1;
#ifdef WIFEXITED
    if (WIFEXITED(rc))
        return WEXITSTATUS(rc);
    return -1;
#else
    return rc;
#endif
}

/* ------------------------------------------------------------------ */
/* Entry point                                                        */
/* ------------------------------------------------------------------ */

int doctor_run(int verbose)
{
    g_doctor_warn_count = 0;
    g_doctor_fail_count = 0;

    printf("========================================\n"
           "  tr4mpass doctor -- environment preflight\n"
           "========================================\n");

    doctor_check_pkgconfig();
    doctor_check_libplist_compat();
    doctor_check_libirecovery_compat();
    doctor_check_build_flags(verbose);
    doctor_check_usbmuxd();
    doctor_check_usb_visibility();
    doctor_check_wsl();
    doctor_check_binary_shadow();

    printf("\n========================================\n");
    if (g_doctor_fail_count > 0)
        printf("  Summary: %d FAIL, %d WARN -- fix the FAIL item(s) above before running tr4mpass.\n",
               g_doctor_fail_count, g_doctor_warn_count);
    else if (g_doctor_warn_count > 0)
        printf("  Summary: 0 FAIL, %d WARN -- tr4mpass should run, but review the warning(s) above.\n",
               g_doctor_warn_count);
    else
        printf("  Summary: all checks passed.\n");
    printf("========================================\n");

    return (g_doctor_fail_count > 0) ? 1 : 0;
}
