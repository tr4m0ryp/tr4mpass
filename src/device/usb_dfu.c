/* usb_dfu.c -- Apple DFU mode device detection and raw USB I/O (libusb) */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>
#include <unistd.h>
#include <errno.h>

#include "device/usb_dfu.h"
#include "util/usb_helpers.h"
#include "util/log.h"

/* DFU control transfer direction flags */
#define DFU_REQUEST_OUT  (LIBUSB_ENDPOINT_OUT | LIBUSB_REQUEST_TYPE_CLASS | \
                          LIBUSB_RECIPIENT_INTERFACE)
#define DFU_REQUEST_IN   (LIBUSB_ENDPOINT_IN  | LIBUSB_REQUEST_TYPE_CLASS | \
                          LIBUSB_RECIPIENT_INTERFACE)

/* Maximum chunk size for a single DFU transfer */
#define DFU_MAX_TRANSFER 0x800

/* Retry / timing constants for pre-claim serial descriptor reads */
#define USB_PRE_CLAIM_READ_RETRIES   5
#define USB_PRE_CLAIM_RETRY_DELAY_US 200000  /* 200ms between retries */
#define USBIPD_SETTLE_DELAY_US       500000  /* 500ms for vhci settle */

/* Module-global libusb context */
static libusb_context *g_ctx = NULL;

/*
 * Serial descriptor cached before interface claim.
 * libusb_get_string_descriptor_ascii succeeds on the default control
 * pipe without any interface being claimed.  After libusb_claim_interface
 * is called some USB-IP / usbipd stacks reconfigure their virtual device
 * state and the same read returns 0 bytes.  Reading once before claiming
 * and caching the result works around this.
 */
static char    g_pre_claim_serial[DFU_SERIAL_MAX];
static uint8_t g_pre_claim_iserial_idx;

static int read_string_descriptor_utf16_ascii(libusb_device_handle *handle,
                                              uint8_t index,
                                              unsigned char *buf, size_t buf_len);

int usb_dfu_init(void)
{
    int ret;
    if (g_ctx)
        return 0;
    ret = libusb_init(&g_ctx);
    if (ret != LIBUSB_SUCCESS) {
        log_error("libusb_init failed: %s", libusb_strerror(ret));
        return -1;
    }
#if LIBUSB_API_VERSION >= 0x01000106
    libusb_set_option(g_ctx, LIBUSB_OPTION_LOG_LEVEL, LIBUSB_LOG_LEVEL_WARNING);
#else
    libusb_set_debug(g_ctx, LIBUSB_LOG_LEVEL_WARNING);
#endif
    log_debug("libusb context initialized");
    return 0;
}

void usb_dfu_cleanup(void)
{
    if (g_ctx) {
        libusb_exit(g_ctx);
        g_ctx = NULL;
    }
}

libusb_context *usb_dfu_ctx(void)
{
    return g_ctx;
}

int usb_dfu_find(libusb_device_handle **handle, uint8_t *iserial_out)
{
    libusb_device **devs = NULL;
    ssize_t count;
    ssize_t i;
    int found = 0;

    if (!handle)
        return -1;
    *handle = NULL;
    if (iserial_out)
        *iserial_out = 0;

    if (!g_ctx) {
        log_error("usb_dfu_find: libusb not initialized (call usb_dfu_init first)");
        return -1;
    }

    count = libusb_get_device_list(g_ctx, &devs);
    if (count < 0) {
        log_error("libusb_get_device_list failed: %s",
                  libusb_strerror((int)count));
        return -1;
    }

    for (i = 0; i < count; i++) {
        struct libusb_device_descriptor desc;
        int ret = libusb_get_device_descriptor(devs[i], &desc);
        if (ret != LIBUSB_SUCCESS)
            continue;

        if (desc.idVendor == APPLE_VID && desc.idProduct == DFU_PID) {
            ret = libusb_open(devs[i], handle);
            if (ret != LIBUSB_SUCCESS) {
                log_error("failed to open DFU device: %s",
                          libusb_strerror(ret));
                *handle = NULL;
                continue;
            }
            if (iserial_out)
                *iserial_out = desc.iSerialNumber;
            log_info("DFU device found (bus %d, addr %d, iSerial=%u)",
                     libusb_get_bus_number(devs[i]),
                     libusb_get_device_address(devs[i]),
                     (unsigned)desc.iSerialNumber);

            /*
             * Read the serial string descriptor NOW, before claiming the
             * interface.  On usbipd-win, libusb_claim_interface causes
             * the virtual device to drop into a state where descriptor
             * reads on EP0 return 0 bytes.  Cache the result for
             * usb_dfu_read_info() to use as its primary source.
             *
             * Brief settle delay: usbipd establishes its vhci_hcd TCP
             * channel asynchronously after libusb_open returns.  Without
             * this delay the first control transfer times out even though
             * the device is physically present.
             */
            usleep(USBIPD_SETTLE_DELAY_US);
            g_pre_claim_serial[0] = '\0';
            g_pre_claim_iserial_idx = desc.iSerialNumber;
            if (desc.iSerialNumber != 0) {
                int n = 0;
                int attempt;
                for (attempt = 0; attempt < USB_PRE_CLAIM_READ_RETRIES; attempt++) {
                    n = read_string_descriptor_utf16_ascii(
                            *handle, desc.iSerialNumber,
                            (unsigned char *)g_pre_claim_serial,
                            sizeof(g_pre_claim_serial));
                    if (n > 0)
                        break;
                    if (attempt < USB_PRE_CLAIM_READ_RETRIES - 1)
                        usleep(USB_PRE_CLAIM_RETRY_DELAY_US);
                }
                if (n > 0) {
                    g_pre_claim_serial[n] = '\0';
                    log_debug("pre-claim serial (idx %u): %s",
                              (unsigned)desc.iSerialNumber, g_pre_claim_serial);
                } else {
                    g_pre_claim_serial[0] = '\0';
                    log_debug("pre-claim serial read failed after retries (idx %u): %s",
                              (unsigned)desc.iSerialNumber,
                              n < 0 ? libusb_strerror(n) : "empty");
                }
            }

            found = 1;
            break;
        }
    }

    libusb_free_device_list(devs, 1);

    if (!found) {
        log_debug("no Apple DFU device found");
        return -1;
    }

    libusb_detach_kernel_driver(*handle, 0);  /* Linux: detach kernel driver; ignore error */

    /* Claim interface 0 (DFU interface) */
    {
        int ret = libusb_claim_interface(*handle, 0);
        if (ret == LIBUSB_ERROR_BUSY) {
            /*
             * EBUSY: a previous killed run left the interface claimed
             * in the kernel's usbip virtual HCD.  Force usbipd to
             * detach and reattach to clear the stale state, then retry.
             */
            log_warn("claim interface 0 busy -- forcing usbipd reattach to clear stale state");
            libusb_close(*handle);
            *handle = NULL;

            if (getenv("WSL_DISTRO_NAME")) {
                /* Resolve usbipd.exe -- -NoProfile skips user PATH additions;
                 * fall back to the default install dir under %ProgramFiles%. */
                system("powershell.exe -NoProfile -NonInteractive -Command "
                       "'$u = if (Get-Command usbipd -EA 0) {\"usbipd\"} "
                       "else {\"$env:ProgramFiles\\usbipd-win\\usbipd.exe\"}; "
                       "try { & $u detach --hardware-id " DFU_USB_VIDPID_STR " 2>$null } catch {}; "
                       "Start-Sleep -Milliseconds 2000; "
                       "try { & $u attach --hardware-id " DFU_USB_VIDPID_STR " --wsl 2>$null } catch {}' "
                       ">/dev/null 2>&1");
                sleep(3); /* wait for re-enumeration */
            }
            /* The caller (checkm8_exploit / usb_dfu_find retry) will call
             * usb_dfu_find again after returning error. */
            return -1;
        }
        if (ret != LIBUSB_SUCCESS)
            log_warn("failed to claim interface 0: %s (continuing anyway)",
                     libusb_strerror(ret));
    }

    return 0;
}

/* Pre-claim serial cache accessors for usb_dfu_serial.c */
const char *usb_dfu_pre_claim_serial(void)    { return g_pre_claim_serial; }
uint8_t usb_dfu_pre_claim_iserial_idx(void)   { return g_pre_claim_iserial_idx; }

int usb_dfu_reopen(libusb_device_handle **handle, uint8_t *iserial_out)
{
    int attempt;

    if (!handle)
        return -1;
    *handle = NULL;
    if (iserial_out)
        *iserial_out = 0;

    if (!g_ctx)
        return -1;

    for (attempt = 0; attempt < 20; attempt++) {
        libusb_device **devs = NULL;
        ssize_t count, i;

        if (attempt > 0)
            usleep(attempt < 4 ? 50000 : 250000);

        count = libusb_get_device_list(g_ctx, &devs);
        if (count < 0)
            continue;

        for (i = 0; i < count; i++) {
            struct libusb_device_descriptor desc;
            if (libusb_get_device_descriptor(devs[i], &desc) != LIBUSB_SUCCESS)
                continue;
            if (desc.idVendor == APPLE_VID && desc.idProduct == DFU_PID) {
                if (libusb_open(devs[i], handle) != LIBUSB_SUCCESS) {
                    *handle = NULL;
                    continue;
                }
                if (iserial_out)
                    *iserial_out = desc.iSerialNumber;
                log_info("DFU device reopened (bus %d, addr %d, iSerial=%u, try %d)",
                         libusb_get_bus_number(devs[i]),
                         libusb_get_device_address(devs[i]),
                         (unsigned)desc.iSerialNumber, attempt + 1);
                libusb_free_device_list(devs, 1);
                /*
                 * Do NOT claim the interface.  libusb_claim_interface
                 * sends SET_INTERFACE which resets the DFU state machine
                 * and destroys staged data.  All DFU traffic is
                 * control transfers on EP0 -- no claim needed.
                 */
                return 0;
            }
        }
        libusb_free_device_list(devs, 1);
    }
    return -1;
}

/*
 * read_string_descriptor_utf16_ascii -- Read a USB string descriptor
 * directly via UTF-16LE with a fixed langid, convert to ASCII.
 * Used as the primary path because libusb_get_string_descriptor_ascii
 * times out fetching language IDs on some stacks (usbipd, Apple Silicon).
 */
static int read_string_descriptor_utf16_ascii(libusb_device_handle *handle,
                                              uint8_t index,
                                              unsigned char *buf, size_t buf_len)
{
    unsigned char raw[DFU_SERIAL_MAX * 2];
    int ret, raw_len, out = 0, i;
    if (!handle || !buf || buf_len < 2 || index == 0)
        return LIBUSB_ERROR_INVALID_PARAM;
    ret = libusb_get_string_descriptor(handle, index, 0x0409,
                                       raw, (int)sizeof(raw));
    if (ret < 0) return ret;
    raw_len = ret;
    if (raw_len < 2 || raw[1] != LIBUSB_DT_STRING)
        return LIBUSB_ERROR_IO;
    for (i = 2; i + 1 < raw_len && out < (int)buf_len - 1; i += 2) {
        unsigned char lo = raw[i], hi = raw[i + 1];
        if (hi == 0 && lo >= 0x20 && lo <= 0x7E)
            buf[out++] = lo;
        else if (hi == 0 && (lo == '\r' || lo == '\n' || lo == '\t'))
            buf[out++] = lo;
        else
            buf[out++] = '?';
    }
    buf[out] = '\0';
    return out;
}

int usb_dfu_send(libusb_device_handle *handle, const void *data, size_t len)
{
    size_t sent = 0;
    uint16_t block_num = 0;
    int ret;

    if (!handle || (!data && len > 0))
        return -1;

    /* DFU DNLOAD: send in DFU_MAX_TRANSFER chunks; wValue is block number (DFU spec). */
    while (sent < len) {
        size_t chunk = len - sent;
        if (chunk > DFU_MAX_TRANSFER)
            chunk = DFU_MAX_TRANSFER;

        ret = usb_ctrl_transfer(handle, DFU_REQUEST_OUT, DFU_DNLOAD,
                                block_num, 0, (unsigned char *)data + sent,
                                (uint16_t)chunk, DFU_USB_TIMEOUT);
        if (ret < 0) {
            log_error("DFU DNLOAD failed at offset %zu: %s",
                      sent, libusb_strerror(ret));
            usb_print_error(ret);
            return -1;
        }
        if (ret == 0) {
            /* Zero-byte transfer: sent would never advance and the loop would spin forever. */
            log_error("DFU DNLOAD transferred 0 bytes at offset %zu", sent);
            return -1;
        }

        sent += (size_t)ret;
        log_debug("DFU DNLOAD block %u: sent %zu / %zu bytes", (unsigned)block_num, sent, len);
        block_num++;
    }

    return 0;
}

int usb_dfu_recv(libusb_device_handle *handle, void *buf, size_t len,
                 size_t *actual)
{
    int ret;
    uint16_t xfer_len;

    if (!handle || !buf || !actual)
        return -1;

    *actual = 0;

    if (len > DFU_MAX_TRANSFER)
        xfer_len = DFU_MAX_TRANSFER;
    else
        xfer_len = (uint16_t)len;

    ret = usb_ctrl_transfer(handle, DFU_REQUEST_IN, DFU_UPLOAD,
                            0, 0, (unsigned char *)buf,
                            xfer_len, DFU_USB_TIMEOUT);
    if (ret < 0) {
        log_error("DFU UPLOAD failed: %s", libusb_strerror(ret));
        usb_print_error(ret);
        return -1;
    }

    *actual = (size_t)ret;
    log_debug("DFU UPLOAD: received %zu bytes", *actual);
    return 0;
}

void usb_dfu_close(libusb_device_handle *handle)
{
    if (!handle)
        return;

    libusb_release_interface(handle, 0);
    libusb_close(handle);
    /* Invalidate the pre-claim serial cache so the next usb_dfu_find
     * reads a fresh descriptor (important after exploit -- the serial
     * may now contain "PWND:" which the stale cache would hide). */
    g_pre_claim_serial[0] = '\0';
    g_pre_claim_iserial_idx = 0;
    log_debug("DFU device handle closed");
}
