/*
 * path_b.h -- Path B bypass module for A12+ devices.
 *
 * Chains: DFU identity manipulation -> signal detection ->
 * drmHandshake session activation -> deletescript cleanup -> verify.
 * Does NOT use a BootROM exploit -- works through identity
 * manipulation and the session-mode activation protocol.
 */

#ifndef TR4MPASS_PATH_B_H
#define TR4MPASS_PATH_B_H

#include "bypass/bypass.h"

/* The Path B bypass module for registration with bypass_register(). */
extern const bypass_module_t path_b_module;

/*
 * Identity verification status codes returned by path_b_manipulate_identity().
 *
 * PATH_B_ID_DESCRIPTOR_CONFIRMED: env-var written AND USB descriptor reflects
 *   the new serial.  Strongest confirmation.
 * PATH_B_ID_ENVVAR_ONLY: env-var write succeeded but the USB string descriptor
 *   still shows the original serial.  Expected on A12+ where iBoot does not
 *   regenerate the descriptor from the env-var.  Session activation works
 *   regardless -- the patched mobileactivationd reads the env-var, not the
 *   descriptor.
 * PATH_B_ID_ERROR: write failed outright.
 */
#define PATH_B_ID_DESCRIPTOR_CONFIRMED  0
#define PATH_B_ID_ENVVAR_ONLY           1
#define PATH_B_ID_ERROR                -1

/*
 * path_b_manipulate_identity -- Modify device serial in recovery mode.
 * Appends PWND:[checkm8] marker to the serial string via iRecovery setenv,
 * then reads the USB string descriptor back to verify whether the
 * descriptor was actually updated (it usually is NOT on A12+).
 *
 * Returns PATH_B_ID_DESCRIPTOR_CONFIRMED (0), PATH_B_ID_ENVVAR_ONLY (1),
 * or PATH_B_ID_ERROR (-1).  The bypass flow continues on both 0 and 1.
 */
int path_b_manipulate_identity(device_info_t *dev);

/*
 * path_b_read_serial -- Read current serial descriptor from DFU mode.
 * Copies the serial string into buf (up to len bytes including NUL).
 * Returns 0 on success, -1 on error.
 */
int path_b_read_serial(device_info_t *dev, char *buf, size_t len);

/*
 * path_b_write_serial -- Write a modified serial descriptor to the device.
 * Routes through path_b_write_serial_irecovery() which uses libirecovery
 * setenv commands from recovery mode (SET_DESCRIPTOR is rejected by A12+ BootROM).
 * Returns 0 on success, -1 on error.
 */
int path_b_write_serial(device_info_t *dev, const char *new_serial);

/*
 * path_b_write_serial_irecovery -- Write serial via iRecovery setenv in recovery mode.
 * Device must already be in recovery mode (PID 0x1281) before calling.
 * Used internally by path_b.c step_manipulate_identity().
 * Returns 0 on success, -1 on error.
 */
int path_b_write_serial_irecovery(device_info_t *dev, const char *new_serial);

#endif /* TR4MPASS_PATH_B_H */
