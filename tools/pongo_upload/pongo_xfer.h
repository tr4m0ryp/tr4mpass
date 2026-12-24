/*
 * pongo_xfer.h -- pongoOS shell commands and file transfer.
 *
 * All functions assume open_pongo() has succeeded.
 */

#ifndef TR4MPASS_PONGO_XFER_H
#define TR4MPASS_PONGO_XFER_H

/* Upload a file into the pongoOS xfer buffer (EP2 bulk). */
int upload(const char *path);

/* Drain a pending EP2 DMA with 1 MiB of zeros. */
int drain(void);

/* Write n (1..511) zero bytes to EP2 to complete a padded DMA. */
int pongo_pad(int n);

/* Send one shell command via 0x21/3. */
int run_cmd(const char *cmd);

/* Read buffered shell stdout via 0xA1/1. */
int query(void);

/* Poll cmd_status, drain stale stdout, send cmd, stream output. */
int cmdq(const char *cmd, const char *expect);

#endif /* TR4MPASS_PONGO_XFER_H */
