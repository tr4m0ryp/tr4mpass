/*
 * pongo_main.c -- CLI dispatcher for pongo_upload.
 *
 * Usage:
 *   pongo_upload upload <file>      upload file into the xfer buffer
 *   pongo_upload cmd "<command>"    run one shell command
 *   pongo_upload run <file> <cmd>   upload then run command
 *   pongo_upload drain              complete a pending 1 MiB EP2 DMA
 *   pongo_upload pad <n>            write n (1..511) zero bytes to EP2
 *   pongo_upload query              read buffered shell stdout
 *   pongo_upload cmdq <cmd> [expect]  safe queued command with polling
 */
static const char *LOG_TAG = "[pongo_main]";

#include "pongo_usb.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Defined in pongo_xfer.c */
extern int upload(const char *path);
extern int drain(void);
extern int pongo_pad(int n);
extern int run_cmd(const char *cmd);
extern int query(void);
extern int cmdq(const char *cmd, const char *expect);

int main(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	setvbuf(stderr, NULL, _IONBF, 0);
	if (argc < 2) {
		fprintf(stderr,
		        "usage: %s upload <file> | cmd <command> | "
		        "run <file> <command> | drain\n",
		        argv[0]);
		return 2;
	}
	if (open_pongo())
		return 1;

	int rc = 0;
	if (!strcmp(argv[1], "upload") && argc == 3) {
		rc = upload(argv[2]);
	} else if (!strcmp(argv[1], "cmd") && argc == 3) {
		rc = run_cmd(argv[2]);
	} else if (!strcmp(argv[1], "run") && argc == 4) {
		rc = upload(argv[2]) || run_cmd(argv[3]);
	} else if (!strcmp(argv[1], "drain") && argc == 2) {
		rc = drain();
	} else if (!strcmp(argv[1], "pad") && argc == 3) {
		rc = pongo_pad(atoi(argv[2]));
	} else if (!strcmp(argv[1], "query") && argc == 2) {
		rc = query();
	} else if (!strcmp(argv[1], "cmdq") && (argc == 3 || argc == 4)) {
		rc = cmdq(argv[2], argc == 4 ? argv[3] : NULL);
	} else {
		fprintf(stderr, "bad args\n");
		rc = 2;
	}

	close_pongo();
	return rc;
}
