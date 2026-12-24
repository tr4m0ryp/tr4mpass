/*
 * path_b_serial.c -- DFU/recovery serial descriptor reading for A12+.
 *
 * Extracted from path_b_identity.c to keep both files under the
 * 300-line cap.  Contains: usb_get_string_descriptor, utf16le_to_ascii,
 * path_b_read_serial.  path_b_identity.c retains serial writing and
 * the high-level manipulate_identity flow.
 */

#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "compat/libusb_compat.h"
#include "compat/libirecovery_compat.h"

#include "bypass/path_b.h"
#include "device/usb_dfu.h"
#include "util/usb_helpers.h"
#include "util/log.h"

#define LOG_TAG "[path_b_id]"

/* USB standard request codes (USB 2.0 spec table 9-4) */
#define USB_REQ_GET_DESCRIPTOR  0x06
#define USB_DT_STRING           0x03

/* Maximum USB string descriptor length per USB 2.0 spec */
#define USB_DESC_MAX_LEN        255

/*
 * usb_get_string_descriptor -- GET_DESCRIPTOR control transfer for a
 * USB string descriptor. Returns bytes received, or -1 on error.
 */
static int usb_get_string_descriptor(libusb_device_handle *usb,
                                     uint8_t index,
                                     uint8_t *buf, size_t len)
{
    int rc;

    if (!usb || !buf || len == 0) {
        log_error("%s Invalid arguments to get_string_descriptor", LOG_TAG);
        return -1;
    }

    rc = usb_ctrl_transfer(
        usb,
        0x80,                                       /* bmRequestType  */
        USB_REQ_GET_DESCRIPTOR,                     /* bRequest       */
        (uint16_t)((USB_DT_STRING << 8) | index),  /* wValue         */
        0x0409,                                     /* wIndex (lang)  */
        buf,                                        /* data           */
        (uint16_t)(len < USB_DESC_MAX_LEN ? len : USB_DESC_MAX_LEN),
        DFU_USB_TIMEOUT                             /* timeout ms     */
    );

    if (rc < 0) {
        log_error("%s GET_DESCRIPTOR failed: %s",
                  LOG_TAG, libusb_error_name(rc));
        usb_print_error(rc);
        return -1;
    }

    /* Validate minimum descriptor header */
    if (rc < 2 || buf[1] != USB_DT_STRING) {
        log_error("%s Invalid string descriptor (len=%d, type=0x%02X)",
                  LOG_TAG, rc, rc >= 2 ? buf[1] : 0);
        return -1;
    }

    return rc;
}

/*
 * utf16le_to_ascii -- Convert USB string descriptor UTF-16LE to ASCII.
 * Skips the 2-byte header. Non-ASCII characters become '?'.
 */
static int utf16le_to_ascii(const uint8_t *desc, int desc_len,
                            char *out, size_t out_len)
{
    int     i;
    size_t  pos = 0;
    int     str_bytes;

    if (!desc || desc_len < 2 || !out || out_len == 0)
        return -1;

    /* String data starts at byte 2, each char is 2 bytes (UTF-16LE) */
    str_bytes = desc_len - 2;

    for (i = 0; i < str_bytes && pos < out_len - 1; i += 2) {
        uint8_t lo = desc[2 + i];
        uint8_t hi = (i + 1 < str_bytes) ? desc[2 + i + 1] : 0;

        if (hi == 0 && lo >= 0x20 && lo <= 0x7E)
            out[pos++] = (char)lo;
        else
            out[pos++] = '?';
    }

    out[pos] = '\0';
    return (int)pos;
}

/*
 * path_b_read_serial -- Read device serial string in DFU or recovery mode.
 *
 * DFU mode (dev->usb set): uses USB GET_DESCRIPTOR control transfer.
 * Recovery mode (dev->usb NULL): uses libirecovery to read serial_string
 * from the irecv_device_info struct (iBoot exposes it in recovery).
 */
int path_b_read_serial(device_info_t *dev, char *buf, size_t len)
{
    if (!dev || !buf || len == 0) {
        log_error("%s Invalid arguments to read_serial", LOG_TAG);
        return -1;
    }

    if (dev->usb) {
        /*
         * DFU mode: USB GET_DESCRIPTOR.  Use the runtime-resolved
         * bDeviceDescriptor.iSerialNumber captured by usb_dfu_find(),
         * falling back to the legacy indices (3 then 4) if the device
         * did not advertise one or the primary read fails.  Any probe
         * that succeeds decodes cleanly to ASCII wins; the first one
         * whose decoded text does not start with the product-string
         * sentinel is accepted.
         */
        static const uint8_t k_legacy_a = 3;
        static const uint8_t k_legacy_b = 4;
        uint8_t probes[3];
        size_t probe_count = 0;
        size_t i, j;
        int last_len = -1;
        char last_ascii[USB_DESC_MAX_LEN] = {0};

        if (dev->iserial_index != 0)
            probes[probe_count++] = dev->iserial_index;
        if (k_legacy_a != dev->iserial_index)
            probes[probe_count++] = k_legacy_a;
        if (k_legacy_b != dev->iserial_index && k_legacy_b != k_legacy_a)
            probes[probe_count++] = k_legacy_b;

        for (i = 0; i < probe_count; i++) {
            uint8_t idx = probes[i];
            int already = 0;
            uint8_t desc[USB_DESC_MAX_LEN];
            char decoded[USB_DESC_MAX_LEN];
            int desc_len;

            for (j = 0; j < i; j++) {
                if (probes[j] == idx) { already = 1; break; }
            }
            if (already)
                continue;

            desc_len = usb_get_string_descriptor(dev->usb, idx,
                                                 desc, sizeof(desc));
            if (desc_len < 0) {
                log_debug("%s GET_DESCRIPTOR idx %u failed, trying next",
                          LOG_TAG, (unsigned)idx);
                continue;
            }

            if (utf16le_to_ascii(desc, desc_len, decoded, sizeof(decoded)) < 0) {
                log_debug("%s decode failed at idx %u", LOG_TAG, (unsigned)idx);
                continue;
            }

            /* Remember the most recent successful decode; if every
             * probe returns the product string we still surface it. */
            snprintf(last_ascii, sizeof(last_ascii), "%s", decoded);
            last_len = (int)strlen(last_ascii);

            if (strncmp(decoded, "Apple Mobile Device", 19) == 0) {
                log_debug("%s idx %u returned product string, probing further",
                          LOG_TAG, (unsigned)idx);
                continue;
            }

            snprintf(buf, len, "%s", decoded);
            log_debug("%s Read serial (DFU, idx %u): %s",
                      LOG_TAG, (unsigned)idx, buf);
            return 0;
        }

        if (last_len > 0) {
            snprintf(buf, len, "%s", last_ascii);
            log_warn("%s All probes returned product string; using \"%s\"",
                     LOG_TAG, buf);
            return 0;
        }

        log_error("%s Failed to read serial descriptor at any probed index",
                  LOG_TAG);
        return -1;
    }

    /* Recovery mode: use libirecovery */
    {
        irecv_client_t client = NULL;
        irecv_error_t  err;
        const struct irecv_device_info *info;

        if (dev->ecid != 0)
            err = irecv_open_with_ecid_and_attempts(&client,
                                                    (uint64_t)dev->ecid, 5);
        else
            err = irecv_open_with_ecid_and_attempts(&client, 0, 5);

        if (err != IRECV_E_SUCCESS || !client) {
            log_error("%s iRecovery open failed for serial read: %s",
                      LOG_TAG, irecv_strerror(err));
            return -1;
        }

        info = irecv_get_device_info(client);
        if (!info || !info->serial_string || info->serial_string[0] == '\0') {
            log_error("%s iRecovery: no serial string available", LOG_TAG);
            irecv_close(client);
            return -1;
        }

        strncpy(buf, info->serial_string, len - 1);
        buf[len - 1] = '\0';
        log_debug("%s Read serial (recovery): %s", LOG_TAG, buf);
        irecv_close(client);
        return 0;
    }
}
