/* wsl_compat.h -- WSL/usbipd compatibility helpers */

#ifndef TR4MPASS_WSL_COMPAT_H
#define TR4MPASS_WSL_COMPAT_H

/* Apple DFU mode VID:PID (N14) */
#define APPLE_DFU_VIDPID  "05ac:1227"

/*
 * usbipd_force_reattach -- Detach and reattach the Apple DFU device
 * via usbipd on WSL. No-op on non-WSL systems.
 */
void usbipd_force_reattach(void);

#endif /* TR4MPASS_WSL_COMPAT_H */
