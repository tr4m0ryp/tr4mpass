/*
 * pongo_usb.h -- IOKit USB transport for the pongoOS shell protocol.
 *
 * g_ifc is exposed so callers (query, cmd_status) that need wLenDone
 * can issue raw ControlRequest calls on the interface.
 */

#ifndef TR4MPASS_PONGO_USB_H
#define TR4MPASS_PONGO_USB_H

#include <stdint.h>
#include <IOKit/usb/IOUSBLib.h>

/* Apple pongoOS USB identifiers */
#define PONGO_VID 0x05AC
#define PONGO_PID 0x4141

/* Shared interface handle (set by open_pongo). */
extern IOUSBInterfaceInterface245 **g_ifc;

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
