/*
 * pongo_xfer.c -- pongoOS file upload, shell commands, and stdout query.
 *
 * Protocol (pongoOS src/shell/usbloader.c):
 *   0x21/1 wLength=4 : init bulk upload (reallocate_loader_xfer_data)
 *   0x21/3 wLength=N : write N bytes to pongo stdin
 *   0xA1/1            : read buffered stdout (wLenDone = actual bytes)
 *   0xA1/2            : command_in_progress status (1 byte, 0 = idle)
 */
static const char *LOG_TAG = "[pongo_xfer]";

#include "pongo_usb.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int upload(const char *path)
{
	FILE *f = fopen(path, "rb");
	if (!f) {
		perror("fopen");
		return 1;
	}
	fseek(f, 0, SEEK_END);
	long sz = ftell(f);
	fseek(f, 0, SEEK_SET);
	uint8_t *buf = malloc((size_t)sz);
	if (!buf || fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
		fprintf(stderr, "read failed\n");
		fclose(f);
		return 1;
	}
	fclose(f);
	printf("file: %s (%ld bytes)\n", path, sz);

	uint32_t newsz = (uint32_t)sz;
	/* $dma\_sz = \lceil sz / 512 \rceil \times 512$ */
	uint32_t dma_sz = (uint32_t)((sz + 0x1ff) & ~0x1ff);
	uint32_t pad_n = dma_sz - (uint32_t)sz;
	static uint8_t padbuf[511];
	memset(padbuf, 0, sizeof(padbuf));
	for (int attempt = 0; attempt < 4; attempt++) {
		if (attempt) {
			fprintf(stderr,
			        "restart %d/3: re-priming DMA and "
			        "re-sending from byte 0\n", attempt);
			sleep(1);
		}
		if (ctrl(0x21, 1, 0, 0, &newsz, 4))
			return 1;
		int rc = bulk_write(buf, sz);
		if (rc == 1)   { free(buf); return 1; }
		if (rc == 2)   continue;
		if (pad_n == 0) {
			printf("uploaded %ld bytes (+0 pad)\n", sz);
			free(buf);
			return 0;
		}
		for (int p = 0; pad_n && p < 8; p++) {
			int prc = bulk_write(padbuf, pad_n);
			if (prc == 0) {
				printf("uploaded %ld bytes (+%u pad, "
				       "%d pad retry(s))\n", sz, pad_n, p);
				free(buf);
				return 0;
			}
			fprintf(stderr, "pad write stalled -- "
			        "pad-only retry %d/8\n", p + 1);
			if (prc == 1) { free(buf); return 1; }
			sleep(1);
		}
		fprintf(stderr, "pad retries exhausted -- restart\n");
	}
	free(buf);
	return 1;
}

int drain(void)
{
	enum { DRAIN_SZ = 1024 * 1024 };
	static uint8_t junk[DRAIN_SZ];
	memset(junk, 0, sizeof(junk));
	printf("draining %d bytes into the pending EP2 DMA\n", DRAIN_SZ);
	return bulk_write(junk, DRAIN_SZ);
}

int pongo_pad(int n)
{
	if (n < 1 || n > 511) {
		fprintf(stderr, "pad must be 1..511\n");
		return 1;
	}
	static uint8_t padbuf[511];
	memset(padbuf, 0, (size_t)n);
	printf("padding %d bytes into the pending EP2 DMA\n", n);
	return bulk_write(padbuf, n);
}

int run_cmd(const char *cmd)
{
	size_t len = strlen(cmd) + 1;
	char *buf = malloc(len + 1);
	snprintf(buf, len + 1, "%s\n", cmd);
	int rc = ctrl(0x21, 3, 0, 0, buf, (uint16_t)strlen(buf));
	free(buf);
	return rc;
}

static uint8_t qbuf[4096];
static long last_query_len;

int query(void)
{
	IOUSBDevRequest request = {
		.bmRequestType = 0xA1,
		.bRequest = 1,
		.wValue = 0,
		.wIndex = 0,
		.wLength = sizeof(qbuf),
		.pData = qbuf,
	};
	IOReturn r = (*g_ifc)->ControlRequest(g_ifc, 0, &request);
	if (r != KERN_SUCCESS) {
		fprintf(stderr, "query: 0x%x\n", r);
		return 1;
	}
	last_query_len = request.wLenDone;
	if (last_query_len)
		fwrite(qbuf, 1, last_query_len, stdout);
	return 0;
}

static int cmd_status(void)
{
	uint8_t st = 0xff;
	IOUSBDevRequest request = {
		.bmRequestType = 0xA1,
		.bRequest = 2,
		.wValue = 0,
		.wIndex = 0,
		.wLength = 1,
		.pData = &st,
	};
	IOReturn r = (*g_ifc)->ControlRequest(g_ifc, 0, &request);
	if (r != KERN_SUCCESS)
		return -1;
	return st;
}

int cmdq(const char *cmd, const char *expect)
{
	int st, waited = 0;
	while ((st = cmd_status()) > 0 && waited < 90000) {
		usleep(300000);
		waited += 300;
		query();
	}
	if (st > 0) {
		fprintf(stderr, "shell busy >90s, refusing to write\n");
		return 1;
	}
	while (query() == 0 && last_query_len > 0)
		;
	if (run_cmd(cmd))
		return 1;

	static char acc[16384];
	size_t accn = 0;
	waited = 0;
	while (waited < 20000) {
		usleep(300000);
		waited += 300;
		if (query() == 0 && last_query_len > 0 &&
		    accn + (size_t)last_query_len < sizeof(acc)) {
			memcpy(acc + accn, qbuf, (size_t)last_query_len);
			accn += (size_t)last_query_len;
		}
		if (expect) {
			size_t el = strlen(expect);
			if (accn >= el && memmem(acc, accn, expect, el)) {
				fwrite(acc, 1, accn, stdout);
				return 0;
			}
		}
		st = cmd_status();
		if (st == 0 && last_query_len == 0)
			break;
	}
	if (accn)
		fwrite(acc, 1, accn, stdout);
	return expect ? 2 : 0;
}
