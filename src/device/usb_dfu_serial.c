/*
 * usb_dfu_serial.c -- DFU serial descriptor reading and CPID/ECID parsing.
 *
 * Split from usb_dfu.c (M1). Contains the serial-string descriptor
 * probe logic: reading USB string descriptors at multiple indices,
 * falling back through UTF-16 raw reads, and parsing CPID/ECID hex
 * fields from the resulting ASCII string.
 */

#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <inttypes.h>
#include <unistd.h>

#include "device/usb_dfu.h"
#include "util/log.h"

/* Legacy fallback string indices tried when the device does not
 * advertise a serial descriptor via bDeviceDescriptor.iSerialNumber.
 * Pre-A9 iBoot exposes CPID/ECID at index 3; A14+ moves it to 4. */
#define DFU_SERIAL_LEGACY_A  3
#define DFU_SERIAL_LEGACY_B  4

/* Retry / timing constants for descriptor reads */
#define USB_SERIAL_READ_RETRIES    3
#define USB_SERIAL_RETRY_DELAY_US  50000   /* 50ms between retries */

/* USB language ID for direct UTF-16 descriptor reads */
#define USB_LANGID_ENGLISH_US  0x0409

/* ASCII printable range for UTF-16 -> ASCII conversion */
#define ASCII_PRINTABLE_MIN  0x20
#define ASCII_PRINTABLE_MAX  0x7E

/* Length of "Apple Mobile Device" prefix for product-string detection */
#define APPLE_PRODUCT_STRING_PREFIX_LEN  19

/* Parse hex value after key prefix (e.g. "CPID:" -> 0x8015). */
static int parse_hex_field(const char *serial, const char *key, uint64_t *out)
{
    const char *p;
    char *endptr;

    if (!serial || !key || !out)
        return -1;
    p = strstr(serial, key);
    if (!p)
        return -1;
    endptr = NULL;
    *out = strtoull(p + strlen(key), &endptr, 16);
    if (!endptr || endptr == p + strlen(key)) {
        log_warn("parse_hex_field: garbage value for key '%s'", key);
        *out = 0;
    }
    return 0;
}

/*
 * Fallback descriptor reader for usbipd/libusb stacks where
 * libusb_get_string_descriptor_ascii() times out while fetching language IDs.
 * Reads the UTF-16LE string directly with a fixed langid and converts to ASCII.
 */
static int read_string_descriptor_utf16_ascii(libusb_device_handle *handle,
                                              uint8_t index,
                                              unsigned char *buf, size_t buf_len)
{
    unsigned char raw[DFU_SERIAL_MAX * 2];
    int ret;
    int raw_len;
    int out = 0;
    int i;

    if (!handle || !buf || buf_len < 2 || index == 0)
        return LIBUSB_ERROR_INVALID_PARAM;

    ret = libusb_get_string_descriptor(handle, index, USB_LANGID_ENGLISH_US,
                                       raw, (int)sizeof(raw));
    if (ret < 0)
        return ret;
    raw_len = ret;
    if (raw_len < 2 || raw[1] != LIBUSB_DT_STRING)
        return LIBUSB_ERROR_IO;

    for (i = 2; i + 1 < raw_len && out < (int)buf_len - 1; i += 2) {
        unsigned char lo = raw[i];
        unsigned char hi = raw[i + 1];
        if (hi == 0 && lo >= ASCII_PRINTABLE_MIN && lo <= ASCII_PRINTABLE_MAX) {
            buf[out++] = lo;
        } else if (hi == 0 && (lo == '\r' || lo == '\n' || lo == '\t')) {
            buf[out++] = lo;
        } else {
            buf[out++] = '?';
        }
    }
    buf[out] = '\0';
    return out;
}

/*
 * try_read_serial_descriptor -- Read one string descriptor at `index`
 * into buf (NUL-terminated on success).  Retries transient PIPE/TIMEOUT
 * errors up to twice.  Returns the number of ASCII bytes read (>=0) on
 * success, or the libusb error on hard failure.  A returned length of
 * zero is treated as a hard failure -- the descriptor exists but is
 * empty, which no Apple DFU firmware produces for CPID/ECID.
 */
static int try_read_serial_descriptor(libusb_device_handle *handle,
                                      uint8_t index,
                                      unsigned char *buf, size_t buf_len)
{
    int ret = LIBUSB_ERROR_INVALID_PARAM;
    int attempt;

    if (index == 0)
        return LIBUSB_ERROR_INVALID_PARAM;

    for (attempt = 0; attempt < USB_SERIAL_READ_RETRIES; attempt++) {
        ret = libusb_get_string_descriptor_ascii(handle, index,
                                                 buf, (int)buf_len);
        if (ret > 0)
            break;
        if (ret == 0 || ret == LIBUSB_ERROR_TIMEOUT) {
            int fb = read_string_descriptor_utf16_ascii(handle, index, buf, buf_len);
            if (fb > 0)
                return fb;
        }
        if (ret >= 0)
            break;
        if (ret != LIBUSB_ERROR_PIPE && ret != LIBUSB_ERROR_TIMEOUT)
            break;
        if (attempt < USB_SERIAL_READ_RETRIES - 1) {
            log_warn("serial descriptor read at idx %u: %s (attempt %d/%d, retrying)",
                     (unsigned)index, libusb_strerror(ret),
                     attempt + 1, USB_SERIAL_READ_RETRIES);
            usleep(USB_SERIAL_RETRY_DELAY_US);
        }
    }
    return ret;
}

int usb_dfu_read_info(libusb_device_handle *handle, uint8_t iserial_hint,
                      uint32_t *cpid, uint64_t *ecid,
                      char *serial, size_t serial_len)
{
    unsigned char buf[DFU_SERIAL_MAX];
    unsigned char sentinel_buf[DFU_SERIAL_MAX];
    int sentinel_len = 0;
    int all_product_string = 1;
    int any_success = 0;
    uint64_t val;
    uint8_t probe_order[3];
    size_t probe_count = 0;
    size_t i, j;

    const char *cached_serial = usb_dfu_pre_claim_serial();
    uint8_t     cached_idx    = usb_dfu_pre_claim_iserial_idx();

    if (!handle)
        return -1;

    /* Initialize outputs to safe defaults */
    if (cpid) *cpid = 0;
    if (ecid) *ecid = 0;
    if (serial && serial_len > 0) serial[0] = '\0';
    buf[0] = '\0';
    sentinel_buf[0] = '\0';

    /*
     * Build a deduplicated probe order.  Hint first (typically the
     * device's own bDeviceDescriptor.iSerialNumber), then the two
     * legacy indices that cover every shipped Apple iBoot layout.
     *
     * Special case: if a pre-claim serial was cached in usb_dfu_find,
     * use it directly when the hint index matches, avoiding a descriptor
     * read on the now-claimed interface (which may return 0 on usbipd).
     */
    if (iserial_hint != 0 &&
        cached_serial[0] != '\0' &&
        cached_idx == iserial_hint &&
        strstr(cached_serial, "CPID:") != NULL) {

        int slen = (int)strlen(cached_serial);
        log_debug("usb_dfu_read_info: using pre-claim serial cache (idx %u): %s",
                  (unsigned)iserial_hint, cached_serial);
        memcpy(buf, cached_serial, (size_t)slen + 1);
        any_success = 1;
        all_product_string = 0;
    }

    if (!any_success) {
        if (iserial_hint != 0)
            probe_order[probe_count++] = iserial_hint;
        if (DFU_SERIAL_LEGACY_A != iserial_hint)
            probe_order[probe_count++] = DFU_SERIAL_LEGACY_A;
        if (DFU_SERIAL_LEGACY_B != iserial_hint &&
            DFU_SERIAL_LEGACY_B != DFU_SERIAL_LEGACY_A)
            probe_order[probe_count++] = DFU_SERIAL_LEGACY_B;

        for (i = 0; i < probe_count; i++) {
            uint8_t idx = probe_order[i];
            int ret;

            /* Skip if we already tried this index (defensive; the dedupe
             * above should have caught it). */
            int already = 0;
            for (j = 0; j < i; j++) {
                if (probe_order[j] == idx) { already = 1; break; }
            }
            if (already)
                continue;

            ret = try_read_serial_descriptor(handle, idx, buf, sizeof(buf));
            if (ret <= 0) {
                log_debug("serial descriptor idx %u: %s",
                          (unsigned)idx,
                          ret == 0 ? "empty" : libusb_strerror(ret));
                continue;
            }

            if (ret >= (int)sizeof(buf))
                ret = (int)sizeof(buf) - 1;
            buf[ret] = '\0';
            any_success = 1;
            log_debug("DFU serial string (idx %u): %s", (unsigned)idx, (char *)buf);

            /*
             * When the read returns the human-readable product string, the
             * device exposed CPID/ECID at a different descriptor.  Record
             * the last one we saw so the sentinel diagnostic can still
             * report what the user is seeing, then keep probing.
             */
            if (strncmp((char *)buf, "Apple Mobile Device",
                        APPLE_PRODUCT_STRING_PREFIX_LEN) == 0) {
                memcpy(sentinel_buf, buf, (size_t)ret + 1);
                sentinel_len = ret;
                continue;
            }

            /* Non-product string: this is the descriptor we want. */
            all_product_string = 0;
            log_info("DFU serial descriptor resolved at index %u", (unsigned)idx);
            break;
        }
    } /* end if (!any_success) probe loop */

    if (!any_success) {
        log_error("Cannot read USB serial descriptors. "
                  "Check cable (use data-capable, not charge-only) "
                  "and try a different USB port (avoid hubs).");
        return -1;
    }

    if (all_product_string) {
        /*
         * Every probe returned the product string, so the caller must
         * either provide --cpid/--ecid or re-enter true SecureROM DFU.
         * Report through the same success path so caller-level override
         * logic (main.c) can still fire.
         */
        if (sentinel_len > 0) {
            if (sentinel_len >= (int)sizeof(sentinel_buf))
                sentinel_len = (int)sizeof(sentinel_buf) - 1;
            sentinel_buf[sentinel_len] = '\0';
            if (serial && serial_len > 0) {
                strncpy(serial, (char *)sentinel_buf, serial_len - 1);
                serial[serial_len - 1] = '\0';
            }
        }
        log_error("DFU serial descriptor at every probed index returned only the product string.");
        log_info("This usually means the device exposes CPID/ECID at a different index");
        log_info("than the tool probes (or is not in true SecureROM DFU).  Verify with");
        log_info("`irecovery -q` and re-run with `--cpid 0xXXXX --ecid 0xYYYYYY`,");
        log_info("or re-enter DFU with the correct button sequence:");
        log_info("  Home button:  Power+Home 10s, release Power, hold Home 5s");
        log_info("  Face ID:      Vol-Up, Vol-Down, hold Side to black screen,");
        log_info("                Side+Vol-Down 5s, release Side, hold Vol-Down 10s");
        log_info("Screen must stay completely BLACK (no Apple logo).");
        return 0;
    }

    /* Copy full serial string to caller */
    if (serial && serial_len > 0) {
        strncpy(serial, (char *)buf, serial_len - 1);
        serial[serial_len - 1] = '\0';
    }

    /* Parse CPID */
    if (cpid) {
        if (parse_hex_field((char *)buf, "CPID:", &val) == 0) {
            *cpid = (uint32_t)val;
            log_info("CPID: 0x%04X", *cpid);
        } else {
            log_warn("Could not read CPID from DFU serial string. "
                     "Device may not be in DFU mode, or model is not "
                     "in chip database. Serial: %s", (char *)buf);
        }
    }

    /* Parse ECID */
    if (ecid) {
        if (parse_hex_field((char *)buf, "ECID:", &val) == 0) {
            *ecid = val;
            log_info("ECID: 0x%016" PRIX64, *ecid);
        } else {
            log_warn("Could not read ECID from DFU serial string. "
                     "Device may not be in DFU mode. Serial: %s",
                     (char *)buf);
        }
    }

    return 0;
}
