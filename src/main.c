/* PSPURP launcher: the PSP home screen with game covers (see DESIGN.md section 4). MIT.
 * Starts every system's games through their players (launch protocol in DESIGN.md section 2) and
 * is started again by them when the game quits. */
#include <pspkernel.h>
#include <pspctrl.h>
#include <psppower.h>
#include <psprtc.h>
#include <pspusb.h>
#include <pspsdk.h>
#include <pspiofilemgr.h>
#include <pspmodulemgr.h>
#include <psputility.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <math.h>
#include <stdarg.h>
#include "gfx.h"
#include "font_data.h"
#include "library.h"
#include "covers.h"
#include "launch.h"
#include "device.h"
#include "usb.h"
#include "devlink.h"
#include "wifilink.h"
#include "pspurp_awake.h"
#include "usb_watch.h"
#include "pspurp_remote.h"
#include "theme.h"
#include "sfx.h"
#include "syncsum.h"
#include "pspurp_controls.h"
#define RUN_PATH rootp("ms0:/PSP/PSPURP/run.txt")
#define LINK_MARK rootp("ms0:/PSP/PSPURP/link.txt")
#include "pspurp_ctl_edit.h"
#include "pspurp_journal.h"
#include "pspurp_home.h"
#include "xfer_status.h"
#include "logo_data.h"
#include "cardio.h"
#define CARD_WARN_FREE_MB 4   /* less free than this at boot: the repair message */

PSP_MODULE_INFO("PSPURPLauncher", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(-2048);
PSP_HEAP_THRESHOLD_SIZE_KB(3072);   /* this PSPSDK ignores a negative heap size: the heap is the largest free block minus
                                     * this threshold (default 512 KB). 3 MB stay outside it, as in the players: thread
                                     * stacks, audio, the user-mode PC link PRX */

#ifndef PSPURP_VERSION
#define PSPURP_VERSION "1.1"
#endif

/* ---------------------------------------------------------------- colours (pixel theme: theme.h,
 * generated from ../pspurp-theme/theme.json, shared with the HOME menu and the PC app) */
#define C_TEXT HEX(TH_TEXT, 255)
#define C_TEXT2 HEX(TH_TEXT2, 255)
#define C_MUTED HEX(TH_DIM, 255)
#define C_PANEL HEX(TH_BG, 248)
#define C_EDGE HEX(TH_EDGE, 255)
#define C_ACCENT HEX(TH_ACCENT, 255)
#define C_SHADOW HEX(TH_SHADOW, 255)
#define BG_TOP TH_BG
#define BG_BOTTOM TH_BG

typedef struct { const char *raw, *shortname, *longname; unsigned rgb; } SysInfo;
static const SysInfo SYSINFO[] = {
	{"rpgmaker", "RPG Maker", "RPG Maker 2000/2003", 0x4F8EF7},
	{"gba", "GBA", "Game Boy Advance", 0x8E6CF7},
	{"gb", "GB", "Game Boy", 0x6DBE45},
	{"gbc", "GBC", "Game Boy Color", 0x2BB3C0},
	{"nes", "NES", "NES", 0xE4473F},
	{"pico8", "PICO-8", "PICO-8", 0xFFA300},
	{"bitsy", "Bitsy", "Bitsy", 0xF2C94C},
	{"love", "L\xC3\x96VE", "L\xC3\x96VE", 0xE8558F},
	{"tic80", "TIC-80", "TIC-80", 0x41A6F6},
	{"ags", "AGS", "Adventure Game Studio", 0x3DBE8B},
	{"renpy", "Ren'Py", "Ren'Py", 0xD06A6A},
	{"godot", "Godot", "Godot Engine", 0x478CBF},
	{"gamemaker", "GameMaker", "GameMaker", 0xB7D433},
};
static const SysInfo *sysinfo(const char *raw) {
	for (unsigned i = 0; i < sizeof SYSINFO / sizeof *SYSINFO; i++)
		if (!strcmp(raw, SYSINFO[i].raw)) return &SYSINFO[i];
	return NULL;
}
static unsigned game_rgb(const Game *g) { const SysInfo *s = sysinfo(g->system); return s ? s->rgb : 0x6B7280; }
static const char *game_short(const Game *g) { const SysInfo *s = sysinfo(g->system); return s ? s->shortname : g->system; }
static const char *game_long(const Game *g) { const SysInfo *s = sysinfo(g->system); return s ? s->longname : g->system; }

/* filters: All, then SYS_* order */
static const int FILTERS[] = {-1, SYS_RPGMAKER, SYS_GBA, SYS_GBGBC, SYS_NES, SYS_PICO8, SYS_TIC80, SYS_BITSY, SYS_LOVE, SYS_AGS, SYS_RENPY, SYS_GODOT, SYS_GAMEMAKER};
#define NFILTERS (int)(sizeof FILTERS / sizeof FILTERS[0])
static const char *filter_label(int f) { return f < 0 ? "All" : system_label(f); }
static unsigned filter_rgb(int f) {
	static const unsigned c[] = {0x4F8EF7, 0x8E6CF7, 0x6DBE45, 0xE4473F, 0xFFA300, 0xF2C94C, 0xE8558F, 0x41A6F6, 0x3DBE8B, 0xD06A6A, 0x478CBF, 0xB7D433, 0x6B7280};
	return f < 0 || f >= SYS_COUNT ? TH_ACCENT : c[f];
}

static uint32_t with_alpha(unsigned rgb, float a) {
	if (a < 0) a = 0;
	if (a > 1) a = 1;
	return HEX(rgb, (int)(a * 255 + 0.5f));
}
static uint32_t col_alpha(uint32_t c, float a) {
	if (a < 0) a = 0;
	if (a > 1) a = 1;
	return (c & 0x00FFFFFF) | ((uint32_t)((c >> 24) * a + 0.5f) << 24);
}
static unsigned mix_rgb(unsigned a, unsigned b, float t) {
	int r = ((a >> 16) & 255) + (int)((((int)((b >> 16) & 255)) - (int)((a >> 16) & 255)) * t);
	int g = ((a >> 8) & 255) + (int)((((int)((b >> 8) & 255)) - (int)((a >> 8) & 255)) * t);
	int bl = (a & 255) + (int)((((int)(b & 255)) - (int)(a & 255)) * t);
	return (unsigned)(r << 16 | g << 8 | bl);
}
static float clamp01(float t) { return t < 0 ? 0 : t > 1 ? 1 : t; }
static float ease_out(float t) { t = clamp01(t); float u = 1 - t; return 1 - u * u * u; }

/* ---------------------------------------------------------------- app state */
static volatile int exit_requested;
static char own_dir[300], own_eboot[300], lib_dir[300], state_path[300];
static Library lib;
static int lib_status = LIB_MISSING;
static State st;
static int *view, nview;          /* indices into lib.games for the current filter + sort */
static int sel;                   /* index into view */
static float pos, pos_from;       /* animated selection */
static unsigned pos_t0, pos_dur = 180;
static unsigned now_ms;

static int text_game = -1, text_prev = -1;  /* title/info crossfade */
static unsigned text_t0;
static unsigned glow_from = TH_EDGE, glow_to = TH_EDGE, glow_t0;

/* filter slide */
static int *old_view, old_nview, filt_dir;
static float old_pos;
static int old_filter;
static unsigned filt_t0;
static int filt_anim;

enum { P_NONE, P_DETAILS, P_SETTINGS, P_ERROR, P_SYSTEM, P_CONFIRM, P_HOWTO, P_SYNC };
/* Settings: one scrolling list in 3 groups (Look · PC link · Advanced), rows in screen order */
#define SETTINGS_ROWS 12
enum { SR_BADGES, SR_LOGO, SR_SOUNDS,                 /* LOOK */
       SR_USB, SR_USB_AUTO, SR_WIFI, SR_CLOCK,        /* PC LINK */
       SR_P8BTN, SR_DEV, SR_DEBUG, SR_RELOAD, SR_SYSTEM };   /* ADVANCED */
#define SETTINGS_GROUPS 3
static const struct { const char *label; int first; } SET_GROUP[SETTINGS_GROUPS] = {
	{"LOOK", SR_BADGES}, {"PC LINK", SR_USB}, {"ADVANCED", SR_P8BTN}};
#define C_OK HEX(TH_OK, 255)
#define C_WARN HEX(TH_ERROR, 255)

/* device report (device.json) and the installers the PC app staged (staged.json) */
static DeviceInfo dev;
static Staged staged;
static const StagedItem *sys_actions[2];
static int nsys_actions;
static const StagedItem *confirm_item;
static char howto_why[96];   /* P_HOWTO: why the launcher did not start the installer itself */
static int panel, panel_closing, panel_row;
static unsigned panel_t0;
static unsigned power_t0;   /* last device_poll_power */
static char err_title[160], err_what[80], err_path[300];
static int dev_on;   /* developer mode as set (dev.txt); see dev_start for the cable rules */
static SyncSummary sync_sum;   /* P_SYNC: the last sync's report */
static int sync_scroll, sync_touched;   /* sync_scroll: first shown row of sync_rows */
/* the summary's list as screen rows: a problem or note too long for one row wraps to a second one (cut there) */
#define SYNC_WIDE_W 346
static struct { short li, off, len; } sync_rows[2 * SYNCSUM_LINES];   /* len -1: to the end, cut to fit */
static int sync_nrows;
static void sync_layout(void) {
	sync_nrows = 0;
	for (int i = 0; i < sync_sum.nlines; i++) {
		const char *s = sync_sum.line[i].text;
		int k = sync_sum.line[i].kind;
		int r = sync_nrows++;
		sync_rows[r].li = i, sync_rows[r].off = 0, sync_rows[r].len = -1;
		if (k != SL_PROBLEM && k != SL_NOTE) continue;
		int b = text_break(FACE_S, s, SYNC_WIDE_W), e = b;
		while (s[e] == ' ') e++;
		if (!s[e]) continue;
		while (b > 0 && s[b - 1] == ' ') b--;
		sync_rows[r].len = (short)b;
		r = sync_nrows++;
		sync_rows[r].li = i, sync_rows[r].off = (short)e, sync_rows[r].len = -1;
	}
}
static unsigned badge_t0;   /* badges toggled: fade */
static float badge_vis;     /* 0..1, follows st.badges */
static unsigned grid_t0;    /* layout switch (Square) */
static int grid_from = -1;  /* layout before the switch (-1: none running) */
static float gcam, gcam_from, gcam_to = -1;   /* grid: camera column, animated */
static unsigned gcam_t0;

static int starting;
static unsigned start_t0;
static unsigned boot_t0;

static int save_checked_for = -1;   /* game index whose saves_hint was checked */
static unsigned settle_t0;

static char ms_free[80];

/* launcher.log next to the EBOOT: one line per boot / launch / return / error / exit, plus the sleep / wake trace.
 * Every line goes into a RAM ring (log_ring, 16 KB). Two small threads drain it, so the main thread never blocks
 * on a file or on USB:
 *  - "pspurp log" appends the new lines to launcher.log in one open + write + close once the oldest is 1 s old
 *    (log_flush does the same at once, for launches, errors and exits). Never while the PC owns the Memory Stick
 *    (usb_mode / log_block) nor from a suspend until 1 s after the wake has completed (pw_asleep / pw_woke_t):
 *    the lines wait in the ring. If the main thread hangs, this thread still writes what came before.
 *  - "pspurp tty" (developer mode) prints them to PSPLink's console (pspsh) while the USB link has been up
 *    1.5 s and no sleep is under way. A tty write that blocks on a dead link stalls only that thread.
 * The same thread pair watches the main loop (main_beat / main_at) and logs where it stalls.
 * At boot a log over 64 KB becomes launcher.old.log (one older generation kept, nothing lost at once). */
static char log_path[300];
static int usb_mode;
static volatile int log_block;   /* 1 from just before the stick goes to the PC until it is back */
static volatile int pw_hold;     /* sleep: no ms0: / host0: work in the main loop until the wake has settled */
static volatile int pw_asleep;   /* from the suspend / power switch callback until resume complete */
static volatile unsigned pw_woke_t;   /* ms of the last resume complete (0: none pending) */
#define LOG_RING 16384
static char log_ring[LOG_RING];
static volatile unsigned log_head, log_file_pos, log_tty_pos;   /* byte counters (mod LOG_RING) */
static volatile unsigned log_lost;
static volatile unsigned log_oldest_t;   /* ms when the oldest line not yet in the file came */
static SceUID log_mtx = -1, log_wr = -1;
static unsigned ms_now(void);
static void log_lock(void) { if (log_mtx >= 0) sceKernelWaitSema(log_mtx, 1, NULL); }
static void log_unlock(void) { if (log_mtx >= 0) sceKernelSignalSema(log_mtx, 1); }
static int log_file_ok(int force) {
	if (usb_mode || log_block || !log_path[0]) return 0;
	if (force) return 1;
	if (pw_asleep) return 0;
	return !pw_woke_t || (int)(ms_now() - pw_woke_t) >= 1000;
}
/* One writer at a time, and only through log_wr: the PSP's FAT driver is not safe for two handles on one file
 * (HW 2026-12-04, fattest: 3 threads open/APPEND/close on one file lost 23% of the lines and
 * leaked clusters; with a rename between them it left ghost directory entries, cross-linked the directory and
 * freed another file's cluster). The log thread, the main thread and the power callback all flush here; the
 * rotation (boot, and LOG_MAX during a session) renames under the same lock. A flush that can't get the lock
 * in time writes nothing: the lines stay in the ring for the next one. */
#define LOG_MAX (256 * 1024)
static long log_fsize = -1;   /* launcher.log's size as we wrote it (-1: not looked up yet); under log_wr */
static void log_rotate_locked(long limit) {
	SceIoStat s;
	char old[320];
	if (sceIoGetstat(log_path, &s) < 0) { log_fsize = 0; return; }
	log_fsize = (long)s.st_size;
	if (log_fsize <= limit) return;
	snprintf(old, sizeof old, "%s/launcher.old.log", own_dir);
	sceIoRemove(old);
	if (sceIoRename(log_path, old) < 0) sceIoRemove(log_path);
	log_fsize = 0;
}
/* append what launcher.log lacks; wait_ms: how long to wait for another writer (the log thread).
 * force: also during a sleep (the power callback's own "suspending" / "resumed" lines, written at once) */
static void log_flush_force(unsigned wait_ms, int force) {
	static char out[LOG_RING];
	if (log_file_pos == log_head || !log_file_ok(force)) return;
	if (log_wr >= 0) { SceUInt to = wait_ms * 1000; if (sceKernelWaitSema(log_wr, 1, &to) < 0) return; }
	/* the card lock for the whole append (open .. close), so the HOME menu never comes between its calls and no
	 * call of it is refused half-way; not free in time (the menu is open): the lines wait in the ring */
	if (!cardio_lock(force ? 0 : (int)wait_ms)) { if (log_wr >= 0) sceKernelSignalSema(log_wr, 1); return; }
	log_lock();
	unsigned from = log_file_pos, to = log_head, n = to - from, lost = log_lost;
	for (unsigned i = 0; i < n; i++) out[i] = log_ring[(from + i) % LOG_RING];
	log_lost = 0;
	log_unlock();
	if (n) {
		/* the size cap: a session that runs for days never grows the log without bound (not from the power
		 * callback: no rename in a suspend; its two lines can go over by a little) */
		if (log_fsize < 0 || (!force && log_fsize + (long)n > LOG_MAX)) log_rotate_locked(force ? 0x7FFFFFFF : LOG_MAX - (long)n);
		SceUID fd = sceIoOpen(log_path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_APPEND, 0777);
		if (fd >= 0) {
			if (lost) {
				char m[64];
				int k = snprintf(m, sizeof m, "(%u log bytes dropped: ring full)\n", lost);
				if (sceIoWrite(fd, m, k) > 0) log_fsize += k;
			}
			int w = sceIoWrite(fd, out, n);
			if (w > 0) log_fsize += w;
			sceIoClose(fd);
			if (w == (int)n) log_file_pos = to;   /* refused / short: kept for the next flush */
		} else { log_lock(); log_lost += lost; log_unlock(); }   /* kept: the next flush tries again */
	}
	cardio_unlock();
	if (log_wr >= 0) sceKernelSignalSema(log_wr, 1);
}
static void log_flush_wait(unsigned wait_ms) { log_flush_force(wait_ms, 0); }
static void log_flush(void) { log_flush_wait(500); }
static void log_put(const char *line, int n) {
	log_lock();
	if (log_head - log_file_pos + n > LOG_RING) {   /* full: the oldest unwritten lines go */
		unsigned drop = log_head - log_file_pos + n - LOG_RING;
		log_file_pos += drop;
		log_lost += drop;
	}
	if (log_file_pos == log_head) log_oldest_t = ms_now();
	for (int i = 0; i < n; i++) log_ring[(log_head + i) % LOG_RING] = line[i];
	log_head += n;
	if (log_head - log_tty_pos > LOG_RING) log_tty_pos = log_head - LOG_RING;
	log_unlock();
}
static void logf_(const char *fmt, ...) {
	char line[512];
	ScePspDateTime t;
	int n = 0;
	if (sceRtcGetCurrentClockLocalTime(&t) >= 0)
		n = snprintf(line, sizeof line, "%04d-%02d-%02d %02d:%02d:%02d ", t.year, t.month, t.day, t.hour, t.minute, t.second);
	va_list ap;
	va_start(ap, fmt);
	int m = vsnprintf(line + n, sizeof line - n - 1, fmt, ap);
	va_end(ap);
	n += m < 0 ? 0 : m >= (int)sizeof line - n - 1 ? (int)sizeof line - n - 2 : m;
	line[n++] = '\n';
	line[n] = 0;
	log_put(line, n);
}
static void log_rotate(void) {   /* boot: over 64 KB -> launcher.old.log */
	if (log_wr >= 0) { SceUInt to = 1000000; if (sceKernelWaitSema(log_wr, 1, &to) < 0) return; }
	log_rotate_locked(64 * 1024);
	if (log_wr >= 0) sceKernelSignalSema(log_wr, 1);
}

/* Detailed logs: the shared flag file ms0:/PSP/PSPURP/debug.txt (players read it too). The user's choice is
 * st.debug; developer mode forces the file on. Written as a temp file + rename, never during USB mode. */
#define DEBUG_DIR rootp("ms0:/PSP/PSPURP")
#define DEBUG_FLAG rootp("ms0:/PSP/PSPURP/debug.txt")
static int dbg_user, dbg_file;
static void dbg_sync(int dev) {
	int want = dbg_user || dev;
	if (want == dbg_file) return;
	if (want) {
		sceIoMkdir(DEBUG_DIR, 0777);
		FILE *f = fopen(rootp("ms0:/PSP/PSPURP/debug.tmp"), "w");
		if (f) {
			fputs("# PSPURP detailed logs: the launcher and the players log more while this file exists.\n", f);
			fclose(f);
			sceIoRemove(DEBUG_FLAG);
			if (sceIoRename(rootp("ms0:/PSP/PSPURP/debug.tmp"), DEBUG_FLAG) >= 0) dbg_file = 1;
		}
	} else if (sceIoRemove(DEBUG_FLAG) >= 0 || !path_exists(DEBUG_FLAG)) dbg_file = 0;
}
/* Player settings for the players (they read it at start): ms0:/PSP/PSPURP/players.txt, key=value lines,
 * written as a temp file + rename. pico8_buttons=match (Cross = PICO-8 X) | primary (Cross = PICO-8 O). */
static void players_txt_write(void) {
	sceIoMkdir(DEBUG_DIR, 0777);
	FILE *f = fopen(rootp("ms0:/PSP/PSPURP/players.tmp"), "w");
	if (!f) return;
	fprintf(f, "# PSPURP player settings (written by the launcher)\npico8_buttons=%s\n", st.p8_primary ? "primary" : "match");
	fclose(f);
	sceIoRemove(rootp("ms0:/PSP/PSPURP/players.txt"));
	sceIoRename(rootp("ms0:/PSP/PSPURP/players.tmp"), rootp("ms0:/PSP/PSPURP/players.txt"));
}
#define dbg_(...) do { if (dbg_file) logf_(__VA_ARGS__); } while (0)

static unsigned ms_now(void) { return (unsigned)(sceKernelGetSystemTimeWide() / 1000); }
/* card space for the screen: MB below 1 GB ("39 MB", was "0.0 GB" = read as nothing left), else "3.7 GB" */
static const char *card_mb_text(char *b, int n, double mb) {
	if (mb < 1024) snprintf(b, n, "%.0f MB", mb < 0 ? 0 : mb);
	else snprintf(b, n, "%.1f GB", mb / 1024);
	return b;
}

/* ---------------------------------------------------------------- HOME */
/* HOME -> "Quit game? Yes" always leaves to the XMB, like any PSP game: the players do the same (they write
 * lastrun.log and call sceKernelExitGame, they never chain-load us on HOME), so every exit request is honoured. */
static void pw_cb_release(void);
static int exit_callback(int a, int b, void *c) {
	exit_requested = 1;
	/* evidence, written at once (forced, like the power callback's lines): HW quits via the system HOME dialog with
	 * the WiFi link on left no exit line at all (2026-12-10 21:55: black screen, then powered off) */
	logf_("exit: callback (wifi link %s)", wifilink_loaded() ? "running" : "off");
	log_flush_force(150, 1);
	/* pspurp_wnet must be stopped before the exit: a WiFi link left running at the exit powered the Slim off
	 * (2026-12-10 18:15 and 21:55). First thing, not after the main loop's turn: the system may not wait for it.
	 * wifilink_stop is single-flight (the main loop's call waits for this one). */
	if (wifilink_loaded()) {
		wifilink_stop();
		logf_("exit: callback stopped the wifi link%s", wifilink_loaded() ? " (still busy)" : "");
		log_flush_force(150, 1);
	}
	for (int i = 0; i < 30; i++) sceKernelDelayThread(100000); /* the main loop exits first normally */
	pw_cb_release();
	cardio_lock(5000);   /* never quit in the middle of a card write; kept: nothing else starts one now */
	sceKernelExitGame();
	return 0;
}
/* ---------------------------------------------------------------- sleep / wake
 * power_cb runs on the "pspurp callbacks" thread (asleep in sceKernelSleepThreadCB). It records the flags and
 * sets state; no host0: or tty I/O. Its only Memory Stick I/O: one synchronous launcher.log append (open + write
 * + close) with "power: suspending" when a sleep starts and "power: resumed" at resume complete, so a PSP that
 * dies in the sleep tells whether it went down in the suspend, the system resume or our wake code (the other
 * lines wait in the ring as before). Not while the PC owns the stick. From the power switch / suspend until the wake
 * has settled (pw_hold): no cover or saves lookups, no input, the remote-input poller paused; launcher.log and
 * the PSPLink console wait in the ring (see logf_).
 * Developer mode, PSPLink's USB link: it must be down before the suspend (a live usbhostfs session can block
 * the resume). The launcher never holds scePowerLock across idle time (a held lock kept the suspend from ever
 * starting, and the firmware then powered the PSP off); only USB storage mode locks, while the stick is the PC's.
 * The power callback itself takes the link down: it hands the USB stop to the "pspurp usbdown" thread and waits
 * at most 100 ms for it, so the callback always returns at once. The launcher is the only owner of the link here
 * (the menu plugin is loaded in the launcher too, but leaves the link alone there and keeps its console quiet
 * until 3 s after a wake): back 1.2 s after RESUME_COMPLETE, remote polling 1.5 s after that.
 * The trace thread also tells a sleep from the clocks (RTC jumped, system timer did not) in case no callback
 * came at all, and logs where the main loop stalls. */
static volatile int pw_flags, pw_suspending;
static volatile unsigned pw_resume_t, pw_switch_t, pw_cb_resume_t;
static int pw_cb_code = -1, pw_cb_uid = -1;
/* the USB stop on suspend: the callback signals usbdn_req and waits up to 100 ms on usbdn_done */
static SceUID usbdn_req = -1, usbdn_done = -1;
static volatile int pw_usb_res, pw_usb_ms, pw_usb_new;   /* 1 stopped, 0 nothing to stop, -1 timed out */
static int usbdown_thread(SceSize args, void *argp) {
	for (;;) {
		if (sceKernelWaitSema(usbdn_req, 1, NULL) < 0) return 0;
		usb_dev_sleep();
		usb_watch_sleep();   /* auto connect's cable watch: the bus driver */
		sceKernelSignalSema(usbdn_done, 1);
	}
	return 0;
}
static void pw_usb_stop(void) {
	unsigned t0 = ms_now();
	if (usbdn_req < 0 || usbdn_done < 0) { pw_usb_res = usb_dev_sleep(); usb_watch_sleep(); }
	else {
		while (sceKernelPollSema(usbdn_done, 1) >= 0) {}   /* a late done from an earlier timed-out stop */
		sceKernelSignalSema(usbdn_req, 1);
		SceUInt to = 100000;
		pw_usb_res = sceKernelWaitSema(usbdn_done, 1, &to) >= 0 ? 1 : -1;
	}
	pw_usb_ms = ms_now() - t0;
	pw_usb_new = 1;
}
#define PW_EV 16
static volatile unsigned pw_ev_flags[PW_EV], pw_ev_t[PW_EV], pw_ev_n;
static volatile unsigned main_beat;
static volatile int devpower_seen;   /* ms0:/PSP/PSPURP/devpower.txt (the menu plugin's mark, see pspurp-menu) */
static const char *volatile main_at = "start";
static volatile int clock_jump_s;   /* the trace thread saw the clock set (not a sleep): journalled by the main loop */

static int power_cb(int unknown, int flags, void *arg) {
	unsigned i = pw_ev_n;
	pw_ev_flags[i % PW_EV] = (unsigned)flags;
	pw_ev_t[i % PW_EV] = ms_now();
	pw_ev_n = i + 1;
	pw_flags = flags;
	if (flags & (PSP_POWER_CB_SUSPENDING | PSP_POWER_CB_STANDBY | PSP_POWER_CB_POWER_SWITCH)) {
		if (flags & (PSP_POWER_CB_SUSPENDING | PSP_POWER_CB_STANDBY)) pw_suspending = 1;
		if (!pw_asleep) {
			pw_asleep = 1;
			pw_hold = 1;
			pw_woke_t = 0;
			pw_switch_t = ms_now() | 1;
			pspurp_remote_pause(1);
			if (devlink_launcher_owns_sleep() || (usb_watching() && !devlink_loaded())) pw_usb_stop();   /* pspurp-link: its own power callback */   /* host0: polling paused above, log writes wait on pw_asleep */
			/* developer mode ran in this power cycle: the menu plugin turns the switch into a power-off (standby) */
			if (devpower_seen) logf_("power: devpower: PSPLink ran in this power cycle: the menu plugin powers the PSP off (standby) instead of sleeping");
			/* written now, before returning (the ring and the log thread wait until after the wake) */
			logf_("power: suspending (flags %08X, main loop at %s, usb %03X)", (unsigned)flags, main_at, sceUsbGetState());
			log_flush_force(150, 1);
		}
	}
	if (flags & PSP_POWER_CB_RESUME_COMPLETE) {
		pw_suspending = 0;
		pw_asleep = 0;
		pw_woke_t = pw_resume_t = pw_cb_resume_t = ms_now() | 1;
		logf_("power: resumed (flags %08X)", (unsigned)flags);
		log_flush_force(150, 1);
	}
	return 0;
}
static int pw_slot = -1;   /* the power callback's slot: released before every LoadExec / exit */
static void pw_cb_register(void) {
	if (pw_cb_uid < 0 || pw_slot >= 0) return;
	int r = scePowerRegisterCallback(-1, pw_cb_uid);
	pw_slot = r;   /* slot -1: the slot it took */
	for (int slot = 15; r < 0 && slot >= 0; slot--) { r = scePowerRegisterCallback(slot, pw_cb_uid); pw_slot = slot; }
	if (r < 0) pw_slot = -1;
	pw_cb_code = r;
}
static void pw_cb_release(void) {
	if (pw_slot >= 0) scePowerUnregisterCallback(pw_slot);
	pw_slot = -1;
}
/* every chain-load goes through here: no callback of ours stays registered across the LoadExec */
static int launch_exec(const char *dir, const char *eboot, const char *const *argv, int argc, char *err, int errlen) {
	pw_cb_release();
	wifilink_stop();   /* a clean goodbye to the PC (LoadExec would cut it; the link's watchdog then detaches) */
	if (wifilink_loaded()) { logf_("wifi: %s; LoadExec anyway", wifilink_error()); log_flush_force(150, 1); }
	int r = launch_eboot(dir, eboot, argv, argc, err, errlen);
	pw_cb_register();   /* still here: the launch failed */
	return r;
}

/* ---- home: the launcher's own folder (pspurp_home.h; DESIGN.md "Install folder") ----
 * own_eboot / own_dir come from argv[0]: PSPURP may sit in an XMB category folder (PSP/GAME/CAT_<name>/PSPURP).
 * At boot the launcher notes its folder in <dev>:/PSP/PSPURP/home.txt (written only when it differs). The PC app
 * may move the folder while the launcher runs (USB storage, over the link) and rewrites home.txt: a self-restart
 * whose EBOOT is gone follows home.txt (self_follow / self_exec). */
static void own_set(const char *eboot) {
	log_lock();   /* the log writer thread reads log_path */
	snprintf(own_eboot, sizeof own_eboot, "%s", eboot);
	snprintf(own_dir, sizeof own_dir, "%s", own_eboot);
	char *s = strrchr(own_dir, '/');
	if (s) *s = 0;
	snprintf(state_path, sizeof state_path, "%s/state.txt", own_dir);
	snprintf(log_path, sizeof log_path, "%s/launcher.log", own_dir);
	snprintf(lib_dir, sizeof lib_dir, "%s/library", own_dir);
	launch_root_set(own_dir);   /* ms0:, or ef0: on a PSP Go's internal storage: PSP/PSPURP and the link live there */
	pj_set_root(launch_root());
	log_unlock();
}
/* own_eboot gone (the PC renamed / moved the folder): take <home.txt>/EBOOT.PBP if that exists. 1 = moved. */
static int self_follow(void) {
	if (path_exists(own_eboot)) return 0;
	char home[PSPURP_HOME_MAX], eb[PSPURP_HOME_MAX + 16];
	int from_file = pspurp_home_get(own_dir, home, sizeof home);
	snprintf(eb, sizeof eb, "%s/EBOOT.PBP", home);
	if (!strcasecmp(eb, own_eboot) || !path_exists(eb)) {
		logf_("self: %s is gone, home %s%s has no EBOOT either", own_eboot, home, from_file ? "" : " (default)");
		return 0;
	}
	logf_("self: %s is gone, following home%s to %s", own_eboot, from_file ? ".txt" : " (default)", eb);
	own_set(eb);
	return 1;
}
/* every restart of the launcher itself: argv = {own_eboot, tag}; follows a moved folder (also when the LoadExec
 * of the old path is refused). card_ok: the log may be written (then the lines go to the folder it restarts from);
 * 0 right after USB storage (no card write before the restart) */
static int self_exec(const char *tag, char *err, int errlen, int card_ok) {
	if (self_follow() && card_ok) log_flush();
	const char *av[2] = {own_eboot, tag};
	int r = launch_exec(own_dir, own_eboot, av, 2, err, errlen);
	if (self_follow()) {
		av[0] = own_eboot;
		r = launch_exec(own_dir, own_eboot, av, 2, err, errlen);
	}
	return r;
}
/* boot: <dev>:/PSP/PSPURP/home.txt = own_dir, rewritten only when it differs (card wear); only for a folder
 * under <dev>:/PSP/GAME/ (not host0: / umd test runs) */
static void home_note(void) {
	char dev[8], want[PSPURP_HOME_MAX + 2], cur[PSPURP_HOME_MAX + 8], p[64], tmp[72];
	pspurp_home_dev(own_dir, dev);
	int n = strlen(own_dir);
	if (strncasecmp(own_dir, dev, strlen(dev)) || !pspurp_home_valid(dev, own_dir, n)) { logf_("home: %s not under %s/PSP/GAME, home.txt left alone", own_dir, dev); return; }
	snprintf(want, sizeof want, "%s\n", own_dir);
	snprintf(p, sizeof p, "%s/PSP/PSPURP/home.txt", dev);
	SceUID fd = sceIoOpen(p, PSP_O_RDONLY, 0);
	int k = fd >= 0 ? sceIoRead(fd, cur, sizeof cur - 1) : -1;
	if (fd >= 0) sceIoClose(fd);
	if (k == (int)strlen(want) && !memcmp(cur, want, k)) return;
	snprintf(tmp, sizeof tmp, "%s.new", p);
	snprintf(cur, sizeof cur, "%s/PSP/PSPURP", dev);
	sceIoMkdir(cur, 0777);
	fd = sceIoOpen(tmp, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
	int w = fd >= 0 ? sceIoWrite(fd, want, strlen(want)) : fd;
	if (fd >= 0 && sceIoClose(fd) < 0) w = -1;
	if (w != (int)strlen(want)) { sceIoRemove(tmp); logf_("home: writing %s failed (%08X)", tmp, (unsigned)w); return; }
	sceIoRemove(p);
	int r = sceIoRename(tmp, p);
	logf_("home: %s = %s (%s)", p, own_dir, r >= 0 ? "written" : "rename failed");
	if (r < 0) sceIoRemove(tmp);
}
static int callback_thread(SceSize args, void *argp) {
	cardio_set_try_thread(sceKernelGetThreadId());   /* power callback writes: only when the card lock is free at once */
	int cbid = sceKernelCreateCallback("pspurp exit", exit_callback, NULL);
	sceKernelRegisterExitCallback(cbid);
	pw_cb_uid = sceKernelCreateCallback("pspurp power", power_cb, NULL);
	/* slot -1 ("any free") returned 0x80000004 in a game on 6.60 PRO (menu plugin): then slots 15..0 */
	pw_cb_register();
	sceKernelSleepThreadCB();
	return 0;
}

/* the console (pspsh) copy of the log: developer mode, link up 1.5 s, no sleep under way */
static int tty_thread(SceSize args, void *argp) {
	static char out[LOG_RING + LOG_RING / 4];
	unsigned up_t = 0;
	for (;;) {
		sceKernelDelayThread(100000);
		int up = devlink_loaded() && devlink_dev_mode() && !usb_mode && !log_block && !pw_asleep && !usb_dev_down() &&
		         (sceUsbGetState() & (USB_ST_ACTIVATED | USB_ST_HOST)) == (USB_ST_ACTIVATED | USB_ST_HOST);
		if (!up) { up_t = 0; continue; }
		if (!up_t) up_t = ms_now() | 1;
		if ((int)(ms_now() - up_t) < 1500 || (pw_woke_t && (int)(ms_now() - pw_woke_t) < 2500)) continue;   /* signed: |1 stamps */
		if (log_tty_pos == log_head) continue;
		log_lock();
		unsigned from = log_tty_pos, to = log_head;
		int n = 0, bol = 1;
		for (unsigned p = from; p != to && n < (int)sizeof out - 16; p++) {
			if (bol) { memcpy(out + n, "[launcher] ", 11); n += 11; bol = 0; }
			char c = log_ring[p % LOG_RING];
			out[n++] = c;
			if (c == '\n') bol = 1;
		}
		log_tty_pos = to;
		log_unlock();
		sceIoWrite(1, out, n);
	}
	return 0;
}

/* power events into the log, the lock release on the switch, sleep seen by the clocks, main-loop stalls,
 * and launcher.log writes */
static int trace_thread(SceSize args, void *argp) {
	unsigned gap_ev = 0, ev_seen = 0, beat = main_beat, beat_t = ms_now(), stall_logged = 0, clock_t = 0, gap_t = 0, gap_win = 0;
	long long gap_len = 0;
	u64 rtc0 = 0;
	unsigned sys0 = ms_now();
	sceRtcGetCurrentTick(&rtc0);
	for (;;) {
		sceKernelDelayThread(50000);
		unsigned t = ms_now();
		while (ev_seen != pw_ev_n) {
			if (pw_ev_n - ev_seen > PW_EV) ev_seen = pw_ev_n - PW_EV;
			unsigned f = pw_ev_flags[ev_seen % PW_EV];
			logf_("power: callback flags %08X%s%s%s%s", f, f & PSP_POWER_CB_POWER_SWITCH ? " switch" : "",
			      f & PSP_POWER_CB_SUSPENDING ? " suspending" : "", f & PSP_POWER_CB_RESUMING ? " resuming" : "",
			      f & PSP_POWER_CB_RESUME_COMPLETE ? " resume-complete" : "");
			ev_seen++;
		}
		if (pw_usb_new) {
			pw_usb_new = 0;
			int us = sceUsbGetState();
			logf_("power: suspend: USB (PSPLink link / cable watch) %s in %d ms (state %03X, %s)",
			      pw_usb_res < 0 ? "stop timed out, returned anyway" : "stopped", pw_usb_ms, us,
			      (us & USB_ST_ACTIVATED) ? "NOT idle" : "idle");
		}
		/* a sleep the callback missed: the RTC moved on, the system timer did not. Settled 3 s later: a resume
		 * callback since the window began = fine, none = the wake path is started from here. */
		if (t - clock_t >= 500) {
			u64 rtc = 0;
			sceRtcGetCurrentTick(&rtc);
			long long gap_ms = ((long long)(rtc - rtc0) - (long long)(t - sys0) * 1000) / 1000;
			if (rtc0 && gap_ms > 2500 && !gap_t) { gap_t = t | 1; gap_win = sys0; gap_len = gap_ms; gap_ev = pw_ev_n; }
			/* the clock set backwards (the PC's "sync clock"): no sleep can do that */
			if (rtc0 && gap_ms < -2500) { clock_jump_s = (int)(gap_ms / 1000); logf_("clock: set back by %lld ms", -gap_ms); }
			rtc0 = rtc;
			sys0 = t;
			clock_t = t;
		}
		if (gap_t && pw_cb_resume_t && (int)(pw_cb_resume_t - gap_win) >= 0) {
			logf_("power: clock gap %lld ms (slept), resume callback came", gap_len);
			gap_t = 0;
		} else if (gap_t && (int)(t - gap_t) >= 3000 && pw_ev_n == gap_ev && !pw_asleep) {
			/* not one power event since: the clock was set (the PC's "sync clock"), not a sleep */
			logf_("clock: set forward by %lld ms (no power event: not a sleep)", gap_len);
			clock_jump_s = (int)(gap_len / 1000);
			gap_t = 0;
		} else if (gap_t && (int)(t - gap_t) >= 3000) {
			logf_("power: clock gap %lld ms (slept) but no resume callback: waking by the clock", gap_len);
			pw_suspending = 0;
			pw_asleep = 0;
			pw_woke_t = pw_resume_t = ms_now() | 1;
			gap_t = 0;
		}
		/* main loop watchdog */
		if (main_beat != beat) { beat = main_beat; beat_t = t; stall_logged = 0; }
		else if (!usb_mode && beat) {   /* beat 0: still booting */
			unsigned d = t - beat_t;
			if ((d >= 2000 && stall_logged < 1) || (d >= 10000 && stall_logged < 2) || (d >= 30000 && stall_logged < 3)) {
				stall_logged++;
				logf_("stall: main loop at %s for %u ms (hold %d, asleep %d, %u ms since wake, usb %03X)", main_at, d,
				      pw_hold, pw_asleep, pw_woke_t ? (unsigned)(int)(t - pw_woke_t) : 0, sceUsbGetState());
			}
		}
		{   /* card writes the guard refused (cardio.c) */
			static unsigned rm, rb;
			if (rm != cardio_refused_mem || rb != cardio_refused_busy) {
				rm = cardio_refused_mem; rb = cardio_refused_busy;
				logf_("card: writes refused: %u low memory (lowest %u KB free), %u lock busy", rm, cardio_low_kb, rb);
			}
		}
		/* not while the HOME menu is open over us: it holds the card lock until it closes (each try used to be a
		 * "lock busy" refusal and a new log line); the lines wait in the ring */
		if (log_file_pos != log_head && t - log_oldest_t >= 1000 && !(cardio_menu_peek() & 1)) log_flush_wait(100);
	}
	return 0;
}
static void trace_start(void) {
	log_mtx = sceKernelCreateSema("pspurp logmtx", 0, 1, 1, NULL);
	log_wr = sceKernelCreateSema("pspurp logwr", 0, 1, 1, NULL);
	SceUID th = sceKernelCreateThread("pspurp trace", trace_thread, 0x14, 0x4000, PSP_THREAD_ATTR_USER, NULL);
	if (th >= 0) sceKernelStartThread(th, 0, NULL);
	th = sceKernelCreateThread("pspurp tty", tty_thread, 0x30, 0x2000, PSP_THREAD_ATTR_USER, NULL);
	if (th >= 0) sceKernelStartThread(th, 0, NULL);
}

/* ---------------------------------------------------------------- library view */
static int filter_count(int f) {
	if (f < 0) return lib.count;
	int n = 0;
	for (int i = 0; i < lib.count; i++) n += lib.games[i].sys == f;
	return n;
}

static Game *cur_game(void) { return nview ? &lib.games[view[sel]] : NULL; }
/* PC link + change journal (defined further down) */
static volatile int link_failed;  /* the link did not load / start: not retried until a USB session or a restart */
static char link_err[160];
static int link_fb_armed = 1;     /* USB storage fallback allowed (once per plug-in; not right after a USB restart) */
/* the "once per plug-in" across launcher restarts (game returns, USB restarts): PSP/PSPURP/fallback.txt exists from
 * a fallback until the cable is seen out */
#define FB_MARK rootp("ms0:/PSP/PSPURP/fallback.txt")
static void fb_used(void) {
	link_fb_armed = 0;
	FILE *f = fopen(FB_MARK, "w");
	if (f) { fputs("USB storage fallback used for this plug-in (removed when the cable is out)\n", f); fclose(f); }
}
static void fb_rearm(void) {
	if (!link_fb_armed) { link_fb_armed = 1; sceIoRemove(FB_MARK); }
}
/* "the cable is out" for the fallback only after 3 s in a row: right after a LoadExec the bus driver reads
 * "no cable" (state 111) for a moment, which re-armed the fallback at every restart: a launcher restarted after
 * a storage session switched to storage again by itself (Street 2026-12-10 23:51:34). Returns 1 once out. */
#define FB_CABLE_OUT_MS 3000
static unsigned fb_out_since;
static int fb_cable(int cable) {
	if (cable) { fb_out_since = 0; return 0; }
	if (!fb_out_since) fb_out_since = now_ms | 1;
	if ((int)(now_ms - fb_out_since) < FB_CABLE_OUT_MS) return 0;
	fb_rearm();
	return 1;
}
/* a PC answered on the link during this plug-in: no storage fallback until the cable is out, also in a launcher
 * started later (a relay restarting / slow to reattach is not "no PC", and the PC may be mid-sync) */
static void fb_pc_seen(void) {
	if (!link_fb_armed) return;
	link_fb_armed = 0;
	FILE *f = fopen(FB_MARK, "w");
	if (f) { fputs("a PC answered on the link during this plug-in: no USB storage fallback (removed when the cable is out)\n", f); fclose(f); }
}
static int jr_append(const char *type, const char *fields);
static void jr_state(int force);
static void run_begin(const Game *g);
static void link_marker(int on);
static void link_hook(void);
static void link_hook_wait(void);
static void remote_seq_restore(void);
static void self_restart(const char *tag, const char *why);
static void jr_acks(unsigned remote_ack);
static struct xfer_status xw;   /* transfer window state (tentative; defined with the window below) */
static int xw_have;
static void hello_changed(void);
static void card_id_read(void);
static int sys_tz(void);
static int sys_dst(void);

static void set_selection(int s, unsigned dur) {
	if (s < 0) s = 0;
	if (s >= nview) s = nview - 1;
	if (s < 0) s = 0;
	pos_from = pos;
	pos_t0 = now_ms;
	pos_dur = dur;
	if (s != sel || !nview) {
		sel = s;
		settle_t0 = now_ms;
	}
	int g = nview ? view[sel] : -1;
	if (g != text_game) {
		text_prev = text_game;
		text_game = g;
		text_t0 = now_ms;
		unsigned c = g >= 0 ? game_rgb(&lib.games[g]) : TH_EDGE;
		if (c != glow_to) {
			float t = clamp01((now_ms - glow_t0) / 240.0f);
			glow_from = mix_rgb(glow_from, glow_to, t);
			glow_to = c;
			glow_t0 = now_ms;
		}
	}
}

/* rebuilds view keeping game index keep (-1: first) selected */
static void rebuild_view(int keep) {
	nview = library_view(&lib, st.filter, st.sort, view);
	int s = 0;
	for (int i = 0; i < nview; i++)
		if (view[i] == keep) { s = i; break; }
	sel = s;
	pos = pos_from = (float)s;
	set_selection(s, 0);
}

static void saves_quiesce(void);
static void load_library(void) {
	saves_quiesce();   /* no lookup into the old game list */
	library_free(&lib);
	free(view);
	free(old_view);
	snprintf(lib_dir, sizeof lib_dir, "%s/library", own_dir);
	char path[340];
	snprintf(path, sizeof path, "%s/index.json", lib_dir);
	lib_status = library_load(&lib, path);
	view = malloc(sizeof(int) * (lib.count + 1));
	old_view = malloc(sizeof(int) * (lib.count + 1));
	nview = 0;
	if (lib_status != LIB_OK) { lib.count = 0; return; }
	int f = st.filter;
	state_load(&st, &lib, state_path);
	if (st.filter >= 0 && !filter_count(st.filter)) st.filter = -1;
	(void)f;
	int keep = -1;
	for (int i = 0; i < lib.count; i++)
		if (!strcmp(lib.games[i].id, st.last)) keep = i;
	rebuild_view(keep);
	/* boot lands on the last game */
	text_prev = -1;
	glow_from = glow_to;
}

static void change_filter(int dir) {
	sfx_play(SFX_FILTER);
	dbg_("filter %+d", dir);
	int idx = 0;
	for (int i = 0; i < NFILTERS; i++)
		if (FILTERS[i] == st.filter) idx = i;
	for (int k = 1; k <= NFILTERS; k++) {
		int f = FILTERS[((idx + dir * k) % NFILTERS + NFILTERS) % NFILTERS];
		if (f >= 0 && !filter_count(f)) continue;
		if (f == st.filter) return;
		memcpy(old_view, view, sizeof(int) * nview);
		old_nview = nview;
		old_pos = pos;
		old_filter = st.filter;
		filt_dir = dir;
		filt_t0 = now_ms;
		filt_anim = 1;
		int keep = nview ? view[sel] : -1;
		st.filter = f;
		nview = library_view(&lib, st.filter, st.sort, view);
		int s = 0;
		for (int i = 0; i < nview; i++)
			if (view[i] == keep) s = i;
		sel = s;
		pos = pos_from = (float)s;
		set_selection(s, 0);
		return;
	}
}

/* ---------------------------------------------------------------- helpers */
static float baseline_top(int face, float top) { return top + font_faces[face].ascent; }
static float baseline_mid(int face, float mid) {
	return mid + (font_faces[face].ascent - font_faces[face].descent) / 2.0f;
}

static void draw_icon(int icon, float x, float y, uint32_t c);
static float panel_alpha(void);

static int saves_present(const char *p) {
	if (!p || !*p) return 0;
	SceIoStat s;
	memset(&s, 0, sizeof s);
	DIR *d = opendir(p);
	if (d) {
		struct dirent *e;
		int n = 0;
		while ((e = readdir(d))) {
			if (e->d_name[0] == '.') continue;
			n++;
			break;
		}
		closedir(d);
		return n > 0;
	}
	return path_exists(p);
}

/* "Saved game" lookups run on a low-priority thread: an opendir on the Memory Stick took tens of ms on the
 * UI thread each time the selection settled (frame drops while cycling slowly). One request slot:
 * the UI posts the latest game, the thread answers; stale answers are dropped. */
static volatile int sv_req = -1, sv_busy, sv_done_gi = -1, sv_done_state;
static SceUID sv_sema = -1;
static int saves_present(const char *p);
static int saves_thread(SceSize a, void *argp) {
	for (;;) {
		sceKernelWaitSema(sv_sema, 1, NULL);
		int gi = sv_req;
		if (gi < 0) continue;
		sv_busy = 1;
		sv_req = -1;
		int r = gi < lib.count ? saves_present(lib.games[gi].saves_hint) : 0;
		sv_done_state = r;
		sv_done_gi = gi;
		sv_busy = 0;
	}
	return 0;
}
static void saves_start(void) {
	if (sv_sema >= 0) return;
	sv_sema = sceKernelCreateSema("pspurp saves", 0, 0, 1, NULL);
	SceUID th = sceKernelCreateThread("pspurp saves", saves_thread, 0x30, 0x4000, PSP_THREAD_ATTR_USER, NULL);
	if (sv_sema < 0 || th < 0) { sv_sema = -1; return; }
	sceKernelStartThread(th, 0, NULL);
}
/* before the Memory Stick goes away (USB) or the library is replaced: no lookup left in flight */
static void saves_quiesce(void) {
	sv_req = -1;
	for (int i = 0; i < 100 && sv_busy; i++) sceKernelDelayThread(10000);
	sv_done_gi = -1;
}

static void when_text(unsigned t, char *out, int len, const char *prefix) {
	when_text_at(t, (long long)time(NULL), out, len, prefix);
}

static void date_text(unsigned t, char *out, int len) {
	static const char *MON[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
	time_t tt = t;
	struct tm *tm = gmtime(&tt);
	snprintf(out, len, "Added %d %s %d", tm->tm_mday, MON[tm->tm_mon], tm->tm_year + 1900);
}

/* ---------------------------------------------------------------- drawing */
/* top-bar space the developer-mode badge may use (draw_home narrows it around the pill and counter) */
static float hud_left, hud_right;

/* text with a 1 px hard pixel shadow (down-right), as in the HOME menu */
static float text_sh(int face, float x, float y, const char *s, uint32_t c, int align) {
	gfx_text(face, x + 1, y + 1, s, HEX(TH_SHADOW, (int)((c >> 24) * 0.85f)), align);
	return gfx_text(face, x, y, s, c, align);
}

/* pixel section label (8x8 display font, accent) */
static void section(float x, float mid, const char *label, float a) {
	text_sh(FACE_D, x, baseline_mid(FACE_D, mid), label, col_alpha(C_ACCENT, a), ALIGN_LEFT);
}

/* button pill (START, SELECT, L, R, HOME): 1 px frame sized from the measured label width + 3 px
 * padding each side; face FACE_I (8 px) or FACE_D (8x8). Returns the pill width. */
static float btn_pill(int face, const char *label, float x, float cy, uint32_t c, int align) {
	float w = (int)text_width(face, label) + 8, h = face == FACE_D ? 13 : 12;
	if (align == ALIGN_RIGHT) x -= w;
	else if (align == ALIGN_CENTER) x -= w / 2;
	x = (int)(x + 0.5f);
	float y = (int)(cy - h / 2 + 0.5f);
	gfx_rect(x + 1, y + 1, w, h, col_alpha(C_SHADOW, (c >> 24) / 255.0f));
	gfx_rect(x + 1, y + 1, w - 2, h - 2, HEX(TH_BAR_BG, (int)(c >> 24)));
	gfx_frame(x, y, w, h, 1, c, 0, 0, 0);
	gfx_text(face, x + 4, baseline_mid(face, y + h / 2.0f), label, c, ALIGN_LEFT);
	return w;
}

/* selected panel row: selection fill, 1 px edge frame, pixel arrow cursor in the accent */
static void sel_row(float x, float y, float w, float h, float a) {
	gfx_frame(x, y, w, h, 1, col_alpha(C_EDGE, a), HEX(TH_SEL, (int)(255 * a)), 0, 0);
	int cx = (int)x + 5, cy = (int)(y + h / 2);
	for (int i = 0; i < 4; i++) gfx_rect(cx + i, cy - 3 + i, 1, 7 - 2 * i, col_alpha(C_ACCENT, a));
}

/* flat navy, a top bar and a footer bar, each closed by a 1 px edge line + 1 px shadow line */
static void draw_background(void) {
	gfx_rect(0, 0, SCR_W, SCR_H, HEX(TH_BG, 255));
	gfx_rect(0, 0, SCR_W, 47, HEX(TH_SURFACE, 255));
	gfx_rect(0, 47, SCR_W, 1, HEX(TH_EDGE, 150));
	gfx_rect(0, 48, SCR_W, 1, C_SHADOW);
	gfx_rect(0, 236, SCR_W, 1, HEX(TH_EDGE, 150));
	gfx_rect(0, 237, SCR_W, SCR_H - 237, HEX(TH_SURFACE, 255));
}

/* brand pixel art (src/logo_data.h, from tools/mkicons.py): made once into textures, drawn 1:1 or at integer
 * scale with nearest filtering only */
static Texture *logo_tex(Texture *t, int *state, const unsigned char *px, const unsigned int *pal, int w, int h) {
	if (*state == 0) {
		*state = -1;
		if (tex_alloc(t, w, h) == 0) {
			for (int y = 0; y < h; y++)
				for (int x = 0; x < w; x++) t->pixels[y * t->stride + x] = pal[px[y * w + x]];
			tex_flush(t);
			*state = 1;
		}
	}
	return *state > 0 ? t : NULL;
}

static void draw_wordmark(float alpha) {
	static Texture t, w; static int st_, sw;
	uint32_t c = HEX(0xFFFFFF, (int)(255 * alpha));
	int wx = 10;   /* Settings › "Show the phoenix logo" Off: the wordmark alone, where the phoenix was */
	if (st.logo) {
		Texture *lt = logo_tex(&t, &st_, logo_phoenix32, logo_phoenix32_pal, LOGO_PHOENIX32_W, LOGO_PHOENIX32_H);
		if (lt) gfx_tex(lt, 10, 8, LOGO_PHOENIX32_W, LOGO_PHOENIX32_H, c, 0);
		wx = 48;
	}
	/* brand pixel wordmark, 17 px letters (tools/mkicons.py), 1:1; letters (texture rows 1..17) centred on
	 * the phoenix (rows 8..39) */
	Texture *wt = logo_tex(&w, &sw, logo_wordmark, logo_wordmark_pal, LOGO_WORDMARK_W, LOGO_WORDMARK_H);
	if (wt) gfx_tex(wt, wx, 14, LOGO_WORDMARK_W, LOGO_WORDMARK_H, c, 0);
}

/* cold-boot splash: the stacked lockup at 2x on the brand background (#0b0a12), alpha 0..1 */
static void draw_splash(float alpha) {
	static Texture t; static int st;
	int a = (int)(255 * alpha);
	gfx_rect(0, 0, SCR_W, SCR_H, HEX(0x0B0A12, a));
	Texture *lt = logo_tex(&t, &st, logo_stacked, logo_stacked_pal, LOGO_STACKED_W, LOGO_STACKED_H);
	if (lt) gfx_tex(lt, (SCR_W - 2 * LOGO_STACKED_W) / 2, (SCR_H - 2 * LOGO_STACKED_H) / 2, 2 * LOGO_STACKED_W,
	                2 * LOGO_STACKED_H, HEX(0xFFFFFF, a), 0);
}

static void draw_icon(int icon, float x, float y, uint32_t c) {
	const FontIcon *ic = &font_icons[icon];
	/* reuse the font atlas binding through a 1-glyph text sprite */
	extern void gfx_atlas(int u, int v, int w, int h, float x, float y, uint32_t c);
	gfx_atlas(ic->x, ic->y, ic->w, ic->h, x, y, c);
}

static void draw_pill(float cx, float cy, const char *text, unsigned rgb, float alpha, float xoff) {
	float tw = text_width(FACE_D, text);
	float w = (int)(tw + 32) & ~1, h = 22;
	float x0 = (int)(cx - w / 2), y0 = (int)(cy - h / 2);
	/* pixel pill: shadow, edge outline, bar fill inside */
	gfx_rrect(x0 + 2, y0 + 2, w, h, 6, col_alpha(C_SHADOW, alpha));
	gfx_rrect(x0, y0, w, h, 6, with_alpha(TH_EDGE, alpha));
	gfx_rrect(x0 + 1, y0 + 1, w - 2, h - 2, 5, with_alpha(TH_BAR_BG, alpha));
	text_sh(FACE_D, cx + xoff, baseline_mid(FACE_D, cy), text, with_alpha(rgb, alpha), ALIGN_CENTER);
	btn_pill(FACE_D, "L", x0 - 6, cy, C_MUTED, ALIGN_RIGHT);
	btn_pill(FACE_D, "R", x0 + w + 6, cy, C_MUTED, ALIGN_LEFT);
}

/* placeholder card: system tint + title (2 lines max) + short system name */
/* name_a: alpha of the system name at the bottom (the row's system badge takes that spot when shown) */
static void draw_placeholder(const Game *g, float x, float y, float w, float h, float bright, float alpha, float name_a) {
	unsigned rgb = game_rgb(g);
	unsigned fill = mix_rgb(TH_SURFACE, rgb, 0.30f);
	unsigned fb = mix_rgb(0, fill, bright);
	gfx_rect(x, y, w, h, with_alpha(fb, alpha));
	uint32_t fr = with_alpha(mix_rgb(0, rgb, bright), 0.6f * alpha);
	gfx_rect(x, y, w, 2, fr);
	gfx_rect(x, y + h - 2, w, 2, fr);
	gfx_rect(x, y + 2, 2, h - 4, fr);
	gfx_rect(x + w - 2, y + 2, 2, h - 4, fr);
	/* word wrap the title into 124 px, 2 lines */
	char line[2][96];
	int nl = 0;
	const char *s = g->title;
	while (*s && nl < 2) {
		int best = 0, i = 0;
		char buf[96];
		while (s[i] && i < 94) {
			buf[i] = s[i];
			buf[i + 1] = 0;
			if (s[i + 1] == ' ' || !s[i + 1]) {
				if (text_width(FACE_S, buf) <= 124) best = i + 1;
				else break;
			}
			i++;
		}
		if (!best) { /* one long word: cut */
			best = i > 0 ? i : 1;
		}
		if (nl == 1 && s[best]) { /* last line: ellipsize the rest */
			char tmp[96];
			snprintf(buf, sizeof buf, "%.*s", 90, s);
			snprintf(line[nl++], 96, "%s", text_fit(FACE_S, buf, 124, tmp, sizeof tmp));
			break;
		}
		snprintf(line[nl++], 96, "%.*s", best, s);
		s += best;
		while (*s == ' ') s++;
	}
	uint32_t tc = with_alpha(mix_rgb(0, 0xFFFFFF, bright), alpha);
	for (int i = 0; i < nl; i++) gfx_text(FACE_S, x + 10, baseline_top(FACE_S, y + 8 + 19 * i) - 3, line[i], tc, ALIGN_LEFT);
	if (name_a > 0)
		gfx_text(FACE_S, x + 10, baseline_mid(FACE_S, y + h - 16), game_short(g), with_alpha(mix_rgb(0, rgb, bright), name_a), ALIGN_LEFT);
}

static void draw_cover(int gi, float cx, float cy, float scale, float bright, float alpha, int selected) {
	const Game *g = &lib.games[gi];
	float w = 144 * scale, h = 80 * scale;
	float x = cx - w / 2, y = cy - h / 2;
	float wsel = (scale - 1) / 0.10f;
	if (wsel > 1) wsel = 1;
	x = (int)(x + 0.5f); y = (int)(y + 0.5f); w = (int)(w + 0.5f); h = (int)(h + 0.5f);
	if (wsel > 0.01f) /* hard pixel shadow, down-right, outside the 2 px frame */
		gfx_rect(x + 2, y + 2, w + 4, h + 4, HEX(TH_SHADOW, (int)(200 * wsel * alpha)));
	else /* unselected: a 1 px dark keyline */
		gfx_frame(x - 1, y - 1, w + 2, h + 2, 1, HEX(TH_BAR_BG, (int)(255 * alpha)), 0, 0, 0);
	int cst;
	unsigned age = 0;
	const Texture *t = cover_get(gi, &cst, &age);
	float fade = t ? clamp01(age / 160.0f) : 0;
	/* system badge visibility (unselected covers): the placeholder's own system name fades out under it */
	float bvis = badge_vis > 0 && !selected && wsel < 0.5f ? (1 - wsel * 2) * badge_vis : 0;
	if (fade < 1) draw_placeholder(g, x, y, w, h, bright, alpha, alpha * (1 - bvis));
	if (t) {
		int b = (int)(bright * 255);
		gfx_tex(t, x, y, w, h, RGBA(b, b, b, (int)(fade * alpha * 255)), scale != 1.0f);
	}
	if (wsel > 0.01f) {
		/* idle pulse once the row has settled: the frame steps between accent and edge (pixel blink) */
		unsigned fcol = TH_ACCENT;
		if (selected && now_ms - settle_t0 > 900) {
			int k = (int)((now_ms - settle_t0) / 140) % 10;
			fcol = mix_rgb(TH_ACCENT, TH_EDGE, (k < 5 ? k : 10 - k) / 5.0f * 0.7f);
		}
		uint32_t fc = HEX(fcol, (int)(255 * wsel * alpha));
		gfx_rect(x - 2, y - 2, w + 4, 2, fc);
		gfx_rect(x - 2, y + h, w + 4, 2, fc);
		gfx_rect(x - 2, y, 2, h, fc);
		gfx_rect(x + w, y, 2, h, fc);
	}
	if (bvis > 0) {
		const char *lab = game_short(g);
		float bw = (int)text_width(FACE_D, lab) + 8, ba = alpha * bvis;
		/* dims with its cover when the row fades back (a game starting); normal neighbours (0.7) keep it bright */
		float bd = clamp01(bright / 0.70f);
		gfx_rect(x + 6, y + 62, bw, 12, HEX(TH_SHADOW, (int)(255 * ba)));
		gfx_rrect(x + 5, y + 61, bw, 12, 2, with_alpha(mix_rgb(0, game_rgb(g), bd), ba));
		gfx_text(FACE_D, x + 5 + bw / 2, baseline_mid(FACE_D, y + 67), lab, HEX(TH_BG, (int)(255 * ba)), ALIGN_CENTER);
	}
}

/* selection pop: +4 % then back over 200 ms after the selection changes */
static float sel_pop(void) {
	unsigned t = now_ms - settle_t0;
	if (t >= 200) return 0;
	return 0.04f * sinf(3.14159f * t / 200.0f);
}

/* ---- two-row grid (Square): smaller covers with titles, column-major, camera centred on the column */
#define GC_W 96
#define GC_H 54
#define GC_PITCH 112
static void draw_grid_cell(int gi, int x, int y, int selected, float alpha) {
	const Game *g = &lib.games[gi];
	int w = GC_W, h = GC_H;
	if (selected) {
		float pop = sel_pop();
		int dw = (int)(w * pop / 2 + 0.5f), dh = (int)(h * pop / 2 + 0.5f);
		x -= dw; y -= dh; w += 2 * dw; h += 2 * dh;
		gfx_rect(x + 2, y + 2, w + 4, h + 4, HEX(TH_SHADOW, (int)(200 * alpha)));
	} else gfx_frame(x - 1, y - 1, w + 2, h + 2, 1, HEX(TH_BAR_BG, (int)(255 * alpha)), 0, 0, 0);
	float bright = selected ? 1 : 0.7f;
	int cst;
	unsigned age = 0;
	const Texture *t = cover_get(gi, &cst, &age);
	float fade = t ? clamp01(age / 160.0f) : 0;
	unsigned rgb = game_rgb(g);
	if (fade < 1) {
		gfx_rect(x, y, w, h, with_alpha(mix_rgb(0, mix_rgb(TH_SURFACE, rgb, 0.30f), bright), alpha));
		if (selected || badge_vis < 1) gfx_text(FACE_D, x + w / 2, baseline_mid(FACE_D, y + h / 2), game_short(g), with_alpha(mix_rgb(0, rgb, bright), alpha), ALIGN_CENTER);
	}
	if (t) {
		int b = (int)(bright * 255);
		gfx_tex(t, x, y, w, h, RGBA(b, b, b, (int)(fade * alpha * 255)), 1);
	}
	if (selected) {
		unsigned fcol = TH_ACCENT;
		if (now_ms - settle_t0 > 900) {
			int k = (int)((now_ms - settle_t0) / 140) % 10;
			fcol = mix_rgb(TH_ACCENT, TH_EDGE, (k < 5 ? k : 10 - k) / 5.0f * 0.7f);
		}
		gfx_frame(x - 2, y - 2, w + 4, h + 4, 2, with_alpha(fcol, alpha), 0, 0, 0);
	} else if (badge_vis > 0) {
		const char *lab = game_short(g);
		float bw = (int)text_width(FACE_D, lab) + 6, ba = alpha * badge_vis;
		gfx_rrect(x + 3, y + h - 14, bw, 11, 2, with_alpha(rgb, ba));
		gfx_text(FACE_D, x + 3 + bw / 2, baseline_mid(FACE_D, y + h - 8.5f), lab, HEX(TH_BG, (int)(255 * ba)), ALIGN_CENTER);
	}
	char fit[200];
	gfx_text(FACE_S, x + w / 2, y + h + 14, text_fit(FACE_S, g->title, GC_PITCH - 8, fit, sizeof fit),
	         col_alpha(selected ? C_TEXT : C_MUTED, alpha), ALIGN_CENTER);
}

static void draw_grid(const int *v, int n, int selidx, float alpha, float yoff) {
	if (!n) return;
	int target = selidx / 2;
	if (gcam_to < 0) { gcam = gcam_from = gcam_to = target; }
	if (target != (int)gcam_to) { gcam_from = gcam; gcam_to = target; gcam_t0 = now_ms; }
	gcam = gcam_from + (gcam_to - gcam_from) * ease_out((now_ms - gcam_t0) / 200.0f);
	int ncol = (n + 1) / 2;
	for (int c = (int)floorf(gcam - 2.6f); c <= (int)ceilf(gcam + 2.6f); c++) {
		if (c < 0 || c >= ncol) continue;
		int x = (int)floorf(240 + (c - gcam) * GC_PITCH - GC_W / 2.0f + 0.5f);
		for (int r = 0; r < 2; r++) {
			int i = c * 2 + r;
			if (i >= n || i == selidx) continue;
			draw_grid_cell(v[i], x, 56 + r * 76 + (int)yoff, 0, alpha);
		}
	}
	if (selidx >= 0 && selidx < n) {   /* selected last, on top */
		int c = selidx / 2, r = selidx % 2;
		int x = (int)floorf(240 + (c - gcam) * GC_PITCH - GC_W / 2.0f + 0.5f);
		draw_grid_cell(v[selidx], x, 56 + r * 76 + (int)yoff, 1, alpha);
	}
}

static void draw_row(const int *v, int n, float p, int selidx, float xoff, float alpha, float start_scale, float others_dim) {
	if (!n) return;
	/* farthest first, selected last */
	int lo = (int)floorf(p - 2.2f), hi = (int)ceilf(p + 2.2f);
	if (lo < 0) lo = 0;
	if (hi > n - 1) hi = n - 1;
	int order[8], k = 0;
	for (int d = 3; d >= 0; d--) {
		for (int i = lo; i <= hi && k < 8; i++) {
			float dd = fabsf(i - p);
			if (dd >= 2.2f) continue;
			if ((int)dd == d || (d == 0 && dd < 1)) {
				if (d == 0 && dd >= 1) continue;
				int dup = 0;
				for (int j = 0; j < k; j++) dup |= order[j] == i;
				if (!dup) order[k++] = i;
			}
		}
	}
	/* ensure the nearest (selected) is last */
	for (int a = 0; a < k; a++)
		for (int b = a + 1; b < k; b++)
			if (fabsf(order[a] - p) < fabsf(order[b] - p)) { int t = order[a]; order[a] = order[b]; order[b] = t; }
	for (int j = 0; j < k; j++) {
		int i = order[j];
		float w = 1 - fabsf(i - p);
		if (w < 0) w = 0;
		float scale = 1 + 0.10f * w;
		float bright = 0.70f + 0.30f * w;
		if (i == selidx && start_scale > 0) scale = start_scale;
		else if (i == selidx) scale += sel_pop();
		else if (others_dim < 1) bright *= others_dim;
		float cx = 240 + (i - p) * 156 + xoff;
		draw_cover(v[i], cx, 112, scale, bright, alpha, i == selidx);
	}
}

static void info_line(const Game *g, char *rest, int len, int with_save) {
	char item[96] = "";
	if (g->played) when_text(g->played, item, sizeof item, "Played");
	else {   /* the system's name is drawn just before: an older library's info repeating it drops it */
		const char *info = info_without_system(info_without_system(g->info, game_long(g)), game_short(g));
		if (info[0]) snprintf(item, sizeof item, "%s", info);
	}
	rest[0] = 0;
	if (item[0]) snprintf(rest, len, "  \xC2\xB7  %s", item);
	if (with_save && g->save_state == 1) {
		char tmp[200];
		snprintf(tmp, sizeof tmp, "%s  \xC2\xB7  Saved game", rest);
		if (text_width(FACE_M, game_long(g)) + text_width(FACE_M, tmp) <= 448) snprintf(rest, len, "%s", tmp);
	}
}

static void draw_title_info(int gi, float alpha, float xoff) {
	if (gi < 0 || alpha <= 0) return;
	const Game *g = &lib.games[gi];
	char buf[200], rest[200];
	text_sh(FACE_T, 240 + xoff, baseline_top(FACE_T, 164), text_fit(FACE_T, g->title, 448, buf, sizeof buf), col_alpha(C_TEXT, alpha), ALIGN_CENTER);
	info_line(g, rest, sizeof rest, 1);
	const char *sysn = game_long(g);
	float w1 = text_width(FACE_M, sysn);
	char fit[200];
	const char *r = text_fit(FACE_M, rest, 448 - w1, fit, sizeof fit);
	float total = w1 + text_width(FACE_M, r);
	float x = 240 - total / 2 + xoff, y = baseline_top(FACE_M, 200);
	gfx_text(FACE_M, x, y, sysn, with_alpha(game_rgb(g), alpha), ALIGN_LEFT);
	gfx_text(FACE_M, x + w1, y, r, col_alpha(C_TEXT2, alpha), ALIGN_LEFT);
}

static void draw_footer(float alpha) {
	float x = 16, y = baseline_mid(FACE_S, 254);
	uint32_t c = col_alpha(C_MUTED, alpha), ic = col_alpha(C_ACCENT, alpha);
	draw_icon(ICON_CROSS, x, 248, ic);
	x += 19;
	x += gfx_text(FACE_S, x, y, "Start", c, ALIGN_LEFT) + 22;
	draw_icon(ICON_TRIANGLE, x, 248, ic);
	x += 19;
	x += gfx_text(FACE_S, x, y, "Details \xC2\xB7 Sort", c, ALIGN_LEFT) + 22;
	x += btn_pill(FACE_I, "START", x, 254, ic, ALIGN_LEFT) + 6;
	x += gfx_text(FACE_S, x, y, "Settings", c, ALIGN_LEFT) + 22;
	draw_icon(ICON_SQUARE, x, 248, ic);
	x += 19;
	gfx_text(FACE_S, x, y, "View", c, ALIGN_LEFT);
}

static void draw_home(void) {
	draw_background();
	draw_wordmark(1);
	/* glow band */
	float gt = clamp01((now_ms - glow_t0) / 240.0f);
	unsigned gc = mix_rgb(glow_from, glow_to, gt);
	for (int i = 0; i < 8; i++) { /* stepped glow: 8 hard bands each side, no smooth gradient */
		int a8 = 5 * (i + 1);
		gfx_rect(i * 30, 60, 30, 104, HEX(gc, a8));
		gfx_rect(450 - i * 30, 60, 30, 104, HEX(gc, a8));
	}

	/* filter pill + counter */
	float fo = 1, fx = 0;
	if (filt_anim) {
		unsigned t = now_ms - filt_t0;
		if (t < 100) {
			float p = t / 100.0f;
			draw_pill(240, 24, filter_label(old_filter), filter_rgb(old_filter), 1 - p, filt_dir * 12 * p);
			fo = -1;
		} else if (t < 240) {
			float p = ease_out((t - 100) / 140.0f);
			fo = p;
			fx = -filt_dir * 12 * (1 - p);
		} else filt_anim = 0;
	}
	if (fo >= 0) draw_pill(240, 24, filter_label(st.filter), filter_rgb(st.filter), fo, fx);
	char cnt[32];
	snprintf(cnt, sizeof cnt, "%d / %d", nview ? sel + 1 : 0, nview);
	float cw = gfx_text(FACE_S, 464, baseline_mid(FACE_S, 24), cnt, C_TEXT2, ALIGN_RIGHT);
	/* the developer-mode badge goes left of the counter, right of the filter pill + its "R" */
	const char *fl = filter_label(fo >= 0 || !filt_anim ? st.filter : old_filter);
	hud_left = 240 + ((int)(text_width(FACE_D, fl) + 32) & ~1) / 2.0f + 6 + text_width(FACE_D, "R") + 8 + 1 + 8;
	hud_right = 464 - cw - 10;

	/* badges fade in/out over 200 ms */
	badge_vis = st.badges ? clamp01((now_ms - badge_t0) / 200.0f) : 1 - clamp01((now_ms - badge_t0) / 200.0f);
	if (badge_t0 == 0) badge_vis = st.badges;

	/* selection animation */
	float pt = pos_dur ? clamp01((now_ms - pos_t0) / (float)pos_dur) : 1;
	pos = pos_from + (sel - pos_from) * ease_out(pt);

	float sscale = 0, dim = 1;
	if (starting) {
		float p = ease_out((now_ms - start_t0) / 200.0f);
		sscale = 1.10f + 0.08f * p;
		dim = 1 - 0.6f * p;
	}
	/* layout switch (Square): old layout out in 100 ms, new one in over 160 ms, sliding 10 px */
	int grid = st.grid;
	float la = 1, ly = 0;
	if (grid_from >= 0) {
		unsigned t = now_ms - grid_t0;
		if (t < 100) { grid = grid_from; la = 1 - t / 100.0f; ly = (grid ? 10 : -10) * (t / 100.0f); }
		else if (t < 260) { float p = ease_out((t - 100) / 160.0f); la = p; ly = (grid ? -10 : 10) * (1 - p); }
		else grid_from = -1;
	}
	if (grid) {
		float a = la, xo = 0;
		if (filt_anim) {
			unsigned t = now_ms - filt_t0;
			a *= t < 100 ? 1 - t / 100.0f : ease_out((t - 100) / 140.0f);
		}
		if (filt_anim && now_ms - filt_t0 < 100) draw_grid(old_view, old_nview, (int)(old_pos + 0.5f), a, ly);
		else draw_grid(view, nview, sel, a * (starting ? 1 - 0.6f * ease_out((now_ms - start_t0) / 200.0f) : 1), ly);
		const Game *g = cur_game();
		if (g && !(filt_anim && now_ms - filt_t0 < 100)) {
			char rest[200], fit[200];
			if (starting) {
				char buf[200];
				snprintf(buf, sizeof buf, "Starting %s\xE2\x80\xA6", g->title);
				text_sh(FACE_L, 240, baseline_top(FACE_L, 212), text_fit(FACE_L, buf, 448, fit, sizeof fit), C_TEXT, ALIGN_CENTER);
			} else {
				info_line(g, rest, sizeof rest, 1);
				const char *sysn = game_long(g);
				float w1 = text_width(FACE_M, sysn);
				const char *r = text_fit(FACE_M, rest, 448 - w1, fit, sizeof fit);
				float x = (int)(240 - (w1 + text_width(FACE_M, r)) / 2);
				gfx_text(FACE_M, x, baseline_top(FACE_M, 212), sysn, with_alpha(game_rgb(g), a), ALIGN_LEFT);
				gfx_text(FACE_M, x + w1, baseline_top(FACE_M, 212), r, col_alpha(C_TEXT2, a), ALIGN_LEFT);
			}
		}
		(void)xo;
	} else if (filt_anim) {
		unsigned t = now_ms - filt_t0;
		if (t < 100) {
			float p = t / 100.0f;
			draw_row(old_view, old_nview, old_pos, -1, filt_dir * -24 * p, 1 - p, 0, 1);
			int og = -1;
			for (int i = 0; i < old_nview; i++) if (i == (int)(old_pos + 0.5f)) og = old_view[i];
			draw_title_info(og, 1 - p, filt_dir * -24 * p);
		} else {
			float p = ease_out((t - 100) / 140.0f);
			draw_row(view, nview, pos, sel, filt_dir * 24 * (1 - p), p, 0, 1);
			draw_title_info(text_game, p, filt_dir * 24 * (1 - p));
		}
	} else {
		draw_row(view, nview, pos, sel, 0, la, sscale, dim);
		if (starting) {
			const Game *g = cur_game();
			float p = ease_out((now_ms - start_t0) / 200.0f);
			/* everything else fades to 40 % */
			float hw = 144 * sscale / 2 + 3, hh = 80 * sscale / 2 + 3;
			uint32_t sc = HEX(BG_BOTTOM, (int)(150 * p));
			gfx_rect(0, 0, SCR_W, 112 - hh, sc);
			gfx_rect(0, 112 + hh, SCR_W, SCR_H - 112 - hh, sc);
			gfx_rect(0, 112 - hh, 240 - hw, 2 * hh, sc);
			gfx_rect(240 + hw, 112 - hh, SCR_W - 240 - hw, 2 * hh, sc);
			char buf[200], fit[200];
			snprintf(buf, sizeof buf, "Starting %s\xE2\x80\xA6", g->title);
			text_sh(FACE_T, 240, baseline_top(FACE_T, 164), text_fit(FACE_T, buf, 448, fit, sizeof fit), C_TEXT, ALIGN_CENTER);
			text_sh(FACE_M, 240, baseline_top(FACE_M, 200), game_long(g), HEX(game_rgb(g), 255), ALIGN_CENTER);
			return;
		}
		/* title/info crossfade: old out 80 ms, new in 100 ms */
		unsigned t = now_ms - text_t0;
		if (text_prev >= 0 && t < 80) draw_title_info(text_prev, la * (1 - t / 80.0f), 0);
		else draw_title_info(text_game, la * (text_prev >= 0 ? clamp01((t - 80) / 100.0f) : 1), 0);
	}
	/* an open panel has its own hints: the home footer fades out under it and back in as it closes */
	if (!panel || panel_alpha() < 1) draw_footer(panel ? 1 - panel_alpha() : 1);
}

static void draw_message(const char *big, const char *small) {
	draw_background();
	draw_wordmark(1);
	float w = text_width(FACE_L, big), w2 = small && *small ? text_width(FACE_M, small) : 0;
	if (w2 > w) w = w2;
	w = (int)(w + 48) & ~1;
	if (w > 456) w = 456;
	int two = small && *small, n = strlen(big);
	int busy = n >= 3 && !strcmp(big + n - 3, "\xE2\x80\xA6");   /* "...": a wait screen */
	float h = (two ? 72 : 48) + (busy ? 12 : 0);
	gfx_frame(240 - w / 2, 136 - (int)h / 2, w, h, 2, C_EDGE, C_PANEL, 3, C_SHADOW);
	float y = 136 - h / 2 + 12;
	text_sh(FACE_L, 240, baseline_top(FACE_L, y), big, C_TEXT, ALIGN_CENTER);
	if (two) gfx_text(FACE_M, 240, baseline_top(FACE_M, y + 26), small, C_TEXT2, ALIGN_CENTER);
	/* wait screens: three pixel dots that step every 300 ms */
	if (busy)
		for (int i = 0; i < 3; i++)
			gfx_rect(232 + i * 7, y + (two ? 50 : 24), 3, 3, (int)(now_ms / 300) % 3 == i ? C_ACCENT : HEX(TH_SEL, 255));
}

/* library message screens (no library / empty): START still opens Settings (USB drive, WiFi link, Reload) */
static void draw_lib_message(const char *big, const char *small) {
	draw_message(big, small);
	float x = 16, y = baseline_mid(FACE_S, 254);
	uint32_t ic = C_ACCENT;
	x += btn_pill(FACE_I, "START", x, 254, ic, ALIGN_LEFT) + 6;
	gfx_text(FACE_S, x, y, "Settings", C_MUTED, ALIGN_LEFT);
}

static void card(float x0, float y0, float x1, float y1, unsigned accent, float a, float rise) {
	/* pixel window: 2 px edge frame (error panels: error colour), hard shadow; the system colour
	 * stays as a 2 px strip under the top frame */
	float w = x1 - x0 + 1, h = y1 - y0 + 1;
	y0 = (int)(y0 + rise + 0.5f);
	unsigned border = accent == TH_ERROR ? TH_ERROR : TH_EDGE;
	gfx_frame(x0, y0, w, h, 2, with_alpha(border, a), col_alpha(C_PANEL, a), 4, HEX(TH_SHADOW, (int)(170 * a)));
	gfx_rect(x0 + 2, y0 + 2, w - 4, 1, with_alpha(accent == TH_ERROR ? TH_ERROR : TH_SEL, a));
}

static void hint(int icon, float x, float y, const char *label, float a) {
	draw_icon(icon, x, y - 7, col_alpha(C_ACCENT, a));
	gfx_text(FACE_S, x + 19, baseline_mid(FACE_S, y), label, col_alpha(C_MUTED, a), ALIGN_LEFT);
}

static float panel_alpha(void) {
	unsigned t = now_ms - panel_t0;
	if (panel_closing) return 1 - ease_out(t / 120.0f);
	return ease_out(t / 160.0f);
}

/* ---------------------------------------------------------------- System (Start › System) */
static void refresh_device(void) {
	char path[340];
	device_collect(&dev, "PSPURP Launcher " PSPURP_VERSION, 0);
	snprintf(path, sizeof path, "%s/device.json", own_dir);
	int r = device_write(&dev, path);
	extern unsigned device_stub_words[5][2];
	logf_("stubs %08X:%08X %08X:%08X %08X:%08X %08X:%08X %08X:%08X", device_stub_words[0][0], device_stub_words[0][1],
	      device_stub_words[1][0], device_stub_words[1][1], device_stub_words[2][0], device_stub_words[2][1],
	      device_stub_words[3][0], device_stub_words[3][1], device_stub_words[4][0], device_stub_words[4][1]);
	logf_("device %s fw=%08X hen=%d/%X ark=%s inf=%d inf_flash=%d inf_cfg=%d inf_cfw=%s apitype_export=%d batt=%d ac=%d write=%d",
	      device_model_name(dev.model), dev.devkit, dev.hen_linked, (unsigned)dev.hen_version,
	      dev.ark_linked ? dev.ark_exploit : "-", dev.inf_linked, dev.inf_installed, dev.inf_config,
	      dev.inf_compat[0] ? dev.inf_compat : "-", device_can_load_exec_apitype(), dev.battery_percent, dev.ac_power, r);
	/* installers the PC app put on the card */
	nsys_actions = 0;
	memset(&staged, 0, sizeof staged);
	snprintf(path, sizeof path, "%s/staged.json", own_dir);
	FILE *f = fopen(path, "r");
	if (f) {
		static char buf[4096];
		int n = (int)fread(buf, 1, sizeof buf - 1, f);
		fclose(f);
		if (n > 0) staged_parse(&staged, buf, n);
	}
	char how[64];
	int perm = device_permanence(&dev, how, sizeof how);
	const StagedItem *p = staged_find(&staged, "persist"), *u = staged_find(&staged, "update");
	if (p && perm != PERM_YES && path_exists(p->eboot)) sys_actions[nsys_actions++] = p;
	if (u && path_exists(u->eboot)) sys_actions[nsys_actions++] = u;
}

static const char *action_label(const StagedItem *it) {
	return !strcmp(it->action, "persist") ? "Make CFW permanent" : "Update CFW";
}

static void sys_line(float y, const char *label, const char *value, uint32_t vc, float a) {
	char fit[200];
	gfx_text(FACE_S, 56, baseline_top(FACE_S, y), label, col_alpha(C_MUTED, a), ALIGN_LEFT);
	/* same ascent (font_data.h): label and value share one baseline */
	gfx_text(FACE_M, 176, baseline_top(FACE_M, y), text_fit(FACE_M, value, 248, fit, sizeof fit), col_alpha(vc, a), ALIGN_LEFT);
}

static void draw_system_panel(float a, float rise, unsigned acc) {
	char v[160], fw[16], cfw[64], how[64];
	card(40, 20, 439, 251, acc, a, rise);
	section(56, 36 + rise, "SYSTEM", a);
	float y = 50 + rise;
	int ram = device_ram_mb(dev.model);
	if (ram) snprintf(v, sizeof v, "%s  \xC2\xB7  %d MB", device_model_name(dev.model), ram);
	else snprintf(v, sizeof v, "%s", dev.emulator ? "Unknown (emulator?)" : "Unknown");
	sys_line(y, "Model", v, C_TEXT, a);
	device_firmware_text(dev.devkit, fw, sizeof fw);
	sys_line(y += 22, "Firmware", fw, C_TEXT, a);
	device_cfw_text(&dev, cfw, sizeof cfw);
	sys_line(y += 22, "CFW", cfw, C_TEXT, a);
	int perm = device_permanence(&dev, how, sizeof how);
	snprintf(v, sizeof v, "%s%s%s", perm == PERM_YES ? "Yes" : perm == PERM_NO ? "No" : "Not sure",
	         how[0] ? "  \xC2\xB7  " : "", how);
	sys_line(y += 22, "Permanent", v, perm == PERM_YES ? C_OK : C_TEXT2, a);
	if (dev.battery_percent >= 0)
		snprintf(v, sizeof v, "%d%%%s", dev.battery_percent, DEVICE_CHARGER(&dev) ? "  \xC2\xB7  charger connected" : "  \xC2\xB7  on battery");
	else snprintf(v, sizeof v, "%s", DEVICE_CHARGER(&dev) ? "No battery  \xC2\xB7  charger connected" : "Unknown");
	sys_line(y += 22, "Battery", v, C_TEXT2, a);
	if (dev.ms_total_mb > 0) { char f1[16], f2[16];
		snprintf(v, sizeof v, "%s free of %s", card_mb_text(f1, sizeof f1, dev.ms_free_mb), card_mb_text(f2, sizeof f2, dev.ms_total_mb)); }
	else snprintf(v, sizeof v, "unknown");
	sys_line(y += 22, "Memory Stick", v, C_TEXT2, a);
	y += 30;
	if (nsys_actions) {
		for (int i = 0; i < nsys_actions; i++) {
			float ry = y + i * 28;
			if (i == panel_row) {
				sel_row(52, ry, 376, 26, a);
			}
			snprintf(v, sizeof v, "%s  \xC2\xB7  %s %s", action_label(sys_actions[i]), sys_actions[i]->tool, sys_actions[i]->version);
			char fit[200];
			gfx_text(FACE_M, 66, baseline_mid(FACE_M, ry + 13), text_fit(FACE_M, v, 352, fit, sizeof fit),
			         col_alpha(i == panel_row ? C_TEXT : C_TEXT2, a), ALIGN_LEFT);
		}
		hint(ICON_CROSS, 232, 230 + rise, "Choose", a);
	} else {
		gfx_text(FACE_S, 56, baseline_top(FACE_S, y), "PSPURP on your PC reads this from the", col_alpha(C_MUTED, a), ALIGN_LEFT);
		gfx_text(FACE_S, 56, baseline_top(FACE_S, y + 19), "Memory Stick (device.json).", col_alpha(C_MUTED, a), ALIGN_LEFT);
	}
	hint(ICON_CIRCLE, 352, 230 + rise, "Back", a);
}

/* installers need the charger AND at least min_battery % (both, as the tools ask) */
static int battery_ok(const StagedItem *it) {
	return DEVICE_CHARGER(&dev) && dev.battery_percent >= it->min_battery;
}

static void draw_confirm_panel(float a, float rise, unsigned acc) {
	const StagedItem *it = confirm_item;
	if (!it) return;
	char v[200], fit[200];
	card(40, 20, 439, 251, TH_ERROR, a, rise);
	int persist = !strcmp(it->action, "persist");
	text_sh(FACE_L, 56, baseline_top(FACE_L, 32 + rise), persist ? "Make CFW permanent" : "Update CFW",
	        col_alpha(C_TEXT, a), ALIGN_LEFT);
	snprintf(v, sizeof v, "This starts %s %s. It changes the", it->tool, it->version);
	const char *generic[5] = {
		v,
		"PSP's system files. If the power is cut while it",
		"works, the PSP may no longer start.",
		"Follow its screens: it asks again before it",
		"writes. Keep the Memory Stick in.",
	};
	/* Infinity, as confirmed on a PSP Street with PRO 6.60: PRO Update first; Infinity's first run installs
	 * it, the second run's Configuration page picks the CFW; then a full power cycle */
	const char *infinity[5] = {
		v,
		"PSP's system files: don't cut the power.",
		"Run PRO Update first. The first run installs",
		"Infinity; start it again and pick PRO in its",
		"Configuration, then turn the PSP off and on.",
	};
	const char *const *lines = staged_is_updater(it) ? infinity : generic;
	float y = 64 + rise;
	for (int i = 0; i < 5; i++, y += 20)
		gfx_text(FACE_S, 56, baseline_top(FACE_S, y), text_fit(FACE_S, lines[i], 368, fit, sizeof fit),
		         col_alpha(i ? C_TEXT2 : C_TEXT, a), ALIGN_LEFT);
	y += 8;
	/* live values (polled every 0.5 s while this screen is open), each condition in its own colour */
	int ok = battery_ok(it);
	int chg = DEVICE_CHARGER(&dev), lvl = dev.battery_percent >= it->min_battery;
	if (dev.battery_percent >= 0) snprintf(v, sizeof v, "Battery %d%%", dev.battery_percent);
	else snprintf(v, sizeof v, "Battery unknown");
	gfx_text(FACE_M, 56, baseline_top(FACE_M, y), v, col_alpha(lvl ? C_OK : C_WARN, a), ALIGN_LEFT);
	gfx_text(FACE_M, 196, baseline_top(FACE_M, y), chg ? "Charger: connected" : "Charger: not connected",
	         col_alpha(chg ? C_OK : C_WARN, a), ALIGN_LEFT);
	if (!ok) {
		if (!chg && !lvl) snprintf(v, sizeof v, "Plug in the charger and charge to at least %d%%.", it->min_battery);
		else if (!chg) snprintf(v, sizeof v, "Plug in the charger (the battery level is fine).");
		else if (dev.battery_percent < 0) snprintf(v, sizeof v, "The battery level can't be read.");
		else snprintf(v, sizeof v, "Charge to at least %d%% (the charger is in).", it->min_battery);
		gfx_text(FACE_S, 56, baseline_top(FACE_S, y + 24), text_fit(FACE_S, v, 368, fit, sizeof fit), col_alpha(C_WARN, a), ALIGN_LEFT);
	} else
		hint(ICON_CROSS, 232, 230 + rise, "Start it", a);
	hint(ICON_CIRCLE, 352, 230 + rise, "Cancel", a);
}

/* "start it from the PSP menu yourself": shown when the installer can't be chain-loaded from here */
static void draw_howto_panel(float a, float rise) {
	const StagedItem *it = confirm_item;
	if (!it) return;
	char v[200], fit[200];
	const char *name = it->xmb_title[0] ? it->xmb_title : it->tool;
	card(40, 20, 439, 251, TH_ERROR, a, rise);
	snprintf(v, sizeof v, "Start %s from the PSP menu", name);
	gfx_text(FACE_L, 56, baseline_top(FACE_L, 32 + rise), text_fit(FACE_L, v, 368, fit, sizeof fit), col_alpha(C_TEXT, a), ALIGN_LEFT);
	char l2[120];
	const char *lines[6];
	int n = 0;
	if (staged_is_updater(it)) {
		/* Infinity steps, as confirmed on hardware (PSP Street, PRO, 6.60) */
		snprintf(l2, sizeof l2, "2. Game \xE2\x80\xBA Memory Stick \xE2\x80\xBA %s: installs it.", name);
		lines[n++] = "1. Run PRO Update (your CFW's installer) first.";
		lines[n++] = l2;
		lines[n++] = "3. Start it again. In Configuration, pick PRO";
		lines[n++] = "    with Cross.";
		lines[n++] = "4. Turn the PSP fully off and on.";
		lines[n++] = "It runs without Fast Recovery.";
	} else {
		snprintf(l2, sizeof l2, "Game \xE2\x80\xBA Memory Stick \xE2\x80\xBA %s", name);
		lines[n++] = "The launcher can't start it from here. In the";
		lines[n++] = "PSP menu open";
		lines[n++] = l2;
		lines[n++] = "and follow its screens.";
	}
	float y = 60 + rise;
	for (int i = 0; i < n; i++, y += 18)
		gfx_text(FACE_S, 56, baseline_top(FACE_S, y), text_fit(FACE_S, lines[i], 372, fit, sizeof fit),
		         col_alpha(i < 5 ? C_TEXT : C_TEXT2, a), ALIGN_LEFT);
	snprintf(v, sizeof v, "Charger in, battery at least %d%%.", it->min_battery);
	gfx_text(FACE_S, 56, baseline_top(FACE_S, 172 + rise), v, col_alpha(C_WARN, a), ALIGN_LEFT);
	if (howto_why[0])
		gfx_text(FACE_S, 56, baseline_top(FACE_S, 194 + rise), text_fit(FACE_S, howto_why, 368, fit, sizeof fit), col_alpha(C_MUTED, a), ALIGN_LEFT);
	hint(ICON_CIRCLE, 352, 230 + rise, "Back", a);
}

/* ---------------------------------------------------------------- Details › Controls (Square): the editor
 * The same editor as the HOME menu's Controls page (model: pspurp_ctl_edit.c, shared with pspurp-menu): a pixel
 * PSP map (the d-pad picks a button, Cross opens its action list), then Stick mode, Preset, Save as new preset,
 * Reset to Auto / default, System shortcuts. Changes stay in memory and are written when the page closes. */
#define CTL_DIR rootp("ms0:/PSP/PSPURP/controls")
#define CTL_PRESETS rootp("ms0:/PSP/PSPURP/controls/presets.cfg")
static int det_ctl;               /* the Controls page of the details panel is open */
static pspurp_controls det_c;     /* the mapping being edited */
static CtlEdit det_ed;
static char det_dir[360];         /* ms0:/PSP/GAME/PSPURP/games/<id> */

static const char *game_engine(const Game *g) {
	switch (g->sys) {
	case SYS_RPGMAKER: return "easyrpg";
	case SYS_PICO8: return "pico8";
	case SYS_BITSY: return "bitsy";
	case SYS_LOVE: return "love";
	case SYS_TIC80: return "tic80";
	case SYS_AGS: return "ags";
	case SYS_GODOT: return "godot";
	case SYS_GAMEMAKER: return "gamemaker";
	case SYS_GBA: case SYS_GBGBC: case SYS_NES: return "retro";
	default: return NULL;
	}
}

static int ctl_read(const char *path, char *buf, int max) {
	buf[0] = 0;
	FILE *f = fopen(path, "rb");
	if (!f) return -1;
	int n = (int)fread(buf, 1, max - 1, f);
	fclose(f);
	if (n < 0) n = 0;
	buf[n] = 0;
	return n;
}

static void open_controls(const Game *g) {
	char p[420];
	const char *eng = game_engine(g);
	snprintf(det_dir, sizeof det_dir, "%s/games/%s", own_dir, g->id);
	int own = pspurp_controls_load(&det_c, det_dir, eng);
	CtlEdit *e = &det_ed;
	memset(e, 0, sizeof *e);
	snprintf(e->engine, sizeof e->engine, "%s", det_c.engine[0] ? det_c.engine : eng ? eng : "");
	if (!strcasecmp(e->engine, "rpgmaker")) snprintf(e->engine, sizeof e->engine, "easyrpg");
	int n = ctl_read(CTL_PRESETS, e->presets, CE_PRESETS_MAX);
	e->presets_len = n > 0 ? n : 0;
	e->presets_full = n >= CE_PRESETS_MAX - 1;
	snprintf(p, sizeof p, "%s/actions-%s.txt", CTL_DIR, e->engine);
	e->has_actions_file = ctl_read(p, e->actions, CE_ACTIONS_MAX) > 0;
	snprintf(p, sizeof p, "%s/controls-auto.cfg", det_dir);
	if (ctl_read(p, e->out, CE_OUT_MAX) > 0) ce_set_auto(e, e->out);
	snprintf(p, sizeof p, "%s/controls-base.cfg", det_dir);
	if (ctl_read(p, e->out, CE_OUT_MAX) > 0) ce_set_base(e, e->out);
	snprintf(p, sizeof p, "%s/controls-seen.txt", det_dir);
	if (ctl_read(p, e->out, CE_OUT_MAX) > 0) ce_set_seen(e, e->out);
	snprintf(p, sizeof p, "%s/controls-used.txt", det_dir);
	if (ctl_read(p, e->out, CE_OUT_MAX) > 0) ce_set_used(e, e->out);
	snprintf(p, sizeof p, "%s/controls-game.txt", det_dir);
	if (ctl_read(p, e->out, CE_OUT_MAX) > 0) ce_set_game(e, e->out);
	if (!strcasecmp(e->engine, "retro")) {
		snprintf(p, sizeof p, "%s/controls-rmp.txt", det_dir);
		if (ctl_read(p, e->out, CE_OUT_MAX) > 0) ce_set_rmp(e, e->out);
	}
	e->out[0] = 0;
	ce_init(e, &det_c);
	logf_("controls %s: %s %s; editor %s, %d actions%s, %d presets, auto %d, base %d, seen %d, used %d, rmp %d, game %d (%d unmapped)", g->id,
	      own ? "controls.cfg" : "default", det_c.preset[0] ? det_c.preset : "-", e->engine, e->n_act,
	      e->has_actions_file ? "" : " (no actions file)", e->npl, e->has_auto, e->has_base, e->n_seen, e->n_used_raw, e->n_rmp,
	      e->n_game, ce_game_unmapped(e));
	det_ctl = 1;
	sfx_play(SFX_SELECT);
}

/* closes the page: one write per changed file (presets.cfg, controls.cfg, RetroArch .rmp files) */
static void ctl_leave(void) {
	if (!det_ctl) return;
	det_ctl = 0;
	CtlEdit *e = &det_ed;
	char p[420];
	if (e->saved_preset) {
		sceIoMkdir(rootp("ms0:/PSP/PSPURP"), 0777);
		sceIoMkdir(CTL_DIR, 0777);
		int r = pspurp_controls_write_file(CTL_PRESETS, e->presets, e->presets_len);
		logf_("controls: wrote %s/presets.cfg: %d (%d bytes)", CTL_DIR, r, e->presets_len);
		if (r >= 0) { char fl[PJ_LINE_MAX] = ""; pj_kv(fl, sizeof fl, "file", CTL_PRESETS); pj_kv(fl, sizeof fl, "by", "launcher"); jr_append("presets", fl); }
	}
	if (e->edits) {
		int n = pspurp_controls_format(&det_c, 0, e->out, CE_OUT_MAX);
		snprintf(p, sizeof p, "%s/controls.cfg", det_dir);
		int r = n < 0 ? -1 : pspurp_controls_write_file(p, e->out, n);
		logf_("controls: wrote %s: %d (%d bytes)", p, r, n);
		const char *gid = strrchr(det_dir, '/') ? strrchr(det_dir, '/') + 1 : "-";
		char fl[PJ_LINE_MAX];
		if (r >= 0) { fl[0] = 0; pj_kv(fl, sizeof fl, "game", gid); pj_kv(fl, sizeof fl, "file", p); pj_kv(fl, sizeof fl, "by", "launcher"); jr_append("controls", fl); }
		if (!strcasecmp(e->engine, "retro") && e->n_rmp) {
			n = ce_rmp_text(&det_c, e->out, CE_OUT_MAX);
			for (int i = 0; i < e->n_rmp; i++) {
				snprintf(p, sizeof p, "%s/%s", launch_root(), e->rmp[i]);
				r = pspurp_controls_write_file(p, e->out, n);
				logf_("controls: wrote %s: %d (%d bytes)", p, r, n);
				if (r >= 0) { fl[0] = 0; pj_kv(fl, sizeof fl, "game", gid); pj_kv(fl, sizeof fl, "file", p); pj_kv(fl, sizeof fl, "by", "launcher"); jr_append("controls", fl); }
			}
		}
	}
	e->saved_preset = e->edits = 0;
}

/* one key press for the editor (repeats for the d-pad), with the launcher's sounds */
static void ctl_input(unsigned pressed, int rep_ud, int rep_lr) {
	CtlEdit *e = &det_ed;
	unsigned k = pressed & (PSP_CTRL_CROSS | PSP_CTRL_CIRCLE | PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER | PSP_CTRL_SELECT);
	if (rep_ud) k |= rep_ud < 0 ? PSP_CTRL_UP : PSP_CTRL_DOWN;
	else if (rep_lr) k |= rep_lr < 0 ? PSP_CTRL_LEFT : PSP_CTRL_RIGHT;
	if (!k) return;
	int cur = e->cur, list = e->list, sel = e->list_sel, edits = e->edits, pl = e->pl_sel, saved = e->presets_len;
	int view = e->view, gsel = e->g_sel;
	int r = ce_key(e, k);
	if (r == CE_BACK) { ctl_leave(); sfx_play(SFX_BACK); return; }
	if (view != e->view) { sfx_play(SFX_SELECT); return; }
	if (gsel != e->g_sel) { sfx_play(SFX_MOVE); return; }
	if (e->msg_err) sfx_play(SFX_ERROR);
	else if (e->presets_len != saved || (k & PSP_CTRL_CROSS && edits != e->edits)) sfx_play(SFX_SELECT);
	else if (edits != e->edits || pl != e->pl_sel) sfx_play(SFX_TOGGLE);
	else if (list && !e->list) sfx_play(SFX_BACK);
	else if (!list && e->list) sfx_play(SFX_SELECT);
	else if (cur != e->cur || sel != e->list_sel) sfx_play(SFX_MOVE);
}

/* labels for the launcher font: the app's arrow glyphs (U+2190..2193) become words */
static void ctl_text(char *o, const char *s, int len) {
	static const char *const arrow[4] = { "Left", "Up", "Right", "Down" };
	int n = 0;
	for (const unsigned char *p = (const unsigned char *)s; *p && n < len - 1; p++) {
		if (p[0] == 0xE2 && p[1] == 0x86 && p[2] >= 0x90 && p[2] <= 0x93) {
			for (const char *w = arrow[p[2] - 0x90]; *w && n < len - 1; w++) o[n++] = *w;
			p += 2;
			continue;
		}
		o[n++] = (char)*p;
	}
	o[n] = 0;
}

/* a button's value: "Nothing", "(player default)", the actions file label of a single action, else the
 * built-in labels ("Space / Z") */
static void ctl_value(const char *v, char *o, int len) {
	char t[120];
	const char *p = v;
	pspurp_action a;
	int n = 0;
	if (!v[0]) { snprintf(o, len, "(player default)"); return; }
	if (!strcasecmp(v, "none")) { snprintf(o, len, "Nothing"); return; }
	while (pspurp_action_next(&p, &a)) n++;
	if (n == 1) ce_action_text(&det_ed, v, t, sizeof t);
	else pspurp_controls_label(v, t, sizeof t);
	ctl_text(o, t, len);
}

static int ctl_mapped(int i) { return strcasecmp(det_c.act[i], "none") != 0; }

/* 7x7 face-button symbols (bit 6 = left) */
static void ctl_sym(float x, float y, int which, uint32_t c) {
	static const unsigned char S[4][7] = {
		{ 0x08, 0x14, 0x14, 0x22, 0x22, 0x41, 0x7F },   /* triangle */
		{ 0x1C, 0x22, 0x41, 0x41, 0x41, 0x22, 0x1C },   /* circle */
		{ 0x41, 0x22, 0x14, 0x08, 0x14, 0x22, 0x41 },   /* cross */
		{ 0x7F, 0x41, 0x41, 0x41, 0x41, 0x41, 0x7F },   /* square */
	};
	for (int r = 0; r < 7; r++)
		for (int b = 0; b < 7; b++)
			if (S[which][r] & (0x40 >> b)) gfx_rect(x + b, y + r, 1, 1, c);
}

/* pixel PSP (left column): shoulders, d-pad, stick, screen with the stick mode, face buttons, Select / Start;
 * mapped buttons in the game's colour, unmapped ("none") muted, the selected one white in a 1 px frame */
static void draw_ctl_map(float x0, float y0, float a, unsigned acc, int sel) {
	uint32_t on = with_alpha(acc, a), off = col_alpha(C_MUTED, a), edge = col_alpha(C_EDGE, a), hi = col_alpha(C_TEXT, a);
	float w = 152, cx = x0 + w / 2;
	float bx[PCTL_N], by[PCTL_N], bw[PCTL_N], bh[PCTL_N];
#define AT(i, X, Y, W, H) (bx[i] = (X), by[i] = (Y), bw[i] = (W), bh[i] = (H))
#define COL(i) ((i) == sel ? hi : ctl_mapped(i) ? on : off)
	AT(PCTL_L, x0 + 6, y0, 30, 4);
	AT(PCTL_R, x0 + w - 36, y0, 30, 4);
	gfx_rect(bx[PCTL_L], by[PCTL_L], 30, 4, COL(PCTL_L));
	gfx_rect(bx[PCTL_R], by[PCTL_R], 30, 4, COL(PCTL_R));
	gfx_rrect(x0, y0 + 5, w, 64, 6, edge);
	gfx_rrect(x0 + 2, y0 + 7, w - 4, 60, 5, HEX(TH_BAR_BG, (int)(255 * a)));
	/* screen */
	gfx_rect(cx - 36, y0 + 12, 72, 42, edge);
	gfx_rect(cx - 35, y0 + 13, 70, 40, HEX(TH_BG, (int)(255 * a)));
	gfx_text(FACE_I, cx, baseline_mid(FACE_I, y0 + 26), "STICK", col_alpha(C_MUTED, a), ALIGN_CENTER);
	gfx_text(FACE_I, cx, baseline_mid(FACE_I, y0 + 38), ce_stick_label(det_c.stick), col_alpha(C_TEXT, a), ALIGN_CENTER);
	/* d-pad */
	float dx = x0 + 19, dy = y0 + 26;
	AT(PCTL_UP, dx - 3, dy - 11, 7, 8);
	AT(PCTL_DOWN, dx - 3, dy + 4, 7, 8);
	AT(PCTL_LEFT, dx - 11, dy - 3, 8, 7);
	AT(PCTL_RIGHT, dx + 4, dy - 3, 8, 7);
	for (int i = PCTL_UP; i <= PCTL_RIGHT; i++) gfx_rect(bx[i], by[i], bw[i], bh[i], COL(i));
	/* stick nub */
	gfx_rect(dx - 4, y0 + 48, 9, 9, edge);
	gfx_rect(dx - 3, y0 + 49, 7, 7, strcasecmp(det_c.stick, "off") ? on : off);
	/* face buttons */
	float fx = x0 + w - 23, fy = y0 + 23;
	AT(PCTL_TRIANGLE, fx, fy - 10, 7, 7);
	AT(PCTL_CIRCLE, fx + 10, fy, 7, 7);
	AT(PCTL_CROSS, fx, fy + 10, 7, 7);
	AT(PCTL_SQUARE, fx - 10, fy, 7, 7);
	ctl_sym(bx[PCTL_TRIANGLE], by[PCTL_TRIANGLE], 0, COL(PCTL_TRIANGLE));
	ctl_sym(bx[PCTL_CIRCLE], by[PCTL_CIRCLE], 1, COL(PCTL_CIRCLE));
	ctl_sym(bx[PCTL_CROSS], by[PCTL_CROSS], 2, COL(PCTL_CROSS));
	ctl_sym(bx[PCTL_SQUARE], by[PCTL_SQUARE], 3, COL(PCTL_SQUARE));
	/* select / start */
	AT(PCTL_SELECT, x0 + w - 36, y0 + 58, 9, 3);
	AT(PCTL_START, x0 + w - 23, y0 + 58, 9, 3);
	gfx_rect(bx[PCTL_SELECT], by[PCTL_SELECT], 9, 3, COL(PCTL_SELECT));
	gfx_rect(bx[PCTL_START], by[PCTL_START], 9, 3, COL(PCTL_START));
	if (sel >= 0 && sel < PCTL_N) gfx_frame(bx[sel] - 2, by[sel] - 2, bw[sel] + 4, bh[sel] + 4, 1, hi, 0, 0, 0);
#undef AT
#undef COL
}

#define CR_X 224                  /* right column */
#define CR_R 424
#define CR_LIST_Y 74              /* first list row (top) */
#define CR_LIST_P 13
#define CR_ROW_Y 104              /* first option row (top) */
#define CR_ROW_P 21

/* "Cross does" list (actions, or the fixed system shortcuts) in the right column */
static void draw_ctl_list(const CtlEdit *e, float a, float rise, unsigned acc) {
	char t[120], b[120], fit[160];
	if (e->list == CE_LIST_SYSTEM) snprintf(b, sizeof b, "SYSTEM (FIXED)");
	else snprintf(b, sizeof b, "%s DOES", pspurp_ctl_names[e->list_btn]);
	section(CR_X, 64 + rise, b, a);
	for (int r = 0; r < CE_LIST_VIS; r++) {
		int k = e->list_scroll + r, cur, tag;
		if (!ce_list_row(e, k, t, sizeof t, &cur, &tag)) break;
		ctl_text(b, t, sizeof b);
		float y = CR_LIST_Y + r * CR_LIST_P + rise;
		int sel = e->list == CE_LIST_PICK && k == e->list_sel;
		if (sel) sel_row(CR_X - 4, y, CR_R - CR_X + 2, CR_LIST_P, a);
		if (cur) gfx_rect(CR_X - 9, y + 5, 3, 3, with_alpha(acc, a));
		float tw = tag ? 128 : 178;
		gfx_text(FACE_S, CR_X + 10, baseline_mid(FACE_S, y + CR_LIST_P / 2.0f), text_fit(FACE_S, b, tw, fit, sizeof fit),
		         col_alpha(sel || cur || e->list == CE_LIST_SYSTEM ? C_TEXT : C_TEXT2, a), ALIGN_LEFT);
		/* seen: the game polled it while playing (no button sends it); used: detection says the game reads it */
		if (tag) gfx_text(FACE_I, CR_R - 4, baseline_mid(FACE_I, y + CR_LIST_P / 2.0f), tag == CE_TAG_SEEN ? "IN PLAY" : "GAME USES",
		                  tag == CE_TAG_SEEN ? with_alpha(acc, a) : col_alpha(C_TEXT2, a), ALIGN_RIGHT);
	}
	if (e->list_n > CE_LIST_VIS) {   /* scrollbar */
		float th = CE_LIST_VIS * CR_LIST_P, bh = th * CE_LIST_VIS / e->list_n;
		if (bh < 8) bh = 8;
		int ms = e->list_n - CE_LIST_VIS;
		float by = CR_LIST_Y + rise + (th - bh) * e->list_scroll / ms;
		gfx_rect(429, CR_LIST_Y + rise, 2, th, HEX(TH_SEL, (int)(255 * a)));
		gfx_rect(429, by, 2, bh, with_alpha(acc, a));
	}
}

/* the selected button's action + the option rows */
static void draw_ctl_rows(const CtlEdit *e, float a, float rise, unsigned acc) {
	static const char *const names[] = { "Stick mode", "Preset", "Save as new preset", "Reset to Auto", "System shortcuts" };
	char v[160], fit[200];
	int btn = e->cur < PCTL_N ? e->cur : e->last_btn, on_map = e->cur < PCTL_N;
	gfx_text(FACE_S, CR_X, baseline_mid(FACE_S, 64 + rise), pspurp_ctl_glyphs[btn], col_alpha(on_map ? C_ACCENT : C_MUTED, a), ALIGN_LEFT);
	ctl_value(ce_value(e, btn), v, sizeof v);   /* a Godot button controls.cfg leaves empty: the game's own map */
	text_sh(FACE_M, CR_X, baseline_top(FACE_M, 72 + rise), text_fit(FACE_M, v, CR_R - CR_X, fit, sizeof fit),
	        col_alpha(on_map ? C_TEXT : C_TEXT2, a), ALIGN_LEFT);
	gfx_rect(CR_X, 96 + rise, CR_R - CR_X, 1, HEX(TH_SEL, (int)(255 * a)));
	for (int r = 0; r < CE_CURSORS - CE_ROW_STICK; r++) {
		int row = CE_ROW_STICK + r, sel = e->cur == row;
		float y = CR_ROW_Y + r * CR_ROW_P + rise, mid = y + (CR_ROW_P - 2) / 2.0f;
		if (sel) sel_row(CR_X - 4, y, CR_R - CR_X + 8, CR_ROW_P - 2, a);
		const char *name = row == CE_ROW_RESET && !e->has_auto ? "Reset to default" : names[r];
		gfx_text(FACE_S, CR_X + 10, baseline_mid(FACE_S, mid), name, col_alpha(sel ? C_TEXT : C_TEXT2, a), ALIGN_LEFT);
		v[0] = 0;
		if (row == CE_ROW_STICK) snprintf(v, sizeof v, "%s", ce_stick_label(det_c.stick));
		else if (row == CE_ROW_PRESET) ctl_text(v, e->npl ? e->pl[e->pl_sel].name : "-", sizeof v);
		else if (row == CE_ROW_SYSTEM) snprintf(v, sizeof v, "Locked");
		if (!v[0]) continue;
		int arrows = sel && (row == CE_ROW_STICK || row == CE_ROW_PRESET);
		float vr = CR_R - (arrows ? 10 : 2), vmax = row == CE_ROW_PRESET ? 96 : 70;
		const char *vt = text_fit(FACE_S, v, vmax, fit, sizeof fit);
		gfx_text(FACE_S, vr, baseline_mid(FACE_S, mid), vt,
		         row == CE_ROW_SYSTEM ? col_alpha(C_MUTED, a) : sel ? with_alpha(acc, a) : col_alpha(C_TEXT2, a), ALIGN_RIGHT);
		if (arrows) {   /* pixel arrows either side of the value */
			float lx = vr - text_width(FACE_S, vt) - 7, rx = CR_R - 5;
			int cy = (int)mid;
			for (int i = 0; i < 3; i++) {
				gfx_rect(lx + i, cy - i, 1, 2 * i + 1, col_alpha(C_ACCENT, a));
				gfx_rect(rx + 2 - i, cy - i, 1, 2 * i + 1, col_alpha(C_ACCENT, a));
			}
		}
	}
}

/* Select view: the game's controls (itch page, detection, seen in play), each with the PSP buttons sending it now;
 * Cross picks the button (CE_LIST_BIND) */
#define GV_Y 70
#define GV_P 16
static void draw_ctl_game(const Game *g, const CtlEdit *e, float a, float rise, unsigned acc) {
	char name[32], verb[32], btns[64], b[160], fit[200];
	int src, st;
	uint32_t warn = HEX(TH_WARN, (int)(255 * a));
	if (e->list == CE_LIST_BIND) {
		ctl_text(b, e->game[e->g_sel].name, sizeof b);
		snprintf(fit, sizeof fit, "%s%s%s", b, e->game[e->g_sel].verb[0] ? " - " : "", e->game[e->g_sel].verb);
		section(56, 50 + rise, "SEND IT WITH", a);
		text_sh(FACE_M, 424, baseline_mid(FACE_M, 50 + rise), text_fit(FACE_M, fit, 230, b, sizeof b), col_alpha(C_TEXT, a), ALIGN_RIGHT);
		for (int r = 0; r < CE_LIST_VIS; r++) {
			int k = e->list_scroll + r, cur, tag;
			if (!ce_list_row(e, k, btns, sizeof btns, &cur, &tag)) break;
			ctl_text(b, btns, sizeof b);
			float y = GV_Y - 4 + r * 14 + rise;
			int sel = k == e->list_sel;
			if (sel) sel_row(52, y, 376, 14, a);
			if (cur) gfx_rect(47, y + 5, 3, 3, with_alpha(acc, a));
			gfx_text(FACE_S, 66, baseline_mid(FACE_S, y + 7), text_fit(FACE_S, b, 350, fit, sizeof fit),
			         col_alpha(sel || cur ? C_TEXT : C_TEXT2, a), ALIGN_LEFT);
		}
		return;
	}
	section(56, 50 + rise, "GAME CONTROLS", a);
	int bad = ce_game_unmapped(e);
	if (!e->n_game) snprintf(b, sizeof b, "Nothing known yet");
	else if (bad) snprintf(b, sizeof b, "%d not mapped", bad);
	else snprintf(b, sizeof b, "All mapped");
	gfx_text(FACE_S, 424, baseline_mid(FACE_S, 50 + rise), b, bad ? warn : col_alpha(C_MUTED, a), ALIGN_RIGHT);
	if (!e->n_game) {
		gfx_text(FACE_S, 56, baseline_top(FACE_S, 80 + rise), "PSPURP on your PC lists the game's controls here", col_alpha(C_TEXT2, a), ALIGN_LEFT);
		gfx_text(FACE_S, 56, baseline_top(FACE_S, 99 + rise), "after Detect, or keys it asks for while you play.", col_alpha(C_TEXT2, a), ALIGN_LEFT);
		return;
	}
	gfx_text(FACE_I, 66, baseline_mid(FACE_I, GV_Y - 6 + rise), "THE GAME EXPECTS", col_alpha(C_MUTED, a), ALIGN_LEFT);
	gfx_text(FACE_I, 424, baseline_mid(FACE_I, GV_Y - 6 + rise), "PSP BUTTON NOW", col_alpha(C_MUTED, a), ALIGN_RIGHT);
	for (int r = 0; r < CE_GAME_VIS; r++) {
		int k = e->g_scroll + r;
		if (!ce_game_row(e, k, name, sizeof name, verb, sizeof verb, btns, sizeof btns, &src, &st)) break;
		float y = GV_Y + r * GV_P + rise, mid = y + GV_P / 2.0f;
		int sel = k == e->g_sel;
		if (sel) sel_row(52, y, 376, GV_P - 1, a);
		/* name (+ the game's word, muted) | where it comes from (tiny) | buttons, or NOT MAPPED */
		ctl_text(b, name, sizeof b);
		float x = 66 + gfx_text(FACE_S, 66, baseline_mid(FACE_S, mid), text_fit(FACE_S, b, 130, fit, sizeof fit),
		                        col_alpha(sel ? C_TEXT : C_TEXT2, a), ALIGN_LEFT);
		if (verb[0]) gfx_text(FACE_S, x + 6, baseline_mid(FACE_S, mid), text_fit(FACE_S, verb, 226 - x, fit, sizeof fit),
		                      col_alpha(C_MUTED, a), ALIGN_LEFT);
		const char *sw = src & CE_SRC_ITCH ? "ITCH" : src & CE_SRC_SEEN ? "PLAY" : "CODE";
		gfx_text(FACE_I, 236, baseline_mid(FACE_I, mid), sw, col_alpha(C_MUTED, a * 0.8f), ALIGN_LEFT);
		if (st == CE_GAME_NONE) text_sh(FACE_S, 424, baseline_mid(FACE_S, mid), "NOT MAPPED", warn, ALIGN_RIGHT);
		else {
			ctl_text(b, btns, sizeof b);
			if (st == CE_GAME_PARTIAL) { int n = (int)strlen(b); snprintf(b + n, sizeof b - n, " (some)"); }
			gfx_text(FACE_S, 424, baseline_mid(FACE_S, mid), text_fit(FACE_S, b, 150, fit, sizeof fit),
			         st == CE_GAME_PARTIAL ? warn : with_alpha(acc, a), ALIGN_RIGHT);
		}
	}
	if (e->n_game > CE_GAME_VIS) {   /* scrollbar */
		float th = CE_GAME_VIS * GV_P, bh = th * CE_GAME_VIS / e->n_game;
		int ms = e->n_game - CE_GAME_VIS;
		gfx_rect(431, GV_Y + rise, 2, th, HEX(TH_SEL, (int)(255 * a)));
		gfx_rect(431, GV_Y + rise + (th - bh) * e->g_scroll / ms, 2, bh, with_alpha(acc, a));
	}
}

static void draw_controls_page(const Game *g, float a, float rise, unsigned acc) {
	const CtlEdit *e = &det_ed;
	char fit[200], b[200];
	if (e->view == CE_VIEW_GAME) {
		draw_ctl_game(g, e, a, rise, acc);
		const char *msg = e->msg;
		if (msg[0]) gfx_text(FACE_S, 56, baseline_mid(FACE_S, 230 + rise), text_fit(FACE_S, msg, 168, fit, sizeof fit), with_alpha(acc, a), ALIGN_LEFT);
		else if (e->list) gfx_text(FACE_S, 56, baseline_mid(FACE_S, 230 + rise), "Replaces what it did", col_alpha(C_MUTED, a), ALIGN_LEFT);
		else {
			float w = btn_pill(FACE_I, "SELECT", 56, 230 + rise, col_alpha(C_MUTED, a), ALIGN_LEFT);
			gfx_text(FACE_S, 56 + w + 6, baseline_mid(FACE_S, 230 + rise), "Button map", col_alpha(C_MUTED, a), ALIGN_LEFT);
		}
		if (e->n_game) hint(ICON_CROSS, 232, 230 + rise, e->list ? "Set" : "Set button", a);
		hint(ICON_CIRCLE, 330, 230 + rise, e->list ? "Cancel" : "Back", a);
		return;
	}
	section(56, 50 + rise, "CONTROLS", a);
	const char *src = e->edits ? "Edited" : det_c.source == PCTL_SRC_GAME ? "This game's own" : "Default";
	gfx_text(FACE_S, 424, baseline_mid(FACE_S, 50 + rise), src,
	         e->edits || det_c.source == PCTL_SRC_GAME ? with_alpha(acc, a) : col_alpha(C_MUTED, a), ALIGN_RIGHT);
	/* left: title, preset, map, the keys the game also uses */
	text_sh(FACE_M, 56, baseline_top(FACE_M, 64 + rise), text_fit(FACE_M, g->title, 152, fit, sizeof fit), col_alpha(C_TEXT, a), ALIGN_LEFT);
	ctl_text(b, det_c.name[0] ? det_c.name : det_c.preset[0] ? det_c.preset : "No mapping", sizeof b);
	gfx_text(FACE_S, 56, baseline_top(FACE_S, 82 + rise), text_fit(FACE_S, b, 152, fit, sizeof fit), col_alpha(C_TEXT2, a), ALIGN_LEFT);
	int sel = e->list == CE_LIST_PICK ? e->list_btn : e->list ? -1 : e->cur < PCTL_N ? e->cur : -1;
	draw_ctl_map(56, 104 + rise, a, acc, sel);
	if (e->n_game && !e->list) {   /* the game view's summary, and how to get there */
		int bad = ce_game_unmapped(e);
		if (bad) snprintf(b, sizeof b, "%d game control%s not mapped", bad, bad == 1 ? "" : "s");
		else snprintf(b, sizeof b, "Game controls all mapped");
		if (text_width(FACE_S, b) > 152) snprintf(b, sizeof b, bad ? "%d not mapped" : "All mapped", bad);
		gfx_text(FACE_S, 56, baseline_top(FACE_S, 182 + rise), b, bad ? HEX(TH_WARN, (int)(255 * a)) : col_alpha(C_MUTED, a), ALIGN_LEFT);
		float w = btn_pill(FACE_I, "SELECT", 56, 205 + rise, col_alpha(C_MUTED, a), ALIGN_LEFT);
		gfx_text(FACE_S, 56 + w + 6, baseline_mid(FACE_S, 205 + rise), "Game controls", col_alpha(C_TEXT2, a), ALIGN_LEFT);
	} else if (e->n_seen) {
		int n = snprintf(b, sizeof b, "Game also uses: ");
		for (int k = 0; k < e->n_seen && n < (int)sizeof b - 30; k++) {
			char t[32];
			ce_seen_text(e, k, t, sizeof t);
			n += snprintf(b + n, sizeof b - n, "%s%s", k ? ", " : "", t);
		}
		ctl_text(fit, b, sizeof fit);
		/* two lines of 152 px, broken after a comma */
		int cut = (int)strlen(fit);
		while (cut > 0 && text_width(FACE_S, fit) > 152) {
			while (cut > 0 && fit[cut] != ',') cut--;
			if (cut <= 0) break;
			char keep = fit[cut + 1];
			fit[cut + 1] = 0;
			int ok = text_width(FACE_S, fit) <= 152;
			fit[cut + 1] = keep;
			if (ok) break;
			cut--;
		}
		if (cut > 0 && fit[cut] == ',' && text_width(FACE_S, fit) > 152) {
			fit[cut + 1] = 0;
			gfx_text(FACE_S, 56, baseline_top(FACE_S, 182 + rise), fit, with_alpha(acc, a), ALIGN_LEFT);
			const char *rest = fit + cut + 2;
			gfx_text(FACE_S, 56, baseline_top(FACE_S, 198 + rise), text_fit(FACE_S, rest, 152, b, sizeof b), with_alpha(acc, a), ALIGN_LEFT);
		} else
			gfx_text(FACE_S, 56, baseline_top(FACE_S, 182 + rise), text_fit(FACE_S, fit, 152, b, sizeof b), with_alpha(acc, a), ALIGN_LEFT);
	} else if (!strcasecmp(e->engine, "retro")) {
		snprintf(b, sizeof b, e->n_rmp ? "RetroArch remap files too" : "No RetroArch remap files");
		gfx_text(FACE_S, 56, baseline_top(FACE_S, 182 + rise), b, col_alpha(C_MUTED, a), ALIGN_LEFT);
	}
	gfx_rect(CR_X - 10, 60 + rise, 1, 160, HEX(TH_SEL, (int)(255 * a)));
	if (e->list) draw_ctl_list(e, a, rise, acc);
	else draw_ctl_rows(e, a, rise, acc);
	/* footer: the last action's message, else what the keys do here */
	const char *left = "", *xl = 0, *ol = "Back";
	if (e->list == CE_LIST_PICK) { xl = "Set"; ol = "Cancel"; left = e->list_n > CE_LIST_VIS ? "L / R page" : ""; }
	else if (e->list) left = "These can't change";
	else if (e->cur < PCTL_N) { xl = "Change"; left = "D-pad: pick a button"; }
	else if (e->cur == CE_ROW_STICK) { xl = "Next"; left = "Left / Right: stick mode"; }
	else if (e->cur == CE_ROW_PRESET) { xl = "Use it"; left = "Left / Right: choose"; }
	else if (e->cur == CE_ROW_SAVE) xl = "Save";
	else if (e->cur == CE_ROW_RESET) { xl = "Reset"; left = e->has_auto ? "To the detected mapping" : "To the engine default"; }
	else xl = "Show";
	if (e->msg[0]) gfx_text(FACE_S, 56, baseline_mid(FACE_S, 230 + rise), text_fit(FACE_S, e->msg, 168, fit, sizeof fit),
	                        with_alpha(e->msg_err ? TH_ERROR : acc, a), ALIGN_LEFT);
	else if (left[0]) gfx_text(FACE_S, 56, baseline_mid(FACE_S, 230 + rise), text_fit(FACE_S, left, 168, fit, sizeof fit),
	                           col_alpha(C_MUTED, a), ALIGN_LEFT);
	if (xl) hint(ICON_CROSS, 232, 230 + rise, xl, a);
	hint(ICON_CIRCLE, 330, 230 + rise, ol, a);
}

/* Settings list geometry: group headers (16 px) before each group's first row, rows of 18 px, in a 142 px window
 * above the help line; the window scrolls (eased) to keep the selected row, and its group header when it is the
 * group's first row, in view */
#define SET_VIEW_Y 60
#define SET_VIEW_H 142
#define SET_ROW_H 18
#define SET_HEAD_H 16
static float set_from, set_to;
static unsigned set_t0;
static int set_snap = 1;   /* next settings_scroll() jumps (the panel just opened) */
static int settings_row_y(int r) {   /* content y of row r */
	int g = 0;
	while (g + 1 < SETTINGS_GROUPS && SET_GROUP[g + 1].first <= r) g++;
	return (g + 1) * SET_HEAD_H + r * SET_ROW_H;
}
static int settings_content_h(void) { return settings_row_y(SETTINGS_ROWS - 1) + SET_ROW_H; }
static float settings_scroll(void) {
	float cur = set_from + (set_to - set_from) * ease_out((now_ms - set_t0) / 140.0f);
	int r = panel_row < 0 ? 0 : panel_row >= SETTINGS_ROWS ? SETTINGS_ROWS - 1 : panel_row, first = 0;
	for (int g = 0; g < SETTINGS_GROUPS; g++) first |= SET_GROUP[g].first == r;
	float want = set_to, lo = settings_row_y(r) - (first ? SET_HEAD_H : 0), hi = settings_row_y(r) + SET_ROW_H;
	float mx = settings_content_h() - SET_VIEW_H;
	if (r == SETTINGS_ROWS - 1) hi = settings_content_h();
	if (lo < want) want = lo;
	if (hi > want + SET_VIEW_H) want = hi - SET_VIEW_H;
	if (want > mx) want = mx;
	if (want < 0) want = 0;
	if (set_snap) { set_snap = 0; set_from = set_to = cur = want; set_t0 = now_ms - 1000; }
	else if (want != set_to) { set_from = cur; set_to = want; set_t0 = now_ms; }
	return cur;
}

static void draw_panel(void) {
	float a = panel_alpha();
	float rise = 12 * (1 - a);
	gfx_rect(0, 0, SCR_W, SCR_H, HEX(TH_BG, (int)(150 * a)));
	/* scrim as a 1-in-2 pixel scanline over the home screen */
	for (int y = 0; y < SCR_H; y += 2) gfx_rect(0, y, SCR_W, 1, HEX(TH_SHADOW, (int)(60 * a)));
	const Game *g = cur_game();
	unsigned acc = g ? game_rgb(g) : TH_ACCENT;
	char buf[200], fit[200];
	if (panel == P_DETAILS && det_ctl && g) {
		card(40, 32, 439, 247, acc, a, rise);
		draw_controls_page(g, a, rise, acc);
	} else if (panel == P_DETAILS) {
		card(40, 32, 439, 247, acc, a, rise);
		section(56, 50 + rise, "SORT BY", a);
		section(232, 50 + rise, "DETAILS", a);
		static const char *S4[] = {"Recently played", "Title", "Recently added", "System"};
		for (int i = 0; i < SORT_COUNT; i++) {
			float y = 68 + i * 28 + rise;
			if (i == panel_row) {
				sel_row(52, y, 160, 26, a);
			}
			gfx_text(FACE_M, 66, baseline_mid(FACE_M, y + 13), S4[i], col_alpha(i == panel_row ? C_TEXT : C_TEXT2, a), ALIGN_LEFT);
		}
		if (g) {
			text_sh(FACE_L, 232, baseline_top(FACE_L, 68 + rise), text_fit(FACE_L, g->title, 196, fit, sizeof fit), col_alpha(C_TEXT, a), ALIGN_LEFT);
			const char *lines[5];
			char l3[64], l4[64];
			lines[0] = game_long(g);
			lines[1] = g->info;
			if (g->added) date_text(g->added, l3, sizeof l3); else l3[0] = 0;
			lines[2] = l3;
			if (g->played) when_text(g->played, l4, sizeof l4, "Played"); else snprintf(l4, sizeof l4, "Never played");
			lines[3] = l4;
			lines[4] = g->save_state == 1 ? "Saved game" : g->save_state == 0 ? "No saved game" : "";
			int k = 0;
			for (int i = 0; i < 5; i++) {
				if (!lines[i][0]) continue;
				uint32_t c = i == 0 ? with_alpha(acc, a) : col_alpha(C_TEXT2, a);
				gfx_text(FACE_M, 232, baseline_top(FACE_M, 102 + 22 * k + rise), text_fit(FACE_M, lines[i], 196, fit, sizeof fit), c, ALIGN_LEFT);
				k++;
			}
		}
		hint(ICON_CROSS, 232, 230 + rise, "Apply", a);
		hint(ICON_CIRCLE, 316, 230 + rise, "Close", a);
		if (g) hint(ICON_SQUARE, 56, 230 + rise, "Controls", a);
	} else if (panel == P_SETTINGS) {
		card(40, 32, 439, 247, acc, a, rise);
		section(56, 50 + rise, "SETTINGS", a);
		gfx_text(FACE_I, 56 + text_width(FACE_D, "SETTINGS") + 8, baseline_mid(FACE_I, 50 + rise), "v" PSPURP_VERSION, col_alpha(C_MUTED, a), ALIGN_LEFT);
		hint(ICON_CIRCLE, 360, 50 + rise, "Close", a);
		static const char *ROWS[SETTINGS_ROWS] = {
			[SR_BADGES] = "Show system badges", [SR_SOUNDS] = "Interface sounds", [SR_LOGO] = "Show the phoenix logo",
			[SR_P8BTN] = "PICO-8 buttons", [SR_USB] = "Connect as USB drive", [SR_USB_AUTO] = "PC link when the cable is in",
			[SR_WIFI] = "WiFi link (cable out)", [SR_CLOCK] = "Sync clock with PC", [SR_DEV] = "Developer mode",
			[SR_DEBUG] = "Detailed logs", [SR_RELOAD] = "Reload library", [SR_SYSTEM] = "System"};
		const char *HELP[SETTINGS_ROWS] = {
			[SR_BADGES] = "System name on each cover.",
			[SR_SOUNDS] = "Soft blips when you move, choose and go back.",
			[SR_LOGO] = "The phoenix next to PSPURP in the top bar.",
			[SR_P8BTN] = st.p8_primary ? "Cross = PICO-8 O (primary), Circle = PICO-8 X."
			                           : "Cross = PICO-8 X, Circle = PICO-8 O, as printed.",
			[SR_USB] = "USB drive now, for big copies. Eject: back to the link.",
			[SR_USB_AUTO] = "Cable in: PSPURP on your PC syncs without USB mode.",
			[SR_WIFI] = "Cable out: link to PSPURP on your PC over WiFi.",
			[SR_CLOCK] = "PSPURP on your PC sets the PSP's clock and time zone.",
			[SR_DEV] = "Link with shell, console and crash logs. L+R+Select.",
			[SR_DEBUG] = "Launcher and players log more. On in developer mode.",
			[SR_RELOAD] = "Read the library from the Memory Stick again.",
			[SR_SYSTEM] = "Model, firmware, CFW, battery, CFW installers.",
		};
		float top = SET_VIEW_Y + (int)rise, off = settings_scroll();
		if (settings_content_h() > SET_VIEW_H) {   /* pixel scrollbar: the list is taller than its window */
			float bh = SET_VIEW_H * SET_VIEW_H / (float)settings_content_h();
			float by = top + (SET_VIEW_H - bh) * off / (settings_content_h() - SET_VIEW_H);
			gfx_rect(432, top, 2, SET_VIEW_H, HEX(TH_SEL, (int)(255 * a)));
			gfx_rect(432, (int)by, 2, (int)bh, col_alpha(C_ACCENT, a));
		}
		gfx_scissor(42, (int)top, 396, SET_VIEW_H);
		for (int gi = 0; gi < SETTINGS_GROUPS; gi++) {
			float hy = top + settings_row_y(SET_GROUP[gi].first) - SET_HEAD_H - off;
			if (hy + SET_HEAD_H < top || hy > top + SET_VIEW_H) continue;
			float mid = hy + SET_HEAD_H / 2.0f + 1, lw = text_width(FACE_D, SET_GROUP[gi].label);
			section(56, mid, SET_GROUP[gi].label, a);
			gfx_rect(56 + lw + 6, (int)mid, 368 - lw - 6, 1, HEX(TH_SEL, (int)(255 * a)));
		}
		for (int i = 0; i < SETTINGS_ROWS; i++) {
			float y = top + settings_row_y(i) - off;
			if (y + SET_ROW_H < top || y > top + SET_VIEW_H) continue;
			if (i == panel_row) sel_row(52, y, 376, SET_ROW_H, a);
			gfx_text(FACE_M, 66, baseline_mid(FACE_M, y + SET_ROW_H / 2.0f), ROWS[i], col_alpha(i == panel_row ? C_TEXT : C_TEXT2, a), ALIGN_LEFT);
			const char *v = i == SR_BADGES ? (st.badges ? "On" : "Off") : i == SR_SOUNDS ? (st.sounds ? "On" : "Off")
			              : i == SR_LOGO ? (st.logo ? "On" : "Off")
			              : i == SR_USB_AUTO ? (st.link_auto ? "On" : "Off") : i == SR_WIFI ? (wifilink_wanted() ? (wifilink_loaded() ? "On (running)" : "On") : "Off") : i == SR_CLOCK ? (st.clock_sync ? "On" : "Off") : i == SR_DEV ? (dev_on ? "On" : "Off")
			              : i == SR_DEBUG ? (dev_on ? "On (developer mode)" : st.debug ? "On" : "Off")
			              : i == SR_P8BTN ? (st.p8_primary ? "Primary on Cross" : "Match symbols")
			              : i == SR_SYSTEM ? device_model_name(dev.model) : NULL;
			if (v) gfx_text(FACE_M, 416, baseline_mid(FACE_M, y + SET_ROW_H / 2.0f), v, col_alpha(C_MUTED, a), ALIGN_RIGHT);
		}
		gfx_scissor_off();
		if (panel_row >= 0 && panel_row < SETTINGS_ROWS)
			gfx_text(FACE_S, 56, baseline_mid(FACE_S, 210 + rise), text_fit(FACE_S, HELP[panel_row], 368, fit, sizeof fit),
			         col_alpha(C_ACCENT, a), ALIGN_LEFT);
		gfx_rect(56, 219 + rise, 368, 1, HEX(TH_SEL, (int)(255 * a)));
		int nsys = 0;
		for (int f = 0; f < SYS_COUNT; f++) nsys += filter_count(f) > 0;
		char l3[200];
		/* "Memory Stick · 1.2 GB free of 3.7 GB · 14 games, 6 systems"; the label goes first when that is too wide */
		for (int lab = 1; lab >= 0; lab--) {
			snprintf(l3, sizeof l3, "%s%s%s%d game%s, %d system%s", ms_free[0] && lab ? "Memory Stick  \xC2\xB7  " : "",
			         ms_free, ms_free[0] ? "  \xC2\xB7  " : "Library  \xC2\xB7  ", lib.count, lib.count == 1 ? "" : "s", nsys,
			         nsys == 1 ? "" : "s");
			if (text_width(FACE_S, l3) <= 368) break;
		}
		gfx_text(FACE_S, 56, 236 + rise, text_fit(FACE_S, l3, 368, fit, sizeof fit), col_alpha(C_MUTED, a), ALIGN_LEFT);
	} else if (panel == P_SYSTEM) {
		draw_system_panel(a, rise, acc);
	} else if (panel == P_CONFIRM) {
		draw_confirm_panel(a, rise, acc);
	} else if (panel == P_HOWTO) {
		draw_howto_panel(a, rise);
	} else if (panel == P_SYNC) {
		/* post-sync summary: headline (wrapped to 2 lines), then a short scrollable list of titles */
		const SyncSummary *sm = &sync_sum;
		card(40, 40, 439, 231, sm->problems ? TH_ERROR : TH_EDGE, a, rise);
		section(56, 57 + rise, sm->problems ? "SYNCED WITH PROBLEMS" : "SYNCED", a);
		hint(ICON_CIRCLE, 368, 57 + rise, "OK", a);
		/* headline minus its first word, split at a " · " so it fits 368 px per line */
		const char *hb = strstr(sm->headline, "\xC2\xB7");
		char l1[200] = "", l2[200] = "";
		if (hb) {
			hb += 3;
			while (*hb == ' ') hb++;
			snprintf(l1, sizeof l1, "%s", hb);
			while (text_width(FACE_M, l1) > 368) {
				char *cut = NULL, *p = l1;
				while ((p = strstr(p, " \xC2\xB7 "))) { cut = p; p += 3; }
				if (!cut) break;
				char tail[200];
				snprintf(tail, sizeof tail, "%s%s%s", cut + 4, l2[0] ? " \xC2\xB7 " : "", l2);
				snprintf(l2, sizeof l2, "%s", tail);
				*cut = 0;
			}
		} else snprintf(l1, sizeof l1, "Nothing changed");
		text_sh(FACE_M, 56, baseline_top(FACE_M, 70 + rise), text_fit(FACE_M, l1, 368, fit, sizeof fit), col_alpha(C_TEXT, a), ALIGN_LEFT);
		if (l2[0]) text_sh(FACE_M, 56, baseline_top(FACE_M, 87 + rise), text_fit(FACE_M, l2, 368, fit, sizeof fit), col_alpha(C_TEXT, a), ALIGN_LEFT);
		gfx_rect(56, 108 + rise, 368, 1, HEX(TH_SEL, (int)(255 * a)));
		static const char *MARK[] = {"+", "~", "\xE2\x80\x93", "\xC2\xBB", "!", "\xC2\xB7"};
		static const char *KIND[] = {"added", "updated", "removed", "to PC", "problem", ""};
		const unsigned KC[] = {TH_OK, TH_ACCENT, TH_WARN, TH_TEXT2, TH_ERROR, TH_DIM};
		const int VIS = 6;
		for (int i = 0; i < VIS && sync_scroll + i < sync_nrows; i++) {
			int r = sync_scroll + i, li = sync_rows[r].li, k = sm->line[li].kind;
			float y = baseline_top(FACE_S, 114 + i * 17 + rise);
			const char *s = sm->line[li].text + sync_rows[r].off;
			if (!sync_rows[r].off) gfx_text(FACE_S, 60, y, MARK[k], with_alpha(KC[k], a), ALIGN_LEFT);
			/* problems and notes are sentences: the full width (the "!" mark and colour already say problem),
			 * wrapped to a second row (sync_layout) */
			int wide = k == SL_PROBLEM || k == SL_NOTE;
			char part[sizeof sm->line[0].text];
			if (sync_rows[r].len >= 0) { snprintf(part, sizeof part, "%.*s", sync_rows[r].len, s); s = part; }
			gfx_text(FACE_S, 74, y, text_fit(FACE_S, s, wide ? SYNC_WIDE_W : 280, fit, sizeof fit), col_alpha(k == SL_NOTE ? C_TEXT2 : C_TEXT, a), ALIGN_LEFT);
			if (!wide) gfx_text(FACE_S, 420, y, KIND[k], with_alpha(KC[k], a), ALIGN_RIGHT);
		}
		if (!sm->nlines) gfx_text(FACE_S, 60, baseline_top(FACE_S, 114 + rise), "No games changed.", col_alpha(C_MUTED, a), ALIGN_LEFT);
		if (sync_nrows > VIS) {   /* pixel scrollbar */
			int th = 100, tw = 3, x = 428, y0 = 114 + (int)rise;
			gfx_rect(x, y0, tw, th, HEX(TH_SEL, (int)(255 * a)));
			int kh = th * VIS / sync_nrows, ky = y0 + (th - kh) * sync_scroll / (sync_nrows - VIS);
			gfx_rect(x, ky, tw, kh, col_alpha(C_ACCENT, a));
		}
		/* auto-close countdown: a thin bar that empties over 4 s, until a scroll stops it */
		if (!sync_touched && !panel_closing) {
			float left = 1 - clamp01((now_ms - panel_t0) / 4000.0f);
			gfx_rect(42, 229 + rise, (int)(396 * left), 1, col_alpha(C_ACCENT, a));
		}
	} else if (panel == P_ERROR) {
		card(40, 76, 439, 195, TH_ERROR, a, rise);
		gfx_rrect(56, 89 + rise, 14, 14, 3, col_alpha(C_WARN, a));
		gfx_rect(62, 92 + rise, 2, 5, HEX(TH_BG, (int)(255 * a)));
		gfx_rect(62, 99 + rise, 2, 2, HEX(TH_BG, (int)(255 * a)));
		text_sh(FACE_L, 78, baseline_top(FACE_L, 88 + rise), text_fit(FACE_L, err_title, 346, fit, sizeof fit), col_alpha(C_TEXT, a), ALIGN_LEFT);
		gfx_text(FACE_M, 56, baseline_top(FACE_M, 120 + rise), text_fit(FACE_M, err_what, 368, fit, sizeof fit), col_alpha(C_TEXT2, a), ALIGN_LEFT);
		/* middle-ellipsize the path: keep the start and the last two parts */
		const char *p = err_path;
		if (text_width(FACE_S, p) > 368) {
			const char *tail = p + strlen(p);
			int slashes = 0;
			while (tail > p && slashes < 2) { tail--; if (*tail == '/') slashes++; }
			char head[64];
			snprintf(head, sizeof head, "%.*s", (int)(strchr(p, '/') ? strchr(p, '/') - p + 5 : 10), p);
			snprintf(buf, sizeof buf, "%s\xE2\x80\xA6%s", head, tail);
			p = text_fit(FACE_S, buf, 368, fit, sizeof fit);
		}
		gfx_text(FACE_S, 56, baseline_mid(FACE_S, 156 + rise), p, col_alpha(C_MUTED, a), ALIGN_LEFT);
		hint(ICON_CIRCLE, 352, 178 + rise, "Back", a);
	}
}

/* ---------------------------------------------------------------- memory stick space */
static void read_ms_space(void) {
	struct { unsigned max_clusters, free_clusters, max_sectors, sector_size, sectors_per_cluster; } info;
	void *p = &info;
	memset(&info, 0, sizeof info);
	ms_free[0] = 0;
	if (sceIoDevctl(launch_root(), 0x02425818, &p, sizeof p, NULL, 0) < 0) return;
	double cl = (double)info.sector_size * info.sectors_per_cluster;
	double fr = info.free_clusters * cl / (1024.0 * 1024), tot = info.max_clusters * cl / (1024.0 * 1024);
	char f1[16], f2[16];
	snprintf(ms_free, sizeof ms_free, "%s free of %s", card_mb_text(f1, sizeof f1, fr), card_mb_text(f2, sizeof f2, tot));
}

/* ---------------------------------------------------------------- launching */
static void open_panel(int p, int row) {
	ctl_leave();   /* the Controls page writes its changes whenever the panel changes or closes */
	sfx_play(p == P_ERROR ? SFX_ERROR : panel && !panel_closing ? SFX_SELECT : SFX_OPEN);
	if (p == P_SETTINGS && (panel != P_SETTINGS || panel_closing)) set_snap = 1;
	panel = p;
	panel_closing = 0;
	panel_row = row;
	panel_t0 = now_ms;
}
static void close_panel(void) {
	if (!panel || panel_closing) return;
	ctl_leave();
	sfx_play(SFX_CLOSE);
	panel_closing = 1;
	panel_t0 = now_ms;
}

static void show_error(const Game *g, const char *what, const char *path) {
	logf_("error %s: %s %s", g->id, what, path ? path : "");
	log_flush();
	snprintf(err_title, sizeof err_title, "Can't start %s", g->title);
	snprintf(err_what, sizeof err_what, "%s", what);
	snprintf(err_path, sizeof err_path, "%s", path ? path : "");
	open_panel(P_ERROR, 0);
}

static int xfer_copying(void);
static void show_toast(const char *msg);
static void try_start(void) {
	Game *g = cur_game();
	if (!g) return;
	if (xfer_copying()) {   /* a game start would LoadExec and cut the PC's copy off */
		sfx_play(SFX_ERROR);
		show_toast("Wait until the copy from the PC is done");
		return;
	}
	if (!g->eboot[0] || !path_exists(g->eboot)) { show_error(g, "Player missing", g->eboot); return; }
	if (g->nargs && strchr(g->args[0], ':') && !path_exists(g->args[0])) {
		/* folders: stat of "dir/" fails on some firmwares; try without the slash */
		char p[300];
		snprintf(p, sizeof p, "%s", g->args[0]);
		size_t l = strlen(p);
		while (l > 1 && p[l - 1] == '/') p[--l] = 0;
		if (!path_exists(p)) { show_error(g, "File missing", g->args[0]); return; }
	}
	starting = 1;
	start_t0 = now_ms;
}

/* state.txt (settings, last game, played times): a write the card guard refused (memory floor, a lock that stayed
 * busy) is not lost: state_dirty makes the main loop write it again */
static int state_dirty;
static unsigned state_retry_t;
static int state_store(void) {
	int r = state_save(&st, &lib, state_path);
	if (r < 0 && !state_dirty) logf_("state: state.txt not written (%d), trying again", r);
	else if (r >= 0 && state_dirty) logf_("state: state.txt written on a retry");
	state_dirty = r < 0;
	state_retry_t = ms_now();
	return r;
}

static void do_launch(void) {
	Game *g = cur_game();
	g->played = (unsigned)time(NULL);
	snprintf(st.last, sizeof st.last, "%s", g->id);
	state_store();
	jr_state(1);
	run_begin(g);   /* the saves as they are now (compared at the next launcher start) */
	/* the HOME menu loads the everyday link into the game when it is up with the cable in */
	link_marker(devlink_loaded() && !devlink_dev_mode() && (sceUsbGetState() & USB_ST_CABLE) != 0);
	sfx_shutdown();   /* free the audio channel for the player */
	/* the display freezes during LoadExec: both buffers hold the final frame */
	for (int i = 0; i < 2; i++) { gfx_begin(0xFF000000); draw_home(); gfx_end(); }
	covers_shutdown();
	self_follow();   /* the player returns to own_eboot: the folder may have moved since the start */
	const char *argv[MAX_ARGS + 2];
	int argc = 0;
	argv[argc++] = g->argv0;
	for (int i = 0; i < g->nargs; i++) argv[argc++] = g->args[i];
	argv[argc++] = own_eboot;
	logf_("launch %s: %s argv0=%s arg1=%s return=%s", g->id, g->eboot, argv[0], g->nargs ? g->args[0] : "-", own_eboot);
	log_flush();   /* before LoadExec: nothing after this point runs on success */
	char err[300];
	launch_exec(own_dir, g->eboot, argv, argc, err, sizeof err);
	/* only here on failure */
	sceIoRemove(RUN_PATH);
	if (sfx_init() == 0) sfx_enable(st.sounds);
	starting = 0;
	covers_init(&lib, lib_dir);
	show_error(g, "The player did not start", err);
}

/* Starts a CFW installer the PC app staged. The installer itself asks before it writes anything.
 * An updater-type EBOOT (Infinity in PSP/GAME/UPDATE) is refused as a game (XMB 80020148): it goes through
 * SystemCtrl's sctrlKernelLoadExecVSHWithApitype with the memory-stick updater apitype, or not at all
 * (then the user is told to start it from the Game menu). Other installers (CustomIPL) are homebrew. */
static void start_installer(const StagedItem *it) {
	char err[300];
	int updater = staged_is_updater(it);
	logf_("installer %s %s %s: %s (%s, battery %d, ac %d, charging %d)", it->action, it->tool, it->version, it->eboot,
	      updater ? "updater" : "homebrew", dev.battery_percent, dev.ac_power, dev.battery_charging);
	howto_why[0] = 0;
	sfx_shutdown();
	if (updater && !device_can_load_exec_apitype()) {
		/* nothing to chain-load with: never fall back to a game-mode start (refused for updaters) */
		logf_("installer: SystemCtrl sctrlKernelLoadExecVSHWithApitype missing, not chain-loading; showing Game menu steps");
		snprintf(howto_why, sizeof howto_why, "(No updater start in this custom firmware.)");
		open_panel(P_HOWTO, 0);
		return;
	}
	for (int i = 0; i < 2; i++) { gfx_begin(HEX(BG_BOTTOM, 255)); draw_message("Starting the installer\xE2\x80\xA6", it->tool); gfx_end(); }
	covers_shutdown();
	if (updater) {
		int r = 0;
		logf_("installer: sctrlKernelLoadExecVSHWithApitype(0x%X, %s, key updater)", APITYPE_MS_UPDATER, it->eboot);
		device_load_exec_apitype(APITYPE_MS_UPDATER, it->eboot, "updater", &r);
		/* only here when it was refused */
		logf_("installer: sctrlKernelLoadExecVSHWithApitype returned %08X; showing Game menu steps", (unsigned)r);
		snprintf(howto_why, sizeof howto_why, "(The updater start failed: error %08X.)", (unsigned)r);
	} else {
		log_flush();
		launch_exec(own_dir, it->eboot, (const char *const[]){it->eboot}, 1, err, sizeof err);
		logf_("installer failed: %s", err);
		snprintf(howto_why, sizeof howto_why, "(It did not start from the launcher.)");
	}
	covers_init(&lib, lib_dir);
	open_panel(P_HOWTO, 0);
}

/* ---------------------------------------------------------------- Connect to PC (USB mass storage) */
/* While connected the PC owns the Memory Stick: no ms0: access at all (no covers, logs, state, saves checks).
 * It ends when the PC lets go (eject / power-off: the host connection drops), the cable is pulled, or
 * Circle (twice while the PC still has it). Then the library is read again and the home screen shows it. */
static unsigned usb_t0, usb_poll_t, usb_warn_t;
static int power_locked;
static int usb_host_seen, usb_lost, usb_last_st = -1;
static char usb_why[64];
static int usb_remote;   /* this export was asked for by the PC (developer mode, "storage open" over host0:) */

static void usb_auto_arm(void) {
	/* the PC link's cable watch: the bus driver only (no storage modules), so the cable bit can be read */
	if (usb_watch_start() < 0) logf_("usb: cable watch unavailable: %s", usb_error());
}

/* ---- the PC must not rewrite files in the running launcher's own folder during the export ----
 * PSP/GAME/PSPURP/ holds the running EBOOT (the firmware keeps it open) and its directory; files the PC
 * rewrote there (EBOOT.PBP, pspurp.json) lost their cluster chains after the session. So the launcher writes
 * PSP/PSPURP/usb_session.txt before the export; while it exists the PC app puts every file meant for
 * PSP/GAME/PSPURP/<name> into PSP/PSPURP/pending/<name> instead. After the export (ms0: assigned again) the
 * launcher moves them into place itself and restarts if its EBOOT changed. */
#define USB_SESSION rootp("ms0:/PSP/PSPURP/usb_session.txt")
#define USB_PENDING rootp("ms0:/PSP/PSPURP/pending")
#define REMOTE_SEQ rootp("ms0:/PSP/PSPURP/remote_seq.txt")   /* developer mode: last "storage open" seq handled */

static int usb_session_write(void) {
	sceIoMkdir(rootp("ms0:/PSP/PSPURP"), 0777);
	FILE *f = fopen(USB_SESSION, "w");
	if (!f) return -1;
	fprintf(f, "launcher-connect %lu\nwrite PSP/GAME/PSPURP/<file> as PSP/PSPURP/pending/<file>\n", (unsigned long)time(NULL));
	int ok = fclose(f) == 0;
	sceIoSync(launch_root(), 0);
	return ok ? 0 : -1;
}

#define PENDING_LOG logf_
#include "pspurp_pending.h"   /* move_file, pending_put, pending_old_recover */

/* 1 when both files exist with the same size and bytes */
static int same_file(const char *a, const char *b) {
	SceIoStat sa, sb;
	if (sceIoGetstat(a, &sa) < 0 || sceIoGetstat(b, &sb) < 0 || sa.st_size != sb.st_size) return 0;
	SceUID fa = sceIoOpen(a, PSP_O_RDONLY, 0), fb = sceIoOpen(b, PSP_O_RDONLY, 0);
	int same = fa >= 0 && fb >= 0;
	static char ba[16384], bb[16384];
	while (same) {
		int na = sceIoRead(fa, ba, sizeof ba), nb = sceIoRead(fb, bb, sizeof bb);
		if (na != nb || na < 0) same = 0;
		else if (na == 0) break;
		else if (memcmp(ba, bb, na)) same = 0;
	}
	if (fa >= 0) sceIoClose(fa);
	if (fb >= 0) sceIoClose(fb);
	return same;
}

/* ---- PSPURP itself updated during the export? ----
 * The launcher's own folder comes through pending/ (above). The HOME menu plugin and the CFW plugin lists are
 * written in place by the PC (SEPLUGINS/): their size + modification time are noted before the export and
 * compared after it. Any change there, or any launcher file from pending/ other than the app's manifest
 * (pspurp.json, rewritten by every sync), restarts the launcher: the new EBOOT runs and the firmware loads the
 * new plugin fresh, so nothing keeps running on files rewritten underneath it. Otherwise only the library is
 * read again. */
#define SELF_N 3
static const char *const self_rel[SELF_N] = {"SEPLUGINS/pspurp_menu.prx", "SEPLUGINS/game.txt", "SEPLUGINS/PLUGINS.TXT"};
static struct { int ok; SceOff size; ScePspDateTime mtime; } self_was[SELF_N];
static void self_path(char *out, int n, int i) {
	const char *c = strchr(own_dir, ':');
	int dev = c ? (int)(c - own_dir) + 1 : 0;
	snprintf(out, n, "%.*s/%s", dev, own_dir, self_rel[i]);
}
static void self_snapshot(void) {
	for (int i = 0; i < SELF_N; i++) {
		char p[340];
		SceIoStat st;
		memset(&st, 0, sizeof st);
		self_path(p, sizeof p, i);
		self_was[i].ok = sceIoGetstat(p, &st) >= 0;
		self_was[i].size = st.st_size;
		self_was[i].mtime = st.sce_st_mtime;
	}
}
/* appends the changed names to why; returns how many changed */
static int self_changed(char *why, int n) {
	int k = 0;
	for (int i = 0; i < SELF_N; i++) {
		char p[340];
		SceIoStat st;
		memset(&st, 0, sizeof st);
		self_path(p, sizeof p, i);
		int ok = sceIoGetstat(p, &st) >= 0;
		if (ok == self_was[i].ok && (!ok || (st.st_size == self_was[i].size &&
		    !memcmp(&st.sce_st_mtime, &self_was[i].mtime, sizeof st.sce_st_mtime)))) continue;
		k++;
		int l = strlen(why);
		snprintf(why + l, n - l, "%s%s", l ? ", " : "", strrchr(self_rel[i], '/') + 1);
	}
	return k;
}

/* returns 1 when PSPURP's own files came in (new EBOOT or other launcher files, not just the manifest);
 * why (may be NULL) gets their names. Each file goes in via pending_put (old one aside until the new one is in);
 * a cut-off apply is put right by pending_old_recover (here and at boot) */
static int usb_apply_pending_why(char *why, int wn) {
	int new_eboot = 0;
	pending_old_recover(own_dir);
	SceUID d = sceIoDopen(USB_PENDING);
	if (d >= 0) {
		SceIoDirent e;
		char names[16][64];
		int n = 0;
		memset(&e, 0, sizeof e);
		while (n < 16 && sceIoDread(d, &e) > 0) {
			if (!FIO_S_ISDIR(e.d_stat.st_mode) && e.d_name[0] != '.' && strlen(e.d_name) < 64) snprintf(names[n++], 64, "%s", e.d_name);
			memset(&e, 0, sizeof e);
		}
		sceIoDclose(d);
		for (int i = 0; i < n; i++) {
			char src[200], dst[340];
			snprintf(src, sizeof src, "%s/%s", USB_PENDING, names[i]);
			snprintf(dst, sizeof dst, "%s/%s", own_dir, names[i]);
			int eb = !strcasecmp(names[i], "EBOOT.PBP");
			if (eb && same_file(src, dst)) {   /* the running launcher again: nothing to restart for */
				sceIoRemove(src);
				logf_("usb: pending %s is the running launcher, dropped", names[i]);
				continue;
			}
			/* the running EBOOT stays as EBOOT.PBP.old; other files' .upd-old goes once the new one is in */
			int r = pending_put(src, dst, eb);
			if (r < 0) continue;
			if (strcasecmp(names[i], "pspurp.json")) {
				new_eboot = 1;
				int l = why ? (int)strlen(why) : 0;
				if (why) snprintf(why + l, wn - l, "%s%s", l ? ", " : "", names[i]);
			}
		}
		sceIoRmdir(USB_PENDING);
	}
	sceIoRemove(USB_SESSION);
	sceIoSync(launch_root(), 0);
	return new_eboot;
}
static int usb_apply_pending(void) { return usb_apply_pending_why(NULL, 0); }

static void usb_enter(const char *why) {
	wifilink_stop();
	if (usb_mode) return;
	if (strcmp(launch_root(), "ms0:")) {
		/* USB storage here exports the Memory Stick (msstor), not the PSP Go's internal storage PSPURP runs from */
		logf_("usb: not on %s (%s): USB storage only exports the Memory Stick", launch_root(), why);
		if (!strcmp(why, "menu") || !strcmp(why, "pc request")) {
			snprintf(err_title, sizeof err_title, "Can't connect as a USB drive");
			snprintf(err_what, sizeof err_what, "PSPURP is on the PSP Go's internal storage.");
			snprintf(err_path, sizeof err_path, "Use Settings \xE2\x80\xBA USB Connection on the XMB instead.");
			open_panel(P_ERROR, 0);
		}
		return;
	}
	jr_state(1);
	logf_("usb: connect (%s), state %03X", why, usb_state());
	if (lib.count) state_store();
	for (int i = 0; i < 2; i++) { gfx_begin(HEX(BG_BOTTOM, 255)); draw_message("Connecting to PC\xE2\x80\xA6", ""); gfx_end(); }
	covers_shutdown();   /* the cover loader reads ms0: */
	saves_quiesce();     /* so does the saves lookup thread */
	if (usb_session_write() < 0) logf_("usb: could not write %s", USB_SESSION);
	self_snapshot();
	log_flush();   /* the stick goes to the PC next: the lines from here wait in the ring */
	log_block = 1;
	/* developer mode: the remote-input poller off host0: before PSPLink's link is stopped (it waits 1.5 s of
	 * live link again after the pause) */
	pspurp_remote_pause(1);
	link_hook_wait();   /* no hello / journal copy still reading the stick */
	sceKernelDelayThread(150000);
	int r = usb_connect();
	if (r >= 0) {
		/* no sleep while the PC owns the stick: power switch and auto sleep (ticked in the loop) */
		int pl = scePowerLock(0);
		power_locked = pl >= 0;
		logf_("usb: power lock %08X", (unsigned)pl);
	}
	if (r < 0) {
		log_block = 0;
		pspurp_remote_pause(0);
		usb_remote = 0;
		sceIoRemove(USB_SESSION);
		logf_("usb: connect failed: %s [%s]", usb_error(), usb_trace());
		covers_init(&lib, lib_dir);
		snprintf(err_title, sizeof err_title, "Can't connect to PC");
		snprintf(err_what, sizeof err_what, "USB mode did not start (%s).", usb_error());
		snprintf(err_path, sizeof err_path, "Use Settings \xE2\x80\xBA USB Connection on the XMB instead.");
		open_panel(P_ERROR, 0);
		return;
	}
	usb_mode = 1;
	usb_t0 = usb_poll_t = now_ms;
	usb_host_seen = usb_lost = 0;
	usb_warn_t = 0;
	usb_last_st = -1;
	usb_why[0] = 0;
	logf_("usb: active, state %03X [%s]", usb_state(), usb_trace());
}

/* last_sync.json (PC app, last step of every sync): shown once per stamp, after USB or at start-up */
static void sync_check(void) {
	SyncSummary *sm = &sync_sum;
	int r = syncsum_load(rootp(SYNCSUM_PATH), sm);
	if (r < 0) { if (r == -2) logf_("sync: last_sync.json unreadable"); return; }
	if (!strcmp(sm->stamp, st.sync_stamp)) return;
	logf_("sync: summary %s: %s", sm->stamp, sm->headline);
	snprintf(st.sync_stamp, sizeof st.sync_stamp, "%s", sm->stamp);
	state_store();
	sync_layout();
	sync_scroll = sync_touched = 0;
	now_ms = ms_now();   /* at start-up the frame clock has not run yet: the 4 s start now */
	open_panel(P_SYNC, 0);
	sfx_play(sm->problems ? SFX_ERROR : SFX_CONNECT);
}

/* before the restart into an updated PSPURP: no USB function or driver may stay started across the LoadExec
 * (after one that did, the state read 221 at boot and the next sleep never woke) */
static void usb_stop_for_restart(void) {
	char b[200];
	pspurp_remote_pause(1);
	int s = usb_stop_all(b, sizeof b, 1500);
	logf_("usb: stopped for the restart: %s%s", b, (s & USB_ST_ACTIVATED) ? " (still active, restarting anyway)" : "");
}

static int boot_loadexec;   /* started by a LoadExec (argc > 1: a game returning, the update restart, devboot), not the XMB */
static void usb_leave(const char *why) {
	if (!usb_mode) return;
	for (int i = 0; i < 2; i++) { gfx_begin(HEX(BG_BOTTOM, 255)); draw_message("Finishing\xE2\x80\xA6", "Reading the Memory Stick"); gfx_end(); }
	usb_disconnect();
	if (power_locked) { scePowerUnlock(0); power_locked = 0; }
	logf_("usb: off (%s) after %u s, state %03X [%s]%s%s", why, (now_ms - usb_t0) / 1000, usb_state(), usb_trace(),
	      usb_error()[0] ? ", " : "", usb_error());
	if (usb_ms_lost()) {
		/* ms0: did not come back: touching it now could write through a stale view. Stay off it for good. */
		for (;;) {
			gfx_begin(HEX(BG_BOTTOM, 255));
			draw_message("Memory Stick not available", "Turn the PSP off and on again (hold POWER up).");
			gfx_end();
			if (exit_requested) sceKernelExitGame();
		}
	}
	/* The stick is assigned again, but the PSP's FAT driver (fatms) did not start over: the free-cluster count
	 * stays what it was before the PC's writes (seen 2026-12-04: the launcher showed the old free space until it
	 * was restarted), so its allocator state survives sceIoUnassign / sceIoAssign too, and a write now could take
	 * clusters the PC just filled. A user-mode EBOOT has no call that makes fatms re-read the FAT, so: no write
	 * of any kind from here (log, pending files, state, journal); restart the launcher at once. The LoadExec
	 * reboots the kernel and fatms mounts the card fresh; the new launcher finds usb_session.txt / pending/ and
	 * finishes the session at boot (as after a HOME exit while connected). The lines since the export stay in the
	 * RAM ring and are lost with it; the new launcher logs the restart. */
	{
		logf_("usb: off: restarting before any Memory Stick write (fresh FAT mount)");
		char err[200];
		usb_stop_for_restart();
		self_exec("pspurp-return=usb", err, sizeof err, 0);
		logf_("usb: restart after the session failed (%s): carrying on with the stick as assigned", err);
		if (devlink_loaded()) { char b[160]; usb_hostfs_start(b, sizeof b); logf_("usb: PSPLink link back: %s", b); }
	}
	usb_mode = 0;
	log_block = 0;
	usb_remote = 0;
	pspurp_remote_pause(0);   /* PSPLink's link is back (developer mode) */
	log_flush();   /* the lines kept while connected */
	char upd[160] = "";
	int self_upd = usb_apply_pending_why(upd, sizeof upd);
	self_upd += self_changed(upd, sizeof upd);
	if (self_upd) {
		/* the PC updated PSPURP itself: start the new launcher (and a freshly loaded menu plugin); state is
		 * saved, it comes back on the same game */
		logf_("usb: PSPURP updated (%s), restarting", upd);
		if (lib.count) state_store();
		char err[200];
		usb_stop_for_restart();
		log_flush();
		self_exec("pspurp-return=update", err, sizeof err, 1);
		logf_("usb: restart failed: %s", err);
		if (devlink_loaded()) { char b[160]; usb_hostfs_start(b, sizeof b); logf_("usb: PSPLink link back: %s", b); }
		pspurp_remote_pause(0);
	} else if (boot_loadexec && usb_mods_loaded()) {
		/* the USB storage modules stay loaded until the next LoadExec, and in a launcher a LoadExec started (not
		 * the XMB) the next sleep with them loaded never woke: a fresh launcher, without them */
		logf_("usb: storage modules loaded in a LoadExec-started launcher: restarting (sleep-safe)");
		if (lib.count) state_store();
		char err[200];
		usb_stop_for_restart();
		log_flush();
		self_exec("pspurp-return=usb", err, sizeof err, 1);
		logf_("usb: restart failed: %s", err);
		if (devlink_loaded()) { char b[160]; usb_hostfs_start(b, sizeof b); logf_("usb: PSPLink link back: %s", b); }
		pspurp_remote_pause(0);
	}
	/* everything the PC may have changed: library, covers, device report, staged installers */
	load_library();
	covers_init(&lib, lib_dir);
	refresh_device();
	save_checked_for = -1;
	logf_("library %d after USB: %d games, last=%s", lib_status, lib.count, st.last);
	jr_acks(0);   /* a journal.ack the PC wrote to the stick */
	card_id_read();
	/* no link (it had failed): the PC may have put it back during the session: try again, no second storage
	 * fallback until the cable was out */
	if (!devlink_loaded() && link_failed) { link_failed = 0; link_fb_armed = 0; logf_("link: retry after the USB session"); }
	sync_check();
}

/* once per frame while connected; returns 1 when it ended */
static int usb_frame(unsigned pressed) {
	if (pressed & PSP_CTRL_CIRCLE) {
		if (!usb_host_seen || (usb_warn_t && now_ms - usb_warn_t < 4000)) { usb_leave("circle"); return 1; }
		usb_warn_t = now_ms;
	}
	if (now_ms - usb_poll_t < 100) return 0;
	usb_poll_t = now_ms;
	int s = usb_state();
	unsigned ev = usb_events();
	if (s != usb_last_st || ev) logf_("usb: state %03X events %08X", s, ev);
	usb_last_st = s;
	if ((s & USB_ST_HOST) && !usb_host_seen) sfx_play(SFX_CONNECT);
	if (s & USB_ST_HOST) usb_host_seen = 1;
	/* two polls in a row, so a bus reset while the PC mounts does not end it */
	int gone = !(s & USB_ST_CABLE) ? 1 : (usb_host_seen && !(s & USB_ST_HOST)) ? 2 : 0;
	usb_lost = gone ? usb_lost + 1 : 0;
	if (usb_lost >= 3) { usb_leave(gone == 1 ? "cable unplugged" : "PC ejected"); return 1; }
	return 0;
}

/* Connected to PC: one framed panel centred in the band between the top bar (y 49) and the footer
 * (y 236), like the other themed screens: plug icon, title, status, help line; hint centred in the footer */
static void draw_usb(void) {
	draw_background();
	draw_wordmark(1);
	const int px = 24, pw = 432, ph = 150, py = 49 + (236 - 49 - ph) / 2;   /* 67..216 */
	gfx_frame(px, py, pw, ph, 2, C_EDGE, C_PANEL, 4, HEX(TH_SHADOW, 170));
	gfx_rect(px + 2, py + 2, pw - 4, 1, HEX(TH_SEL, 255));
	/* a plug: two prongs into a body, cable below (46 px tall, 1 px hard shadow) */
	unsigned c = TH_ACCENT;
	float pulse = usb_host_seen ? 1 : 0.55f + 0.45f * (0.5f + 0.5f * sinf((now_ms - usb_t0) / 300.0f));
	pulse = (int)(pulse * 4 + 0.5f) / 4.0f;   /* stepped, like a pixel-art blink */
	int iy = py + 17;   /* 17 px above the prongs, ~17 px under the help line */
	gfx_rect(225, iy + 13, 32, 24, HEX(TH_SHADOW, 255));
	gfx_rrect(222, iy + 10, 36, 26, 4, with_alpha(c, pulse));
	gfx_rect(229, iy, 6, 10, with_alpha(c, pulse));
	gfx_rect(245, iy, 6, 10, with_alpha(c, pulse));
	gfx_rect(237, iy + 36, 6, 10, with_alpha(c, pulse));
	/* the title follows the state: the PC has not taken the drive yet = waiting (the status says what is on) */
	int conn = usb_host_seen || usb_remote;
	text_sh(FACE_L, 240, baseline_top(FACE_L, iy + 56), conn ? "Connected to PC" : "Waiting for the PC", C_TEXT, ALIGN_CENTER);
	/* the PSP can't see the PC's reads/writes (usbstor reports no activity: state stays 222, no events),
	 * so the connected state gets a gentle "ready" animation instead of a fake progress: three pixel
	 * dots stepping after the status line */
	const char *stl = usb_remote ? "Don't unplug the cable" : usb_host_seen ? "Your PC can sync now" : "USB drive mode is on";
	float sw = text_width(FACE_M, stl), sx = (int)(240 - (sw + 24) / 2);
	gfx_text(FACE_M, sx, baseline_top(FACE_M, iy + 80), stl, usb_host_seen ? C_TEXT : C_TEXT2, ALIGN_LEFT);
	for (int i = 0; i < 3; i++) {
		int on = (int)((now_ms - usb_t0) / (usb_host_seen ? 400 : 250)) % 4 == i;
		gfx_rect(sx + sw + 5 + i * 7, iy + 89, 3, 3, on ? C_ACCENT : HEX(TH_SEL, 255));
	}
	int warn = usb_warn_t && now_ms - usb_warn_t < 4000;
	const char *l2 = warn ? "The PC still has it. Press Circle again to leave anyway."
	               : usb_remote ? "When you are done, click Eject in PSPURP on your PC."
	                            : "When you are done, eject the PSP on your PC.";
	char fit[200];
	gfx_text(FACE_S, 240, baseline_top(FACE_S, iy + 104), text_fit(FACE_S, l2, pw - 24, fit, sizeof fit),
	         warn ? C_WARN : C_MUTED, ALIGN_CENTER);
	float hw = 19 + text_width(FACE_S, "Disconnect");
	hint(ICON_CIRCLE, (int)(240 - hw / 2), 254, "Disconnect", 1);
}

/* ---------------------------------------------------------------- developer "PC control" mode */
static char toast[96];
static unsigned toast_t0, combo_t0;
static int combo_done;

static void show_toast(const char *msg) { snprintf(toast, sizeof toast, "%s", msg); toast_t0 = now_ms; }

/* developer mode as the user set it (dev.txt); PSPLink itself stays loaded until PSPURP restarts.
 * Cable rules: dev mode on = the cable is PC control (PSPLink); "Connect when the cable is plugged in" is
 * skipped then, and Settings > Connect to PC switches the link to storage for the sync and back after. */
/* owner start / stop: not in launcher.log any more (one card write per button burst all session long, 2026-12-05
 * lost-free-space hunt: no periodic card writes in normal use); the PC tools read host0:/pspurp-owner */
static void owner_log_line(const char *what) { (void)what; }

static int boot_usb_reset;   /* the boot found USB active and stopped it */
static void dev_start(int from_combo) {
	char dir[200], err[160];
	if (!devlink_wanted(own_dir, dir, sizeof dir)) return;
	if (usb_mode) return;
	if (devlink_loaded() && !devlink_dev_mode()) { self_restart("pspurp-return=dev", "developer mode on, the everyday link is loaded"); return; }
	int r = devlink_load(dir, err, sizeof err);
	if (r < 0) { logf_("dev: %s", err); show_toast(err); link_failed = 1; snprintf(link_err, sizeof link_err, "%s", err); return; }
	logf_("dev: %s loaded from %s%s", devlink_name(), dir, devlink_resident() ? " (already running)" : "");
	if (boot_usb_reset && devlink_resident() && !(usb_state_raw() & USB_ST_ACTIVATED)) {
		/* PSPLink did not start fresh, so it will not bring its link up itself after the boot reset */
		char b[160];
		usb_hostfs_start(b, sizeof b);
		logf_("usb: PSPLink link started after the boot reset: %s", b);
	}
	{ DeviceInfo d2; d2 = dev; device_poll_power(&d2);
	  logf_("dev: power after PSPLink: battery %d%%, ac %d, charging %d, usb %03X", d2.battery_percent, d2.ac_power,
	        d2.battery_charging, usb_state_raw()); }
	pspurp_remote_set_game("launcher", "launcher");
	pspurp_remote_set_log(owner_log_line);
	remote_seq_restore();
	pspurp_remote_set_link_up(wifilink_connected);   /* host0: over WiFi too (wifi_watch starts pspurp_wnet) */
	pspurp_remote_start_link(1, link_hook);   /* remote input + the hello / journal copies */
	logf_("dev: remote input %s", pspurp_remote_active() ? "polling host0:/pspurp-input" : "off");
	logf_("dev: sleep: power callback %08X, no power lock (the link stops in the suspend callback)", (unsigned)pw_cb_code);
	if (from_combo) show_toast(devlink_kind() ? "Developer mode on: pspurp-link with shell + crash logs" : "Developer mode on: PC control (PSPLink)");
}

static void dev_toggle(const char *src);

/* hidden combo on the home screen: hold L + R + Select for 2 s */
static void dev_combo(unsigned held) {
	unsigned want = PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER | PSP_CTRL_SELECT;
	if ((held & want) != want) { combo_t0 = 0; combo_done = 0; return; }
	if (!combo_t0) combo_t0 = now_ms;
	if (combo_done || now_ms - combo_t0 < 2000) return;
	combo_done = 1;
	dev_toggle("combo");
}

static void dev_toggle(const char *src) {
	char dir[200];
	if (devlink_wanted(own_dir, dir, sizeof dir)) {
		devlink_set(own_dir, 0);
		dev_on = 0;
		dbg_sync(0);
		logf_("dev: off (%s)", src);
		/* the developer link goes with a restart (the new launcher loads the everyday link if the cable is in) */
		if (devlink_loaded() && devlink_dev_mode()) self_restart("pspurp-return=dev", "developer mode off");
		show_toast("Developer mode off");
	} else {
		devlink_set(own_dir, 1);
		dev_on = 1;
		dbg_sync(1);
		logf_("dev: on (%s)", src);
		dev_start(1);
	}
}

/* "launch <id>" from the PC (psplink-host/launch.sh): the same path as choosing the game and pressing Cross */
static void dev_launch(void) {
	char id[48];
	if (!pspurp_remote_launch(id, sizeof id)) return;
	int gi = -1;
	for (int i = 0; i < lib.count; i++)
		if (!strcmp(lib.games[i].id, id)) { gi = i; break; }
	logf_("dev: launch %s (%s)", id, gi < 0 ? "not in the library" : "found");
	if (gi < 0) { char m[96]; snprintf(m, sizeof m, "No game \"%s\" in the library", id); show_toast(m); return; }
	if (panel) panel = panel_closing = 0;
	int in_view = 0;
	for (int i = 0; i < nview; i++) in_view |= view[i] == gi;
	if (!in_view) st.filter = -1;
	rebuild_view(gi);
	try_start();
}

/* "storage open" from the PC app (developer mode): Connect to PC without touching the PSP. PSPLink's link is
 * stopped for the export and started again when the PC ejects the stick (usb_connect / usb_disconnect). */
static void dev_storage(void) {
	if (!pspurp_remote_storage()) return;
	unsigned q = pspurp_remote_storage_seq();
	logf_("dev: storage requested by the PC (seq %u)", q);
	FILE *f = fopen(REMOTE_SEQ, "w");   /* handled: a launcher started later ignores this line */
	if (f) { fprintf(f, "%u\n", q); fclose(f); }
	if (panel) panel = panel_closing = 0;
	usb_remote = 1;
	usb_enter("pc request");
	if (!usb_mode) usb_remote = 0;
}

/* developer mode: battery in host0:/pspurp-status for the PC app (every 20 s) */
static void dev_battery(void) {
	static unsigned t;
	if (t && now_ms - t < 20000) return;
	t = now_ms;
	DeviceInfo d2 = dev;
	device_poll_power(&d2);
	char kv[48];
	if (d2.battery_percent >= 0) snprintf(kv, sizeof kv, "battery=%d charging=%d", d2.battery_percent, DEVICE_CHARGER(&d2) ? 1 : 0);
	else snprintf(kv, sizeof kv, "battery=- charging=%d", DEVICE_CHARGER(&d2) ? 1 : 0);
	pspurp_remote_set_extra(kv);
}

/* ---------------------------------------------------------------- PC link (everyday) + change journal
 * The PC link: when the cable is in (bus-only cable watch, Settings "PC link when the cable is in", default on)
 * the launcher loads pspurp-link in "user" mode (host0: + its own power callback, no shell / tty / crash
 * extras) without any screen change; the top bar then says "CONNECTED TO PC" while the PC app answers on host0:.
 * The link stays loaded until the next LoadExec; the HOME menu plugin loads it again in a game when the launcher
 * left PSP/PSPURP/link.txt (written at a launch while the link is up and the cable in, removed otherwise).
 * USB storage only on request (Settings "Connect as USB drive" or "storage open" from the PC); after the eject
 * usb_disconnect_restore puts the link back on the bus.
 *
 * On the remote poller's thread while host0: is up (link_hook):
 *   host0:/pspurp-hello    key=value lines (see hello_text), rewritten when something in it changed / every 10 s
 *   host0:/pspurp-journal  a copy of PSP/PSPURP/journal.txt, rewritten after every append and on (re)connect
 * The PC acknowledges with "<seq> journal ack <n>" in host0:/pspurp-input or a file PSP/PSPURP/journal.ack.
 *
 * Journal entries written here (pspurp_journal.h; the menu plugin adds its own):
 *   play     game= start= end= secs= [active=] how=<return tag|xmb>  [end_local=]   (one per game session)
 *   save     game= path= change=new|changed|deleted size= mtime=<FAT local YYYYMMDDhhmmss>
 *   controls game= file= by=launcher        presets file= by=launcher
 *   state    sort= filter= grid= badges= sounds= logo= p8= debug= link_auto= dev=   (after the user changed one)
 * Saves are found generically: the game's saves_hint (a folder: everything in it; a file: its folder's files with
 * the same extension when that is the game's own folder, else the files named like it), listed at the launch
 * (PSP/PSPURP/run.txt) and again when the launcher next starts. */
#define JR_WORK (160 * 1024)
#define JR_MAX (128 * 1024)
static SceUID jr_mtx = -1;
static char *jr_work;
static volatile unsigned jr_changes;            /* bumps with every journal change (the poller copies it) */
static volatile int hello_dirty = 1, link_host_ok, link_hook_busy;
static volatile unsigned link_host_t;
static int link_mark_on = -1;
static int link_cable;          /* the cable, as the watch last saw it */
static void jr_lock(void) { if (jr_mtx >= 0) sceKernelWaitSema(jr_mtx, 1, NULL); }
static void jr_unlock(void) { if (jr_mtx >= 0) sceKernelSignalSema(jr_mtx, 1); }
static int jr_append(const char *type, const char *fields) {
	if (usb_mode || log_block || pw_asleep) { logf_("journal: %s not written (stick busy / asleep)", type); return -1; }
	jr_lock();
	int r = pj_append(type, fields);
	jr_unlock();
	if (r > 0) { jr_changes++; hello_dirty = 1; }
	logf_("journal: %d %s%s", r, type, fields);
	return r;
}
static int link_connected(void) { return devlink_loaded() && link_host_ok && ms_now() - link_host_t < 15000; }

/* --- saves listing (run.txt) --- */
typedef struct { char path[192]; unsigned size; char mtime[16]; } SnapEnt;
#define SNAP_MAX 256
static SnapEnt snap_a[SNAP_MAX], snap_b[SNAP_MAX];
static int snap_add(SnapEnt *out, int n, const char *path, const SceIoStat *s) {
	if (n >= SNAP_MAX) return n;
	snprintf(out[n].path, sizeof out[n].path, "%s", path);
	out[n].size = (unsigned)s->st_size;
	const ScePspDateTime *t = &s->sce_st_mtime;
	snprintf(out[n].mtime, sizeof out[n].mtime, "%04d%02d%02d%02d%02d%02d", t->year, t->month, t->day, t->hour, t->minute, t->second);
	return n + 1;
}
static int snap_dir(SnapEnt *out, int n, const char *dir, int depth, const char *ext, const char *stem) {
	SceUID d = sceIoDopen(dir);
	if (d < 0) return n;
	SceIoDirent e;
	memset(&e, 0, sizeof e);
	while (n < SNAP_MAX && sceIoDread(d, &e) > 0) {
		char p[300];
		if (e.d_name[0] == '.') { memset(&e, 0, sizeof e); continue; }
		snprintf(p, sizeof p, "%s/%s", dir, e.d_name);
		if (FIO_S_ISDIR(e.d_stat.st_mode)) {
			if (depth > 0 && !ext && !stem) n = snap_dir(out, n, p, depth - 1, NULL, NULL);
		} else {
			const char *dot = strrchr(e.d_name, '.');
			int ok = (!ext || (dot && !strcasecmp(dot, ext))) && (!stem || !strncasecmp(e.d_name, stem, strlen(stem)));
			if (ok) n = snap_add(out, n, p, &e.d_stat);
		}
		memset(&e, 0, sizeof e);
	}
	sceIoDclose(d);
	return n;
}
static int snap_list(const char *hint, const char *gamedir, SnapEnt *out) {
	if (!hint || !hint[0]) return 0;
	char h[256];
	snprintf(h, sizeof h, "%s", hint);
	size_t l = strlen(h);
	while (l > 1 && h[l - 1] == '/') h[--l] = 0;
	SceIoStat s;
	memset(&s, 0, sizeof s);
	if (sceIoGetstat(h, &s) >= 0 && FIO_S_ISDIR(s.st_mode)) return snap_dir(out, 0, h, 3, NULL, NULL);
	char *slash = strrchr(h, '/');
	if (!slash) return 0;
	*slash = 0;
	const char *name = slash + 1, *dot = strrchr(name, '.');
	if (!strcasecmp(h, gamedir)) return snap_dir(out, 0, h, 0, dot ? dot : "", NULL);
	char stem[96];
	snprintf(stem, sizeof stem, "%s", name);
	char *sd = strchr(stem, '.');
	if (sd) *sd = 0;
	return snap_dir(out, 0, h, 0, NULL, stem);
}
static void game_dir_of(const Game *g, char *out, int n) { snprintf(out, n, "%s/games/%s", own_dir, g->id); }

/* at the launch: game, start times, the saves as they are now */
static void run_begin(const Game *g) {
	char gd[300];
	game_dir_of(g, gd, sizeof gd);
	int n = snap_list(g->saves_hint, gd, snap_a);
	sceIoMkdir(rootp("ms0:/PSP/PSPURP"), 0777);
	FILE *f = fopen(RUN_PATH, "w");
	if (!f) { logf_("journal: run.txt not written"); return; }
	ScePspDateTime lt;
	char sl[16] = "0";
	if (sceRtcGetCurrentClockLocalTime(&lt) >= 0)
		snprintf(sl, sizeof sl, "%04d%02d%02d%02d%02d%02d", lt.year, lt.month, lt.day, lt.hour, lt.minute, lt.second);
	fprintf(f, "game=%s\nstart=%u\nstart_local=%s\nsys=%u\nhint=%s\ngamedir=%s\n", g->id, pj_unix_now(), sl, ms_now(), g->saves_hint, gd);
	for (int i = 0; i < n; i++) fprintf(f, "f %u %s %s\n", snap_a[i].size, snap_a[i].mtime, snap_a[i].path);
	fclose(f);
	sceIoSync(launch_root(), 0);
	dbg_("journal: run.txt %s, %d save files", g->id, n);
}
/* the next launcher start: what the session changed */
static void run_end(const char *ret_tag) {
	FILE *f = fopen(RUN_PATH, "r");
	if (!f) return;
	char line[400], id[48] = "", hint[256] = "", gd[300] = "", start_local[16] = "";
	unsigned start = 0, sys = 0;
	int na = 0;
	while (fgets(line, sizeof line, f)) {
		line[strcspn(line, "\r\n")] = 0;
		if (!strncmp(line, "game=", 5)) snprintf(id, sizeof id, "%s", line + 5);
		else if (!strncmp(line, "start=", 6)) start = strtoul(line + 6, NULL, 10);
		else if (!strncmp(line, "sys=", 4)) sys = strtoul(line + 4, NULL, 10);
		else if (!strncmp(line, "start_local=", 12)) snprintf(start_local, sizeof start_local, "%.14s", line + 12);
		else if (!strncmp(line, "hint=", 5)) snprintf(hint, sizeof hint, "%s", line + 5);
		else if (!strncmp(line, "gamedir=", 8)) snprintf(gd, sizeof gd, "%s", line + 8);
		else if (line[0] == 'f' && line[1] == ' ' && na < SNAP_MAX) {
			char *p = line + 2, *e;
			snap_a[na].size = strtoul(p, &e, 10);
			if (*e != ' ') continue;
			p = e + 1;
			snprintf(snap_a[na].mtime, sizeof snap_a[na].mtime, "%.14s", p);
			if (strlen(p) < 16) continue;
			snprintf(snap_a[na].path, sizeof snap_a[na].path, "%s", p + 15);
			na++;
		}
	}
	fclose(f);
	if (!id[0]) { sceIoRemove(RUN_PATH); return; }
	int nb = snap_list(hint, gd, snap_b), saves = 0;
	char fl[PJ_LINE_MAX];
	for (int i = 0; i < nb; i++) {
		int j = 0;
		while (j < na && strcmp(snap_a[j].path, snap_b[i].path)) j++;
		if (j < na && snap_a[j].size == snap_b[i].size && !strcmp(snap_a[j].mtime, snap_b[i].mtime)) continue;
		fl[0] = 0;
		pj_kv(fl, sizeof fl, "game", id);
		pj_kv(fl, sizeof fl, "path", snap_b[i].path);
		pj_kv(fl, sizeof fl, "change", j < na ? "changed" : "new");
		pj_kvu(fl, sizeof fl, "size", snap_b[i].size);
		pj_kv(fl, sizeof fl, "mtime", snap_b[i].mtime);
		jr_append("save", fl);
		saves++;
	}
	for (int j = 0; j < na; j++) {
		int i = 0;
		while (i < nb && strcmp(snap_a[j].path, snap_b[i].path)) i++;
		if (i < nb) continue;
		fl[0] = 0;
		pj_kv(fl, sizeof fl, "game", id);
		pj_kv(fl, sizeof fl, "path", snap_a[j].path);
		pj_kv(fl, sizeof fl, "change", "deleted");
		jr_append("save", fl);
		saves++;
	}
	/* the session: back through the launcher (a return tag) = now; started from the XMB = the game ended
	 * there (HOME > Quit, a crash, power off): its lastrun.log's time, if any */
	fl[0] = 0;
	pj_kv(fl, sizeof fl, "game", id);
	pj_kvu(fl, sizeof fl, "start", start);
	unsigned now = pj_unix_now(), ms = ms_now();
	if (ret_tag) {
		pj_kvu(fl, sizeof fl, "end", now);
		pj_kvu(fl, sizeof fl, "secs", now > start ? now - start : 0);
		/* the system timer stops in a sleep: the time actually played, when it is still the same power cycle */
		if (sys && ms > sys && (ms - sys) / 1000 <= (now > start ? now - start : 0) + 5) pj_kvu(fl, sizeof fl, "active", (ms - sys) / 1000);
		pj_kv(fl, sizeof fl, "how", ret_tag);
	} else {
		char lr[340];
		SceIoStat s;
		snprintf(lr, sizeof lr, "%s/lastrun.log", gd);
		if (sceIoGetstat(lr, &s) >= 0) {
			char t[16];
			snprintf(t, sizeof t, "%04d%02d%02d%02d%02d%02d", s.sce_st_mtime.year, s.sce_st_mtime.month, s.sce_st_mtime.day,
			         s.sce_st_mtime.hour, s.sce_st_mtime.minute, s.sce_st_mtime.second);
			if (strcmp(t, start_local) >= 0) pj_kv(fl, sizeof fl, "end_local", t);   /* this session's log, not an older one */
		}
		pj_kv(fl, sizeof fl, "how", "xmb");
	}
	jr_append("play", fl);
	sceIoRemove(RUN_PATH);
	logf_("journal: session %s ended (%s): %d save change(s)", id, ret_tag ? ret_tag : "xmb", saves);
}

/* --- launcher state (sort, filter, layout, settings) --- */
static char jr_state_last[224];
static unsigned jr_state_t;
static void state_summary(char *out, int n) {
	out[0] = 0;
	pj_kvu(out, n, "sort", st.sort);
	pj_kv(out, n, "filter", filter_label(st.filter));
	pj_kvu(out, n, "grid", st.grid);
	pj_kvu(out, n, "badges", st.badges);
	pj_kvu(out, n, "sounds", st.sounds);
	pj_kvu(out, n, "logo", st.logo);
	pj_kv(out, n, "p8", st.p8_primary ? "primary" : "match");
	pj_kvu(out, n, "debug", st.debug);
	pj_kvu(out, n, "link_auto", st.link_auto);
	pj_kvu(out, n, "clock_sync", st.clock_sync);
	{ char t[12]; snprintf(t, sizeof t, "%d", sys_tz()); pj_kv(out, n, "tz", t); }
	pj_kvu(out, n, "dst", sys_dst());
	pj_kvu(out, n, "dev", dev_on);
}
/* force: now (launch, USB, exit); else once it has been unchanged for 5 s */
static void jr_state(int force) {
	char s[224];
	state_summary(s, sizeof s);
	if (!jr_state_last[0]) { snprintf(jr_state_last, sizeof jr_state_last, "%s", s); return; }   /* boot: the baseline */
	if (!strcmp(s, jr_state_last)) { jr_state_t = 0; return; }
	if (!jr_state_t) jr_state_t = now_ms | 1;
	if (!force && (int)(now_ms - jr_state_t) < 5000) return;
	if (jr_append("state", s) > 0) snprintf(jr_state_last, sizeof jr_state_last, "%s", s);
	jr_state_t = 0;
}

/* --- hello + journal copy (remote poller thread) --- */
/* the system time zone (minutes east of UTC) and summer time, from the system settings */
static int sys_tz(void) { int v = 0; return sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_TIMEZONE, &v) >= 0 ? v : 0; }
static int sys_dst(void) { int v = 0; return sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_DAYLIGHTSAVINGS, &v) >= 0 ? v : 0; }
/* PSP/PSPURP/card-id.txt (the PC app writes it on first contact): read at start and after USB / pending */
static char card_id[64] = "-";
static void card_id_read(void) {
	FILE *f = fopen(rootp("ms0:/PSP/PSPURP/card-id.txt"), "r");
	char l[64] = "";
	if (f) { if (!fgets(l, sizeof l, f)) l[0] = 0; fclose(f); }
	l[strcspn(l, "\r\n \t")] = 0;
	snprintf(card_id, sizeof card_id, "%s", l[0] ? l : "-");
	hello_dirty = 1;
}
/* the Memory Stick's free / total space as the PSP's FAT driver counts it, read fresh. That count is only as good
 * as the FSInfo sector it started from at the mount (the PSP never rewrites FSInfo) and drifted to 0 on the owner's
 * card while about 500 MB were free (2026-12-03): 0 is reported as -1 = unknown (the PC knows better from its scan) */
static void card_space(long *free_mb, long *total_mb, unsigned *free_cl, unsigned *cl_kb) {
	struct { unsigned max_clusters, free_clusters, max_sectors, sector_size, sectors_per_cluster; } info;
	void *p = &info;
	memset(&info, 0, sizeof info);
	*free_mb = *total_mb = -1;
	*free_cl = *cl_kb = 0;
	if (sceIoDevctl(launch_root(), 0x02425818, &p, sizeof p, NULL, 0) < 0) return;
	double cl = (double)info.sector_size * info.sectors_per_cluster;
	*cl_kb = (unsigned)(cl / 1024);
	*free_cl = info.free_clusters;
	*total_mb = (long)(info.max_clusters * cl / (1024.0 * 1024));
	*free_mb = info.free_clusters ? (long)(info.free_clusters * cl / (1024.0 * 1024)) : -1;
}
static int hello_text(char *b, int n) {
	int bat = scePowerGetBatteryLifePercent(), chg = scePowerIsBatteryCharging() == 1, ac = scePowerIsPowerOnline() == 1;
	long fmb, tmb;
	unsigned fcl, clkb;
	card_space(&fmb, &tmb, &fcl, &clkb);
	unsigned v = devlink_version();
	char lv[16] = "-";   /* user mode can't always query a kernel module's info */
	if (v) snprintf(lv, sizeof lv, "%u.%u", v >> 8, v & 255);
	jr_lock();
	unsigned head = pj_head(), base = pj_base(), id = pj_id();
	jr_unlock();
	return snprintf(b, n,
	                "pspurp-hello=1\ncard_id=%s\nlauncher=%s\nlink=%s\nlink_mode=%s\nrunning=launcher\ngame=-\n"
	                "card_free_mb=%ld\ncard_total_mb=%ld\ncard_free_clusters=%u\ncard_cluster_kb=%u\nbattery=%d\ncharging=%d\nac=%d\n"
	                "journal_id=%u\njournal_head=%u\njournal_base=%u\npsp_time=%u\ntz_offset_min=%d\ndst=%d\nclock_sync=%d\nmodel=%s\ndev=%d\n"
	                "link_via=%s\n",
	                card_id, PSPURP_VERSION, lv, devlink_dev_mode() ? "dev" : "user",
	                fmb, tmb, fcl, clkb, bat < 0 ? -1 : bat, chg, ac, id, head, base, pj_unix_now(),
	                sys_tz(), sys_dst(), st.clock_sync, device_model_name(dev.model), dev_on,
	                (sceUsbGetState() & 0x002) ? "usb" : wifilink_connected() ? "wifi" : "-");
}
static void link_hook(void) {
	static unsigned hello_t, pushed_changes = 0xFFFFFFFF;
	link_hook_busy = 1;
	if (usb_mode || log_block || pw_hold || pw_asleep) { link_hook_busy = 0; return; }
	/* a PC copy over the link: no host0: traffic next to the bulk tunnel (host0: + tunnel share the USB link; heavy
	 * host0: use during a push dropped the connection, err 8F580007 at the PSP) */
	if (xw_have && xw.state == XS_ACTIVE) { link_hook_busy = 0; return; }
	unsigned t = ms_now();
	/* when something in it changed, while the PC app is not answering (each pass: a failed host0: open returns
	 * at once), and every 10 s (battery, the PC's "still there") */
	if (hello_dirty || !link_host_ok || t - hello_t >= 10000) {
		char b[640];
		int n = hello_text(b, sizeof b), was = link_host_ok;
		hello_dirty = 0;
		int r = pj_put_file("host0:/pspurp-hello", b, n);
		link_host_ok = r >= 0;
		if (r >= 0) link_host_t = t;
		if (link_host_ok != was) {
			logf_("link: PC app %s (host0: hello %d)", r >= 0 ? "connected" : "gone", r);
			if (r >= 0) pushed_changes = jr_changes - 1;   /* a (re)connect: the journal again */
		}
		hello_t = t;
	}
	if (link_host_ok && pushed_changes != jr_changes) {
		unsigned c = jr_changes;
		static char cbuf[4096];   /* own buffer: jr_work belongs to the acks (main thread) */
		int r = pj_copy_locked("host0:/pspurp-journal", cbuf, sizeof cbuf, jr_lock, jr_unlock);
		if (r >= 0) pushed_changes = c;
		dbg_("link: journal copied to host0: (%d)", r);
	}
	link_hook_busy = 0;
}
static void link_hook_wait(void) { for (int i = 0; i < 100 && link_hook_busy; i++) sceKernelDelayThread(10000); }

/* acks: the PC's "journal ack <n>" (host0:) or journal.ack on the card */
static void hello_changed(void) { card_id_read(); }
static void jr_acks(unsigned a) {
	unsigned f = 0;
	if (!jr_work || usb_mode || log_block) return;
	jr_lock();
	int r = a ? pj_ack(a, jr_work, JR_WORK) : 0;
	f = pj_ack_file(jr_work, JR_WORK);
	jr_unlock();
	if (a) logf_("journal: ack %u from the PC: %d entries kept", a, r);
	if (f) logf_("journal: journal.ack %u applied", f);
	if (a || f) { jr_changes++; hello_dirty = 1; }
}

/* *.new left by a write that was cut off (card full, power off): the real file was never replaced, the .new goes */
static void clean_new_files(const char *dir) {
	SceUID d = sceIoDopen(dir);
	if (d < 0) return;
	SceIoDirent e;
	char names[8][128];
	int n = 0;
	memset(&e, 0, sizeof e);
	while (n < 8 && sceIoDread(d, &e) > 0) {
		size_t l = strlen(e.d_name);
		if (!FIO_S_ISDIR(e.d_stat.st_mode) && l > 4 && l < 128 && !strcasecmp(e.d_name + l - 4, ".new")) snprintf(names[n++], 128, "%s", e.d_name);
		memset(&e, 0, sizeof e);
	}
	sceIoDclose(d);
	for (int i = 0; i < n; i++) {
		char p[400];
		snprintf(p, sizeof p, "%s/%s", dir, names[i]);
		logf_("boot: stale %s removed: %d", p, sceIoRemove(p));
	}
}
static void journal_boot(const char *ret_tag) {
	pending_old_recover(own_dir);
	clean_new_files(own_dir);
	clean_new_files(rootp("ms0:/PSP/PSPURP"));
	clean_new_files(CTL_DIR);
	jr_mtx = sceKernelCreateSema("pspurp journal", 0, 1, 1, NULL);
	jr_work = malloc(JR_WORK);
	if (!jr_work) logf_("journal: no work buffer (acks / copies off)");
	jr_acks(0);
	if (jr_work) { int r = pj_trim(JR_MAX, jr_work, JR_WORK); if (r) logf_("journal: over %d KB without an ack: trimmed (%d kept)", JR_MAX / 1024, r); }
	run_end(ret_tag);
	jr_state(0);   /* baseline */
	card_id_read();
	logf_("journal: id %u head %u base %u", pj_id(), pj_head(), pj_base());
}

/* PSP/PSPURP/link.txt: the HOME menu plugin loads the link into the next game */
static void link_marker(int on) {
	if (link_mark_on < 0) link_mark_on = path_exists(LINK_MARK);
	if (on == link_mark_on) return;
	if (on) {
		FILE *f = fopen(LINK_MARK, "w");
		if (f) { fputs("user\n# the launcher had the PC link up with the cable in: the HOME menu loads it into the game\n", f); fclose(f); }
	} else sceIoRemove(LINK_MARK);
	link_mark_on = on;
}

static void remote_seq_restore(void) {
	/* the last "storage open" acted on (any boot): a line left in host0:/pspurp-input is not run again */
	FILE *f = fopen(REMOTE_SEQ, "r");
	unsigned q;
	if (f) { if (fscanf(f, "%u", &q) == 1) pspurp_remote_storage_seen(q); fclose(f); }
}

static void link_start(const char *why) {
	char err[160];
	if (devlink_loaded() || usb_mode || link_failed) return;
	unsigned t0 = ms_now();
	int r = devlink_load_user(err, sizeof err);
	if (r < 0) { link_failed = 1; snprintf(link_err, sizeof link_err, "%s", err); logf_("link: %s (not retried until PSPURP restarts)", err); return; }
	unsigned v = devlink_version();
	logf_("link: pspurp-link %u.%u loaded in user mode (%s) in %u ms%s, usb %03X", v >> 8, v & 255, why, ms_now() - t0,
	      devlink_resident() ? " (already running)" : "", sceUsbGetState());
	pspurp_remote_set_game("launcher", "launcher");
	remote_seq_restore();
	pspurp_remote_set_link_up(wifilink_connected);
	pspurp_remote_start_link(0, link_hook);
	hello_dirty = 1;
}

/* the cable watch (bus driver only) until the link is loaded. If pspurp-link is missing or does not start, the
 * PC would see nothing on the bus: then the old USB storage connect, once per plug-in (not again after the
 * restart that follows its eject, not again until the cable was out) */
static void link_watch(int held) {
	static unsigned t;
	if (!st.link_auto || devlink_loaded() || usb_mode || held || starting) return;
	if (now_ms - t < 250) return;
	t = now_ms;
	if (!usb_watching() && !usb_prepared()) return;
	link_cable = (usb_state() & USB_ST_CABLE) != 0;
	fb_cable(link_cable);
	if (!link_cable) return;
	if (!link_failed) { if (dev_on) dev_start(0); else link_start("cable in"); }
	if (link_failed && link_fb_armed && !panel) {
		fb_used();
		logf_("link: load failed %s -> usb storage", link_err);
		usb_enter("link missing");
	}
}
/* pspurp-link over WiFi (wifilink.c): link.ini wifi=1, cable out -> link (user mode) + pspurp_wnet.prx */
static void wifi_watch(int held) {
	static unsigned t, fail_t;
	static int failed, gen;   /* failed: pspurp_wnet starts that failed in a row (retried with a back-off) */
	static int stuck_logged;
	if (wifilink_poll()) {   /* Settings Off: pspurp_wnet still shutting its network down (bounded: the UI never waits) */
		if (wifilink_stuck() && !stuck_logged) { stuck_logged = 1; logf_("wifi: %s", wifilink_error()); }
		return;
	}
	stuck_logged = 0;
	if (gen != wifilink_gen()) { gen = wifilink_gen(); failed = 0; }
	if (!st.link_auto || starting || !wifilink_wanted()) return;
	if (now_ms - t < 1000) return;
	t = now_ms;
	/* stopped by the menu plugin for the system HOME dialog: not again while that dialog may still Quit (its
	 * handover gives HOME back after <= 60 s) */
	static unsigned gone_t;
	if (wifilink_gone()) { gone_t = now_ms | 1; logf_("wifi: link stopped from outside (HOME dialog); restart in 60 s"); }
	if (gone_t && now_ms - gone_t < 60000) return;
	gone_t = 0;
	/* the bus driver is up (cable watch or link): read the cable itself (link_cable is not set yet at boot; the
	 * 2026-12-10 Slim boot with the cable in started WiFi). The first 3 s after boot: wait for the bus. */
	static unsigned t0;
	if (!t0) t0 = now_ms | 1;
	if ((int)(now_ms - t0) < 3000) return;
	int cable = (sceUsbGetState() & USB_ST_CABLE) != 0;
	if (cable || usb_mode) {
		/* async: wifilink_poll above watches it; a stuck pspurp_wnet must not cost a 10 s wait per tick */
		if (wifilink_loaded()) { wifilink_stop_async(); logf_("wifi: link stopping (%s)", cable ? "cable in" : "usb mode"); }
		failed = 0;
		return;
	}
	/* pspurp_wnet's main thread ended by itself (net libraries gone after a sleep, no wifi.key ...): unload it and
	 * start it again like a failed start, so a dev run never stays without a link until PSPURP restarts */
	if (wifilink_ended()) {
		wifilink_stop_async();
		failed++; fail_t = now_ms;
		logf_("wifi: pspurp_wnet ended by itself (see wnet.log); again in %u s", wifi_retry_ms(failed) / 1000);
		return;
	}
	if (wifilink_loaded() || held) return;
	/* a failed start is tried again (30 s, doubling up to 5 min) for as long as the link is wanted; not when the
	 * link itself cannot load (link_failed: not retried until PSPURP restarts) */
	if (failed && (link_failed || now_ms - fail_t < wifi_retry_ms(failed))) return;
	if (!devlink_loaded()) link_start("wifi");
	if (!devlink_loaded()) { failed++; fail_t = now_ms; logf_("wifi: no link (%s)", link_err); return; }
	int r = wifilink_start();
	if (r < 0) { failed++; fail_t = now_ms; logf_("wifi: %s; again in %u s", wifilink_error(), wifi_retry_ms(failed) / 1000); return; }
	logf_("wifi: pspurp_wnet started%s (log: PSPURPLINK/wnet.log)", failed ? " (retry)" : "");
	failed = 0;
}

/* the link is up with the cable in, but no PC answered on it (no PSPURP app / relay: Windows, a plain Linux):
 * after 10 s the old USB storage connect, once per plug-in, so the PC still sees the card. The link stays loaded
 * (the storage swap takes it off the bus and puts it back after the eject), so a PC app started later finds it. */
static int link_nohost;          /* the fallback ran for this plug-in: top-bar hint */
static unsigned link_replug_t;   /* the last software re-plug (link_replug_watch) */
static void link_nohost_watch(int held) {
	static unsigned t, up_t;
	static int answered;
	if (!st.link_auto || !devlink_loaded() || usb_mode || held || starting) return;
	/* right after a software re-plug the cable bit can be missing: that is no new plug-in (it would allow the USB
	 * drive fallback again). signed: the stamp can be ahead of now_ms */
	if (link_replug_t) { if ((int)(now_ms - link_replug_t) < 2000) return; link_replug_t = 0; }
	if (now_ms - t < 250) return;
	t = now_ms;
	int cable = (sceUsbGetState() & USB_ST_CABLE) != 0;
	link_cable = cable;
	if (!cable) { if (fb_cable(0)) answered = 0; up_t = 0; link_nohost = 0; return; }
	fb_cable(1);
	if (link_connected()) { answered = 1; link_nohost = 0; fb_pc_seen(); return; }
	if (!up_t) up_t = now_ms | 1;
	/* signed: up_t = now_ms | 1 can be 1 ms ahead of now_ms (the unsigned difference wrapped and fired at once) */
	if (!answered && link_fb_armed && (int)(now_ms - up_t) >= 10000 && !panel) {
		fb_used();
		link_nohost = 1;
		logf_("link: no PC answered -> usb storage (usb %03X)", sceUsbGetState());
		usb_enter("no pc answered");
	}
}
/* the PC lost the link although the cable stayed in: back as a new plug (rules: usb_watch.h), and launcher.log says
 * when the cable or the PC went away and for how long. pspurp-link only: PSPLink's USB is restarted by power_frame. */
static void link_replug_watch(int held) {
	static UsbWatch w;
	static unsigned on_t;     /* the last "on again" */
	static int on_pending;    /* its number of tries, until the link has stayed on the bus for 3 s: a failed "on" must
	                           * not leave it off (every second, from the 6th try once a minute) */
	int s = sceUsbGetState();
	int ours = devlink_loaded() && !devlink_launcher_owns_sleep() && !usb_mode && !log_block && !starting && !held &&
	           !pw_asleep && !pw_suspending && !pw_switch_t;
	if (on_pending) {
		if (!ours) { on_pending = 0; return; }   /* a sleep or USB drive mode puts the link back by itself */
		int dt = (int)(now_ms - on_t);   /* signed: the stamp can be ahead of now_ms */
		if (s & USB_ST_ACTIVATED) { if (dt >= 3000) on_pending = 0; }
		else if (dt >= (on_pending <= 5 ? 1000 : 60000)) {
			int r = usb_replug_on();
			on_t = now_ms;
			logf_("link: USB was off the bus after the re-plug (usb %03X): on again %08X, try %d", s, (unsigned)r, on_pending++);
		}
		if (on_pending && !(s & USB_ST_ACTIVATED)) return;
	}
	int ev = uw_step(&w, ours && (s & USB_ST_ACTIVATED) && !wifilink_connected() && !xfer_copying(),
	                 (s & USB_ST_CABLE) != 0, (s & USB_ST_HOST) != 0, now_ms);
	if (ev == UW_CABLE_IN) logf_("link: cable in (usb %03X)", s);
	else if (ev == UW_CABLE_OUT) logf_("link: cable out, or no contact (usb %03X)", s);
	else if (ev == UW_LOST) logf_("link: the PC lost us, the cable is still in (usb %03X)", s);
	else if (ev == UW_BACK && w.gone_ms) logf_("link: a PC has us again after %u ms, %d re-plugs (usb %03X)", w.gone_ms, w.tries, s);
	else if (ev == UW_BACK) logf_("link: a PC has us (usb %03X)", s);
	else if (ev == UW_REPLUG) {
		int off = usb_replug_off();
		if (off < 0) { logf_("link: no PC with the cable in: re-plug %d refused %08X (usb %03X)", w.tries, (unsigned)off, s); return; }
		main_at = "link: re-plug";
		sceKernelDelayThread(100000);
		int r = 0, sleeping = pw_suspending || pw_asleep || pw_switch_t;   /* then pspurp-link raises it after the wake */
		if (!sleeping) { r = usb_replug_on(); on_pending = 1; }
		on_t = link_replug_t = ms_now();
		logf_("link: no PC with the cable in: re-plugged in software, try %d (usb %03X, %s %08X)", w.tries, s,
		      sleeping ? "going to sleep" : "on again", (unsigned)r);
	}
}
/* top bar: the link could not start (missing / broken PSP/GAME/PSPURPLINK), or no PC answered on it; cable in */
static void draw_nolink_badge(const char *lab) {
	float w = text_width(FACE_D, lab) + 10;
	if (hud_right - w < hud_left) return;
	float x = (int)(hud_right - w);
	gfx_rect(x + 1, 18, w, 13, C_SHADOW);
	gfx_rrect(x, 17, w, 13, 2, HEX(TH_SEL, 255));
	gfx_frame(x, 17, w, 13, 1, C_WARN, 0, 0, 0);
	gfx_text(FACE_D, x + w / 2, baseline_mid(FACE_D, 23.5f), lab, C_WARN, ALIGN_CENTER);
}

/* a restart of the launcher (developer mode switched while a link of the other kind is loaded) */
static void self_restart(const char *tag, const char *why) {
	self_follow();   /* a moved folder: state and log go to the new one */
	logf_("restart (%s)", why);
	jr_state(1);
	if (lib.count) state_store();
	char err[200];
	usb_stop_for_restart();
	log_flush();
	self_exec(tag, err, sizeof err, 1);
	logf_("restart failed: %s", err);
	pspurp_remote_pause(0);
}

/* the top-bar indicator: the PC app answers over the link (same pixel pill as developer mode) */
static void draw_link_badge(void) {
	const char *lab = dev_on ? "PC CONTROL" : "CONNECTED TO PC";
	float w = text_width(FACE_D, lab) + 10;
	if (hud_right - w < hud_left && !dev_on) { lab = "CONNECTED"; w = text_width(FACE_D, lab) + 10; }
	if (hud_right - w < hud_left) { lab = "PC"; w = text_width(FACE_D, lab) + 10; }
	if (hud_right - w < hud_left) return;
	float x = (int)(hud_right - w);
	gfx_rect(x + 1, 18, w, 13, C_SHADOW);
	gfx_rrect(x, 17, w, 13, 2, HEX(TH_SEL, 255));
	gfx_frame(x, 17, w, 13, 1, C_EDGE, 0, 0, 0);
	gfx_text(FACE_D, x + w / 2, baseline_mid(FACE_D, 23.5f), lab, C_ACCENT, ALIGN_CENTER);
}

/* ---------------------------------------------------------------- transfer window (pspurp-link xfer)
 * While the PC copies files over the link (pspurp-link's batch engine), the link fills devlink_xs (xfer_status.h,
 * its address went in the link's argv) and this window shows it on top of the home screen: what is copied (the
 * PC's label, e.g. the game), the current file, file N of M, a bar for the file and one for the batch, MB done of
 * the total, speed and time left, and not to unplug. "Done" stays 2.5 s, an error 6 s. The launcher's own clock
 * times everything (the link's millisecond counter has another base). */
static struct xfer_status xw;          /* the last consistent copy */
static int xw_have;
static unsigned xw_seq_seen = 0xFFFFFFFF, xw_change_t, xw_state_t, xw_last_state, xw_batch;
static unsigned xw_sample_t;
static unsigned long long xw_sample_done;
static float xw_speed;                 /* bytes / s, smoothed */
static void xfer_poll(void) {
	const volatile struct xfer_status *s = &devlink_xs;
#ifdef PSPURP_XFER_SCREEN_TEST   /* PPSSPP has no link: a made-up 860 MB batch of 3 files, then done */
	{
		static unsigned t0;
		if (!t0) t0 = now_ms | 1;
		int el = (int)(now_ms - t0);
		if (el < 0) el = 0;
		struct xfer_status *w = &devlink_xs;
		w->magic = XS_MAGIC; w->seq += 2; w->batch = 1; w->files = 3; w->bytes = 860ULL << 20;
		snprintf(w->label, sizeof w->label, "ARR World");
		w->done = el < 4000 ? 0 : (unsigned long long)(el - 4000) * 5 * 1048576 / 1000;
		if (w->done > w->bytes) w->done = w->bytes;
		w->file_no = w->done < (2ULL << 20) ? 1 : w->done < (4ULL << 20) ? 2 : 3;
		w->fsize = w->file_no < 3 ? 2ULL << 20 : w->bytes - (4ULL << 20);
		w->fdone = w->file_no == 1 ? w->done : w->file_no == 2 ? w->done - (2ULL << 20) : w->done - (4ULL << 20);
		snprintf(w->path, sizeof w->path, "%s/games/e67/game/%s", own_dir, w->file_no == 3 ? "data.pak" : "cover.png");
		w->state = el > 30000 ? XS_DONE : XS_ACTIVE;
	}
	if (s->magic != XS_MAGIC) return;
#else
	if (!devlink_loaded() || s->magic != XS_MAGIC) return;
#endif
	unsigned a = s->seq;
	if (a == xw_seq_seen || (a & 1)) return;
	struct xfer_status c;
	memcpy(&c, (const void *)s, sizeof c);
	if (s->seq != a) return;   /* written meanwhile: next frame */
	xw_seq_seen = a;
	if (c.batch != xw_batch) { xw_batch = c.batch; xw_speed = 0; xw_sample_t = now_ms; xw_sample_done = c.done; }
	if (c.state != xw_last_state && c.state == XS_ACTIVE) { xw_speed = 0; xw_sample_t = now_ms; xw_sample_done = c.done; }
	if (c.state != xw_last_state) { xw_last_state = c.state; xw_state_t = now_ms; logf_("xfer: %s %s (%u of %u files, %llu of %llu bytes, err %08X)",
	                                    c.state == XS_ACTIVE ? "copying" : c.state == XS_DONE ? "done" : c.state == XS_ERROR ? "error" : "idle",
	                                    c.label, c.file_no, c.files, c.done, c.bytes, (unsigned)c.err); }
	xw = c;
	xw_have = 1;
	xw_change_t = now_ms;
	/* the card changed: one hello when the copy ends (NOT per update: that re-read card-id.txt every frame and
	 * rewrote host0:/pspurp-hello every 250 ms next to the bulk tunnel, which stalled the UI and dropped transfers) */
	if (c.state == XS_DONE || c.state == XS_ERROR) hello_dirty = 1;
}
static void xfer_speed_tick(void) {
	if (!xw_have || xw.state != XS_ACTIVE) return;
	int dt = (int)(now_ms - xw_sample_t);
	if (dt < 500) return;
	if (xw.done < xw_sample_done) {   /* a new batch / a retried file: start measuring again */
		xw_sample_t = now_ms; xw_sample_done = xw.done; xw_speed = 0;
		return;
	}
	float v = (float)(xw.done - xw_sample_done) * 1000.0f / dt;
	xw_speed = xw_speed > 0 ? xw_speed * 0.7f + v * 0.3f : v;
	xw_sample_t = now_ms;
	xw_sample_done = xw.done;
}
static int xfer_showing(void) {
	if (!xw_have) return 0;
	if (xw.state == XS_ACTIVE) return 1;
	int age = (int)(now_ms - xw_state_t);
	return (xw.state == XS_DONE && age < 2500) || (xw.state == XS_ERROR && age < 6000);
}
static int xfer_copying(void) { return xw_have && xw.state == XS_ACTIVE && (int)(now_ms - xw_change_t) < 30000; }

/* no auto sleep while the PC uses us (USB storage, a copy, a connected PC, developer mode, a WiFi dev run whose hotspot
 * went away: src/pspurp_awake.h). The screen may still dim and turn off (TICK_SUSPEND only resets the sleep timer, not
 * the backlight one). A thread of its own: the main loop stands still while the HOME menu is open or the card is busy.
 * wifi_wanted is read by the main thread before the start (it reads link.ini once). */
static int awake_thread(SceSize args, void *argp) {
	unsigned pc_t = 0, tick_t = 0;
	int was = AWAKE_NO;
	AwakeCopy copy = {0};
	for (;;) {
		sceKernelDelayThread(1000000);
		if (pw_suspending) continue;   /* going to sleep / not back yet: nothing here gets in its way */
		unsigned answer_t = link_host_t, now = ms_now();   /* this order: a stamp ahead of now is not "recent" */
		int loaded = devlink_loaded(), wifi = wifilink_connected();
		int up = wifi || (loaded && (sceUsbGetState() & USB_ST_CABLE));
#ifdef PSPURP_XFER_SCREEN_TEST   /* PPSSPP has no link: the made-up batch of xfer_poll */
		loaded = up = 1;
#endif
		const volatile struct xfer_status *s = &devlink_xs;
		if (wifi) pc_t = now ? now : 1;   /* not now | 1: that can be ahead of now */
		AwakeIn a = { usb_mode, dev_on, loaded, up, answer_t,
		              awake_copy(&copy, loaded && s->magic == XS_MAGIC && s->state == XS_ACTIVE, s->seq, now),
		              st.link_auto && wifilink_wanted(), pc_t, now };
		int why = awake_wanted(&a);
		if (!why != !was && !usb_mode) { logf_("power: auto sleep %s", awake_why(why)); was = why; }
		if (why && now - tick_t >= 5000) { scePowerTick(PSP_POWER_TICK_SUSPEND); tick_t = now; }
	}
	return 0;
}
static void awake_start(void) {
	wifilink_wanted();
	SceUID th = sceKernelCreateThread("pspurp awake", awake_thread, 0x14, 0x2000, PSP_THREAD_ATTR_USER, NULL);
	int r = th >= 0 ? sceKernelStartThread(th, 0, NULL) : th;
	if (r < 0) logf_("power: awake thread %08X: auto sleep not held", (unsigned)r);
}
static void mb_text(char *out, int n, unsigned long long b) {
	if (b >= 100ULL << 20) snprintf(out, n, "%.0f MB", b / 1048576.0);
	else if (b >= 1ULL << 20) snprintf(out, n, "%.1f MB", b / 1048576.0);
	else snprintf(out, n, "%.0f KB", b / 1024.0);
}
static void bar(float x, float y, float w, float h, float f, float a) {
	if (f < 0) f = 0;
	if (f > 1) f = 1;
	gfx_rect(x, y, w, h, HEX(TH_SEL, (int)(255 * a)));
	if (f > 0) gfx_rect(x, y, (int)(w * f + 0.5f), h, col_alpha(C_ACCENT, a));
}
static void draw_xfer(void) {
	xfer_speed_tick();
	if (!xfer_showing()) return;
	char t[200], fit[200], a1[24], a2[24];
	const struct xfer_status *s = &xw;
	float a = 1;
	gfx_rect(0, 0, SCR_W, SCR_H, HEX(0, 150));
	unsigned acc = s->state == XS_ERROR ? TH_ERROR : TH_ACCENT;
	card(56, 52, 423, 219, acc, a, 0);
	const char *head = s->state == XS_DONE ? "COPIED FROM PC" : s->state == XS_ERROR ? "COPY STOPPED" : "COPYING FROM PC";
	section(72, 70, head, a);
	gfx_text(FACE_M, 72, baseline_mid(FACE_M, 90), text_fit(FACE_M, s->label[0] ? s->label : "Files from PSPURP on your PC", 336, fit, sizeof fit),
	         C_TEXT, ALIGN_LEFT);
	if (s->state == XS_DONE) {
		snprintf(t, sizeof t, "%u file%s, ", s->file_no, s->file_no == 1 ? "" : "s");
		mb_text(a1, sizeof a1, s->done);
		strncat(t, a1, sizeof t - strlen(t) - 1);
		gfx_text(FACE_S, 72, baseline_mid(FACE_S, 112), t, C_TEXT2, ALIGN_LEFT);
		bar(72, 130, 336, 6, 1, a);
		gfx_text(FACE_S, 72, baseline_mid(FACE_S, 150), "Done.", C_OK, ALIGN_LEFT);
		return;
	}
	const char *base = strrchr(s->path, '/');
	base = base ? base + 1 : s->path;
	gfx_text(FACE_S, 72, baseline_mid(FACE_S, 110), text_fit(FACE_S, base[0] ? base : "Starting", 250, fit, sizeof fit), C_TEXT2, ALIGN_LEFT);
	if (s->files) snprintf(t, sizeof t, "File %u of %u", s->file_no ? s->file_no : 1, s->files);
	else snprintf(t, sizeof t, "File %u", s->file_no ? s->file_no : 1);
	gfx_text(FACE_S, 408, baseline_mid(FACE_S, 110), t, C_MUTED, ALIGN_RIGHT);
	bar(72, 120, 336, 5, s->fsize ? (float)s->fdone / (float)s->fsize : 0, a);
	unsigned long long total = s->bytes ? s->bytes : 0;
	bar(72, 138, 336, 9, total ? (float)s->done / (float)total : (s->fsize ? (float)s->fdone / (float)s->fsize : 0), a);
	mb_text(a1, sizeof a1, s->done);
	if (total) { mb_text(a2, sizeof a2, total); snprintf(t, sizeof t, "%s of %s", a1, a2); }
	else snprintf(t, sizeof t, "%s", a1);
	gfx_text(FACE_S, 72, baseline_mid(FACE_S, 160), t, C_TEXT2, ALIGN_LEFT);
	if (s->state == XS_ERROR) {
		snprintf(t, sizeof t, "Error %08X. PSPURP on your PC tries again at the next sync.", (unsigned)s->err);
		gfx_text(FACE_S, 72, baseline_mid(FACE_S, 182), text_fit(FACE_S, t, 336, fit, sizeof fit), C_WARN, ALIGN_LEFT);
		return;
	}
	t[0] = 0;
	if ((int)(now_ms - xw_change_t) > 4000) snprintf(t, sizeof t, "Waiting for the PC\xE2\x80\xA6");
	else if (xw_speed > 1024) {
		mb_text(a2, sizeof a2, (unsigned long long)xw_speed);
		int n = snprintf(t, sizeof t, "%s/s", a2);
		if (total > s->done) {
			unsigned left = (unsigned)((total - s->done) / xw_speed);
			if (left >= 60) snprintf(t + n, sizeof t - n, "  \xC2\xB7  %u min %02u s left", left / 60, left % 60);
			else snprintf(t + n, sizeof t - n, "  \xC2\xB7  %u s left", left);
		}
	}
	gfx_text(FACE_S, 408, baseline_mid(FACE_S, 160), t, C_MUTED, ALIGN_RIGHT);
	gfx_rect(72, 172, 336, 1, HEX(TH_SEL, 255));
	/* the WiFi link (cable out) copies too: no cable to keep in then */
	gfx_text(FACE_S, 240, baseline_mid(FACE_S, 190), !link_cable && wifilink_loaded() ? "Keep the WLAN switch on and the PSP awake."
	         : "Don't unplug the cable or switch the PSP off.", C_ACCENT, ALIGN_CENTER);
}

static void draw_toast(void) {
	if (!toast[0] || now_ms - toast_t0 > 3500) return;
	float a = clamp01((3500 - (now_ms - toast_t0)) / 300.0f) * clamp01((now_ms - toast_t0) / 150.0f);
	char fit[200];
	const char *s = text_fit(FACE_S, toast, 440, fit, sizeof fit);   /* stays inside the 480 px screen */
	float w = (int)(text_width(FACE_S, s) + 28) & ~1;
	gfx_frame(240 - w / 2, 206, w, 24, 1, col_alpha(C_EDGE, a), HEX(TH_BAR_BG, (int)(245 * a)), 2, col_alpha(C_SHADOW, a));
	gfx_text(FACE_S, 240, baseline_mid(FACE_S, 218), s, col_alpha(C_TEXT, a), ALIGN_CENTER);
}

/* ---------------------------------------------------------------- input */
typedef struct { unsigned held, pressed; int rep_lr, rep_ud; } Input;
static unsigned lr_t0, lr_next, ud_next;

static void read_input(Input *in) {
	static unsigned prev;
	SceCtrlData pad;
	sceCtrlPeekBufferPositive(&pad, 1);
	pspurp_remote_apply(&pad);   /* developer mode: buttons sent from the PC */
	unsigned b = pad.Buttons;
	int dx = (int)pad.Lx - 128, dy = (int)pad.Ly - 128;
	if (abs(dx) > 51 || abs(dy) > 51) {
		if (abs(dx) > abs(dy)) b |= dx < 0 ? PSP_CTRL_LEFT : PSP_CTRL_RIGHT;
		else b |= dy < 0 ? PSP_CTRL_UP : PSP_CTRL_DOWN;
	}
	in->held = b;
	in->pressed = b & ~prev;
	prev = b;
	/* left/right: first repeat 320 ms, then 90 ms, after 1.2 s 45 ms */
	in->rep_lr = 0;
	if (in->pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) {
		in->rep_lr = in->pressed & PSP_CTRL_LEFT ? -1 : 1;
		lr_t0 = now_ms;
		lr_next = now_ms + 320;
	} else if (b & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) {
		if ((int)(now_ms - lr_next) >= 0) {
			in->rep_lr = b & PSP_CTRL_LEFT ? -1 : 1;
			lr_next = now_ms + (now_ms - lr_t0 > 1200 ? 45 : 90);
		}
	}
	in->rep_ud = 0;
	if (in->pressed & (PSP_CTRL_UP | PSP_CTRL_DOWN)) {
		in->rep_ud = in->pressed & PSP_CTRL_UP ? -1 : 1;
		ud_next = now_ms + 320;
	} else if (b & (PSP_CTRL_UP | PSP_CTRL_DOWN)) {
		if ((int)(now_ms - ud_next) >= 0) {
			in->rep_ud = b & PSP_CTRL_UP ? -1 : 1;
			ud_next = now_ms + 160;
		}
	}
}

static void handle_input(const Input *in) {
	if (starting) return;
	if (panel && !panel_closing) {
		if (panel == P_ERROR) {
			if (in->pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_CROSS)) close_panel();
			return;
		}
		if (panel == P_SYNC) {
			if (in->rep_ud) {
				int mx = sync_nrows > 6 ? sync_nrows - 6 : 0, s2 = sync_scroll + in->rep_ud;
				sync_touched = 1;
				if (s2 >= 0 && s2 <= mx && s2 != sync_scroll) { sync_scroll = s2; sfx_play(SFX_MOVE); }
			} else if (in->pressed & ~(PSP_CTRL_UP | PSP_CTRL_DOWN | PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) close_panel();
			return;
		}
		if (panel == P_SYSTEM) {
			if (nsys_actions && in->rep_ud) { panel_row = (panel_row + in->rep_ud + nsys_actions) % nsys_actions; sfx_play(SFX_MOVE); }
			if (in->pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_START)) { open_panel(P_SETTINGS, SR_SYSTEM); return; }
			if (nsys_actions && (in->pressed & PSP_CTRL_CROSS)) {
				confirm_item = sys_actions[panel_row];
				refresh_device();    /* battery and charger as they are now */
				open_panel(P_CONFIRM, 0);
			}
			return;
		}
		if (panel == P_CONFIRM) {
			if (in->pressed & PSP_CTRL_CIRCLE) { open_panel(P_SYSTEM, 0); return; }
			if ((in->pressed & PSP_CTRL_CROSS) && confirm_item) {
				refresh_device();
				if (battery_ok(confirm_item)) start_installer(confirm_item);
			}
			return;
		}
		if (panel == P_HOWTO) {
			if (in->pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_CROSS)) open_panel(P_SYSTEM, 0);
			return;
		}
		if (panel == P_DETAILS && det_ctl) {
			/* Controls page: the editor (Circle backs out of a list, then to sort + details); Square back to sort +
			 * details, Triangle closes; both write the changes */
			if (in->pressed & PSP_CTRL_SQUARE) { ctl_leave(); sfx_play(SFX_BACK); }
			else if (in->pressed & PSP_CTRL_TRIANGLE) close_panel();
			else ctl_input(in->pressed, in->rep_ud, in->rep_lr);
			return;
		}
		int rows = panel == P_DETAILS ? SORT_COUNT : SETTINGS_ROWS;
		if (in->rep_ud) { panel_row = (panel_row + in->rep_ud + rows) % rows; sfx_play(SFX_MOVE); }
		if (in->pressed & PSP_CTRL_CIRCLE) close_panel();
		if (panel == P_DETAILS) {
			if (in->pressed & PSP_CTRL_TRIANGLE) close_panel();
			if ((in->pressed & PSP_CTRL_SQUARE) && cur_game()) { open_controls(cur_game()); return; }
			if (in->pressed & PSP_CTRL_CROSS) {
				if (panel_row != st.sort) {
					int keep = nview ? view[sel] : -1;
					st.sort = panel_row;
					rebuild_view(keep);
					state_store();
				}
				close_panel();
			}
		} else {
			if (in->pressed & PSP_CTRL_START) close_panel();
			if (panel_row == SR_BADGES && ((in->pressed & PSP_CTRL_CROSS) || in->rep_lr)) {
				st.badges = !st.badges;
				badge_t0 = now_ms;
				sfx_play(SFX_TOGGLE);
				state_store();
			}
			if (panel_row == SR_LOGO && ((in->pressed & PSP_CTRL_CROSS) || in->rep_lr)) {
				st.logo = !st.logo;
				sfx_play(SFX_TOGGLE);
				logf_("settings: phoenix logo %s", st.logo ? "on" : "off");
				state_store();
			}
			if (panel_row == SR_P8BTN && ((in->pressed & PSP_CTRL_CROSS) || in->rep_lr)) {
				st.p8_primary = !st.p8_primary;
				players_txt_write();
				sfx_play(SFX_TOGGLE);
				logf_("settings: pico8 buttons %s", st.p8_primary ? "primary" : "match");
				state_store();
			}
			if (panel_row == SR_SOUNDS && ((in->pressed & PSP_CTRL_CROSS) || in->rep_lr)) {
				st.sounds = !st.sounds;
				sfx_enable(st.sounds);
				sfx_play(SFX_TOGGLE);
				state_store();
			}
			if (panel_row == SR_DEBUG && ((in->pressed & PSP_CTRL_CROSS) || in->rep_lr)) {
				if (dev_on) { sfx_play(SFX_ERROR); show_toast("Detailed logs stay on in developer mode"); }
				else {
					st.debug = !st.debug;
					dbg_user = st.debug;
					dbg_sync(dev_on);
					sfx_play(SFX_TOGGLE);
					logf_("debug: detailed logs %s (flag file %s)", st.debug ? "on" : "off", dbg_file ? "present" : "absent");
					state_store();
				}
			}
			if (panel_row == SR_USB && (in->pressed & PSP_CTRL_CROSS)) {
				close_panel();
				usb_enter("menu");
				return;
			}
			if (panel_row == SR_USB_AUTO && ((in->pressed & PSP_CTRL_CROSS) || in->rep_lr)) {
				st.link_auto = !st.link_auto;
				sfx_play(SFX_TOGGLE);
				state_store();
				logf_("link: when the cable is in: %s", st.link_auto ? "on" : "off");
				if (st.link_auto && !dev_on) usb_auto_arm();
				if (!st.link_auto && devlink_loaded()) show_toast("The link stays until PSPURP restarts");
			}
			if (panel_row == SR_WIFI && ((in->pressed & PSP_CTRL_CROSS) || in->rep_lr)) {
				int on = !wifilink_wanted();
				sfx_play(SFX_TOGGLE);
				int r = wifilink_set(on);
				logf_("settings: wifi link %s%s", on ? "on" : "off", r < 0 ? " (link.ini not written)" : "");
				if (r < 0) show_toast("Could not write link.ini");
				else if (on && !st.link_auto) show_toast("Also needs: PC link when the cable is in");
				else if (on) show_toast("WiFi link on: starts with the cable out");
			}
			if (panel_row == SR_CLOCK && ((in->pressed & PSP_CTRL_CROSS) || in->rep_lr)) {
				st.clock_sync = !st.clock_sync;
				sfx_play(SFX_TOGGLE);
				state_store();   /* pspurp-link reads clock_sync= in state.txt before setting the clock */
				logf_("settings: sync clock with PC %s", st.clock_sync ? "on" : "off");
				hello_changed();
			}
			if (panel_row == SR_DEV && ((in->pressed & PSP_CTRL_CROSS) || in->rep_lr)) { sfx_play(SFX_TOGGLE); dev_toggle("settings"); }
			if (panel_row == SR_RELOAD && (in->pressed & PSP_CTRL_CROSS)) {
				covers_shutdown();
				load_library();
				covers_init(&lib, lib_dir);
				close_panel();
			}
			if (panel_row == SR_SYSTEM && (in->pressed & PSP_CTRL_CROSS)) {
				refresh_device();
				open_panel(P_SYSTEM, 0);
			}
		}
		return;
	}
	if (panel) return; /* closing */
	if (in->pressed & PSP_CTRL_START) { read_ms_space(); open_panel(P_SETTINGS, 0); return; }
	if (lib_status != LIB_OK || !nview) return;
	if (in->pressed & PSP_CTRL_TRIANGLE) { open_panel(P_DETAILS, st.sort); return; }
	if (in->pressed & PSP_CTRL_LTRIGGER) { change_filter(-1); return; }
	if (in->pressed & PSP_CTRL_RTRIGGER) { change_filter(1); return; }
	if (in->pressed & PSP_CTRL_CROSS) { sfx_play(SFX_SELECT); try_start(); return; }
	if (in->pressed & PSP_CTRL_SQUARE) {
		grid_from = st.grid;
		grid_t0 = now_ms;
		st.grid = !st.grid;
		gcam_to = -1;
		sfx_play(SFX_TOGGLE);
		dbg_("view: %s", st.grid ? "grid" : "row");
		state_store();
		return;
	}
	if (st.grid) {   /* column-major 2 rows: left/right = a column, up/down = the other row */
		int s = sel;
		if (in->rep_lr) {
			s = sel + 2 * in->rep_lr;
			if (s >= nview && in->rep_lr > 0) s = (sel / 2 + 1) * 2 < nview ? nview - 1 : sel;
			if (s < 0) s = sel;
		}
		if (in->rep_ud > 0 && sel % 2 == 0 && sel + 1 < nview) s = sel + 1;
		if (in->rep_ud < 0 && sel % 2 == 1) s = sel - 1;
		if (s != sel) { sfx_play(SFX_MOVE); set_selection(s, 180); }
		return;
	}
	unsigned rep = now_ms - lr_t0 > 1200 ? 45 : 90;
	if (in->rep_lr) {
		int s = sel + in->rep_lr;
		if (s >= 0 && s < nview) { sfx_play(SFX_MOVE); set_selection(s, (in->pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) ? 180 : rep); }
	}
	if (in->rep_ud) {
		int s = sel + 10 * in->rep_ud;
		if (s < 0) s = 0;
		if (s >= nview) s = nview - 1;
		if (s != sel) { sfx_play(SFX_MOVE); set_selection(s, 180); }
	}
}

/* the main loop's half of sleep / wake (see power_cb); 1 while input and Memory Stick work wait */
static unsigned pw_wake_t, pw_link_t;
static int power_frame(void) {
	if (pw_resume_t) {
		pw_wake_t = pw_resume_t;
		pw_resume_t = pw_switch_t = 0;
		pw_link_t = 0;
		pw_hold = 1;
		pspurp_remote_pause(1);
		main_at = "wake: gfx_resume";
		gfx_resume();
		covers_retry_failed();
		save_checked_for = -1;
		logf_("power: wake, main loop running (flags %08X)%s", (unsigned)pw_flags,
		      devlink_launcher_owns_sleep() ? ", PSPLink link back at 1.2 s" : devlink_loaded() ? ", pspurp-link restarts its own USB" : "");
	}
	if (pw_wake_t) {
		int dt = (int)(now_ms - pw_wake_t);   /* signed: the stamps are ms_now() | 1, can be ahead of now_ms */
		int done = 0;
		if (devlink_launcher_owns_sleep()) {
			int act = (sceUsbGetState() & USB_ST_ACTIVATED) != 0;
			/* back at 1.2 s (a stale link, if the suspend came before the stop, first goes down) */
			if (!pw_link_t && dt >= 1200) {
				/* the same clean restart as at boot: anything still active is stopped and waited idle first */
				char b[200];
				main_at = "wake: PSPLink link restart";
				int s0 = sceUsbGetState();
				if (act) {
					int s1 = usb_stop_all(b, sizeof b, 1000);
					logf_("usb: after resume state %03X -> %03X%s %s", (unsigned)s0, (unsigned)s1,
					      (s1 & USB_ST_ACTIVATED) ? " (not idle)" : "", b);
				} else logf_("usb: after resume state %03X (idle, %s)", (unsigned)s0,
				             usb_dev_down() ? "stopped at suspend" : "not stopped by the launcher");
				usb_hostfs_start(b, sizeof b);
				logf_("power: PSPLink link restarted: %s", b);
				pw_link_t = now_ms | 1;
			}
			done = (pw_link_t && (int)(now_ms - pw_link_t) >= 1500) || dt >= 8000;
		} else done = dt >= 1000;
		if (done && !devlink_loaded()) {
			int w = usb_watch_wake();
			if (w) logf_("usb: cable watch back after the wake (bus start %08X)", (unsigned)w);
			else if (st.link_auto) logf_("usb: cable watch back after the wake");
		}
		if (done) {
			pw_wake_t = pw_link_t = 0;
			pw_hold = 0;
			pspurp_remote_pause(0);
			logf_("power: wake settled (usb %03X)", sceUsbGetState());
		}
	}
	/* the power switch moved but no suspend followed (10 s): everything back */
	if (pw_switch_t && !pw_suspending && !pw_wake_t && (int)(now_ms - pw_switch_t) >= 10000) {
		char b[96] = "";
		pw_switch_t = 0;
		if (devlink_launcher_owns_sleep() && !(sceUsbGetState() & USB_ST_ACTIVATED)) usb_dev_wake(b, sizeof b);
		pw_asleep = 0;
		pw_hold = 0;
		pspurp_remote_pause(0);
		logf_("power: switch without a sleep%s%s", b[0] ? ", PSPLink link " : "", b);
	}
	return pw_hold;
}

/* every boot: the modules loaded right now (user mode sees the names of user modules; kernel ones may show as
 * ?<uid>), so an XMB start and a LoadExec start can be compared in launcher.log */
static void log_modules(void) {
	static SceUID ids[96];
	int n = 0;
	if (sceKernelGetModuleIdList(ids, sizeof ids, &n) < 0) { logf_("modules: list unavailable"); return; }
	if (n > 96) n = 96;
	char line[200];
	int len = snprintf(line, sizeof line, "modules at boot (%d):", n);
	for (int i = 0; i < n; i++) {
		SceKernelModuleInfo mi;
		memset(&mi, 0, sizeof mi);
		mi.size = sizeof mi;
		char nm[40];
		if (sceKernelQueryModuleInfo(ids[i], &mi) >= 0) snprintf(nm, sizeof nm, " %.27s", mi.name);
		else snprintf(nm, sizeof nm, " ?%X", (unsigned)ids[i]);
		if (len + (int)strlen(nm) >= (int)sizeof line - 1) { logf_("%s", line); len = snprintf(line, sizeof line, "modules:"); }
		len += snprintf(line + len, sizeof line - len, "%s", nm);
	}
	logf_("%s", line);
}

/* ---------------------------------------------------------------- main */
/* ---------------------------------------------------------------- memory stick repair needed
 * The FAT driver can leave every free cluster in one orphaned chain (a write that broke inside it: 2026-12-04/05).
 * After the next boot the PSP counts the FAT and finds (almost) nothing free, though the files are as small as
 * before. A card that is really full looks the same here, so the message says both; the PC app's check tells them
 * apart (lost space = used clusters no file accounts for) and its Repair (USB drive mode) gets the space back. */
static int card_warn;
static void card_check_lost(void) {
#ifdef PSPURP_CARD_WARN_TEST   /* PPSSPP: the host's free space; this build shows the message anyway */
	dev.ms_free_mb = 0.03;
	if (dev.ms_total_mb <= 0) dev.ms_total_mb = 3828;
#endif
	if (dev.ms_total_mb <= 0 || dev.ms_free_mb >= CARD_WARN_FREE_MB) return;
	card_warn = 1;
	logf_("card: only %.1f MB free of %.0f MB: full, or free space lost in a crash -> repair message shown",
	      dev.ms_free_mb, dev.ms_total_mb);
}
static int card_warn_input(const Input *in) {
	if (!card_warn) return 0;
	if (in->pressed & (PSP_CTRL_CROSS | PSP_CTRL_CIRCLE | PSP_CTRL_START)) { card_warn = 0; logf_("card: repair message closed"); }
	return 1;   /* nothing else reacts while it is shown */
}
static void draw_card_warn(void) {
	static const char *l[] = { "This Memory Stick has no free space left.",
	                           "If you did not fill it, a crash marked its free space as used.",
	                           "Connect the PSP to PSPURP on your PC:",
	                           "Check the Memory Stick, then Repair (USB drive mode)." };
	gfx_rect(0, 0, SCR_W, SCR_H, HEX(0, 160));
	float w = 452, h = 150, x = 240 - w / 2, y = 136 - h / 2;
	gfx_frame(x, y, w, h, 2, HEX(TH_ERROR, 255), C_PANEL, 3, C_SHADOW);
	text_sh(FACE_L, 240, baseline_top(FACE_L, y + 12), "Memory Stick needs a repair", C_TEXT, ALIGN_CENTER);
	for (int i = 0; i < 4; i++)
		gfx_text(FACE_M, 240, baseline_top(FACE_M, y + 44 + i * 20), l[i], i < 2 ? C_TEXT2 : C_TEXT, ALIGN_CENTER);
	/* the same button hint as the panels (Cross, Circle and START all close it) */
	float hw = 19 + text_width(FACE_S, "Continue");
	hint(ICON_CROSS, (int)(240 - hw / 2), y + h - 15, "Continue", 1);
}

int main(int argc, char *argv[]) {
	cardio_init();
	scePowerSetClockFrequency(333, 333, 166);
	pspSdkDisableFPUExceptions();
	trace_start();
	usbdn_req = sceKernelCreateSema("pspurp usbdn req", 0, 0, 1, NULL);
	usbdn_done = sceKernelCreateSema("pspurp usbdn done", 0, 0, 1, NULL);
	SceUID uth = sceKernelCreateThread("pspurp usbdown", usbdown_thread, 0x10, 0x1000, PSP_THREAD_ATTR_USER, NULL);
	if (uth >= 0) sceKernelStartThread(uth, 0, NULL);
	SceUID th = sceKernelCreateThread("pspurp callbacks", callback_thread, 0x11, 0x1000, PSP_THREAD_ATTR_USER, NULL);
	if (th >= 0) sceKernelStartThread(th, 0, NULL);

	own_set(argc > 0 && argv[0] ? argv[0] : "ms0:/PSP/GAME/PSPURP/EBOOT.PBP");
	log_rotate();
	/* players pass "pspurp-return=<reason>" */
	const char *ret_tag = NULL;
	if (argc > 1 && argv[1]) {
		if (!strncmp(argv[1], "pspurp-return=", 14)) ret_tag = argv[1] + 14;
	}
	logf_("boot %s argv0=%s argc=%d%s%s", PSPURP_VERSION, own_eboot, argc, ret_tag ? " return=" : "", ret_tag ? ret_tag : "");
	/* the menu plugin's crash return adds "pspurp-crash=<cause, thread, handler; epc/ra module+offset, badvaddr, sp>":
	 * the crashed game often held too much memory for the menu to write its own crash.log */
	if (argc > 2 && argv[2] && !strncmp(argv[2], "pspurp-crash=", 13)) logf_("crash: %.240s", argv[2] + 13);
	home_note();
	/* the brand splash on a cold start and on the restart after an update, not on a return from a game */
	int cold_boot = !ret_tag || !strcmp(ret_tag, "update");
	boot_loadexec = argc > 1;
	log_modules();
	state_defaults(&st);
	state_load(&st, NULL, state_path);
	now_ms = ms_now();
	load_library();
	logf_("library %d (0 ok, -1 missing, -2 bad, -3 no memory): %d games, last=%s", lib_status, lib.count, st.last);
	covers_init(&lib, lib_dir);
	refresh_device();
	logf_("card: write lock %s; user memory %u KB free (writes stop below %u KB)",
	      cardio_menu_linked() ? "shared with the menu plugin / link" : "local (no menu plugin)", cardio_user_free_kb(), CARDIO_USER_FLOOR_KB);
	card_check_lost();

	sceCtrlSetSamplingCycle(0);
	sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
	gfx_init();
	boot_t0 = ms_now();

	{ char d[200]; dev_on = devlink_wanted(own_dir, d, sizeof d); }
	dbg_user = st.debug;
	dbg_file = path_exists(DEBUG_FLAG);
	dbg_sync(dev_on);
	if (!path_exists(rootp("ms0:/PSP/PSPURP/players.txt"))) players_txt_write();
	if (sfx_init() == 0) sfx_enable(st.sounds); else logf_("sfx: no audio channel");
	saves_start();
	/* every USB session is finished here: usb_leave restarts before any Memory Stick write (fresh FAT mount) and
	 * leaves usb_session.txt / pending/ for this boot (return=usb); without return=usb the session ended without
	 * the launcher (HOME exit, power off while connected) */
	if (path_exists(USB_SESSION) || path_exists(USB_PENDING)) {
		int after_leave = ret_tag && !strcmp(ret_tag, "usb");
		logf_("usb: %s", after_leave ? "finishing the session after its restart (marker / pending files)"
		                             : "leftover session marker / pending files at start (ended without the launcher)");
		if (usb_apply_pending()) {
			char err[200];
			usb_stop_for_restart();
			log_flush();
			self_exec("pspurp-return=update", err, sizeof err, 1);
			logf_("usb: restart failed: %s", err);
			pspurp_remote_pause(0);
		}
	}
	sync_check();   /* a sync through a card reader: the summary at the next start */
	{   /* USB left active by what ran before (221 after an update restart: the next sleep died): clean stop,
	     * in place, then PSPLink / auto connect start it as on a cold boot */
		int s0 = usb_state_raw();
		if (s0 > 0 && (s0 & USB_ST_ACTIVATED)) {
			char b[200];
			int s1 = usb_stop_all(b, sizeof b, 1500);
			boot_usb_reset = 1;
			logf_("usb: reset at boot (state %03X -> %03X) %s", (unsigned)s0, (unsigned)s1, b);
		}
	}
	dev_start(0);   /* developer mode (dev.txt): PSPLink, remote input */
	journal_boot(ret_tag);
	/* the restart after a USB session (or its update): no storage fallback until the cable was out */
	if (ret_tag && (!strcmp(ret_tag, "usb") || !strcmp(ret_tag, "update"))) link_fb_armed = 0;
	if (path_exists(FB_MARK)) link_fb_armed = 0;   /* used for this plug-in already (until the cable is out) */
	self_snapshot();   /* the plugin files as they are: a sync over the link that changes them restarts us */
	/* the cable watch: loads the link (user mode) or, in developer mode, notices a link that failed to start */
	if (st.link_auto && !devlink_loaded()) { usb_auto_arm(); logf_("link: cable watch armed (bus only, state %03X)", usb_state()); }
	if (dev_on) logf_("boot: after dev start (link when the cable is in: %s)", st.link_auto ? "on" : "off");
	awake_start();
	unsigned boot_frames = 0;

	while (!exit_requested) {
		main_beat++;
		main_at = "loop";
		now_ms = ms_now();
		{   /* the HOME menu plugin is open over us: no input, launches, link work or card writes until it closes
			 * (it does not suspend our threads when we answer this every frame: none can stop inside a write) */
			static int menu_seen;
			if (cardio_menu_state() & 1) {
				if (!menu_seen) { menu_seen = 1; logf_("menu: open over the launcher (paused; user memory %u KB free)", cardio_user_free_kb()); }
				main_at = "menu open";
				sceKernelDelayThread(16000);
				continue;
			}
			if (menu_seen) { menu_seen = 0; logf_("menu: closed (user memory %u KB free)", cardio_user_free_kb()); }
		}
		if (state_dirty && !usb_mode && !log_block && !pw_hold && !pw_asleep && now_ms - state_retry_t >= 1000 && lib.count) state_store();
		Input in;

		if (usb_mode) {
			read_input(&in);
			if (!usb_frame(in.pressed)) {
				gfx_begin(HEX(BG_BOTTOM, 255));
				draw_usb();
				gfx_end();
				continue;
			}
			read_input(&in);   /* the Circle that disconnected is not a new press on the home screen */
			continue;
		}
		main_at = "power_frame";
		int held = power_frame();   /* around a sleep: drawn, but no input, launches or Memory Stick reads */
		main_at = "covers_frame";
		covers_frame();
		main_at = "input";
		read_input(&in);
		if (!held && !card_warn_input(&in)) handle_input(&in);
		if (!panel && !starting && !held) dev_combo(in.held);
		if (devlink_loaded() && !starting && !held) dev_launch();
		if (devlink_loaded() && !starting && !held) { dev_battery(); dev_storage(); }
		{   /* the menu plugin's developer-mode power mark, looked up every 2 s */
			static unsigned t_dp;
			if (!held && !usb_mode && now_ms - t_dp >= 2000) { t_dp = now_ms; devpower_seen = path_exists(rootp("ms0:/PSP/PSPURP/devpower.txt")); }
#ifdef PSPURP_SELF_RESTART_TEST   /* PPSSPP has no link / USB: ms0:/PSP/PSPURP/test-restart.txt = a self-restart (moved-folder test) */
			{ static unsigned t_tr; if (!usb_mode && now_ms - t_tr >= 1000) { t_tr = now_ms;
				if (path_exists(rootp("ms0:/PSP/PSPURP/test-restart.txt"))) { sceIoRemove(rootp("ms0:/PSP/PSPURP/test-restart.txt")); self_restart("pspurp-return=update", "test: test-restart.txt"); } } }
#endif
		}
		/* the PC link: loaded when the cable is in (Settings "PC link when the cable is in") */
		main_at = "link";
		xfer_poll();
		link_watch(held);
		link_nohost_watch(held);
		link_replug_watch(held);
		wifi_watch(held);
		if (!held) {   /* journal: the PC's acks (host0: at once, journal.ack every 5 s while linked), state changes */
			static unsigned t_ack, t_st;
			unsigned a = pspurp_remote_journal_ack();
			if (a || (link_connected() && now_ms - t_ack >= 5000)) { t_ack = now_ms; jr_acks(a); }
			if (now_ms - t_st >= 500) { t_st = now_ms; jr_state(0); }
			if (clock_jump_s) {   /* the clock / time zone were set (the PC's "sync clock" through the link) */
				char fl[96] = "", t[16];
				snprintf(t, sizeof t, "%d", clock_jump_s);
				clock_jump_s = 0;
				pj_kv(fl, sizeof fl, "delta", t);
				snprintf(t, sizeof t, "%d", sys_tz());
				pj_kv(fl, sizeof fl, "tz", t);
				pj_kvu(fl, sizeof fl, "dst", sys_dst());
				jr_append("clock", fl);
				hello_changed();
			}
			/* "pending apply" from the PC after a sync over the link: the files for PSP/GAME/PSPURP/ it put in
			 * PSP/PSPURP/pending/ go into place now (as after a USB session); a new launcher / plugin = restart */
			if (pspurp_remote_pending_apply()) {
				char upd[160] = "";
				int moved = self_follow();   /* the PC moved PSPURP's folder: pending files go to the new one */
				int k = usb_apply_pending_why(upd, sizeof upd);
				k += self_changed(upd, sizeof upd);
				if (moved) { k++; snprintf(upd + strlen(upd), sizeof upd - strlen(upd), "%sfolder moved", upd[0] ? ", " : ""); }
				logf_("link: pending apply: %s", k ? upd : "nothing of PSPURP's own");
				card_id_read();
				if (k) self_restart("pspurp-return=update", "PSPURP updated over the link");
				else { covers_shutdown(); load_library(); covers_init(&lib, lib_dir); refresh_device(); save_checked_for = -1; }
			}
		}
		/* System / confirm screens: battery and charger live, not as they were when the screen opened */
		if ((panel == P_SYSTEM || panel == P_CONFIRM) && now_ms - power_t0 >= 500) {
			int was = confirm_item ? battery_ok(confirm_item) : 0;
			device_poll_power(&dev);
			power_t0 = now_ms;
			if (panel == P_CONFIRM && confirm_item && battery_ok(confirm_item) != was)
				logf_("power: battery %d, ac %d, charging %d -> %s", dev.battery_percent, dev.ac_power,
				      dev.battery_charging, was ? "not ready" : "ready");
		}
		if (panel == P_SYNC && !panel_closing && !sync_touched && now_ms - panel_t0 >= 4000) close_panel();
		if (panel && panel_closing && now_ms - panel_t0 >= 120) panel = panel_closing = 0;

		/* covers: selected first, then outwards to +-3 */
		if (nview && !held) {
			int c = st.grid ? sel : (int)(pos + 0.5f), dmax = st.grid ? 6 : 3;   /* grid: about 5 columns x 2 */
			for (int d = 0; d <= dmax; d++) {
				if (c + d < nview && cover_request(view[c + d])) break;
				if (d && c - d >= 0 && cover_request(view[c - d])) break;
			}
		}
		/* saves_hint: once per selection, after the row has settled for 250 ms */
		Game *g = cur_game();
		if (g && save_checked_for != view[sel] && now_ms - settle_t0 > 250 && !starting && !held) {
			if (sv_sema >= 0) { sv_req = view[sel]; sceKernelSignalSema(sv_sema, 1); }
			else g->save_state = saves_present(g->saves_hint);   /* no thread: old way */
			save_checked_for = view[sel];
		}
		if (sv_done_gi >= 0) {   /* an answer from the saves thread */
			int gi = sv_done_gi;
			sv_done_gi = -1;
			if (gi < lib.count) lib.games[gi].save_state = sv_done_state;
		}

		main_at = "gfx_begin";
		gfx_begin(HEX(BG_BOTTOM, 255));
		main_at = "draw";
		hud_left = 200; hud_right = 464;   /* draw_home narrows this around the filter pill and counter */
		if (lib_status == LIB_MISSING) draw_lib_message("Library not found", "Sync this Memory Stick with PSPURP on your PC");
		else if (lib_status == LIB_BAD) draw_lib_message("Library can't be read", "Sync again with PSPURP on your PC");
		else if (lib_status == LIB_NOMEM) draw_lib_message("Library too big to load", "Remove some games with PSPURP on your PC");
		else if (!lib.count) draw_lib_message("No games yet", "Add games with PSPURP on your PC");
		else
#ifdef PSPURP_USB_SCREEN_TEST   /* PPSSPP has no USB storage: render the Connected to PC screen instead */
			draw_usb();
#else
			draw_home();
#endif
		/* top-bar link badges: under the panels' scrim like the rest of the top bar */
		if (devlink_loaded() && (dev_on || link_connected())) draw_link_badge();
		else if (link_failed && link_cable && st.link_auto) draw_nolink_badge("NO PC LINK");
		else if (link_nohost && link_cable && st.link_auto && devlink_loaded()) draw_nolink_badge("NO PC ANSWER");
		if (panel) draw_panel();
		draw_toast();
		unsigned bt = now_ms - boot_t0;
		draw_xfer();   /* the PC copying files over the link: on top of everything but the splash */
		if (card_warn) draw_card_warn();
		if (cold_boot) { if (bt < 1100) draw_splash(bt < 800 ? 1 : 1 - (bt - 800) / 300.0f); }
		else if (bt < 300) gfx_rect(0, 0, SCR_W, SCR_H, HEX(0, (int)(255 * (1 - bt / 300.0f))));
		main_at = "gfx_end";
		gfx_end();
		main_at = "after frame";
		/* developer mode: boot milestones, each line written + closed at once (a power-off keeps them) */
		if (dev_on && boot_frames < 121 && (++boot_frames == 1 || boot_frames == 30 || boot_frames == 120))
			logf_("boot: frame %u (%u ms), panel %d", boot_frames, now_ms - boot_t0, panel);

		/* Detailed logs: frame stats every 5 s (frames drawn, frames over 20 ms, worst frame) */
		/* only with Detailed logs chosen by the user (Settings), not just developer mode's debug.txt, and only
		 * a real stall (worst frame > 100 ms): this was a card write every 5 s all session long (2026-12-05) */
		if (st.debug) {
			static unsigned fs_t0, fs_prev, fs_n, fs_slow, fs_worst;
			unsigned t = ms_now();
			if (fs_prev) { unsigned d = t - fs_prev; fs_n++; if (d > 20) fs_slow++; if (d > fs_worst) fs_worst = d; }
			fs_prev = t;
			if (!fs_t0) fs_t0 = t;
			static unsigned fs_logged;
			if (t - fs_t0 > 15000) { fs_t0 = t; fs_n = fs_slow = fs_worst = 0; }   /* a sleep in between */
			else if (t - fs_t0 >= 5000 && !fs_slow && t - fs_logged < 60000) { fs_t0 = t; fs_n = fs_worst = 0; }
			else if (t - fs_t0 >= 5000 && fs_worst <= 100) { fs_t0 = t; fs_n = fs_slow = fs_worst = 0; }
			else if (t - fs_t0 >= 5000) {
				fs_logged = t;
				logf_("frames: %u in %u ms (%.1f fps), %u over 20 ms, worst %u ms, sel %d, user mem %u KB", fs_n, t - fs_t0,
				      fs_n * 1000.0 / (t - fs_t0), fs_slow, fs_worst, sel, cardio_user_free_kb());
				fs_t0 = t; fs_n = fs_slow = fs_worst = 0;
				fs_prev = ms_now();   /* the log write itself is not a frame */
			}
		}
		if (starting && !held && now_ms - start_t0 >= 260) do_launch();
	}
	int was_usb = usb_mode;
	if (usb_mode) usb_disconnect();   /* HOME while connected: the stick goes back before anything is written */
	if (power_locked) { scePowerUnlock(0); power_locked = 0; }
	if (!was_usb) {   /* after a USB session nothing is written: fatms still has its pre-session view (usb_leave) */
		usb_mode = 0;
		log_block = 0;
		if (lib.count) state_store();
		jr_state(1);
		logf_("exit (HOME)");
		log_flush_force(150, 1);
	}
	if (wifilink_loaded()) {   /* see exit_callback */
		wifilink_stop();
		if (!was_usb) { logf_("wifi: link stopped (exit)%s", wifilink_loaded() ? ", still busy" : ""); log_flush_force(150, 1); }
	}
	covers_shutdown();
	gfx_term();
	pw_cb_release();
	sceKernelExitGame();
	return 0;
}
