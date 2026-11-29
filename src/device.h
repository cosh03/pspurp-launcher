/* Device report: what PSP this is, which firmware and custom firmware it runs, memory, battery.
 * Written to device.json next to the launcher on every start, read by the PC app. MIT.
 *
 * device_info.c  platform-neutral: model names, CFW naming, permanence, JSON writer, staged.json
 * device_psp.c   gathers the values on the PSP (user-mode calls and the CFW's own user APIs, each
 *                only when its import was really linked) */
#ifndef TUPRP_DEVICE_H
#define TUPRP_DEVICE_H

#define DEV_UNKNOWN (-1)

/* CFW families */
enum { CFW_UNKNOWN = 0, CFW_NONE, CFW_ARK, CFW_PRO, CFW_ME, CFW_OTHER };
/* permanence */
enum { PERM_UNKNOWN = -1, PERM_NO = 0, PERM_YES = 1 };

typedef struct {
	int model;               /* sceKernelGetModel: 0 = 01g (PSP-1000) … 10 = 11g (Street), DEV_UNKNOWN */
	unsigned devkit;         /* sceKernelDevkitVersion, e.g. 0x06060110 = 6.61; 0 unknown */
	int hen_linked;          /* SystemCtrlForUser present */
	int hen_version, hen_minor;
	int se_version;          /* sctrlSEGetVersion: the ARK major version (4, 5) */
	int ark_linked;          /* sctrlArkGetConfig present and returned a valid config */
	char ark_exploit[16];    /* "Live", "cIPL", "DC", or a game exploit name */
	int inf_linked;          /* Infinity's libinfinityUser present */
	int inf_version;         /* infGetVersion: major<<24 | minor<<12 | patch */
	int emulator;            /* running in PPSSPP (best guess) */
	long user_free_kb;       /* sceKernelTotalFreeMemSize at the time of the report */
	long user_max_kb;        /* sceKernelMaxFreeMemSize */
	long heap_kb;            /* our own malloc heap (PSP_HEAP_SIZE_KB) */
	int battery_present, battery_percent, battery_charging, ac_power;
	double ms_free_mb, ms_total_mb;
	char time_iso[32];       /* local time "2026-11-29T14:05:00" */
	unsigned long unix_time;
	char writer[48];         /* "TUPRP Launcher 1.1" */
} DeviceInfo;

/* derived */
const char *device_model_name(int model);     /* "PSP-1000", "PSP Street (E1000)", "Unknown" */
int device_ram_mb(int model);                 /* 32, 64 or 0 */
void device_firmware_text(unsigned devkit, char *out, int len);   /* "6.61" */
int device_cfw_family(const DeviceInfo *d);
void device_cfw_text(const DeviceInfo *d, char *out, int len);    /* "ARK-4 4.20.69", "PRO (6.61 PRO-C)" */
/* permanent / temporary; how = "cIPL", "Infinity 2.0.5", "Fast Recovery / Live loader" */
int device_permanence(const DeviceInfo *d, char *how, int len);
/* writes the JSON report; returns bytes or -1 */
int device_json(const DeviceInfo *d, char *out, int len);

/* staged.json (written by the PC app next to the launcher): installers it put on the card */
#define MAX_STAGED 4
typedef struct {
	char action[16];     /* "persist" (make CFW permanent) or "update" (update the CFW) */
	char tool[32];       /* "Infinity", "ARK-4 cIPL", "ARK-4" */
	char version[24];
	char eboot[160];     /* ms0:/PSP/GAME/UPDATE/EBOOT.PBP */
	char xmb_title[48];  /* what the icon in Game › Memory Stick is called (fallback for the user) */
	int min_battery;     /* percent, default 75 */
} StagedItem;
typedef struct { StagedItem items[MAX_STAGED]; int count; } Staged;
int staged_parse(Staged *st, const char *text, int len);   /* 0 ok, <0 bad */
const StagedItem *staged_find(const Staged *st, const char *action);

/* PSP side (device_psp.c) */
void device_collect(DeviceInfo *d, const char *writer, long heap_kb);
int device_write(const DeviceInfo *d, const char *path);

#endif
