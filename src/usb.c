/* "Connect to PC": USB mass storage from a user-mode EBOOT on 6.xx CFW. MIT.
 *
 * Same steps as the PSPSDK usb storage sample and the homebrew shells: the firmware's storage modules from
 * flash0:/kd are loaded with kernel rights (KUBridge kuKernelLoadModule on PRO/ARK, device_load_start_module),
 * then sceUsbStart(USBBusDriver), sceUsbStart(USBStor_Driver), sceUsbstorBootSetCapacity and
 * sceUsbActivate(0x1C8). The sceUsb / sceUsbstorBoot imports are weak (0x0009): they are linked when the
 * modules register their libraries.
 *
 * ms0: is unassigned while the PC owns the stick and assigned again afterwards, so the PSP's FAT driver
 * mounts it fresh and sees what the PC wrote (no stale directory cache). */
#include "usb.h"
#include "device.h"
#include <pspkernel.h>
#include <pspusb.h>
#include <pspusbstor.h>
#include <pspiofilemgr.h>
#include <stdio.h>
#include <string.h>

#define PID_STOR 0x1C8
#define PID_HOSTFS 0x1C9   /* PSPLink's usbhostfs */

static int prepared, active, reactivate_pid, ms_unassigned;
static SceUID evf = -1;
static char err[96];

const char *usb_error(void) { return err; }
int usb_prepared(void) { return prepared; }

int usb_prepare(void) {
	static const char *MODS[] = {"flash0:/kd/chkreg.prx", "flash0:/kd/npdrm.prx", "flash0:/kd/semawm.prx",
	                             "flash0:/kd/usbstor.prx", "flash0:/kd/usbstormgr.prx", "flash0:/kd/usbstorms.prx",
	                             "flash0:/kd/usbstorboot.prx"};
	if (prepared) return 0;
	err[0] = 0;
	for (unsigned i = 0; i < sizeof MODS / sizeof *MODS; i++) {
		int r = device_load_start_module(MODS[i]);
		/* chkreg/npdrm are usually resident already; only the usbstor ones matter */
		if (r < 0 && i >= 3) {
			snprintf(err, sizeof err, "load %s: %08X", MODS[i] + 11, (unsigned)r);
			return r;
		}
	}
	/* the bus driver may already run (PSPLink's usbhostfs in developer mode): only the storage start counts */
	int rb = sceUsbStart(PSP_USBBUS_DRIVERNAME, 0, 0);
	int r = sceUsbStart(PSP_USBSTOR_DRIVERNAME, 0, 0);
	if (r < 0) {
		snprintf(err, sizeof err, "bus %08X, storage %08X", (unsigned)rb, (unsigned)r);
		return r;
	}
	sceUsbstorBootSetCapacity(0x800000);
	if (evf < 0) {
		evf = sceKernelCreateEventFlag("pspurp usbstor", 0x200, 0, NULL);
		if (evf >= 0 && sceUsbstorBootRegisterNotify(evf) < 0) { sceKernelDeleteEventFlag(evf); evf = -1; }
	}
	prepared = 1;
	return 0;
}

int usb_connect(void) {
	int r = usb_prepare();
	if (r < 0) return r;
	if (active) return 0;
	reactivate_pid = 0;
	if (sceUsbGetState() & USB_ST_ACTIVATED) {   /* PSPLink's link (developer mode) */
		if (sceUsbDeactivate(PID_HOSTFS) >= 0) reactivate_pid = PID_HOSTFS;
		sceKernelDelayThread(200000);
	}
	ms_unassigned = sceIoUnassign("ms0:") >= 0;
	r = sceUsbActivate(PID_STOR);
	if (r < 0) {
		snprintf(err, sizeof err, "activate: %08X", (unsigned)r);
		if (ms_unassigned) sceIoAssign("ms0:", "msstor0p1:", "fatms0:", IOASSIGN_RDWR, NULL, 0);
		ms_unassigned = 0;
		if (reactivate_pid) sceUsbActivate(reactivate_pid);
		return r;
	}
	usb_events();   /* drop anything older */
	active = 1;
	return 0;
}

void usb_disconnect(void) {
	if (!active) return;
	sceUsbDeactivate(PID_STOR);
	active = 0;
	sceKernelDelayThread(300000);
	if (ms_unassigned) {
		int r = -1;
		for (int i = 0; i < 20 && r < 0; i++) {   /* the stick can take a moment to come back */
			r = sceIoAssign("ms0:", "msstor0p1:", "fatms0:", IOASSIGN_RDWR, NULL, 0);
			if (r < 0) sceKernelDelayThread(100000);
		}
		if (r < 0) snprintf(err, sizeof err, "ms0 assign: %08X", (unsigned)r);
		ms_unassigned = 0;
	}
	if (reactivate_pid) { sceUsbActivate(reactivate_pid); reactivate_pid = 0; }
}

int usb_state(void) { return prepared ? sceUsbGetState() : 0; }

unsigned usb_events(void) {
	if (evf < 0) return 0;
	u32 bits = 0;
	if (sceKernelPollEventFlag(evf, 0xFFFFFFFF, PSP_EVENT_WAITOR | PSP_EVENT_WAITCLEAR, &bits) < 0) return 0;
	return bits;
}
