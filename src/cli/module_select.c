/*
 * module_select.c -- Bypass module registration, selection, and diagnostics.
 *
 * Extracted from main.c to keep the entry point under 300 lines.
 */

#include <stdio.h>
#include <string.h>

#include "cli/module_select.h"
#include "bypass/path_a.h"
#include "bypass/path_b.h"
#include "bypass/path_c.h"
#include "util/log.h"
#include "util/errors.h"

#define LOG_TAG "[bypass]"

void register_bypass_modules(void)
{
    if (bypass_register(&path_a_module) < 0)
        log_warn("[bypass] Failed to register Path A module");
    if (bypass_register(&path_b_module) < 0)
        log_warn("[bypass] Failed to register Path B module");
    if (bypass_register(&path_c_module) < 0)
        log_warn("[bypass] Failed to register Path C module");
    log_debug("Registered %d bypass module(s)", bypass_count());
}

/* DIAG: improved unsupported-device diagnostics (P3) */
static void print_module_diagnostics(const device_info_t *dev)
{
    char diag[256];

    snprintf(diag, sizeof(diag),
             "No compatible bypass module (DFU=%s CPID=0x%04X Chip=%s checkm8=%s)",
             dev->is_dfu_mode ? "YES" : "NO", dev->cpid,
             dev->chip_name[0] ? dev->chip_name : "(unknown)",
             dev->checkm8_vulnerable ? "YES" : "NO");

    if (!dev->is_dfu_mode) {
        err_ctx(ERR_DFU_MODE, diag,
                "Your phone needs to be in DFU mode (black screen, no logo). "
                "See DFU instructions for your model");
    } else if (!dev->checkm8_vulnerable && dev->cpid != 0) {
        /* A12+ detected -- direct to Path C (usbliter8) or Path B. */
        if (path_c_supported((uint16_t)dev->cpid)) {
            err_ctx(ERR_CHIP_UNSUPPORTED, diag,
                    "This chip (A12/A13) supports Path C (usbliter8, RP2350 required). "
                    "Use --force-path-c or see README for hardware setup");
        } else {
            err_ctx(ERR_CHIP_UNSUPPORTED, diag,
                    "This chip (A12+) needs Path B, which supports iOS 12-26.1. "
                    "iOS 26.2+ removed the factory activation commands Path B uses");
        }
    } else if (dev->cpid == 0) {
        err_ctx(ERR_CPID_UNPARSED, diag,
                "Try reconnecting USB and re-entering DFU mode, or use --cpid to set manually");
    } else if (dev->chip_name[0] == '\0' ||
               strcmp(dev->chip_name, "Unknown") == 0) {
        err_ctx(ERR_CHIP_UNSUPPORTED, diag,
                "Chip not found in the chip database. "
                "This phone model may not be supported yet");
    } else {
        err_ctx(ERR_CHIP_UNSUPPORTED, diag,
                "No registered bypass module matched this device");
    }
}

const bypass_module_t *select_bypass_module(device_info_t *dev,
                                            const cli_opts_t *opts)
{
    if (opts->force_path_a) { log_info("Path A forced"); return &path_a_module; }
    if (opts->force_path_b) { log_info("Path B forced"); return &path_b_module; }
    if (opts->force_path_c) { log_info("Path C forced"); return &path_c_module; }
    const bypass_module_t *mod = bypass_select(dev);
    if (!mod) { print_module_diagnostics(dev); return NULL; }
    log_info("Auto-selected module: %s", mod->name);
    return mod;
}
