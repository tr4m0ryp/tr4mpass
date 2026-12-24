/*
 * pongo_usb.h -- IOKit USB transport for the pongoOS shell protocol.
 *
 * Shared state: g_dev (device) and g_ifc (interface) are opened by
 * open_pongo() and released by close_pongo(). All USB I/O goes
 * through ctrl() and bulk_write().
 */

#ifndef TR4MPASS_PONGO_USB_H
#define TR4MPASS_PONGO_USB_H

#include <stdint.h>

/* Apple pongoOS USB identifiers */
#define PONGO_VID 0x05AC
#define PONGO_PID 0x4141

/* Open/close the pongoOS device + interface 0. */
int  open_pongo(void);
void close_pongo(void);

/* USB control transfer via the interface user client. */
int ctrl(uint8_t bm, uint8_t req, uint16_t wv, uint16_t wi,
         void *data, uint16_t len);

/*
 * Bulk write to EP2 OUT in 16 KiB chunks.
 * Returns 0 on success, 1 on fatal error, 2 on stall (caller must
 * restart the entire transfer from byte 0).
 */
int bulk_write(const uint8_t *buf, long sz);

#endif /* TR4MPASS_PONGO_USB_H */
