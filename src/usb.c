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
void usb_disconnect_restore(void);

static int prepared, mods_loaded, stor_started, active, swapped, ms_unassigned;
static SceUID evf = -1;
static char err[96], trace[160];

#define HOSTFS_DRIVER "USBHostFSDriver"   /* PSPLink's usbhostfs */
#define E_ALREADY 0x80243001              /* sceUsbStart: driver already started */

const char *usb_error(void) { return err; }
const char *usb_trace(void) { return trace; }
int usb_prepared(void) { return prepared; }

static void tr(const char *step, int r) {
	int n = (int)strlen(trace);
	if (n < (int)sizeof trace - 24) snprintf(trace + n, sizeof trace - n, "%s%s %X", n ? ", " : "", step, (unsigned)r);
}

static int load_mods(void) {
	static const char *MODS[] = {"flash0:/kd/chkreg.prx", "flash0:/kd/npdrm.prx", "flash0:/kd/semawm.prx",
	                             "flash0:/kd/usbstor.prx", "flash0:/kd/usbstormgr.prx", "flash0:/kd/usbstorms.prx",
	                             "flash0:/kd/usbstorboot.prx"};
	if (mods_loaded) return 0;
	for (unsigned i = 0; i < sizeof MODS / sizeof *MODS; i++) {
		int r = device_load_start_module(MODS[i]);
		/* chkreg/npdrm are usually resident already; only the usbstor ones matter */
		if (r < 0 && i >= 3) {
			snprintf(err, sizeof err, "load %s: %08X", MODS[i] + 11, (unsigned)r);
			return r;
		}
	}
	mods_loaded = 1;
	return 0;
}

/* bus + storage driver started (not activated) */
static int start_stor(void) {
	if (stor_started) return 0;
	int rb = sceUsbStart(PSP_USBBUS_DRIVERNAME, 0, 0);
	tr("bus start", rb);
	if (rb < 0 && rb != (int)E_ALREADY) { snprintf(err, sizeof err, "bus start %08X", (unsigned)rb); return rb; }
	int r = sceUsbStart(PSP_USBSTOR_DRIVERNAME, 0, 0);
	tr("stor start", r);
	if (r < 0 && r != (int)E_ALREADY) { snprintf(err, sizeof err, "bus %08X, storage %08X", (unsigned)rb, (unsigned)r); return r; }
	sceUsbstorBootSetCapacity(0x800000);
	if (evf < 0) {
		evf = sceKernelCreateEventFlag("pspurp usbstor", 0x200, 0, NULL);
		if (evf >= 0 && sceUsbstorBootRegisterNotify(evf) < 0) { sceKernelDeleteEventFlag(evf); evf = -1; }
	}
	stor_started = 1;
	return 0;
}

/* PSPLink's usbhostfs owns the bus (developer mode): a device is active before we activated one */
static int hostfs_running(void) { return (sceUsbGetState() & USB_ST_ACTIVATED) != 0; }

int usb_prepare(void) {
	if (prepared) return 0;
	err[0] = 0;
	int r = load_mods();
	if (r < 0) return r;
	/* with PSPLink on the bus only its state is read here; the storage drivers start at usb_connect */
	if (!hostfs_running() && (r = start_stor()) < 0) return r;
	prepared = 1;
	return 0;
}

int usb_connect(void) {
	trace[0] = err[0] = 0;
	int r = usb_prepare();
	if (r < 0) return r;
	if (active) return 0;
	swapped = 0;
	if (!stor_started && hostfs_running()) {
		/* developer mode: PSPLink's link off (deactivate, its driver, the bus), storage on; reversed later */
		tr("hostfs deact", sceUsbDeactivate(PID_HOSTFS));
		sceKernelDelayThread(200000);
		tr("hostfs stop", sceUsbStop(HOSTFS_DRIVER, 0, 0));
		tr("bus stop", sceUsbStop(PSP_USBBUS_DRIVERNAME, 0, 0));
		swapped = 1;
	}
	if ((r = start_stor()) < 0) { if (swapped) usb_disconnect_restore(); return r; }
	ms_unassigned = sceIoUnassign("ms0:") >= 0;
	r = sceUsbActivate(PID_STOR);
	tr("stor act", r);
	if (r < 0) {
		snprintf(err, sizeof err, "activate: %08X", (unsigned)r);
		if (ms_unassigned) sceIoAssign("ms0:", "msstor0p1:", "fatms0:", IOASSIGN_RDWR, NULL, 0);
		ms_unassigned = 0;
		if (swapped) usb_disconnect_restore();
		return r;
	}
	usb_events();   /* drop anything older */
	active = 1;
	return 0;
}

/* developer mode: storage drivers off, PSPLink's usbhostfs back on the bus (pspsh reconnects) */
void usb_disconnect_restore(void) {
	if (!swapped) return;
	tr("stor stop", sceUsbStop(PSP_USBSTOR_DRIVERNAME, 0, 0));
	tr("bus stop", sceUsbStop(PSP_USBBUS_DRIVERNAME, 0, 0));
	stor_started = 0;
	tr("bus start", sceUsbStart(PSP_USBBUS_DRIVERNAME, 0, 0));
	tr("hostfs start", sceUsbStart(HOSTFS_DRIVER, 0, 0));
	tr("hostfs act", sceUsbActivate(PID_HOSTFS));
	swapped = 0;
}

void usb_disconnect(void) {
	if (!active) return;
	trace[0] = 0;
	tr("stor deact", sceUsbDeactivate(PID_STOR));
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
	usb_disconnect_restore();
}

int usb_state(void) { return prepared ? sceUsbGetState() : 0; }

unsigned usb_events(void) {
	if (evf < 0) return 0;
	u32 bits = 0;
	if (sceKernelPollEventFlag(evf, 0xFFFFFFFF, PSP_EVENT_WAITOR | PSP_EVENT_WAITCLEAR, &bits) < 0) return 0;
	return bits;
}
