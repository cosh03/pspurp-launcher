/* Device report: what PSP this is, which firmware and custom firmware it runs, memory, battery.
 * Written to device.json next to the launcher on every start, read by the PC app. MIT.
 *
 * device_info.c  platform-neutral: model names, CFW naming, permanence, JSON writer, staged.json
 * device_psp.c   gathers the values on the PSP (user-mode calls and the CFW's own user APIs, each
 *                only when its import was really linked) */
#ifndef PSPURP_DEVICE_H
#define PSPURP_DEVICE_H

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
	int inf_installed;       /* flash0:/kd/infinityctrl.prx exists (Infinity is installed, booted or not) */
	int inf_config;          /* 1 = flash1:/config.inf was read */
	char inf_compat[8];      /* CFW Infinity boots ("inf_boot_compat_path"): "pro", "me", "" none/unknown */
	int emulator;            /* running in PPSSPP (best guess) */
	long user_free_kb;       /* sceKernelTotalFreeMemSize at the time of the report */
	long user_max_kb;        /* sceKernelMaxFreeMemSize */
	long heap_kb;            /* our own malloc heap (PSP_HEAP_SIZE_KB) */
	int battery_present, battery_percent, battery_charging, ac_power;
	double ms_free_mb, ms_total_mb;
	char time_iso[32];       /* local time "2026-11-29T14:05:00" */
	unsigned long unix_time;
	char writer[48];         /* "PSPURP Launcher 1.1" */
} DeviceInfo;

/* Infinity's flash1:/config.inf (libconfig: header + named entries, plain strings): the CFW picked in its
 * Configuration page is entry "inf_boot_compat_path" = flash0:/kd/procompat.bin or mecompat.bin */
void device_parse_inf_config(DeviceInfo *d, const char *buf, int len);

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
/* 1 when the item is an updater-type EBOOT (PSP/GAME/UPDATE/EBOOT.PBP, e.g. Infinity): the firmware only
 * starts it with the memory-stick updater apitype, never as a game (XMB error 80020148). The same path
 * rule as ARK's menu (arkMenu Eboot::getEbootType). Other staged installers (CustomIPL) are homebrew. */
int staged_is_updater(const StagedItem *it);

/* memory-stick updater apitype (PSP_INIT_APITYPE_MS1 in ARK-4 pspinit.h = sceKernelLoadExecVSHMs1;
 * arkMenu's UPDATER_RUNLEVEL), started with key "updater" */
#define APITYPE_MS_UPDATER 0x140

/* PSP side (device_psp.c) */
void device_collect(DeviceInfo *d, const char *writer, long heap_kb);
int device_write(const DeviceInfo *d, const char *path);
/* re-reads only battery percent / charging / AC (cheap; polled while the installer screens are open) */
void device_poll_power(DeviceInfo *d);
/* charger plugged in: AC online OR charging (IsPowerOnline lags on some models) */
#define DEVICE_CHARGER(d) ((d)->ac_power || (d)->battery_charging)
/* sctrlKernelLoadExecVSHWithApitype(apitype, file, {argp = file, key}) through SystemCtrlForUser
 * (PRO and ARK export it, NID 0x2D10FB28). Returns 1 and the call's result in *result when the export
 * is linked (only returns at all on failure), 0 when it is missing (nothing was called). */
int device_can_load_exec_apitype(void);
int device_load_exec_apitype(int apitype, const char *file, const char *key, int *result);
/* the same with the caller's argv block (args bytes at argp, NUL-separated) */
int device_load_exec_apitype_args(int apitype, const char *file, const char *key, int args, void *argp, int *result);
/* homebrew game apitypes (ARK-4 pspinit.h): PSP_INIT_APITYPE_MS2 (Memory Stick) and PSP_INIT_APITYPE_EF2 (the PSP
 * Go's internal storage, ef0:). An ef0: EBOOT started with the Memory Stick apitype fails after the reboot with
 * XMB error 80010002 (file not found). */
#define APITYPE_MS_GAME 0x141
#define APITYPE_EF_GAME 0x152

/* load + start a flash0 kernel module from user mode (KUBridge, then plain); 0 or an error code */
int device_load_start_module(const char *path);

#endif
