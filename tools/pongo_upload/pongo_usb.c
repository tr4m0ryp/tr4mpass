/*
 * pongo_usb.c -- IOKit USB transport for the pongoOS shell.
 *
 * Opens device 05ac:4141 (pongoOS in DFU-like mode), grabs interface 0,
 * and exposes ctrl() for control transfers and bulk_write() for EP2 OUT.
 */
static const char *LOG_TAG = "[pongo_usb]";

#include "pongo_usb.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/IOCFPlugIn.h>
#include <IOKit/usb/IOUSBLib.h>
#include <CoreFoundation/CoreFoundation.h>

static IOUSBDeviceInterface245 **g_dev;
static IOUSBInterfaceInterface245 **g_ifc;

static io_service_t find_pongo(void)
{
	CFMutableDictionaryRef dict =
	    IOServiceMatching(kIOUSBDeviceClassName);
	if (!dict)
		return IO_OBJECT_NULL;
	CFNumberRef vid = CFNumberCreate(NULL, kCFNumberSInt16Type,
	                                 &(SInt16){PONGO_VID});
	CFNumberRef pid = CFNumberCreate(NULL, kCFNumberSInt16Type,
	                                 &(SInt16){PONGO_PID});
	CFDictionarySetValue(dict, CFSTR(kUSBVendorID), vid);
	CFDictionarySetValue(dict, CFSTR(kUSBProductID), pid);
	CFRelease(vid);
	CFRelease(pid);

	io_iterator_t iter = IO_OBJECT_NULL;
	if (IOServiceGetMatchingServices(kIOMainPortDefault, dict, &iter)
	    != KERN_SUCCESS)
		return IO_OBJECT_NULL;
	io_service_t serv = IOIteratorNext(iter);
	IOObjectRelease(iter);
	return serv;
}

int open_pongo(void)
{
	io_service_t serv = find_pongo();
	if (!serv) {
		fprintf(stderr, "pongoOS device not found (05ac:4141)\n");
		return 1;
	}
	IOCFPlugInInterface **plug = NULL;
	SInt32 score = 0;
	if (IOCreatePlugInInterfaceForService(
	        serv, kIOUSBDeviceUserClientTypeID,
	        kIOCFPlugInInterfaceID, &plug, &score) != KERN_SUCCESS) {
		fprintf(stderr, "plug-in creation failed\n");
		return 1;
	}
	HRESULT hr = (*plug)->QueryInterface(
	    plug, CFUUIDGetUUIDBytes(kIOUSBDeviceInterfaceID245),
	    (LPVOID *)&g_dev);
	(*plug)->Release(plug);
	IOObjectRelease(serv);
	if (hr != 0) {
		fprintf(stderr, "QueryInterface failed 0x%x\n", hr);
		return 1;
	}
	IOReturn r = (*g_dev)->USBDeviceOpenSeize(g_dev);
	if (r != KERN_SUCCESS) {
		fprintf(stderr, "USBDeviceOpenSeize: 0x%x\n", r);
		return 1;
	}
	r = (*g_dev)->SetConfiguration(g_dev, 1);
	if (r != KERN_SUCCESS)
		fprintf(stderr, "SetConfiguration: 0x%x (continuing)\n", r);

	/* Open interface 0 (pongoterm opens the first interface and uses
	 * it for both control and the EP2 bulk pipe). */
	IOUSBFindInterfaceRequest ifreq = {
		.bInterfaceClass = kIOUSBFindInterfaceDontCare,
		.bInterfaceSubClass = kIOUSBFindInterfaceDontCare,
		.bInterfaceProtocol = kIOUSBFindInterfaceDontCare,
		.bAlternateSetting = kIOUSBFindInterfaceDontCare,
	};
	io_iterator_t iter = IO_OBJECT_NULL;
	r = (*g_dev)->CreateInterfaceIterator(g_dev, &ifreq, &iter);
	if (r != KERN_SUCCESS) {
		fprintf(stderr, "CreateInterfaceIterator: 0x%x\n", r);
		return 1;
	}
	io_service_t ifsrv = IOIteratorNext(iter);
	IOObjectRelease(iter);
	if (!ifsrv) {
		fprintf(stderr, "no interface\n");
		return 1;
	}
	IOCFPlugInInterface **iplug = NULL;
	SInt32 iscore = 0;
	r = IOCreatePlugInInterfaceForService(
	    ifsrv, kIOUSBInterfaceUserClientTypeID,
	    kIOCFPlugInInterfaceID, &iplug, &iscore);
	IOObjectRelease(ifsrv);
	if (r != KERN_SUCCESS) {
		fprintf(stderr, "interface plug-in failed\n");
		return 1;
	}
	HRESULT ihr = (*iplug)->QueryInterface(
	    iplug, CFUUIDGetUUIDBytes(kIOUSBInterfaceInterfaceID245),
	    (LPVOID *)&g_ifc);
	(*iplug)->Release(iplug);
	if (ihr != 0) {
		fprintf(stderr, "interface QueryInterface 0x%x\n", ihr);
		return 1;
	}
	r = (*g_ifc)->USBInterfaceOpen(g_ifc);
	if (r != KERN_SUCCESS) {
		fprintf(stderr, "USBInterfaceOpen: 0x%x\n", r);
		return 1;
	}
	return 0;
}

void close_pongo(void)
{
	(*g_ifc)->USBInterfaceClose(g_ifc);
	(*g_ifc)->Release(g_ifc);
	(*g_dev)->USBDeviceClose(g_dev);
	(*g_dev)->Release(g_dev);
}

/* Control transfers go through the INTERFACE user client, mirroring
 * pongoterm (USBControlTransfer = ControlRequest on
 * IOUSBInterfaceInterface245).  E9/E28: on M-series the device user
 * client stalls where the interface client survives. */
int ctrl(uint8_t bm, uint8_t req, uint16_t wv, uint16_t wi,
         void *data, uint16_t len)
{
	IOUSBDevRequest request = {
		.bmRequestType = bm,
		.bRequest = req,
		.wValue = wv,
		.wIndex = wi,
		.wLength = len,
		.pData = data,
	};
	IOReturn r = (*g_ifc)->ControlRequest(g_ifc, 0, &request);
	if (r != KERN_SUCCESS) {
		fprintf(stderr, "ctrl 0x%02x/%d: 0x%x\n", bm, req, r);
		return 1;
	}
	return 0;
}

int bulk_write(const uint8_t *buf, long sz)
{
	/* 16 KiB chunks with a no-data timeout. On ANY stall: return 2 and
	 * let upload() restart the WHOLE transfer. Resending just the
	 * current chunk is UNSAFE: the device already consumed some of the
	 * stalled chunk's packets into its DMA, so a chunk-resend
	 * duplicates bytes and SHIFTS all subsequent data. A full restart
	 * re-primes the DMA from byte 0 and is idempotent. */
	long off = 0;
	long next_report = 0;
	while (off < sz) {
		long chunk = (sz - off > 16384) ? 16384 : (sz - off);
		IOReturn r = (*g_ifc)->WritePipeTO(g_ifc, 2,
		                                   (void *)(buf + off),
		                                   (UInt32)chunk, 5000, 0);
		if (r != KERN_SUCCESS) {
			fprintf(stderr, "\nWritePipe at %ld: 0x%x -- "
			        "need full restart\n", off, r);
			(*g_ifc)->ClearPipeStallBothEnds(g_ifc, 2);
			return 2;
		}
		off += chunk;
		if (off >= next_report) {
			fprintf(stderr, "\r%ld/%ld bytes (%ld%%)", off, sz,
			        off * 100 / sz);
			next_report = off + (4 << 20);
		}
	}
	fprintf(stderr, "\n");
	return 0;
}
