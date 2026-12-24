/*
 * path_c.h -- Path C: usbliter8-assisted demotion for A12+ devices.
 *
 * Path C is the host-side classification and guidance layer for the
 * usbliter8 SecureROM exploit. The exploit itself runs on an RP2350
 * board; this module never implements it. It tells the user whether the
 * connected chip is covered, whether the device has already been pwned
 * (PWND:[usbliter8] in iSerial), and what to run next.
 *
 * Route reality (2026 research, see 26.3-vulnerability.md):
 *   - A12 (0x8020), A13 (0x8030), S4/S5 (0x8006): public PoC, RP2350
 *   - A12X/Z (0x8027): theoretical, not implemented upstream
 *   - A14+: USB DART is configured correctly, no public vector
 *   - unknown chip: no Path C route; use Path B legacy research path
 */

#ifndef TR4MPASS_PATH_C_H
#define TR4MPASS_PATH_C_H

#include "bypass/bypass.h"

/* The Path C module for registration with bypass_register(). */
extern const bypass_module_t path_c_module;

/*
 * path_c_route_t -- Feasibility classification for a Path C candidate,
 * derived from the CPID and the DFU iSerial exploit markers.
 */
typedef enum {
    /* iSerial carries PWND:[usbliter8]: the device is exploited and can
     * be demoted via usbliter8ctl on the RP2350 board (host cannot). */
    PATH_C_ROUTE_USBLITER8_READY,
    /* A12 (0x8020) / A13 (0x8030) / S4/S5 (0x8006) with no exploit
     * marker: the public usbliter8 PoC covers this chip, but it must run
     * on RP2350 hardware first. */
    PATH_C_ROUTE_NEEDS_USBLITER8,
    /* A12X/Z (0x8027): upstream lists as "theoretically possible,
     * not implemented". */
    PATH_C_ROUTE_THEORETICAL,
    /* Known non-checkm8 chip outside A12/A13/S4/S5 (A14+): DART is
     * configured correctly, no public bootrom vector. Honest refusal. */
    PATH_C_ROUTE_UNSUPPORTED,
    /* Unidentified chip: Path C has no route. Path B remains available
     * as a legacy research path. */
    PATH_C_ROUTE_UNKNOWN,
} path_c_route_t;

/*
 * path_c_supported -- Quick check: does this CPID have a usbliter8 PoC?
 * Returns 1 for A12 (0x8020), A13 (0x8030), S4/S5 (0x8006); 0 otherwise.
 */
int path_c_supported(uint16_t cpid);

/*
 * path_c_detect_pwnd -- Check iSerial for the "PWND:[usbliter8]" marker.
 * Returns 1 if the marker is present, 0 otherwise.
 */
int path_c_detect_pwnd(const device_info_t *dev);

/*
 * path_c_classify -- Classify a probed device into a Path C route.
 * Pure except for reading device fields; no USB or network access.
 * Returns PATH_C_ROUTE_UNSUPPORTED for a NULL device.
 */
path_c_route_t path_c_classify(const device_info_t *dev);

/*
 * path_c_preflight -- Print route-specific guidance and report whether
 * the host has reached the end of its Path C work.
 *
 * Returns 0 when the device is already pwned (PWND:[usbliter8]) and the
 * next action is on the RP2350; returns -1 for every route that cannot
 * proceed from the host. The caller must not interpret 0 as a completed
 * bypass: demotion still has to run on the board.
 */
int path_c_preflight(const device_info_t *dev);

#endif /* TR4MPASS_PATH_C_H */
