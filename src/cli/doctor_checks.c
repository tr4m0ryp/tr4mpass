/*
 * doctor_checks.c -- individual check routines for `tr4mpass doctor`.
 *
 * Split from doctor.c (300-line cap).  Uses doctor_report() and
 * doctor_run_capture() from doctor.c via doctor_internal.h.
 */

static const char *LOG_TAG = "[doctor]";

#include "cli/doctor_internal.h"
#include "compat/plist_compat.h"
#include "compat/libirecovery_compat.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* Suppress unused-variable warning for LOG_TAG. */
static void doctor_checks_use_tag_(void) { (void)LOG_TAG; }

/* ------------------------------------------------------------------ */
/* pkg-config dependencies                                            */
/* ------------------------------------------------------------------ */

/* Kept in sync with Makefile PKG_LIBS and start.sh PKGCONFIG_DEPS. */
static const char *const g_pkg_libs[] = {
    "libimobiledevice-1.0",
    "libirecovery-1.0",
    "libusb-1.0",
    "libplist-2.0",
    "openssl",
    "libcurl",
    "libssh2",
};

static const size_t NUM_PKG_LIBS = sizeof(g_pkg_libs) / sizeof(g_pkg_libs[0]);

void doctor_check_pkgconfig(void)
{
    printf("\n-- pkg-config dependencies --\n");
    for (size_t i = 0; i < NUM_PKG_LIBS; i++) {
        char cmd[128];
        char version[64];

        snprintf(cmd, sizeof(cmd), "pkg-config --modversion %s 2>/dev/null",
                  g_pkg_libs[i]);
        int rc = doctor_run_capture(cmd, version, sizeof(version));
        if (rc == 0 && version[0])
            doctor_report(CHK_OK, "%-24s version %s", g_pkg_libs[i], version);
        else
            doctor_report(CHK_FAIL, "%-24s not found by pkg-config", g_pkg_libs[i]);
    }
}

/* ------------------------------------------------------------------ */
/* Compat shim status                                                 */
/* ------------------------------------------------------------------ */

void doctor_check_libplist_compat(void)
{
    printf("\n-- libplist compat shim (include/compat/plist_compat.h) --\n");
#ifdef TP_PLIST_HAS_MEM_FREE
    doctor_report(CHK_OK, "plist_mem_free() available (libplist >= 2.3)");
#else
    doctor_report(CHK_WARN,
           "plist_mem_free() not available; using free() fallback (libplist < 2.3)");
#endif
#ifdef TP_PLIST_HAS_FMT_ARG
    doctor_report(CHK_OK, "plist_from_memory() 4-arg form available (libplist >= 2.3)");
#else
    doctor_report(CHK_WARN,
           "plist_from_memory() 4-arg form not available; using 3-arg fallback (libplist < 2.3)");
#endif
}

void doctor_check_libirecovery_compat(void)
{
    printf("\n-- libirecovery compat shim (include/compat/libirecovery_compat.h) --\n");
#if TP_IRECV_NEEDS_MANUAL_ZLP
    doctor_report(CHK_WARN,
           "IRECV_SEND_OPT_DFU_NOTIFY_FINISH not available; manual zero-length-packet fallback in use");
#else
    doctor_report(CHK_OK, "IRECV_SEND_OPT_DFU_NOTIFY_FINISH available");
#endif
}

/* ------------------------------------------------------------------ */
/* Build-time probe flags                                             */
/* ------------------------------------------------------------------ */

void doctor_check_build_flags(int verbose)
{
    printf("\n-- build-time probe flags (.build-flags) --\n");

    FILE *fp = fopen(".build-flags", "r");
    if (!fp) {
        doctor_report(CHK_WARN,
               ".build-flags not found in the current directory -- "
               "run from the repo root after `make` to cross-check probe results");
        return;
    }

    char line[128];
    int count = 0;
    while (fgets(line, sizeof(line), fp)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
            line[--len] = '\0';
        if (line[0] == '\0')
            continue;
        count++;
        if (verbose)
            doctor_report(CHK_OK, "%s", line);
    }
    fclose(fp);

    if (!verbose)
        doctor_report(CHK_OK, "%d probe result(s) recorded (pass -v for details)", count);
}

/* ------------------------------------------------------------------ */
/* usbmuxd                                                            */
/* ------------------------------------------------------------------ */

void doctor_check_usbmuxd(void)
{
    printf("\n-- usbmuxd --\n");

    int rc = doctor_run_capture("pgrep -x usbmuxd 2>/dev/null", NULL, 0);
    if (rc == 0) {
        doctor_report(CHK_OK, "usbmuxd process is running");
        return;
    }

    struct stat st;
    if (stat("/var/run/usbmuxd", &st) == 0) {
        doctor_report(CHK_OK, "usbmuxd socket present at /var/run/usbmuxd");
        return;
    }

    doctor_report(CHK_WARN,
           "usbmuxd not detected (no process, no /var/run/usbmuxd socket) -- "
           "normal-mode device queries will fail; "
           "start it (Linux: sudo systemctl start usbmuxd)");
}

/* ------------------------------------------------------------------ */
/* USB visibility                                                     */
/* ------------------------------------------------------------------ */

void doctor_check_usb_visibility(void)
{
    printf("\n-- USB visibility (Apple vendor 05ac) --\n");

    char path[256];
    int rc = doctor_run_capture("command -v lsusb 2>/dev/null", path, sizeof(path));
    if (rc != 0 || path[0] == '\0') {
        doctor_report(CHK_WARN,
               "lsusb not available on this platform (expected on macOS) -- "
               "skipping USB visibility check");
        return;
    }

    char out[64];
    doctor_run_capture("lsusb 2>/dev/null | grep -ci '05ac:'", out, sizeof(out));
    int count = out[0] ? atoi(out) : 0;

    if (count > 0)
        doctor_report(CHK_OK, "%d Apple (05ac) USB device(s) visible via lsusb", count);
    else
        doctor_report(CHK_WARN,
               "No Apple (05ac) USB device visible via lsusb -- "
               "connect the device (and its cable/port) or enter DFU mode");
}

/* ------------------------------------------------------------------ */
/* WSL detection                                                      */
/* ------------------------------------------------------------------ */

void doctor_check_wsl(void)
{
    printf("\n-- WSL / environment --\n");

    const char *distro = getenv("WSL_DISTRO_NAME");
    int is_wsl = (distro && *distro) ? 1 : 0;

    FILE *fp = fopen("/proc/version", "r");
    if (fp) {
        char buf[512];
        if (fgets(buf, sizeof(buf), fp)) {
            for (char *p = buf; *p; p++)
                *p = (char)tolower((unsigned char)*p);
            if (strstr(buf, "microsoft") || strstr(buf, "wsl"))
                is_wsl = 1;
        }
        fclose(fp);
    }

    if (!is_wsl) {
        doctor_report(CHK_OK, "Not running under WSL");
        return;
    }

    doctor_report(CHK_WARN,
           "Running under WSL%s%s -- USB devices need usbipd-win "
           "passthrough (`usbipd attach --wsl --busid <id>`)",
           (distro && *distro) ? ": " : "",
           (distro && *distro) ? distro : "");

    char cwd[1024];
    if (getcwd(cwd, sizeof(cwd)) &&
        (strncmp(cwd, "/mnt/c", 6) == 0 || strncmp(cwd, "/mnt/d", 6) == 0)) {
        doctor_report(CHK_FAIL,
               "Checked out on a Windows-mounted path (%s) -- "
               "clone into your Linux home instead (e.g. ~/tr4mpass) "
               "for working USB passthrough and I/O performance",
               cwd);
    }
}

/* ------------------------------------------------------------------ */
/* Binary shadowing                                                   */
/* ------------------------------------------------------------------ */

void doctor_check_binary_shadow(void)
{
    printf("\n-- binary shadowing --\n");

    struct stat st;
    if (stat("./tr4mpass", &st) != 0) {
        doctor_report(CHK_WARN,
               "./tr4mpass not found in the current directory -- "
               "run doctor from the repo root after `make`, "
               "or ignore this if invoked as `tr4mpass doctor` from PATH");
        return;
    }

    if (S_ISDIR(st.st_mode)) {
        doctor_report(CHK_FAIL,
               "./tr4mpass exists but is a DIRECTORY, not the binary -- "
               "remove it and rebuild: rm -rf ./tr4mpass && make clean && make");
        return;
    }

    if (!S_ISREG(st.st_mode)) {
        doctor_report(CHK_WARN,
               "./tr4mpass exists but is not a regular file (mode 0%o)",
               (unsigned)(st.st_mode & 07777u));
        return;
    }

    doctor_report(CHK_OK, "./tr4mpass is a regular file");
}
