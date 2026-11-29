/* Device report, PSP half: collects the values with user-mode calls only. MIT.
 *
 * The CFW-specific functions are imported from the user libraries the CFW itself exports:
 *   SystemCtrlForUser   sctrlHENGetVersion / sctrlHENGetMinorVersion (PRO, ME, ARK), sctrlArkGetConfig (ARK-4)
 *   KUBridge            kuKernelGetModel (ARK-4 and PRO export it from SystemControl; PPSSPP emulates it)
 *   libinfinityUser     infGetVersion (Infinity 2, the persistence layer)
 * Each library is a weak import (attribute 0x0009): the EBOOT loads without it, and a function is only
 * called after its stub was checked to be linked (a linked stub is "jr ra; syscall N" or a "j"). An
 * unlinked stub is left as "jr ra; nop" or points at the "not linked" syscall 0x15, and is never called. */
#include "device.h"
#include <pspkernel.h>
#include <psppower.h>
#include <psprtc.h>
#include <pspiofilemgr.h>
#include <pspsysmem.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

int dev_sctrlHENGetVersion(void);
int dev_sctrlHENGetMinorVersion(void);
void *dev_sctrlArkGetConfig(void *conf);
int dev_sctrlSEGetVersion(void);
int dev_kuKernelGetModel(void);
int dev_infGetVersion(void);

/* one stub block per library (each library's stubs contiguous, see tools/check-imports.py) */
#define STUB(name) \
	"	.globl " #name "\n	.type " #name ", @function\n	.ent " #name ", 0\n" #name ":\n" \
	"	jr $ra\n	nop\n	.end " #name "\n	.size " #name ", .-" #name "\n"
#define LIBSTUB(lib, count, nids, funcs) __asm__( \
	"	.set push\n" \
	"	.pushsection .rodata.sceResident, \"a\"\n	.word 0\n" \
	"__dstub_modulestr_" #lib ":\n	.asciz \"" #lib "\"\n	.align 2\n	.popsection\n" \
	"	.pushsection .lib.stub, \"a\", @progbits\n" \
	"	.word __dstub_modulestr_" #lib "\n	.word 0x40090000\n	.word 0x" #count "0005\n" \
	"	.word __dstub_idtable_" #lib "\n	.word __dstub_text_" #lib "\n	.popsection\n" \
	"	.pushsection .rodata.sceNid, \"a\"\n__dstub_idtable_" #lib ":\n" nids "	.popsection\n" \
	"	.pushsection .sceStub.text, \"ax\", @progbits\n__dstub_text_" #lib ":\n	.set noreorder\n" \
	funcs "	.popsection\n	.set pop\n")

LIBSTUB(SystemCtrlForUser, 0004,
        "	.word 0x1090A2E1\n	.word 0x5328B431\n	.word 0xB00B1E55\n	.word 0xB47C9D77\n",
        STUB(dev_sctrlHENGetVersion) STUB(dev_sctrlHENGetMinorVersion) STUB(dev_sctrlArkGetConfig)
        STUB(dev_sctrlSEGetVersion));
LIBSTUB(KUBridge, 0001, "	.word 0x24331850\n", STUB(dev_kuKernelGetModel));
LIBSTUB(libinfinityUser, 0001, "	.word 0x0527FEC1\n", STUB(dev_infGetVersion));

unsigned device_stub_words[5][2];

static int stub_linked(void *fn) {
	volatile const unsigned *w = (const unsigned *)fn;
	unsigned a = w[0], b = w[1];
	if ((a >> 26) == 2) return 1;                                   /* j target (user library) */
	if ((b & 0xFC00003F) == 0x0000000C) {                           /* ...; syscall code */
		unsigned code = (b >> 6) & 0xFFFFF;
		/* 0x15: firmware's "not linked"; 0xFFFFF: PPSSPP's unknown function (the emulator also
		 * rewrites the first word, so only the syscall word is checked) */
		return code != 0x15 && code != 0 && code != 0xFFFFF;
	}
	return 0;
}

typedef struct {
	unsigned magic;
	char arkpath[108];
	char exploit_id[12];
	char launcher[20];
	unsigned char exec_mode, recovery;
	char pad[110];   /* room in case a newer ARK grows the struct */
} ArkConfigBuf;

void device_collect(DeviceInfo *d, const char *writer, long heap_kb) {
	memset(d, 0, sizeof *d);
	snprintf(d->writer, sizeof d->writer, "%s", writer);
	d->model = DEV_UNKNOWN;
	d->devkit = (unsigned)sceKernelDevkitVersion();
	d->heap_kb = heap_kb;

	void *fns[5] = {(void *)dev_sctrlHENGetVersion, (void *)dev_sctrlHENGetMinorVersion, (void *)dev_sctrlArkGetConfig,
	                (void *)dev_kuKernelGetModel, (void *)dev_infGetVersion};
	for (int i = 0; i < 5; i++) {
		device_stub_words[i][0] = ((volatile unsigned *)fns[i])[0];
		device_stub_words[i][1] = ((volatile unsigned *)fns[i])[1];
	}
	/* 0x8002013A = SCE_KERNEL_ERROR_LIBRARY_NOT_YET_LINKED (what an unresolved import returns) */
	if (stub_linked((void *)dev_sctrlHENGetVersion)) {
		int v = dev_sctrlHENGetVersion();
		if (v != (int)0x8002013A && v >= 0) {
			d->hen_linked = 1;
			d->hen_version = v;
			if (stub_linked((void *)dev_sctrlHENGetMinorVersion)) {
				int m = dev_sctrlHENGetMinorVersion();
				d->hen_minor = m < 0 ? 0 : m;
			}
		}
	}
	if (d->hen_linked && stub_linked((void *)dev_sctrlArkGetConfig)) {
		static ArkConfigBuf cfg;
		memset(&cfg, 0, sizeof cfg);
		dev_sctrlArkGetConfig(&cfg);
		if (cfg.magic == 0xB00B1E55) {
			d->ark_linked = 1;
			d->se_version = 4;
			if (stub_linked((void *)dev_sctrlSEGetVersion)) {
				int v = dev_sctrlSEGetVersion();
				if (v >= 4 && v < 20) d->se_version = v;
			}
			memcpy(d->ark_exploit, cfg.exploit_id, sizeof cfg.exploit_id);
			d->ark_exploit[sizeof cfg.exploit_id < sizeof d->ark_exploit ? sizeof cfg.exploit_id : sizeof d->ark_exploit - 1] = 0;
		}
	}
	if (stub_linked((void *)dev_kuKernelGetModel)) {
		int m = dev_kuKernelGetModel();
		if (m >= 0 && m < 16) d->model = m;
	}
	if (stub_linked((void *)dev_infGetVersion)) {
		int v = dev_infGetVersion();
		int major = (v >> 24) & 0x7F;
		if (v > 0 && major >= 1 && major < 10) {
			d->inf_linked = 1;
			d->inf_version = v;
		}
	}
	/* a real PSP that runs this EBOOT has a CFW exporting SystemCtrlForUser */
	d->emulator = !d->hen_linked && !d->inf_linked;

	d->user_free_kb = (long)(sceKernelTotalFreeMemSize() / 1024);
	d->user_max_kb = (long)(sceKernelMaxFreeMemSize() / 1024);

	d->battery_present = scePowerIsBatteryExist() > 0;
	d->battery_percent = d->battery_present ? scePowerGetBatteryLifePercent() : -1;
	if (d->battery_percent < 0 || d->battery_percent > 100) d->battery_percent = -1;
	d->battery_charging = d->battery_present ? scePowerIsBatteryCharging() > 0 : 0;
	d->ac_power = scePowerIsPowerOnline() > 0;

	struct { unsigned max_clusters, free_clusters, max_sectors, sector_size, sectors_per_cluster; } info;
	void *p = &info;
	memset(&info, 0, sizeof info);
	if (sceIoDevctl("ms0:", 0x02425818, &p, sizeof p, NULL, 0) >= 0) {
		double cl = (double)info.sector_size * info.sectors_per_cluster;
		d->ms_free_mb = info.free_clusters * cl / (1024.0 * 1024);
		d->ms_total_mb = info.max_clusters * cl / (1024.0 * 1024);
	}

	ScePspDateTime t;
	memset(&t, 0, sizeof t);
	if (sceRtcGetCurrentClockLocalTime(&t) >= 0)
		snprintf(d->time_iso, sizeof d->time_iso, "%04d-%02d-%02dT%02d:%02d:%02d",
		         t.year, t.month, t.day, t.hour, t.minute, t.second);
	d->unix_time = (unsigned long)time(NULL);
}

int device_write(const DeviceInfo *d, const char *path) {
	static char buf[2048];
	int n = device_json(d, buf, sizeof buf);
	if (n < 0) return -1;
	FILE *f = fopen(path, "w");
	if (!f) return -2;
	int ok = fwrite(buf, 1, n, f) == (size_t)n;
	fclose(f);
	return ok ? 0 : -3;
}
