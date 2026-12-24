/*
 * path_b_steps.h -- Step functions for Path B bypass flow.
 *
 * Internal to the bypass module. Called by path_b_execute() in path_b.c.
 */

#ifndef TR4MPASS_PATH_B_STEPS_H
#define TR4MPASS_PATH_B_STEPS_H

#include <plist/plist.h>
#include "device/device.h"

/** Step 1/10: DFU -> recovery mode via DFU_ABORT + USB poll. */
int step_reboot_to_recovery(device_info_t *dev);

/** Step 3/10: recovery -> normal iOS via iRecovery reboot + idevice poll. */
int step_reboot_to_normal(device_info_t *dev);

/** Step 4/10: probe for patched mobileactivationd (jailbreak check). */
int step_check_jailbreak(device_info_t *dev);

/** Steps 6-8/10: session info + drmHandshake + activation info. */
int step_session_handshake(device_info_t *dev,
                           plist_t *out_response,
                           plist_t *out_info);

#endif /* TR4MPASS_PATH_B_STEPS_H */
