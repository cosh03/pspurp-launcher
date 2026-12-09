/* pspurp-link over WiFi (pspurp-link WIFI.md): with link.ini wifi=1 and the cable out, the launcher loads the link
 * (user mode, as for the cable) and starts pspurp_wnet.prx, which joins the WLAN profile and connects to the PC
 * relay. Stopped when the cable comes in (USB takes over), for the USB storage mode and before every LoadExec. */
#include <pspkernel.h>
#include <string.h>
#include <stdio.h>
#include "devlink.h"
#include "launch.h"
#include "wifilink.h"

static SceUID mod = -1;
static int wanted = -1;
static char last_err[96];

int wifilink_wanted(void) {
	if (wanted >= 0) return wanted;
	wanted = 0;
	SceUID f = sceIoOpen(rootp(DEVLINK_OURS_DIR "/link.ini"), PSP_O_RDONLY, 0);
	if (f < 0) return 0;
	char b[2048]; int n = sceIoRead(f, b, sizeof b - 1); sceIoClose(f);
	b[n > 0 ? n : 0] = 0;
	for (char *l = b; l; ) {
		if (!strncmp(l, "wifi=1", 6)) wanted = 1;
		l = strchr(l, '\n'); if (l) l++;
	}
	return wanted;
}

int wifilink_loaded(void) { return mod >= 0; }
const char *wifilink_error(void) { return last_err; }

int wifilink_start(void) {
	if (mod >= 0) return 0;
	char prx[160], dir[128];
	snprintf(dir, sizeof dir, "%s", rootp(DEVLINK_OURS_DIR));
	snprintf(prx, sizeof prx, "%s/pspurp_wnet.prx", dir);
	SceUID id = sceKernelLoadModule(prx, 0, NULL);
	if (id < 0) { snprintf(last_err, sizeof last_err, "wnet load %08X", (unsigned)id); return id; }
	char args[300]; int n = snprintf(args, sizeof args, "%s", prx) + 1;
	n += snprintf(args + n, sizeof args - n, "%s", dir) + 1;
	int st = 0, r = sceKernelStartModule(id, n, args, &st, NULL);
	if (r < 0) { sceKernelUnloadModule(id); snprintf(last_err, sizeof last_err, "wnet start %08X", (unsigned)r); return r; }
	mod = id; last_err[0] = 0;
	return 0;
}

void wifilink_stop(void) {
	if (mod < 0) return;
	int st = 0;
	sceKernelStopModule(mod, 0, NULL, &st, NULL);
	sceKernelUnloadModule(mod);
	mod = -1;
}
