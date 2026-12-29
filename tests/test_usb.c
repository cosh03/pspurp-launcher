/* host test of src/usb.c's software re-plug on a made-up USB bus (tests/usb_stub) */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/usb.c"

static int bus, hostfs, stor, act, act_fails;   /* act: the PID on the bus */
static int *drv(const char *n) { return !strcmp(n, PSP_USBBUS_DRIVERNAME) ? &bus : !strcmp(n, HOSTFS_DRIVER) ? &hostfs : &stor; }
int sceUsbGetState(void) { return act ? 0x221 : bus ? 0x121 : 0x111; }
int sceUsbStart(const char *n, int s, void *a) { int *p = drv(n); if (*p) return E_ALREADY; *p = 1; return 0; }
int sceUsbStop(const char *n, int s, void *a) { int *p = drv(n); if (!*p || act) return 0x80243007; *p = 0; return 0; }
int sceUsbActivate(int pid) {
	if (act_fails) { act_fails--; return 0x80243005; }
	if (act || !bus || !(pid == PID_STOR ? stor : hostfs)) return 0x80243006;
	act = pid; return 0;
}
int sceUsbDeactivate(int pid) { if (act != pid) return 0x80243008; act = 0; return 0; }
int sceKernelDelayThread(int us) { return 0; }
int sceKernelCreateEventFlag(const char *n, int a, int b, void *o) { return 1; }
int sceKernelDeleteEventFlag(int e) { return 0; }
int sceKernelPollEventFlag(int e, u32 bits, int mode, u32 *out) { return -1; }
int sceIoSync(const char *d, int f) { return 0; }
int sceIoUnassign(const char *d) { return 0; }
int sceIoAssign(const char *a, const char *b, const char *c, int m, void *u, int n) { return 0; }
int sceUsbstorBootSetCapacity(u32 n) { return 0; }
int sceUsbstorBootRegisterNotify(int e) { return 0; }
int device_load_start_module(const char *p) { return 0; }

static void load_link(void) { sceUsbStart(PSP_USBBUS_DRIVERNAME, 0, 0); sceUsbStart(HOSTFS_DRIVER, 0, 0); sceUsbActivate(PID_HOSTFS); }

int main(void) {
	assert(usb_replug_off() < 0);   /* no link: refused */
	/* on battery with the cable watch, any number of sleeps, then the cable comes: the re-plug must work */
	assert(usb_watch_start() == 0 && usb_watching());
	for (int i = 0; i < 3; i++) { usb_dev_sleep(); usb_watch_sleep(); assert(!bus); assert(usb_watch_wake() == 0 && bus && !usb_dev_down()); }
	load_link();
	assert(act == PID_HOSTFS);
	assert(usb_replug_off() == 0 && !act && bus && hostfs);
	assert(usb_replug_on() == 0 && act == PID_HOSTFS);
	assert(usb_replug_on() == 1);   /* already on */
	/* "on" fails, a later one works */
	assert(usb_replug_off() == 0); act_fails = 2;
	assert(usb_replug_on() < 0 && usb_replug_on() < 0 && !act && usb_replug_on() == 0 && act == PID_HOSTFS);
	/* USB drive mode has the bus: both refuse, and the drive stays on */
	assert(usb_connect() == 0 && act == PID_STOR);
	assert(usb_replug_off() < 0 && usb_replug_on() < 0 && act == PID_STOR);
	puts("test_usb: ok");
	return 0;
}
