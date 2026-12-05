/* Chain-load another EBOOT with arguments (the way RetroArch does it). MIT.
 * kernel_functions.prx (RetroArch bootstrap/psp1/kernel_functions_prx, GPL, shipped as a separate
 * file) exports exitspawn_kernel = sceKernelLoadExecVSHMs2(file, {args, argp, key "game"}) run in
 * kernel mode. */
#include "launch.h"
#include "device.h"
#include <pspkernel.h>
#include <pspmodulemgr.h>
#include <pspsdk.h>
#include <sys/stat.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

void exitspawn_kernel(const char *fileName, SceSize args, void *argp);

/* import stub for it (what psp-build-exports -s would generate) */
__asm__(
	"	.set push\n"
	"	.pushsection .rodata.sceResident, \"a\"\n"
	"	.word 0\n"
	"__stub_modulestr_kernel_functions:\n"
	"	.asciz \"kernel_functions\"\n"
	"	.align 2\n"
	"	.popsection\n"
	"	.pushsection .lib.stub, \"a\", @progbits\n"
	"	.word __stub_modulestr_kernel_functions\n"
	"	.word 0x40090000\n"
	"	.word 0x00010005\n"
	"	.word __stub_idtable_kernel_functions\n"
	"	.word __stub_text_kernel_functions\n"
	"	.popsection\n"
	"	.pushsection .rodata.sceNid, \"a\"\n"
	"__stub_idtable_kernel_functions:\n"
	"	.word 0xC2E1F88E\n"
	"	.popsection\n"
	"	.pushsection .sceStub.text, \"ax\", @progbits\n"
	"__stub_text_kernel_functions:\n"
	"	.set noreorder\n"
	"	.globl exitspawn_kernel\n"
	"	.type exitspawn_kernel, @function\n"
	"	.ent exitspawn_kernel, 0\n"
	"exitspawn_kernel:\n"
	"	jr $ra\n"
	"	nop\n"
	"	.end exitspawn_kernel\n"
	"	.size exitspawn_kernel, .-exitspawn_kernel\n"
	"	.popsection\n"
	"	.set pop\n");

int path_exists(const char *p) {
	struct stat st;
	return p && *p && stat(p, &st) == 0;
}

static char root[8] = "ms0:";

void launch_root_set(const char *own_path) {
	int n = 0;
	while (own_path && own_path[n] && own_path[n] != ':' && own_path[n] != '/' && n < 6) n++;
	if (!own_path || !n || own_path[n] != ':') { strcpy(root, "ms0:"); return; }
	for (int i = 0; i < n; i++) root[i] = (char)(own_path[i] >= 'A' && own_path[i] <= 'Z' ? own_path[i] + 32 : own_path[i]);
	root[n] = ':';
	root[n + 1] = 0;
}
const char *launch_root(void) { return root; }
const char *rootp(const char *p) {
	static char buf[8][320];
	static int k;
	if (!p || strncasecmp(p, "ms0:", 4) || !strcmp(root, "ms0:")) return p;
	char *b = buf[k++ & 7];
	snprintf(b, sizeof buf[0], "%s%s", root, p + 4);
	return b;
}

static int prx_loaded;

static int load_prx(const char *prx) {
	SceKernelLMOption opt;
	memset(&opt, 0, sizeof opt);
	opt.size = sizeof opt;
	opt.mpidtext = opt.mpiddata = 1; /* kernel partition */
	opt.access = 1;
	int id = sceKernelLoadModule(prx, 0, &opt);
	if (id >= 0) {
		int st = 0;
		id = sceKernelStartModule(id, (int)strlen(prx) + 1, (void *)prx, &st, NULL);
	}
	return id;
}

int launch_eboot(const char *own_dir, const char *eboot, const char *const *argv, int argc,
                 char *err, int errlen) {
	static char argp[1024], prx[300];
	int n = 0;
	if (!path_exists(eboot)) {
		snprintf(err, errlen, "The player for this game is missing:\n%s", eboot ? eboot : "");
		return -1;
	}
	for (int i = 0; i < argc; i++) {
		int l = (int)strlen(argv[i]) + 1;
		if (n + l > (int)sizeof argp) {
			snprintf(err, errlen, "The start command is too long.");
			return -2;
		}
		memcpy(argp + n, argv[i], l);
		n += l;
	}
	if (!prx_loaded) {
		const char *dirs[2] = {own_dir, rootp("ms0:/PSP/GAME/RetroArch")};
		int r = -1;
		for (int i = 0; i < 2 && r < 0; i++) {
			snprintf(prx, sizeof prx, "%s/kernel_functions.prx", dirs[i]);
			if (path_exists(prx)) r = load_prx(prx);
		}
		if (r >= 0) prx_loaded = 1;
	}
	/* a PSP Go's internal storage (ef0:): the EBOOT must be started with the ef0 apitype, which RetroArch's
	 * kernel_functions.prx (sceKernelLoadExecVSHMs2) never does: SystemCtrl's LoadExec with that apitype first
	 * (PRO / ARK); PSPURP's own kernel_functions.prx does the same when this is missing */
	if (!strncasecmp(eboot, "ef", 2)) {
		int r = 0;
		if (device_load_exec_apitype_args(APITYPE_EF_GAME, eboot, "game", n, argp, &r))
			snprintf(err, errlen, "The game could not be started (ef0 error %08X).", (unsigned)r);
	}
	if (prx_loaded) exitspawn_kernel(eboot, n, argp);
	/* fallback (works from user mode on some CFWs) */
	struct SceKernelLoadExecParam p;
	memset(&p, 0, sizeof p);
	p.size = sizeof p;
	p.args = n;
	p.argp = argp;
	int r = sceKernelLoadExec(eboot, &p);
	snprintf(err, errlen, "The game could not be started (error %08X).\n"
	         "This needs custom firmware and kernel_functions.prx next to the launcher.", r);
	return -3;
}
