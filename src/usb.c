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
static int hostfs_running(void);

static int bus_watch, bus_down;   /* auto connect's cable watch (below) */
static volatile int dev_down;     /* usb_dev_sleep stopped the link for a sleep */
static int prepared, mods_loaded, stor_started, active, swapped, ms_unassigned, ms_lost;
static SceUID evf = -1;
static char err[96], trace[160];

#define HOSTFS_DRIVER "USBHostFSDriver"   /* PSPLink's usbhostfs */
#define E_ALREADY 0x80243001              /* sceUsbStart: driver already started */

const char *usb_error(void) { return err; }
const char *usb_trace(void) { return trace; }
static void tr(const char *step, int r) {
	int n = (int)strlen(trace);
	if (n < (int)sizeof trace - 24) snprintf(trace + n, sizeof trace - n, "%s%s %X", n ? ", " : "", step, (unsigned)r);
}

int usb_prepared(void) { return prepared; }
int usb_ms_lost(void) { return ms_lost; }

/* The PSP's FAT driver must not keep its FAT / free-cluster cache across the PC's writes, or its next write
 * reuses clusters the PC just filled (fsck: "free cluster ... cluster chain length is 0"). So ms0: is
 * synced and unassigned (fatms unmounts, cache dropped) BEFORE the stick is exported, and assigned again
 * (fresh mount, FAT re-read) only after the export ended. No unassign = no USB storage. */
static int ms_release(void) {
	tr("ms sync", sceIoSync("ms0:", 0));
	int r = -1;
	for (int i = 0; i < 10 && r < 0; i++) {
		r = sceIoUnassign("ms0:");
		if (r < 0) sceKernelDelayThread(100000);
	}
	tr("ms unassign", r);
	if (r < 0) { snprintf(err, sizeof err, "Memory Stick busy (unassign %08X)", (unsigned)r); return r; }
	ms_unassigned = 1;
	return 0;
}
static int ms_reclaim(void) {
	if (!ms_unassigned) return 0;
	int r = -1;
	for (int i = 0; i < 30 && r < 0; i++) {   /* the stick can take a moment to come back */
		r = sceIoAssign("ms0:", "msstor0p1:", "fatms0:", IOASSIGN_RDWR, NULL, 0);
		if (r < 0) sceKernelDelayThread(100000);
	}
	tr("ms assign", r);
	if (r < 0) { snprintf(err, sizeof err, "ms0 assign: %08X", (unsigned)r); ms_lost = 1; return r; }
	ms_unassigned = 0;
	return 0;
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
	if ((r = ms_release()) < 0) return r;   /* before any USB change: a refusal leaves everything as it was */
	swapped = 0;
	if (!stor_started && hostfs_running()) {
		/* developer mode: PSPLink's link off (deactivate, its driver, the bus), storage on; reversed later */
		tr("hostfs deact", sceUsbDeactivate(PID_HOSTFS));
		sceKernelDelayThread(200000);
		tr("hostfs stop", sceUsbStop(HOSTFS_DRIVER, 0, 0));
		tr("bus stop", sceUsbStop(PSP_USBBUS_DRIVERNAME, 0, 0));
		swapped = 1;
	}
	if ((r = start_stor()) < 0) { if (swapped) usb_disconnect_restore(); ms_reclaim(); return r; }
	r = sceUsbActivate(PID_STOR);
	tr("stor act", r);
	if (r < 0) {
		snprintf(err, sizeof err, "activate: %08X", (unsigned)r);
		if (swapped) usb_disconnect_restore();
		ms_reclaim();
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
	usb_disconnect_restore();
	ms_reclaim();   /* last: the export is over in every case */
}

int usb_state(void) {
	if (!prepared && !bus_watch) return 0;
	int s = sceUsbGetState();
	return s < 0 ? 0 : s;
}

/* ---- auto connect's cable watch: the bus driver only ----
 * The storage modules (usbstor*, usbstorboot from flash0:/kd) are loaded at an actual connect, never to
 * watch the cable: with them loaded the next sleep killed the PSP whenever the launcher had been started by
 * a LoadExec (a game returning, the update restart, devboot) instead of the XMB. The bus driver alone reports
 * the cable (bit 0x020); it is stopped before a suspend and started again after the wake. */
int usb_watch_start(void) {
	if (bus_watch || prepared) return 0;
	if (!hostfs_running()) {
		int r = sceUsbStart(PSP_USBBUS_DRIVERNAME, 0, 0);
		if (r < 0 && r != (int)E_ALREADY) { snprintf(err, sizeof err, "bus start %08X", (unsigned)r); return r; }
	}
	bus_watch = 1;
	return 0;
}
int usb_watching(void) { return bus_watch && !bus_down && !stor_started && !active && !hostfs_running(); }
int usb_watch_sleep(void) {
	if (!usb_watching()) return 0;
	sceUsbStop(PSP_USBBUS_DRIVERNAME, 0, 0);
	bus_down = 1;
	return 1;
}
int usb_watch_wake(void) {
	if (!bus_down) return 0;
	bus_down = 0;
	dev_down = 0;   /* only the watch was up: no link was stopped, and none is waiting to come back */
	return sceUsbStart(PSP_USBBUS_DRIVERNAME, 0, 0);
}
int usb_mods_loaded(void) { return mods_loaded; }

unsigned usb_events(void) {
	if (evf < 0) return 0;
	u32 bits = 0;
	if (sceKernelPollEventFlag(evf, 0xFFFFFFFF, PSP_EVENT_WAITOR | PSP_EVENT_WAITCLEAR, &bits) < 0) return 0;
	return bits;
}
int usb_state_raw(void) { return sceUsbGetState(); }

/* ---- developer mode across sleep (same steps as the menu plugin, pspurp-menu ebde0cc) ----
 * PSPLink's USB link does not survive a suspend. On suspend its USB function, its usbhostfs driver and the
 * bus are stopped: usbhostfs deletes its semaphores / event flags, so threads waiting in host0: calls fail
 * instead of hanging. After the wake they are started again. The menu plugin (loaded in the launcher too)
 * may do the same: both steps check the state first and a second stop / start only returns an error code. */
static volatile int dev_codes[3];
int usb_dev_sleep(void) {
	if (dev_down || stor_started || active) return 0;   /* USB storage owns the bus (power locked anyway) */
	dev_codes[0] = (sceUsbGetState() & USB_ST_ACTIVATED) ? sceUsbDeactivate(PID_HOSTFS) : 0;
	dev_codes[1] = sceUsbStop(HOSTFS_DRIVER, 0, 0);
	dev_codes[2] = sceUsbStop(PSP_USBBUS_DRIVERNAME, 0, 0);
	dev_down = 1;
	for (int i = 0; i < 6 && (sceUsbGetState() & USB_ST_ACTIVATED); i++) sceKernelDelayThread(10000);   /* idle, within the 100 ms */
	return 1;
}
int usb_dev_down(void) { return dev_down; }
int usb_replug_off(void) {
	if (dev_down || stor_started || active || !(sceUsbGetState() & USB_ST_ACTIVATED)) return -1;
	return sceUsbDeactivate(PID_HOSTFS);
}
int usb_replug_on(void) {
	if (dev_down || stor_started || active) return -1;
	if (sceUsbGetState() & USB_ST_ACTIVATED) return 1;
	int r = sceUsbActivate(PID_HOSTFS);
	return r < 0 ? r : 0;
}
void usb_dev_wake(char *out, int len) {
	int n = dev_down ? snprintf(out, len, "stopped %X %X %X / ", (unsigned)dev_codes[0], (unsigned)dev_codes[1], (unsigned)dev_codes[2])
	                 : snprintf(out, len, "not stopped by the launcher / ");
	if (sceUsbGetState() & USB_ST_ACTIVATED) snprintf(out + n, len - n, "already active");
	else {
		int a = sceUsbStart(PSP_USBBUS_DRIVERNAME, 0, 0);
		int b = sceUsbStart(HOSTFS_DRIVER, 0, 0);
		int c = sceUsbActivate(PID_HOSTFS);
		snprintf(out + n, len - n, "restarted %X %X %X", (unsigned)a, (unsigned)b, (unsigned)c);
	}
	dev_down = 0;
}

/* ---- clean USB stop (update restart, boot reset) ---- */
int usb_stop_all(char *out, int len, int timeout_ms) {
	int s0 = sceUsbGetState();
	int d1 = active ? sceUsbDeactivate(PID_STOR) : 0;
	int d2 = (sceUsbGetState() & USB_ST_ACTIVATED) ? sceUsbDeactivate(PID_HOSTFS) : 0;
	active = 0;
	sceKernelDelayThread(200000);
	int a = sceUsbStop(PSP_USBSTOR_DRIVERNAME, 0, 0);
	int b = sceUsbStop(HOSTFS_DRIVER, 0, 0);
	int c = sceUsbStop(PSP_USBBUS_DRIVERNAME, 0, 0);
	stor_started = prepared = swapped = 0;
	int st = sceUsbGetState(), waited = 0;
	while (st > 0 && (st & USB_ST_ACTIVATED) && waited < timeout_ms) {
		sceKernelDelayThread(50000);
		waited += 50;
		st = sceUsbGetState();
	}
	if (out) snprintf(out, len, "state %03X -> %03X in %d ms [stor deact %X, hostfs deact %X, stor stop %X, hostfs stop %X, bus stop %X]",
	                  (unsigned)s0, (unsigned)st, waited, (unsigned)d1, (unsigned)d2, (unsigned)a, (unsigned)b, (unsigned)c);
	return st;
}

void usb_hostfs_start(char *out, int len) {
	dev_down = 0;
	int a = sceUsbStart(PSP_USBBUS_DRIVERNAME, 0, 0);
	int b = sceUsbStart(HOSTFS_DRIVER, 0, 0);
	int c = sceUsbActivate(PID_HOSTFS);
	if (out) snprintf(out, len, "bus start %X, hostfs start %X, hostfs act %X, state %03X", (unsigned)a, (unsigned)b, (unsigned)c,
	                  (unsigned)sceUsbGetState());
}
