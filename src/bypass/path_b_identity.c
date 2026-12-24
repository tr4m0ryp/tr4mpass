/*
 * path_b_identity.c -- DFU identity manipulation for A12+ devices.
 *
 * Serial writing and the high-level manipulate_identity flow.
 * Serial reading (path_b_read_serial) lives in path_b_serial.c.
 */

#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <libusb.h>
#include "compat/libirecovery_compat.h"

#include "bypass/path_b.h"
#include "device/usb_dfu.h"
#include "util/log.h"

#define LOG_TAG "[path_b_id]"

/* PWND marker appended to the serial string */
#define PWND_MARKER             " PWND:[checkm8]"

/*
 * path_b_write_serial_irecovery -- Set serial-number env var in recovery mode.
 *
 * Apple's A12+ BootROM rejects SET_DESCRIPTOR with LIBUSB_ERROR_PIPE.
 * Instead, this function uses libirecovery to send "setenv serial-number"
 * from recovery mode (PID 0x1281), which iBoot accepts before booting iOS.
 * The PWND marker in the serial is then visible to mobileactivationd.
 *
 * Device must already be in recovery mode before this is called.
 * path_b.c:step_reboot_to_recovery() handles the DFU -> recovery transition.
 */
int path_b_write_serial_irecovery(device_info_t *dev, const char *new_serial)
{
    irecv_client_t client = NULL;
    irecv_error_t  err;
    int            mode = 0;
    int            rc = -1;

    if (!dev || !new_serial) {
        log_error(LOG_TAG "Invalid arguments to write_serial_irecovery");
        return -1;
    }

    /* Open device -- prefer ECID match to avoid touching wrong device.
     * irecv_open_with_ecid with ecid=0 matches any connected device. */
    if (dev->ecid != 0)
        err = irecv_open_with_ecid_and_attempts(&client, (uint64_t)dev->ecid, 5);
    else
        err = irecv_open_with_ecid_and_attempts(&client, 0, 5);

    if (err != IRECV_E_SUCCESS || !client) {
        log_error(LOG_TAG "Could not open device in recovery mode: %s",
                  irecv_strerror(err));
        return -1;
    }

    /* Verify the device is actually in recovery (not DFU or normal).
     * struct irecv_device_info has no pid field on any released
     * libirecovery; query the mode via irecv_get_mode() instead and
     * accept any of the four recovery-mode PIDs (0x1280..0x1283). */
    err = irecv_get_mode(client, &mode);
    if (err != IRECV_E_SUCCESS ||
        mode < IRECV_K_RECOVERY_MODE_1 || mode > IRECV_K_RECOVERY_MODE_4) {
        log_error(LOG_TAG "Device is not in recovery mode (mode=0x%04X, err=%s)",
                  (unsigned)mode, irecv_strerror(err));
        irecv_close(client);
        return -1;
    }

    /* Set the serial-number environment variable */
    err = irecv_setenv(client, "serial-number", new_serial);
    if (err != IRECV_E_SUCCESS) {
        log_error(LOG_TAG "irecv_setenv serial-number failed: %s",
                  irecv_strerror(err));
        goto done;
    }
    log_info(LOG_TAG "setenv serial-number succeeded");

    /* Persist to NVRAM -- non-fatal if saveenv is unsupported by iBoot */
    err = irecv_saveenv(client);
    if (err != IRECV_E_SUCCESS)
        log_warn(LOG_TAG "saveenv failed (%s), continuing (in-session only)",
                 irecv_strerror(err));
    else
        log_info(LOG_TAG "Serial persisted to NVRAM via saveenv");

    log_info(LOG_TAG " Serial set via iRecovery: %s", new_serial);
    rc = 0;

done:
    irecv_close(client);
    return rc;
}

/*
 * path_b_write_serial -- Write modified serial to the device.
 * Routes through iRecovery setenv (recovery mode) since A12+ BootROM
 * STALLs the USB SET_DESCRIPTOR request.
 */
int path_b_write_serial(device_info_t *dev, const char *new_serial)
{
    if (!dev || !new_serial) {
        log_error(LOG_TAG "Invalid arguments to write_serial");
        return -1;
    }

    log_info(LOG_TAG "Writing serial via iRecovery (recovery mode)...");
    return path_b_write_serial_irecovery(dev, new_serial);
}

/* path_b_manipulate_identity -- Read, append PWND marker, write, verify. */
int path_b_manipulate_identity(device_info_t *dev)
{
    char current[DFU_SERIAL_MAX];
    char modified[DFU_SERIAL_MAX];
    char verify[DFU_SERIAL_MAX];
    int  rc;

    if (!dev) {
        log_error(LOG_TAG "NULL device");
        return -1;
    }

    if (!dev->usb) {
        log_error(LOG_TAG "No USB handle for DFU mode");
        return -1;
    }

    /* Step 1: read current serial */
    log_info(LOG_TAG "Reading current serial descriptor...");
    rc = path_b_read_serial(dev, current, sizeof(current));
    if (rc != 0) {
        log_error(LOG_TAG "Cannot read serial descriptor");
        return -1;
    }
    log_info(LOG_TAG "Current serial: %s", current);

    /* Step 2: check if already manipulated */
    if (strstr(current, "PWND:") != NULL) {
        log_info(LOG_TAG "PWND marker already present -- skipping");
        return 0;
    }

    /* Step 3: build modified serial with PWND marker */
    rc = snprintf(modified, sizeof(modified), "%s%s", current, PWND_MARKER);
    if (rc < 0 || (size_t)rc >= sizeof(modified)) {
        log_error(LOG_TAG "Modified serial exceeds buffer size");
        return -1;
    }
    log_info(LOG_TAG "Modified serial: %s", modified);

    /* Step 4: write modified serial */
    log_info(LOG_TAG "Writing modified serial descriptor...");
    rc = path_b_write_serial(dev, modified);
    if (rc != 0) {
        log_error(LOG_TAG "Failed to write modified serial");
        return -1;
    }

    /* Step 5: verify by reading back */
    log_info(LOG_TAG "Verifying serial descriptor...");
    rc = path_b_read_serial(dev, verify, sizeof(verify));
    if (rc != 0) {
        log_warn(LOG_TAG "Could not verify serial (read-back failed)");
        /* Non-fatal: write may have succeeded even if re-read fails. */
        return 0;
    }

    if (strstr(verify, "PWND:") == NULL) {
        log_error(LOG_TAG "Verification failed: PWND marker not found");
        log_error(LOG_TAG "Read-back serial: %s", verify);
        return -1;
    }

    log_info(LOG_TAG "Identity manipulation verified");
    return 0;
}
