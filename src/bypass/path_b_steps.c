/*
 * path_b_steps.c -- Individual step functions for Path B bypass flow.
 *
 * Extracted from path_b.c to keep both files under the 300-line cap.
 * Contains: step_reboot_to_recovery, step_reboot_to_normal,
 * step_session_handshake.  path_b.c retains the orchestration
 * (path_b_execute) and the module definition.
 */

#include <string.h>
#include <unistd.h>
#include <plist/plist.h>
#include <libusb.h>
#include <libimobiledevice/libimobiledevice.h>
#include <libirecovery.h>

#include "bypass/path_b.h"
#include "bypass/path_b_steps.h"
#include "activation/session.h"
#include "device/device.h"
#include "device/usb_dfu.h"
#include "util/log.h"

/* Polling interval (2 s) and max wait for device mode transitions.
 * RECOVERY_WAIT_SECS is a calibration knob, not a hard spec --
 * DFU_ABORT does not always kick A12+ into recovery on its own, and
 * users often finish the transition with the manual button sequence.
 * 60s was too tight (one device landed at 52s); raise if slower devices
 * or manual entry need more room. */
#define REBOOT_POLL_USEC     2000000
#define RECOVERY_WAIT_SECS   120
#define NORMAL_WAIT_SECS     90

/* Apple USB IDs */
#define APPLE_VID_PATH_B     0x05AC
#define RECOVERY_PID_PATH_B  0x1281

/*
 * step_reboot_to_recovery -- Step 1/10: transition device from DFU to
 * recovery mode so that iRecovery setenv commands become available.
 *
 * Sends a DFU_ABORT class request which causes the device to reset.
 * On A12+ this typically lands in recovery mode (PID 0x1281).
 * Polls for recovery mode appearance up to RECOVERY_WAIT_SECS seconds.
 */
int step_reboot_to_recovery(device_info_t *dev)
{
    libusb_context  *ctx = NULL;
    libusb_device  **devs = NULL;
    ssize_t          count;
    ssize_t          i;
    int              elapsed = 0;
    int              found   = 0;

    log_info("[path_b] Step 1/10: Rebooting device from DFU to recovery mode...");

    if (!dev->usb) {
        log_error("[path_b] No USB handle -- device not in DFU mode");
        return -1;
    }

    /* DFU_ABORT: bmRequestType=0x21 (class, interface, host-to-device),
     * bRequest=DFU_ABORT(6), wValue=0, wIndex=0, wLength=0 */
    libusb_control_transfer(dev->usb, 0x21, 6, 0, 0, NULL, 0, 1000);

    /* Release DFU handle -- device is resetting */
    usb_dfu_close(dev->usb);
    dev->usb         = NULL;
    dev->is_dfu_mode = 0;

    log_info("[path_b] DFU abort sent, waiting for recovery mode...");
    log_info("[path_b] If it does not appear automatically, enter recovery "
             "manually (hold the button sequence until the recovery screen).");

    if (libusb_init(&ctx) != LIBUSB_SUCCESS) {
        log_error("[path_b] libusb_init failed for recovery poll");
        return -1;
    }

    while (elapsed < RECOVERY_WAIT_SECS) {
        usleep(REBOOT_POLL_USEC);
        elapsed += 2;

        count = libusb_get_device_list(ctx, &devs);
        if (count < 0) {
            libusb_free_device_list(devs, 1);
            continue;
        }

        for (i = 0; i < count && !found; i++) {
            struct libusb_device_descriptor desc;
            if (libusb_get_device_descriptor(devs[i], &desc) != LIBUSB_SUCCESS)
                continue;
            if (desc.idVendor == APPLE_VID_PATH_B &&
                desc.idProduct == RECOVERY_PID_PATH_B)
                found = 1;
        }

        libusb_free_device_list(devs, 1);

        if (found) {
            log_info("[path_b] Recovery mode detected (%ds)", elapsed);
            libusb_exit(ctx);
            return 0;
        }

        log_debug("[path_b] Waiting for recovery... %ds / %ds",
                  elapsed, RECOVERY_WAIT_SECS);
    }

    libusb_exit(ctx);
    log_error("[path_b] Device did not enter recovery mode within %ds. "
              "Re-enter DFU and retry. If on WSL, re-attach USB with "
              "usbipd after DFU entry.",
              RECOVERY_WAIT_SECS);
    return -1;
}

/*
 * step_reboot_to_normal -- Step 3/10: reboot from recovery to normal iOS
 * and reconnect via lockdownd so activation services become available.
 *
 * Sends "reboot" via iRecovery, then polls for normal mode (idevice_id).
 * Repopulates dev->handle and dev->lockdown on success.
 */
int step_reboot_to_normal(device_info_t *dev)
{
    irecv_client_t  client  = NULL;
    irecv_error_t   err;
    char          **devices = NULL;
    int             count   = 0;
    int             elapsed = 0;

    log_info("[path_b] Step 3/10: Rebooting from recovery to normal iOS...");

    /* Open recovery device to send reboot command */
    if (dev->ecid != 0)
        err = irecv_open_with_ecid_and_attempts(&client, (uint64_t)dev->ecid, 5);
    else
        err = irecv_open_with_ecid_and_attempts(&client, 0, 5);

    if (err != IRECV_E_SUCCESS || !client) {
        log_error("[path_b] Could not open iRecovery for reboot: %s",
                  irecv_strerror(err));
        return -1;
    }

    err = irecv_reboot(client);
    irecv_close(client);

    if (err != IRECV_E_SUCCESS)
        log_warn("[path_b] iRecovery reboot command returned: %s (continuing)",
                 irecv_strerror(err));
    else
        log_info("[path_b] Reboot command sent, waiting for normal iOS mode...");

    /* Poll for normal mode */
    while (elapsed < NORMAL_WAIT_SECS) {
        usleep(REBOOT_POLL_USEC);
        elapsed += 2;

        if (idevice_get_device_list(&devices, &count) == IDEVICE_E_SUCCESS
            && count > 0) {
            idevice_device_list_free(devices);
            log_info("[path_b] Device visible in normal mode (%ds)", elapsed);
            break;
        }
        if (devices) {
            idevice_device_list_free(devices);
            devices = NULL;
        }
        log_debug("[path_b] Waiting for normal mode... %ds / %ds",
                  elapsed, NORMAL_WAIT_SECS);
    }

    if (elapsed >= NORMAL_WAIT_SECS) {
        log_error("[path_b] Timed out waiting for normal iOS mode (%ds)",
                  NORMAL_WAIT_SECS);
        return -1;
    }

    /* Reconnect via lockdownd with retry -- the device may need a few
     * seconds after appearing on usbmux before lockdownd is ready. */
    {
        int retry;
        int connected = -1;
        for (retry = 0; retry < 5 && connected != 0; retry++) {
            connected = device_detect(dev);
            if (connected != 0) {
                log_debug("[path_b] device_detect attempt %d failed, retrying...",
                          retry + 1);
                sleep(3);
            }
        }
        if (connected != 0) {
            log_error("[path_b] device_detect failed after %d attempts", retry);
            return -1;
        }
    }
    if (device_query_info(dev) < 0)
        log_warn("[path_b] device_query_info incomplete (continuing)");

    log_info("[path_b] Reconnected in normal mode, lockdownd available");
    return 0;
}

/*
 * step_check_jailbreak -- Step 4/10: check if device has patched
 * mobileactivationd.  Path B REQUIRES a jailbroken device with a patched
 * daemon; without it, session activation always fails with error -5.
 *
 * Must be called AFTER step_reboot_to_normal() because session_get_info()
 * needs dev->handle (idevice connection) which exists only in normal mode.
 */
int step_check_jailbreak(device_info_t *dev)
{
    plist_t state = NULL;
    plist_t jb_marker = NULL;
    int is_jailbroken = 0;

    log_info("[path_b] Step 4/10: Checking jailbreak status...");

    if (!dev || !dev->handle) {
        log_error("[path_b] No device handle -- not connected in normal mode");
        return -1;
    }

    if (session_get_info(dev, &state) != 0 || !state) {
        log_error("[path_b] Cannot retrieve session info -- device not ready");
        return -1;
    }

    /* On a patched mobileactivationd, session_info often contains extra
     * fields.  serverKP in the initial session info hints at a patched
     * daemon, though its absence is not conclusive. */
    jb_marker = plist_dict_get_item(state, "serverKP");
    if (jb_marker) {
        log_info("[path_b] serverKP present -- daemon may be patched");
        is_jailbroken = 1;
    } else {
        log_warn("[path_b] serverKP NOT in session info -- daemon likely stock");
        log_warn("[path_b] Path B requires patched mobileactivationd");
    }

    plist_free(state);

    if (!is_jailbroken) {
        log_error("[path_b] PATH B REQUIRES JAILBREAK");
        log_error("[path_b] Your device does not appear to be jailbroken, "
                  "or mobileactivationd is not patched. Path B cannot work "
                  "without a patched daemon that accepts local responses.");
        return -1;
    }

    log_info("[path_b] Jailbreak check passed -- proceeding with Path B");
    return 0;
}

/*
 * step_session_handshake -- Steps 6-8/10: session info + drmHandshake +
 * activation info.  On success, *out_response and *out_info are set
 * (caller must free both).
 */
int step_session_handshake(device_info_t *dev,
                           plist_t *out_response,
                           plist_t *out_info)
{
    plist_t session  = NULL;
    plist_t response = NULL;
    plist_t info     = NULL;
    int     rc;

    /* Step 6: get session info blob from device */
    log_info("[path_b] Step 6/10: Requesting session info...");
    rc = session_get_info(dev, &session);
    if (rc != 0 || !session) {
        log_error("[path_b] Failed to get session info");
        return -1;
    }
    log_info("[path_b] Session info retrieved");

    /* Step 7: perform local drmHandshake */
    log_info("[path_b] Step 7/10: Performing drmHandshake...");
    rc = session_drm_handshake(dev, session, &response);
    if (rc != 0 || !response) {
        log_error("[path_b] drmHandshake failed");
        plist_free(session);
        return -1;
    }
    log_info("[path_b] drmHandshake succeeded");

    /* Step 8: create activation info with session response */
    log_info("[path_b] Step 8/10: Creating activation info...");
    rc = session_create_activation_info(dev, response, &info);
    if (rc != 0 || !info) {
        log_error("[path_b] Failed to create activation info");
        plist_free(session);
        plist_free(response);
        return -1;
    }
    log_info("[path_b] Activation info created");

    plist_free(session);

    *out_response = response;
    *out_info     = info;
    return 0;
}
