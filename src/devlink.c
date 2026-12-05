/* Developer "PC control" mode: the launcher loads PSPLink itself. MIT.
 *
 * On when <launcher dir>/dev.txt exists (hidden combo: hold L + R + Select for 2 s on the home screen, or
 * create the file on the PC). Then psplink.prx from the PSPLink folder (default ms0:/PSP/GAME/PSPLINK, or
 * "psplink=<folder>" in dev.txt) is loaded and started the way PSPLink's own bootstrap EBOOT does it
 * (sceKernelLoadModule from user mode, allowed on PRO/ARK), with argv[0] = PSPLink's EBOOT, so PSPLink
 * finds psplink.ini and usbhostfs.prx in its own folder and its `reset` restarts plain PSPLink. argv[2] =
 * "pspurp": our fork does not hook sceKernelExitGame, so quitting still goes to the XMB. pspsh / usbhostfs_pc on the PC connect as usual. */
#include "devlink.h"
#include "launch.h"
#include "device.h"
#include "xfer_status.h"
#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <stdio.h>
#include <string.h>

static int loaded, resident, kind = 1, devmode;
/* pspurp-link fills this while the PC copies files over the link (its address goes in the link's argv) */
struct xfer_status devlink_xs __attribute__((aligned(64)));
static unsigned version;
int devlink_dev_mode(void) { return devmode; }
unsigned devlink_version(void) { return version; }
int devlink_loaded(void) { return loaded; }
int devlink_kind(void) { return kind; }
const char *devlink_name(void) { return kind ? "pspurp-link" : "PSPLink"; }
int devlink_resident(void) { return resident; }

static void flag_path(const char *own_dir, char *out, int len) { snprintf(out, len, "%s/dev.txt", own_dir); }

int devlink_wanted(const char *own_dir, char *dir, int dirlen) {
	char p[320], line[200];
	flag_path(own_dir, p, sizeof p);
	FILE *f = fopen(p, "r");
	if (!f) return 0;
	char pl[200], ours[200];
	snprintf(pl, sizeof pl, "%s", rootp("ms0:/PSP/GAME/PSPLINK"));
	snprintf(ours, sizeof ours, "%s", rootp(DEVLINK_OURS_DIR));
	kind = 1;
	while (fgets(line, sizeof line, f)) {
		char *e = line + strlen(line);
		while (e > line && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' ' || e[-1] == '/')) *--e = 0;
		if (!strncmp(line, "psplink=", 8) && line[8]) snprintf(pl, sizeof pl, "%s", line + 8);
		if (!strncmp(line, "pspurplink=", 11) && line[11]) snprintf(ours, sizeof ours, "%s", line + 11);
		/* our own link (pspurp-link repo) by default; "link=psplink" = the old PSPLink, an explicit dev option */
		if (!strncmp(line, "link=", 5)) kind = strcmp(line + 5, "psplink") != 0;
	}
	snprintf(dir, dirlen, "%s", kind ? ours : pl);
	fclose(f);
	return 1;
}

int devlink_set(const char *own_dir, int on) {
	char p[320];
	flag_path(own_dir, p, sizeof p);
	if (!on) return remove(p) == 0 ? 0 : -1;
	FILE *f = fopen(p, "w");
	if (!f) return -1;
	fputs("# PSPURP developer mode: pspurp-link with its developer extras (shell, tty, crash capture). Delete this\n"
	      "# file to turn it off. A line link=psplink loads the old PSPLink (ms0:/PSP/GAME/PSPLINK) instead.\n"
	      "link=pspurp-link\n", f);
	fclose(f);
	return 0;
}

static void read_version(SceUID id) {
	SceKernelModuleInfo mi;
	memset(&mi, 0, sizeof mi);
	mi.size = sizeof mi;
	if (sceKernelQueryModuleInfo(id, &mi) >= 0) version = (unsigned)mi.version[1] << 8 | mi.version[0];
}

static int load(const char *dir, int dev, char *err, int errlen);
int devlink_load_user(char *err, int errlen) {
	if (loaded) return 0;
	kind = 1;
	return load(rootp(DEVLINK_OURS_DIR), 0, err, errlen);
}
int devlink_load(const char *dir, char *err, int errlen) { return load(dir, 1, err, errlen); }

static int load(const char *dir, int dev, char *err, int errlen) {
	char prx[300], args[300];
	if (loaded) return 0;
	snprintf(prx, sizeof prx, "%s/%s", dir, kind ? "pspurp_link.prx" : "psplink.prx");
	SceIoStat st;
	if (sceIoGetstat(prx, &st) < 0) { snprintf(err, errlen, "%s not found (%s)", devlink_name(), prx); return -1; }
	/* argv: the link's EBOOT (its folder holds psplink.ini / link.ini...), start directory, "pspurp", and for
	 * pspurp-link the mode: "user" (host0: + power callback) or "dev" (link.ini's extras) */
	int n = snprintf(args, sizeof args, "%s/EBOOT.PBP", dir) + 1;
	n += snprintf(args + n, sizeof args - n, "host0:/") + 1;
	/* "pspurp": our PSPLink fork (psplink-src branch pspurp) then leaves sceKernelExitGame alone, so quitting
	 * goes to the XMB as usual instead of resetting into PSPLink */
	n += snprintf(args + n, sizeof args - n, "pspurp") + 1;
	if (kind) {
		n += snprintf(args + n, sizeof args - n, "%s", dev ? "dev" : "user") + 1;
		n += snprintf(args + n, sizeof args - n, "status=0x%08X", (unsigned)&devlink_xs) + 1;
	}
	devmode = dev;
	SceUID id = sceKernelLoadModule(prx, 0, NULL);
	if (id == (int)0x8002013B) { loaded = resident = 1; return 0; }
	if (id < 0) {
		int r = device_load_start_module(prx);   /* KUBridge (starts it without args: PSPLink then uses ms0:) */
		if (r < 0) { snprintf(err, errlen, "%s load error %08X", devlink_name(), (unsigned)id); return id; }
		loaded = 1;
		return 0;
	}
	read_version(id);
	int status = 0;
	int r = sceKernelStartModule(id, n, args, &status, NULL);
	/* 0x8002013B: its library is registered already = the link is running (kept from before) */
	if (r == (int)0x8002013B) { sceKernelUnloadModule(id); loaded = resident = 1; return 0; }
	if (r < 0) { snprintf(err, errlen, "%s start error %08X", devlink_name(), (unsigned)r); return r; }
	loaded = 1;
	return 0;
}
