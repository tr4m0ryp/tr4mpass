/*
 * path_c.c -- Path C host-side orchestration for usbliter8 demotion.
 *
 * The actual exploit runs on an RP2350 microcontroller; this module
 * classifies the connected device, detects the PWND:[usbliter8] marker
 * left by a successful run, and prints precise next-step guidance. It
 * deliberately does not implement or transmit any exploit traffic.
 */

#include <string.h>

#include "bypass/path_c.h"
#include "device/device.h"
#include "util/log.h"

#define LOG_TAG "[path_c]"

/* CPIDs with a public usbliter8 PoC (per upstream README, June 2026). */
#define CPID_S4S5    0x8006
#define CPID_A12     0x8020
#define CPID_A12XZ   0x8027
#define CPID_A13     0x8030

/* iSerial marker appended by a successful usbliter8 run. */
#define USBLITER8_PWND_MARKER  "PWND:[usbliter8]"

/* Forward declarations for module callbacks. */
static int path_c_probe(device_info_t *dev);
static int path_c_execute(device_info_t *dev);

const bypass_module_t path_c_module = {
    .name        = "path_c_usbliter8",
    .description = "A12/A13/S4/S5 via usbliter8-assisted demotion (RP2350 required)",
    .probe       = path_c_probe,
    .execute     = path_c_execute
};

int path_c_supported(uint16_t cpid)
{
    switch ((uint32_t)cpid) {
    case CPID_S4S5:
    case CPID_A12:
    case CPID_A13:
        return 1;
    default:
        return 0;
    }
}

int path_c_detect_pwnd(const device_info_t *dev)
{
    if (!dev)
        return 0;
    return strstr(dev->serial, USBLITER8_PWND_MARKER) != NULL;
}

path_c_route_t path_c_classify(const device_info_t *dev)
{
    if (!dev)
        return PATH_C_ROUTE_UNSUPPORTED;

    /* A genuine usbliter8 run leaves its marker in the iSerial string,
     * which detect_device() stores in dev->serial. */
    if (path_c_detect_pwnd(dev))
        return PATH_C_ROUTE_USBLITER8_READY;

    if (path_c_supported((uint16_t)dev->cpid))
        return PATH_C_ROUTE_NEEDS_USBLITER8;

    if (dev->cpid == CPID_A12XZ)
        return PATH_C_ROUTE_THEORETICAL;

    /* Unknown CPID (or chip DB miss): Path C has no route. The restored
     * Path B legacy pipeline remains available as a research fallback. */
    if (dev->cpid == 0 || dev->chip_name[0] == '\0' ||
        strcmp(dev->chip_name, "Unknown") == 0)
        return PATH_C_ROUTE_UNKNOWN;

    /* Known chip, not checkm8-vulnerable, not A12/A13/S4/S5 -> A14+ era. */
    return PATH_C_ROUTE_UNSUPPORTED;
}

/*
 * path_c_probe -- Check if this device belongs to the Path C route.
 *
 * Known A12+ devices in DFU mode are Path C candidates even when the
 * route is theoretical or unsupported: the execute() preflight gives an
 * honest refusal instead of silently trying a dead session flow.
 *
 * Unidentified chips return 0 so auto-selection can fall through to the
 * legacy Path B module. This preserves the original behavior for
 * devices whose CPID could not be read.
 */
static int path_c_probe(device_info_t *dev)
{
    path_c_route_t route;

    if (!dev) {
        log_error(LOG_TAG " NULL device in probe");
        return -1;
    }

    if (dev->checkm8_vulnerable != 0) {
        log_debug(LOG_TAG " Device is checkm8-vulnerable (A5-A11), skipping");
        return 0;
    }

    if (dev->is_dfu_mode != 1) {
        log_debug(LOG_TAG " Device not in DFU mode, skipping");
        return 0;
    }

    route = path_c_classify(dev);
    if (route == PATH_C_ROUTE_UNKNOWN) {
        log_debug(LOG_TAG " Unknown chip; leaving selection to Path B");
        return 0;
    }

    log_info(LOG_TAG " A12+ device in DFU mode detected -- Path C candidate");
    return 1;
}

int path_c_preflight(const device_info_t *dev)
{
    if (!dev)
        return -1;

    switch (path_c_classify(dev)) {
    case PATH_C_ROUTE_USBLITER8_READY:
        log_info(LOG_TAG " Device is already pwned via usbliter8 "
                 "(iSerial marker found)");
        log_info(LOG_TAG " Next step runs on the RP2350 board, not this host:");
        log_info(LOG_TAG "   ./usbliter8ctl demote");
        log_info(LOG_TAG " WARNING: demote is VOLATILE (SEP RAM only). A cold");
        log_info(LOG_TAG " reboot (/sbin/reboot) resets the SEP and clears it.");
        log_info(LOG_TAG " After demote, warm-boot within the same power cycle:");
        log_info(LOG_TAG "   ./usbliter8ctl boot   (or boot iBSS/iBEC from DFU)");
        log_info(LOG_TAG " A demoted device hactivates straight to the home screen");
        log_info(LOG_TAG " (gestalthax mechanism), no activation server needed.");
        return 0;

    case PATH_C_ROUTE_NEEDS_USBLITER8:
        log_error(LOG_TAG " A12/A13/S4/S5 device without a bootrom exploit.");
        log_error(LOG_TAG " The legacy session-activation route is dead on "
                  "iOS 26.2+");
        log_error(LOG_TAG " (factory activation commands removed; nonce barrier "
                  "--");
        log_error(LOG_TAG " see 26.3-vulnerability.md). The viable route:");
        log_error(LOG_TAG "   1. Flash usbliter8 firmware onto an RP2350 board");
        log_error(LOG_TAG "   2. Enter DFU, move the device to the board "
                  "(~1 s run)");
        log_error(LOG_TAG "   3. Replug here -- iSerial will carry "
                  "PWND:[usbliter8]");
        log_error(LOG_TAG " Then run this command again to get demote guidance.");
        log_error(LOG_TAG " Research fallback for iOS <= 26.1: --force-path-b");
        return -1;

    case PATH_C_ROUTE_THEORETICAL:
        log_error(LOG_TAG " A12X/Z: usbliter8 lists this chip as theoretically");
        log_error(LOG_TAG " possible but NOT implemented upstream. No supported");
        log_error(LOG_TAG " route exists today.");
        log_error(LOG_TAG " Research fallback: --force-path-b");
        return -1;

    case PATH_C_ROUTE_UNSUPPORTED:
        log_error(LOG_TAG " %s (CPID 0x%04X): no public bootrom vector.",
                  dev->chip_name[0] ? dev->chip_name : "(unknown)", dev->cpid);
        log_error(LOG_TAG " A14+ configures the USB DART correctly, so the");
        log_error(LOG_TAG " usbliter8 primitive does not apply. Not supported.");
        return -1;

    case PATH_C_ROUTE_UNKNOWN:
        log_warn(LOG_TAG " Unidentified chip (CPID 0x%04X) -- no usbliter8 "
                 "route.", dev->cpid);
        log_warn(LOG_TAG " Use --force-path-b to attempt the legacy session flow");
        log_warn(LOG_TAG " (research only; expect the nonce barrier on "
                 "iOS 26.2+).");
        return -1;
    }

    return -1;
}

/*
 * path_c_execute -- Print Path C guidance.
 *
 * There is no host-side bypass to complete: the RP2350 runs the exploit
 * and demotion. Returning 0 here would make the CLI claim success without
 * a demoted device, so execute() always reports failure while keeping the
 * guidance actionable.
 */
static int path_c_execute(device_info_t *dev)
{
    int preflight_rc;

    if (!dev) {
        log_error(LOG_TAG " NULL device in execute");
        return -1;
    }

    log_info(LOG_TAG " === Path C: usbliter8-assisted demotion ===");
    log_info(LOG_TAG " Device: %s (CPID 0x%04X, ECID 0x%llX)",
             dev->product_type, dev->cpid,
             (unsigned long long)dev->ecid);

    preflight_rc = path_c_preflight(dev);
    if (preflight_rc == 0) {
        log_info(LOG_TAG " Host guidance complete. Demotion still has to run");
        log_info(LOG_TAG " on the RP2350; no host-side bypass was attempted.");
    } else {
        log_error(LOG_TAG " No host-side Path C action is available.");
    }

    return -1;
}
