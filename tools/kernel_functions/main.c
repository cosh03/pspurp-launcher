/* PSPURP's kernel_functions.prx: the chain-load helper every PSPURP binary loads (DESIGN.md section 2). MIT.
 * Drop-in for RetroArch's kernel_functions.prx (same module and library name, same export exitspawn_kernel, NID
 * 0xC2E1F88E): LoadExec of a homebrew EBOOT with key "game" and the caller's argv block. RetroArch's always uses
 * sceKernelLoadExecVSHMs2 (the Memory Stick apitype); an EBOOT on a PSP Go's internal storage (ef0:) started that
 * way fails after the reboot with XMB error 80010002 (file not found). So an ef0: path goes through SystemCtrl's
 * sctrlKernelLoadExecVSHWithApitype with the ef0 homebrew apitype (PSP_INIT_APITYPE_EF2 0x152, PRO / ARK; the
 * same call the HOME menu plugin makes); everything else, and ef0: without SystemCtrl, exactly as RetroArch's. */
#include <pspsdk.h>
#include <pspkernel.h>
#include <psploadexec_kernel.h>
#include <string.h>

PSP_MODULE_INFO("kernel_functions", PSP_MODULE_KERNEL, 1, 1);
PSP_MAIN_THREAD_ATTR(0);

#define APITYPE_EF2 0x152

int sctrlKernelLoadExecVSHWithApitype(int apitype, const char *file, struct SceKernelLoadExecVSHParam *param);

/* an import stub the loader linked: "j <target>" (a missing library leaves it unlinked, e.g. PPSSPP) */
static int linked(void *stub) { return stub && ((*(volatile unsigned *)stub) >> 26) == 2; }

void exitspawn_kernel(const char *fileName, SceSize args, void *argp) {
	struct SceKernelLoadExecVSHParam p;
	memset(&p, 0, sizeof p);
	p.size = sizeof p;
	p.args = args;
	p.argp = argp;
	p.key = "game";
	p.vshmain_args_size = 0;
	p.vshmain_args = NULL;
	p.configfile = 0;
	p.unk4 = 0;
	p.unk5 = 0x10000;
	int k1 = pspSdkSetK1(0);
	int ef = fileName && (fileName[0] == 'e' || fileName[0] == 'E') && (fileName[1] == 'f' || fileName[1] == 'F');
	if (ef && linked((void *)sctrlKernelLoadExecVSHWithApitype))
		sctrlKernelLoadExecVSHWithApitype(APITYPE_EF2, fileName, &p);
	sceKernelLoadExecVSHMs2(fileName, &p);
	pspSdkSetK1(k1);
}

int module_start(SceSize args, void *argp) { return 0; }
int module_stop(void) { return 0; }
