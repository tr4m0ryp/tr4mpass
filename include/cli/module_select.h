/*
 * module_select.h -- Bypass module selection and diagnostics.
 *
 * Extracted from main.c to stay under the 300-line source file cap.
 * Owns the auto-select logic (probe order: C before B for A12/A13)
 * and the diagnostic messaging for unsupported devices.
 */

#ifndef TR4MPASS_CLI_MODULE_SELECT_H
#define TR4MPASS_CLI_MODULE_SELECT_H

#include "bypass/bypass.h"
#include "cli/parse_args.h"
#include "device/device.h"

/*
 * register_bypass_modules -- Register all known bypass modules (A, B, C).
 */
void register_bypass_modules(void);

/*
 * select_bypass_module -- Choose a bypass module based on device info
 * and CLI force flags. Returns NULL if no module matches (diagnostics
 * are printed to stderr in that case).
 */
const bypass_module_t *select_bypass_module(device_info_t *dev,
                                            const cli_opts_t *opts);

#endif /* TR4MPASS_CLI_MODULE_SELECT_H */
