/* pspurp_boot.prx: (re)starts the PSPURP launcher from PSPLink (psplink-host/restart-launcher.sh). MIT.
 * A kernel module: `ldstart host0:/pspurp_boot.prx` chain-loads ms0:/PSP/GAME/PSPURP/EBOOT.PBP with
 * sceKernelLoadExecVSHMs2, the call PSPLink's own `reset` uses, so it works from plain PSPLink, from the
 * launcher's developer mode and from a running game. argv[1] = "pspurp-return=dev". An optional first
 * module argument replaces the EBOOT path. */
#include <pspkernel.h>
#include <psploadexec_kernel.h>
#include <string.h>

PSP_MODULE_INFO("PSPURPDevBoot", 0x1000, 1, 0);

static char path[256] = "ms0:/PSP/GAME/PSPURP/EBOOT.PBP";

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
