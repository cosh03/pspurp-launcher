/* pspurp_boot.prx: (re)starts the PSPURP launcher from PSPLink (psplink-host/restart-launcher.sh). MIT.
 * A kernel module: `ldstart host0:/pspurp_boot.prx` chain-loads ms0:/PSP/GAME/PSPURP/EBOOT.PBP with
 * sceKernelLoadExecVSHMs2, the call PSPLink's own `reset` uses, so it works from plain PSPLink, from the
 * launcher's developer mode and from a running game. argv[1] = "pspurp-return=dev". An optional first
 * module argument replaces the EBOOT path. */
#include <pspkernel.h>
#include <psploadexec_kernel.h>
#include <pspmodulemgr.h>
#include <string.h>

PSP_MODULE_INFO("PSPURPDevBoot", 0x1000, 1, 0);

static char path[256] = "ms0:/PSP/GAME/PSPURP/EBOOT.PBP";

/* The launcher's WiFi link (pspurp_wnet.prx, user module "PSPURPWNet") must be down before a LoadExec: one left
 * running (threads in the net libraries) hung the Slim at this restart and powered it off at an exit (2026-12-10).
 * Its module_stop answers 1 (busy) until its threads have left the net modules: ask again every 100 ms, <= 10 s. */
static void wnet_stop(void) {
	SceUID ids[128];
	int n = 0;
	if (sceKernelGetModuleIdList(ids, sizeof ids, &n) < 0) return;
	if (n > 128) n = 128;
	for (int i = 0; i < n; i++) {
		SceKernelModuleInfo mi;
		memset(&mi, 0, sizeof mi);
		mi.size = sizeof mi;
		if (sceKernelQueryModuleInfo(ids[i], &mi) < 0 || strcmp(mi.name, "PSPURPWNet")) continue;
		for (int t = 0; t < 100; t++) {
			int st = 0, r = sceKernelStopModule(ids[i], 0, NULL, &st, NULL);
			if (r >= 0 && st == 0) { sceKernelUnloadModule(ids[i]); Kprintf("pspurp_boot: wnet stopped\n"); return; }
			sceKernelDelayThread(100000);
		}
		Kprintf("pspurp_boot: wnet still busy after 10 s\n");
		return;
	}
}

static int boot(SceSize args, void *argp) {
	static char a[320];
	int n = strlen(path) + 1;
	memcpy(a, path, n);
	strcpy(a + n, "pspurp-return=dev");
	n += strlen("pspurp-return=dev") + 1;
	struct SceKernelLoadExecVSHParam p;
	memset(&p, 0, sizeof p);
	p.size = sizeof p;
	p.args = n;
	p.argp = a;
	p.key = "game";
	sceKernelDelayThread(200000);   /* let pspsh get its "Load/Start" answer */
	wnet_stop();
	int r = sceKernelLoadExecVSHMs2(path, &p);
	Kprintf("pspurp_boot: LoadExecVSHMs2 %s failed %08X\n", path, r);
	return 0;
}

int module_start(SceSize args, void *argp) {
	/* PSPLink passes argv[0] = this module's path, then the user's arguments */
	const char *s = argp, *end = s + args;
	if (args) s += strlen(s) + 1;
	if (s < end && *s && strlen(s) < sizeof path) strcpy(path, s);
	SceUID th = sceKernelCreateThread("pspurp_boot", boot, 8, 0x2000, 0, NULL);
	if (th >= 0) sceKernelStartThread(th, 0, NULL);
	return 0;
}

int module_stop(SceSize args, void *argp) { return 0; }
