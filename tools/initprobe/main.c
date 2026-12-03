/* initprobe.prx (debug probe for PSPLink: `ldstart host0:/initprobe.prx <mode>`). Modes: info (boot file name, apitype,
 * bootfrom, keyconfig), regs (sysreg words), conf (PRO SEConfig), dbg (CPU debug unit), swmode (power switch mode),
 * exec0 / exec1 (chain-load the launcher with argv0 only), setinit, clean (stops USB, UNLOADS PSPLink: powered the
 * PSP off, do not use). Output in host0:/<mode>.txt. MIT. */
#include <pspkernel.h>
#include <pspinit.h>
#include <psploadexec_kernel.h>
#include <systemctrl.h>
#include <systemctrl_se.h>
#include <pspusb.h>
#include <pspmodulemgr_kernel.h>
#include <stdio.h>
#include <string.h>

PSP_MODULE_INFO("PSPURPInitProbe", 0x1000, 1, 0);

static char mode[16], path[256] = "ms0:/PSP/GAME/PSPURP/EBOOT.PBP";

static int run(SceSize args, void *argp) {
	sceKernelDelayThread(200000);
	if (!strcmp(mode, "info")) {
		char b[512];
		const char *f = sceKernelInitFileName();
		int n = snprintf(b, sizeof b, "initfile=[%s]\napitype=%X\nbootfrom=%X\nkeyconfig=%X\n", f ? f : "(null)",
		                 sceKernelInitApitype(), sceKernelBootFrom(), sceKernelInitKeyConfig());
		SceUID fd = sceIoOpen("host0:/initinfo.txt", PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
		if (fd >= 0) { sceIoWrite(fd, b, n); sceIoClose(fd); }
		return 0;
	}
	if (!strcmp(mode, "setinit")) {
		static char f[80] = "ms0:/PSP/GAME/PSPURP/EBOOT.PBP";
		int r = sctrlKernelSetInitFileName(f);
		Kprintf("initprobe: setinit %08X\n", r);
		return 0;
	}
	if (!strcmp(mode, "swmode")) {
		int (*get)(void) = (void *)sctrlHENFindFunction("scePower_Service", "scePower_driver", 0xE11CDFFA);
		char b[64];
		int n = snprintf(b, sizeof b, "swmode=%d\n", get ? get() : -99);
		SceUID fd = sceIoOpen("host0:/swmode.txt", PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
		if (fd >= 0) { sceIoWrite(fd, b, n); sceIoClose(fd); }
		return 0;
	}
	if (!strcmp(mode, "dbg")) {
		unsigned st, dv;
		__asm__ volatile("mfc0 %0, $12" : "=r"(st));
		__asm__ volatile("cfc0 %0, $10" : "=r"(dv));
		char b[200];
		int n = snprintf(b, sizeof b, "status=%08X debugbit=%d dvec=%08X bfc01000=%08X %08X %08X %08X\n", st, (st >> 19) & 1, dv,
		                 *(volatile unsigned *)0xBFC01000, *(volatile unsigned *)0xBFC01004, *(volatile unsigned *)0xBFC01008, *(volatile unsigned *)0xBFC0100C);
		SceUID fd = sceIoOpen("host0:/dbg.txt", PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
		if (fd >= 0) { sceIoWrite(fd, b, n); sceIoClose(fd); }
		return 0;
	}
	if (!strcmp(mode, "conf")) {
		static short c[64];
		memset(c, 0, sizeof c);
		int r = sctrlSEGetConfig((void *)c);
		char b[600];
		int n = snprintf(b, sizeof b, "r=%08X magic=%08X\n", r, *(int *)c);
		for (int i = 2; i < 40; i++) n += snprintf(b + n, sizeof b - n, "%d:%d ", i - 2, c[i]);
		n += snprintf(b + n, sizeof b - n, "\n");
		SceUID fd = sceIoOpen("host0:/conf.txt", PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
		if (fd >= 0) { sceIoWrite(fd, b, n); sceIoClose(fd); }
		return 0;
	}
	if (!strcmp(mode, "regs")) {
		static char b[4096];
		int n = 0;
		const unsigned bases[3] = {0xBC100000, 0xBC000000, 0xBC300000};
		const int counts[3] = {64, 20, 16};
		for (int k = 0; k < 3; k++)
			for (int i = 0; i < counts[k]; i++) {
				unsigned a = bases[k] + i * 4;
				n += snprintf(b + n, sizeof b - n, "%08X %08X\n", a, *(volatile unsigned *)a);
			}
		n += snprintf(b + n, sizeof b - n, "usbstate %08X\n", sceUsbGetState());
		SceUID fd = sceIoOpen("host0:/regs.txt", PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
		if (fd >= 0) { sceIoWrite(fd, b, n); sceIoClose(fd); }
		return 0;
	}
	if (!strcmp(mode, "clean")) {
		/* USB fully down and PSPLink's modules unloaded, then the launcher chain-loaded (return=dev) */
		char b[400];
		int n = 0;
		n += snprintf(b + n, sizeof b - n, "deact %08X ", sceUsbDeactivate(0x1C9));
		n += snprintf(b + n, sizeof b - n, "hostfs stop %08X ", sceUsbStop("USBHostFSDriver", 0, 0));
		n += snprintf(b + n, sizeof b - n, "bus stop %08X state %08X\n", sceUsbStop(PSP_USBBUS_DRIVERNAME, 0, 0), sceUsbGetState());
		const char *mods[2] = {"USBHostFS", "PSPLINK"};
		for (int i = 0; i < 2; i++) {
			SceModule *m = sceKernelFindModuleByName(mods[i]);
			if (!m) { n += snprintf(b + n, sizeof b - n, "%s not found\n", mods[i]); continue; }
			SceUID id = m->modid;
			int st = 0;
			int r1 = sceKernelStopModule(id, 0, NULL, &st, NULL);
			int r2 = sceKernelUnloadModule(id);
			n += snprintf(b + n, sizeof b - n, "%s stop %08X unload %08X\n", mods[i], r1, r2);
		}
		SceUID fd = sceIoOpen("ms0:/PSP/PSPURP/probe.txt", PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
		if (fd >= 0) { sceIoWrite(fd, b, n); sceIoClose(fd); }
		sceKernelDelayThread(500000);
		static char a2[300];
		int k = strlen(path) + 1;
		memcpy(a2, path, k);
		strcpy(a2 + k, "pspurp-return=dev");
		k += strlen("pspurp-return=dev") + 1;
		struct SceKernelLoadExecVSHParam q;
		memset(&q, 0, sizeof q);
		q.size = sizeof q; q.args = k; q.argp = a2; q.key = "game";
		sceKernelLoadExecVSHMs2(path, &q);
		return 0;
	}
	static char a[300];
	strcpy(a, path);
	struct SceKernelLoadExecVSHParam p;
	memset(&p, 0, sizeof p);
	p.size = sizeof p;
	p.args = strlen(path) + 1;
	p.argp = a;
	p.key = "game";
	if (!strcmp(mode, "exec1")) sctrlKernelLoadExecVSHWithApitype(0x141, path, &p);
	else sceKernelLoadExecVSHMs2(path, &p);
	return 0;
}

int module_start(SceSize args, void *argp) {
	const char *s = argp, *end = s + args;
	if (args) s += strlen(s) + 1;
	if (s < end && *s) snprintf(mode, sizeof mode, "%s", s);
	SceUID th = sceKernelCreateThread("initprobe", run, 8, 0x2000, 0, NULL);
	if (th >= 0) sceKernelStartThread(th, 0, NULL);
	return 0;
}
int module_stop(SceSize args, void *argp) { return 0; }
