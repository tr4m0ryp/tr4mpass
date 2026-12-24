/*
 * subcommands.c -- Standalone subcommand handlers for tr4mpass CLI.
 *
 * Extracted from main.c (M5) so the entry point stays under 300 lines.
 * Each function owns its own plist lifecycle and returns a process
 * exit code (0 = success, 1 = failure).
 */

#include "cli/subcommands.h"
#include "activation/session.h"
#include "activation/activation.h"
#include "util/log.h"

#include <stdio.h>
#include <plist/plist.h>

/* ------------------------------------------------------------------ */
/* --probe-albert                                                     */
/* ------------------------------------------------------------------ */

int subcmd_probe_albert(device_info_t *dev)
{
    plist_t session_info = NULL;
    int rc = -1;

    if (!dev->handle) {
        log_error("[cli] --probe-albert requires device in normal mode "
                  "with lockdownd. Connect via USB and unlock the device.");
        return 1;
    }

    log_info("=== Albert probe: IngestBody dump + drmHandshake only ===");

    if (session_get_info(dev, &session_info) == 0)
        rc = session_probe_albert(dev, session_info);

    if (session_info)
        plist_free(session_info);

    return (rc == 0) ? 0 : 1;
}

/* ------------------------------------------------------------------ */
/* --activate-only                                                    */
/* ------------------------------------------------------------------ */

int subcmd_activate_only(device_info_t *dev)
{
    plist_t session_info  = NULL;
    plist_t hs_response   = NULL;
    plist_t activ_info    = NULL;
    plist_t activ_record  = NULL;
    int rc = -1;

    if (!dev->handle) {
        log_error("[cli] --activate-only requires device in normal mode "
                  "with lockdownd. Connect via USB and unlock the device.");
        return 1;
    }

    log_info("=== Online activation via Albert server ===");

    if (session_get_info(dev, &session_info) != 0)                          goto done;
    if (session_drm_handshake_online(dev, session_info, &hs_response) != 0) goto done;
    if (session_create_activation_info(dev, hs_response, &activ_info) != 0) goto done;
    if (session_device_activation_online(dev, activ_info, &activ_record) != 0) goto done;
    if (session_activate(dev, activ_record, hs_response) != 0)              goto done;

    rc = activation_is_activated(dev);
    if (rc == 1) {
        printf("\n[+] Device activated successfully.\n");
        rc = 0;
    } else {
        printf("\n[-] Activation step completed but device not yet activated.\n");
        rc = 1;
    }

done:
    if (session_info)  plist_free(session_info);
    if (hs_response)   plist_free(hs_response);
    if (activ_info)    plist_free(activ_info);
    if (activ_record)  plist_free(activ_record);

    return rc < 0 ? 1 : rc;
}
