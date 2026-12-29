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
static int wanted = -1, stopping;
static char last_err[96];
/* pspurp_wnet writes 1 here while its relay session is attached to the link (argv "up=0x<addr>"; an older wnet
 * ignores it: then host0: never counts as up over WiFi, as before) */
static volatile int net_up __attribute__((aligned(4)));
/* pspurp_wnet's phase ("ph=0x<addr>", an older wnet leaves 0): 1 inside sceUtilityLoadNetModule (it holds the module
 * manager, so a sceKernelStopModule of ours waits until that call returns; 2026-12-11 Slim: it never did, and the
 * Settings Off froze the launcher), 2 running, 3 tearing down, 4 its main thread ended without a stop request (a
 * wnet from before 2026-12-19 never says 4) */
static volatile int net_phase __attribute__((aligned(4)));
int wifilink_connected(void) { return mod >= 0 && net_up; }
int wifilink_phase(void) { return mod >= 0 ? net_phase : 0; }
int wifilink_ended(void) { return mod >= 0 && !stopping && net_phase == 4; }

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
	n += snprintf(args + n, sizeof args - n, "up=0x%08X", (unsigned)&net_up) + 1;
	n += snprintf(args + n, sizeof args - n, "ph=0x%08X", (unsigned)&net_phase) + 1;
	net_up = 0; net_phase = 0;
	int st = 0, r = sceKernelStartModule(id, n, args, &st, NULL);
	if (r < 0) { sceKernelUnloadModule(id); snprintf(last_err, sizeof last_err, "wnet start %08X", (unsigned)r); return r; }
	mod = id; last_err[0] = 0;
	return 0;
}

/* pspurp_wnet's module_stop only asks its threads to stop and answers 1 ("busy") until its main thread has left the
 * net libraries: its teardown unloads the net modules, which the module manager cannot do while it runs our
 * sceKernelStopModule (waiting inside module_stop deadlocked; unloading early ran freed code: the 2026-12-10 Slim
 * Off freeze). So ask again every 100 ms; 0 = stopped and unloaded. */
/* the menu plugin stops pspurp_wnet itself when the system HOME dialog opens (its Quit never runs our exit code:
 * HW Slim 2026-12-10, a running WiFi link at that exit powered the PSP off): the id is gone then. 1 = it was. */
int wifilink_gone(void) {
	if (mod < 0) return 0;
	SceKernelModuleInfo info;
	memset(&info, 0, sizeof info);
	info.size = sizeof info;
	if (sceKernelQueryModuleInfo(mod, &info) >= 0) return 0;
	mod = -1; stopping = 0; net_up = 0;
	snprintf(last_err, sizeof last_err, "wnet stopped from outside");
	return 1;
}

static int stop_try(void) {
	if (mod < 0) return 0;
	if (wifilink_gone()) return 0;
	int st = 0;
	int r = sceKernelStopModule(mod, 0, NULL, &st, NULL);
	if (r < 0 || st != 0) { snprintf(last_err, sizeof last_err, "wnet stopping %08X/%d", (unsigned)r, st); return 1; }
	sceKernelUnloadModule(mod);
	mod = -1; stopping = 0; net_up = 0; net_phase = 0;
	return 0;
}

/* The stop runs in a thread of its own: sceKernelStopModule itself can block for good (pspurp_wnet stuck inside a
 * module manager call, see net_phase), and no caller may hang with it. Callers wait for it with a bound. */
static volatile int worker_busy;
static volatile unsigned worker_t0;
static int stop_worker(SceSize a, void *p) {
	(void)a; (void)p;
	for (int i = 0; i < 600 && stop_try(); i++) sceKernelDelayThread(100000);   /* a refusal for 60 s: give up */
	worker_busy = 0;
	sceKernelExitDeleteThread(0);
	return 0;
}
static int stuck_said;
static void worker_start(void) {
	if (worker_busy || mod < 0) return;
	worker_busy = 1; worker_t0 = sceKernelGetSystemTimeLow(); stuck_said = 0;
	SceUID th = sceKernelCreateThread("PurpWnetStop", stop_worker, 0x30, 0x1000, 0, NULL);
	if (th < 0 || sceKernelStartThread(th, 0, NULL) < 0) {   /* no thread: the old inline way, bounded */
		if (th >= 0) sceKernelDeleteThread(th);
		for (int i = 0; i < 100 && stop_try(); i++) sceKernelDelayThread(100000);
		worker_busy = 0;
	}
}
static void note_stuck(void) {
	if (stuck_said) return;
	stuck_said = 1;
	snprintf(last_err, sizeof last_err, "wnet does not stop (%s): left loaded",
	         net_phase == 1 ? "stuck loading the network modules" : "module_stop never finished");
}
int wifilink_stuck(void) { return worker_busy && stuck_said; }

/* blocking (LoadExec, exit, cable in, USB mode): up to 10 s, usually 1-2 s; then the caller carries on with the
 * module still loaded (wifilink_error says why). A second caller waits for the same stop. */
void wifilink_stop(void) {
	worker_start();
	for (int i = 0; i < 100 && worker_busy; i++) sceKernelDelayThread(100000);
	if (worker_busy) note_stuck();
}

/* Settings Off: no UI freeze; wifilink_poll() from the main loop watches it */
void wifilink_stop_async(void) { if (mod >= 0) { stopping = 1; worker_start(); } }
int wifilink_poll(void) {
	if (!stopping) return 0;
	if (!worker_busy) { stopping = 0; return 0; }
	if (sceKernelGetSystemTimeLow() - worker_t0 > 10000000) note_stuck();
	return 1;
}

static int gen;
int wifilink_gen(void) { return gen; }

/* Settings > WiFi link: rewrite only the wifi= line of link.ini (appended when missing; the other keys and comments
 * stay), via a temp file so a power cut never leaves half a link.ini. Takes effect at once: Off stops pspurp_wnet,
 * On lets wifi_watch start it on its next tick (cable out). 0 ok, < 0 = the file could not be written. */
int wifilink_set(int on) {
	char path[160], tmp[168];
	snprintf(path, sizeof path, "%s", rootp(DEVLINK_OURS_DIR "/link.ini"));
	snprintf(tmp, sizeof tmp, "%s.tmp", path);
	static char b[4096], o[4200];
	int n = 0, m = 0, done = 0;
	SceUID f = sceIoOpen(path, PSP_O_RDONLY, 0);
	if (f >= 0) { n = sceIoRead(f, b, sizeof b - 1); sceIoClose(f); }
	b[n > 0 ? n : 0] = 0;
	for (char *l = b; l && *l; ) {
		char *nl = strchr(l, '\n');
		int len = nl ? (int)(nl - l) + 1 : (int)strlen(l);
		if (!strncmp(l, "wifi=", 5)) {
			if (!done) m += snprintf(o + m, sizeof o - m, "wifi=%d\n", on ? 1 : 0);
			done = 1;
		} else if (m + len < (int)sizeof o) { memcpy(o + m, l, len); m += len; }
		l = nl ? nl + 1 : NULL;
	}
	if (!done) {
		if (m > 0 && o[m - 1] != '\n') o[m++] = '\n';
		m += snprintf(o + m, sizeof o - m, "wifi=%d\n", on ? 1 : 0);
	}
	f = sceIoOpen(tmp, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0666);
	if (f < 0) return f;
	int w = sceIoWrite(f, o, m); sceIoClose(f);
	if (w != m) { sceIoRemove(tmp); return -1; }
	sceIoRemove(path);
	int r = sceIoRename(tmp, path);
	if (r < 0) return r;
	wanted = on ? 1 : 0; gen++;
	if (!on) wifilink_stop_async();
	return 0;
}
