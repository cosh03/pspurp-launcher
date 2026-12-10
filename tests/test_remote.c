/* host test: pspurp_remote.c's host0: gate (link_ready): USB connection established, or the second transport
 * (pspurp_remote_set_link_up: the launcher's WiFi link), each only after 1.5 s up in a row. */
#include <assert.h>
#include <stdio.h>
#include "../src/pspurp_remote.c"
static uint64_t t_us;
static int usb_state, wifi_up;
int sceUsbGetState(void) { return usb_state; }
uint64_t sceKernelGetSystemTimeWide(void) { return t_us; }
SceUID sceKernelCreateThread(const char *n, SceKernelThreadEntry e, int p, int s, unsigned a, void *o) { return 1; }
int sceKernelStartThread(SceUID th, SceSize args, void *argp) { return 0; }
int sceKernelDelayThread(unsigned us) { return 0; }
SceUID sceIoOpen(const char *p, int f, SceMode m) { return -1; }
int sceIoClose(SceUID fd) { return 0; }
int sceIoRead(SceUID fd, void *b, unsigned n) { return 0; }
int sceIoWrite(SceUID fd, const void *b, unsigned n) { return n; }
int sceIoGetstat(const char *p, SceIoStat *s) { return -1; }
static int wifi(void) { return wifi_up; }
static void step(unsigned ms) { t_us += ms * 1000ULL; }

int main(void) {
	t_us = 1000000;
	/* USB only (the default): cable in, not established (0x221 class states) never opens host0: */
	usb_state = 0x221 & ~0x002; assert(!link_ready()); step(5000); assert(!link_ready());
	usb_state = 0x002; assert(!link_ready()); step(1499); assert(!link_ready()); step(1); assert(link_ready());
	usb_state = 0; assert(!link_ready());
	/* WiFi up but no second transport registered: still USB only (engines, old callers) */
	wifi_up = 1; step(3000); assert(!link_ready());
	/* registered: the same 1.5 s settle, dropping the session closes the gate at once */
	pspurp_remote_set_link_up(wifi);
	assert(!link_ready()); step(1500); assert(link_ready());
	wifi_up = 0; assert(!link_ready()); wifi_up = 1; assert(!link_ready()); step(1500); assert(link_ready());
	/* a pause (sleep) restarts the settle; so does (re)registering */
	pspurp_remote_pause(1); pspurp_remote_pause(0); assert(!link_ready()); step(1500); assert(link_ready());
	pspurp_remote_set_link_up(wifi); assert(!link_ready());
	/* either transport keeps it up: WiFi gone while USB is established */
	step(1500); assert(link_ready()); usb_state = 0x002; wifi_up = 0; assert(link_ready());
	pspurp_remote_set_link_up(NULL); usb_state = 0; wifi_up = 1; assert(!link_ready());
	printf("test_remote: ok\n");
	return 0;
}
