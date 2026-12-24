/*
 * subcommands.h -- Standalone subcommand handlers for tr4mpass CLI.
 *
 * Each function implements a top-level mode (--activate-only,
 * --probe-albert) that exits early without entering the bypass
 * pipeline.  Extracted from main.c to keep the entry point under
 * the 300-line cap.
 */

#ifndef TR4MPASS_CLI_SUBCOMMANDS_H
#define TR4MPASS_CLI_SUBCOMMANDS_H

#include "device/device.h"

/**
 * subcmd_probe_albert -- Run the Albert diagnostic probe.
 *
 * Dumps IngestBody fields and drmHandshake response for debugging
 * activation issues.  Requires the device in normal mode with an
 * active lockdownd connection.
 *
 * Returns 0 on success, 1 on failure.
 */
int subcmd_probe_albert(device_info_t *dev);

/**
 * subcmd_activate_only -- Online activation via Albert server.
 *
 * Runs the full drmHandshake + deviceActivation pipeline without
 * the bypass exploit, for devices already in normal mode.
 *
 * Returns 0 on success, 1 on failure.
 */
int subcmd_activate_only(device_info_t *dev);

#endif /* TR4MPASS_CLI_SUBCOMMANDS_H */
