/* TUPRP launcher: the PSP home screen with game covers (see DESIGN.md section 4). MIT.
 * Starts every system's games through their players (launch protocol in DESIGN.md section 2) and
 * is started again by them when the game quits. */
#include <pspkernel.h>
#include <pspctrl.h>
#include <psppower.h>
#include <pspsdk.h>
#include <pspiofilemgr.h>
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

PSP_MODULE_INFO("TUPRPLauncher", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(-2048);

#ifndef TUPRP_VERSION
#define TUPRP_VERSION "1.1"
#endif

/* ---------------------------------------------------------------- colours */
#define C_TEXT HEX(0xF2F4F7, 255)
#define C_TEXT2 HEX(0xAEB6C4, 255)
#define C_MUTED HEX(0x8A93A3, 255)
#define C_PANEL HEX(0x1E222B, 245)
#define BG_TOP 0x171A21
#define BG_BOTTOM 0x0B0D11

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
static const int FILTERS[] = {-1, SYS_RPGMAKER, SYS_GBA, SYS_GBGBC, SYS_NES, SYS_PICO8, SYS_TIC80, SYS_BITSY, SYS_LOVE};
#define NFILTERS 9
static const char *filter_label(int f) { return f < 0 ? "All" : system_label(f); }
static unsigned filter_rgb(int f) {
	static const unsigned c[] = {0x4F8EF7, 0x8E6CF7, 0x6DBE45, 0xE4473F, 0xFFA300, 0xF2C94C, 0xE8558F, 0x41A6F6, 0x6B7280};
	return f < 0 || f >= SYS_COUNT ? 0xE6E8EC : c[f];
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
static unsigned glow_from = 0xE6E8EC, glow_to = 0xE6E8EC, glow_t0;

/* filter slide */
static int *old_view, old_nview, filt_dir;
static float old_pos;
static int old_filter;
static unsigned filt_t0;
static int filt_anim;

enum { P_NONE, P_DETAILS, P_SETTINGS, P_ERROR, P_SYSTEM, P_CONFIRM, P_HOWTO };
#define SETTINGS_ROWS 3
#define C_OK HEX(0x6DBE45, 255)
#define C_WARN HEX(0xF2706B, 255)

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

static int starting;
static unsigned start_t0;
static unsigned boot_t0;

static int save_checked_for = -1;   /* game index whose saves_hint was checked */
static unsigned settle_t0;

static char ms_free[80];

/* launcher.log next to the EBOOT: one line per boot / launch / error (opened and closed each time, so
 * it survives a crash; started fresh when it grows past 32 KB) */
static char log_path[300];
static void logf_(const char *fmt, ...) {
	FILE *f = fopen(log_path, "a");
	if (!f) return;
	time_t t = time(NULL);
	fprintf(f, "%lu ", (unsigned long)t);
	va_list ap;
	va_start(ap, fmt);
	vfprintf(f, fmt, ap);
	va_end(ap);
	fputc('\n', f);
	fclose(f);
}

static unsigned ms_now(void) { return (unsigned)(sceKernelGetSystemTimeWide() / 1000); }

/* ---------------------------------------------------------------- HOME */
/* A game left with HOME -> "Quit game? Yes" and chain-loaded us: on hardware the system's quit request then also
 * reaches the launcher a few seconds after it starts (launcher.log: "boot" then "exit (HOME)" 3-6 s later) and
 * would drop to the XMB. So for a while after such a return the exit callback is ignored (logged). Players pass
 * argv[1] = "tuprp-return=<reason>"; RetroArch cores pass nothing, so a recent launch counts too. */
static volatile unsigned ignore_exit_until_ms;
static volatile int exit_ignored;
static unsigned ms_now(void);
static int exit_callback(int a, int b, void *c) {
	if (ms_now() < ignore_exit_until_ms) { exit_ignored++; return 0; }
	exit_requested = 1;
	for (int i = 0; i < 30; i++) sceKernelDelayThread(100000); /* the main loop exits first normally */
	sceKernelExitGame();
	return 0;
}
static int callback_thread(SceSize args, void *argp) {
	int cbid = sceKernelCreateCallback("tuprp exit", exit_callback, NULL);
	sceKernelRegisterExitCallback(cbid);
	sceKernelSleepThreadCB();
	return 0;
}

/* ---------------------------------------------------------------- library view */
static int filter_count(int f) {
	if (f < 0) return lib.count;
	int n = 0;
	for (int i = 0; i < lib.count; i++) n += lib.games[i].sys == f;
	return n;
}

static Game *cur_game(void) { return nview ? &lib.games[view[sel]] : NULL; }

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
		unsigned c = g >= 0 ? game_rgb(&lib.games[g]) : 0xE6E8EC;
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

static void load_library(void) {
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

static void when_text(unsigned t, char *out, int len, const char *prefix) {
	static const char *MON[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
	time_t nowt = time(NULL);
	long days = ((long)nowt / 86400) - ((long)t / 86400);
	if (days <= 0) snprintf(out, len, "%s today", prefix);
	else if (days == 1) snprintf(out, len, "%s yesterday", prefix);
	else if (days < 7) snprintf(out, len, "%s %ld days ago", prefix, days);
	else if (days < 14) snprintf(out, len, "%s last week", prefix);
	else {
		time_t tt = t;
		struct tm *tm = gmtime(&tt);
		struct tm now_tm = *gmtime(&nowt);
		if (tm->tm_year == now_tm.tm_year) snprintf(out, len, "%s %d %s", prefix, tm->tm_mday, MON[tm->tm_mon]);
		else snprintf(out, len, "%s %d %s %d", prefix, tm->tm_mday, MON[tm->tm_mon], tm->tm_year + 1900);
	}
}

static void date_text(unsigned t, char *out, int len) {
	static const char *MON[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
	time_t tt = t;
	struct tm *tm = gmtime(&tt);
	snprintf(out, len, "Added %d %s %d", tm->tm_mday, MON[tm->tm_mon], tm->tm_year + 1900);
}

/* ---------------------------------------------------------------- drawing */
static void draw_background(void) {
	gfx_vgrad(0, 0, SCR_W, SCR_H, HEX(BG_TOP, 255), HEX(BG_BOTTOM, 255));
}

static void draw_wordmark(float alpha) {
	const char *w = "TUPRP";
	float x = 16, y = baseline_mid(FACE_L, 24);
	char ch[2] = {0, 0};
	for (const char *p = w; *p; p++) {
		ch[0] = *p;
		x += gfx_text(FACE_L, x, y, ch, col_alpha(C_TEXT, alpha), ALIGN_LEFT) + 4;
	}
}

static void draw_icon(int icon, float x, float y, uint32_t c) {
	const FontIcon *ic = &font_icons[icon];
	/* reuse the font atlas binding through a 1-glyph text sprite */
	extern void gfx_atlas(int u, int v, int w, int h, float x, float y, uint32_t c);
	gfx_atlas(ic->x, ic->y, ic->w, ic->h, x, y, c);
}

static void draw_pill(float cx, float cy, const char *text, unsigned rgb, float alpha, float xoff) {
	float tw = text_width(FACE_S, text);
	float w = tw + 32, h = 24;
	gfx_rrect(cx - w / 2, cy - h / 2, w, h, 12, HEX(0xFFFFFF, (int)(28 * alpha)));
	gfx_text(FACE_S, cx + xoff, baseline_mid(FACE_S, cy), text, with_alpha(rgb, alpha), ALIGN_CENTER);
	gfx_text(FACE_S, cx - w / 2 - 12, baseline_mid(FACE_S, cy), "L", col_alpha(C_MUTED, 1), ALIGN_RIGHT);
	gfx_text(FACE_S, cx + w / 2 + 12, baseline_mid(FACE_S, cy), "R", col_alpha(C_MUTED, 1), ALIGN_LEFT);
}

/* placeholder card: system tint + title (2 lines max) + short system name */
static void draw_placeholder(const Game *g, float x, float y, float w, float h, float bright, float alpha) {
	unsigned rgb = game_rgb(g);
	unsigned fill = mix_rgb(0x1C2028, rgb, 0.35f);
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
	gfx_text(FACE_S, x + 10, baseline_mid(FACE_S, y + h - 16), game_short(g), with_alpha(mix_rgb(0, rgb, bright), alpha), ALIGN_LEFT);
}

static void draw_cover(int gi, float cx, float cy, float scale, float bright, float alpha, int selected) {
	const Game *g = &lib.games[gi];
	float w = 144 * scale, h = 80 * scale;
	float x = cx - w / 2, y = cy - h / 2;
	float wsel = (scale - 1) / 0.10f;
	if (wsel > 1) wsel = 1;
	if (wsel > 0.01f) { /* shadow: 3 outset steps + core */
		float sa = 0.5f * wsel * alpha;
		gfx_rect(x - 4, y, w + 8, h + 8, HEX(0, (int)(sa * 0.25f * 255)));
		gfx_rect(x - 2, y + 2, w + 4, h + 4, HEX(0, (int)(sa * 0.35f * 255)));
		gfx_rect(x, y + 4, w, h, HEX(0, (int)(sa * 0.8f * 255)));
	}
	int cst;
	unsigned age = 0;
	const Texture *t = cover_get(gi, &cst, &age);
	float fade = t ? clamp01(age / 160.0f) : 0;
	if (fade < 1) draw_placeholder(g, x, y, w, h, bright, alpha);
	if (t) {
		int b = (int)(bright * 255);
		gfx_tex(t, x, y, w, h, RGBA(b, b, b, (int)(fade * alpha * 255)), scale != 1.0f);
	}
	if (wsel > 0.01f) {
		uint32_t fc = HEX(0xFFFFFF, (int)(230 * wsel * alpha));
		gfx_rect(x - 2, y - 2, w + 4, 2, fc);
		gfx_rect(x - 2, y + h, w + 4, 2, fc);
		gfx_rect(x - 2, y, 2, h, fc);
		gfx_rect(x + w, y, 2, h, fc);
	}
	if (st.badges && !selected && wsel < 0.5f) {
		const char *lab = game_short(g);
		float bw = text_width(FACE_S, lab) + 14;
		gfx_rrect(x + 6, y + 56, bw, 18, 9, with_alpha(game_rgb(g), alpha * (1 - wsel * 2)));
		gfx_text(FACE_S, x + 6 + bw / 2, baseline_mid(FACE_S, y + 65), lab, HEX(0x0B0D11, (int)(255 * alpha * (1 - wsel * 2))), ALIGN_CENTER);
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
		else if (others_dim < 1) bright *= others_dim;
		float cx = 240 + (i - p) * 156 + xoff;
		draw_cover(v[i], cx, 112, scale, bright, alpha, i == selidx);
	}
}

static void info_line(const Game *g, char *rest, int len, int with_save) {
	char item[96] = "";
	if (g->played) when_text(g->played, item, sizeof item, "Played");
	else if (g->info[0]) snprintf(item, sizeof item, "%s", g->info);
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
	gfx_text(FACE_L, 240 + xoff, baseline_top(FACE_L, 170), text_fit(FACE_L, g->title, 448, buf, sizeof buf), col_alpha(C_TEXT, alpha), ALIGN_CENTER);
	info_line(g, rest, sizeof rest, 1);
	const char *sysn = game_long(g);
	float w1 = text_width(FACE_M, sysn);
	char fit[200];
	const char *r = text_fit(FACE_M, rest, 448 - w1, fit, sizeof fit);
	float total = w1 + text_width(FACE_M, r);
	float x = 240 - total / 2 + xoff, y = baseline_top(FACE_M, 202);
	gfx_text(FACE_M, x, y, sysn, with_alpha(game_rgb(g), alpha), ALIGN_LEFT);
	gfx_text(FACE_M, x + w1, y, r, col_alpha(C_TEXT2, alpha), ALIGN_LEFT);
}

static void draw_footer(float alpha) {
	float x = 16, y = baseline_mid(FACE_S, 252);
	uint32_t c = col_alpha(C_MUTED, alpha);
	draw_icon(ICON_CROSS, x, 244, c);
	x += 22;
	x += gfx_text(FACE_S, x, y, "Start", c, ALIGN_LEFT) + 26;
	draw_icon(ICON_TRIANGLE, x, 244, c);
	x += 22;
	x += gfx_text(FACE_S, x, y, "Details \xC2\xB7 Sort", c, ALIGN_LEFT) + 26;
	draw_icon(ICON_START, x, 246, c);
	x += 44;
	gfx_text(FACE_S, x, y, "Settings", c, ALIGN_LEFT);
}

static void draw_home(void) {
	draw_background();
	draw_wordmark(1);
	/* glow band */
	float gt = clamp01((now_ms - glow_t0) / 240.0f);
	unsigned gc = mix_rgb(glow_from, glow_to, gt);
	gfx_hgrad(0, 56, 240, 112, HEX(gc, 0), HEX(gc, 41));
	gfx_hgrad(240, 56, 240, 112, HEX(gc, 41), HEX(gc, 0));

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
	gfx_text(FACE_S, 464, baseline_mid(FACE_S, 24), cnt, C_TEXT2, ALIGN_RIGHT);

	/* selection animation */
	float pt = pos_dur ? clamp01((now_ms - pos_t0) / (float)pos_dur) : 1;
	pos = pos_from + (sel - pos_from) * ease_out(pt);

	float sscale = 0, dim = 1;
	if (starting) {
		float p = ease_out((now_ms - start_t0) / 200.0f);
		sscale = 1.10f + 0.08f * p;
		dim = 1 - 0.6f * p;
	}
	if (filt_anim) {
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
		draw_row(view, nview, pos, sel, 0, 1, sscale, dim);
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
			gfx_text(FACE_L, 240, baseline_top(FACE_L, 174), text_fit(FACE_L, buf, 448, fit, sizeof fit), C_TEXT, ALIGN_CENTER);
			gfx_text(FACE_M, 240, baseline_top(FACE_M, 204), game_long(g), HEX(game_rgb(g), 255), ALIGN_CENTER);
			return;
		}
		/* title/info crossfade: old out 80 ms, new in 100 ms */
		unsigned t = now_ms - text_t0;
		if (text_prev >= 0 && t < 80) draw_title_info(text_prev, 1 - t / 80.0f, 0);
		else draw_title_info(text_game, text_prev >= 0 ? clamp01((t - 80) / 100.0f) : 1, 0);
	}
	draw_footer(1);
}

static void draw_message(const char *big, const char *small) {
	draw_background();
	draw_wordmark(1);
	gfx_text(FACE_L, 240, baseline_top(FACE_L, 108), big, C_TEXT, ALIGN_CENTER);
	gfx_text(FACE_M, 240, baseline_top(FACE_M, 140), small, C_TEXT2, ALIGN_CENTER);
}

static void card(float x0, float y0, float x1, float y1, unsigned accent, float a, float rise) {
	float w = x1 - x0 + 1, h = y1 - y0 + 1;
	y0 += rise;
	gfx_rect(x0 - 4, y0 + 2, w + 8, h + 8, HEX(0, (int)(40 * a)));
	gfx_rect(x0 - 2, y0 + 4, w + 4, h + 4, HEX(0, (int)(60 * a)));
	gfx_rect(x0, y0, w, h, col_alpha(C_PANEL, a));
	gfx_rect(x0, y0, w, 2, with_alpha(accent, a));
}

static void hint(int icon, float x, float y, const char *label, float a) {
	draw_icon(icon, x, y - 8, col_alpha(C_MUTED, a));
	gfx_text(FACE_S, x + 22, baseline_mid(FACE_S, y), label, col_alpha(C_MUTED, a), ALIGN_LEFT);
}

static float panel_alpha(void) {
	unsigned t = now_ms - panel_t0;
	if (panel_closing) return 1 - ease_out(t / 120.0f);
	return ease_out(t / 160.0f);
}

/* ---------------------------------------------------------------- System (Start › System) */
static void refresh_device(void) {
	char path[340];
	device_collect(&dev, "TUPRP Launcher " TUPRP_VERSION, 0);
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
	gfx_text(FACE_M, 176, baseline_top(FACE_M, y - 2), text_fit(FACE_M, value, 248, fit, sizeof fit), col_alpha(vc, a), ALIGN_LEFT);
}

static void draw_system_panel(float a, float rise, unsigned acc) {
	char v[160], fw[16], cfw[64], how[64];
	card(40, 20, 439, 251, acc, a, rise);
	gfx_text(FACE_S, 56, baseline_mid(FACE_S, 36 + rise), "SYSTEM", col_alpha(C_MUTED, a), ALIGN_LEFT);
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
		snprintf(v, sizeof v, "%d %%%s", dev.battery_percent, DEVICE_CHARGER(&dev) ? "  \xC2\xB7  charger connected" : "  \xC2\xB7  on battery");
	else snprintf(v, sizeof v, "%s", DEVICE_CHARGER(&dev) ? "No battery  \xC2\xB7  charger connected" : "Unknown");
	sys_line(y += 22, "Battery", v, C_TEXT2, a);
	if (dev.ms_total_mb > 0) snprintf(v, sizeof v, "%.1f GB free of %.1f GB", dev.ms_free_mb / 1024, dev.ms_total_mb / 1024);
	else snprintf(v, sizeof v, "unknown");
	sys_line(y += 22, "Memory Stick", v, C_TEXT2, a);
	y += 30;
	if (nsys_actions) {
		for (int i = 0; i < nsys_actions; i++) {
			float ry = y + i * 28;
			if (i == panel_row) {
				gfx_rect(52, ry, 376, 26, HEX(0xFFFFFF, (int)(31 * a)));
				gfx_rect(52, ry + 4, 4, 18, with_alpha(acc, a));
			}
			snprintf(v, sizeof v, "%s  \xC2\xB7  %s %s", action_label(sys_actions[i]), sys_actions[i]->tool, sys_actions[i]->version);
			char fit[200];
			gfx_text(FACE_M, 66, baseline_mid(FACE_M, ry + 13), text_fit(FACE_M, v, 352, fit, sizeof fit),
			         col_alpha(i == panel_row ? C_TEXT : C_TEXT2, a), ALIGN_LEFT);
		}
		hint(ICON_CROSS, 232, 230 + rise, "Choose", a);
	} else {
		gfx_text(FACE_S, 56, baseline_top(FACE_S, y), "TUPRP on your computer reads this from the", col_alpha(C_MUTED, a), ALIGN_LEFT);
		gfx_text(FACE_S, 56, baseline_top(FACE_S, y + 19), "memory stick (device.json).", col_alpha(C_MUTED, a), ALIGN_LEFT);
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
	card(40, 20, 439, 251, 0xF2706B, a, rise);
	int persist = !strcmp(it->action, "persist");
	gfx_text(FACE_L, 56, baseline_top(FACE_L, 32 + rise), persist ? "Make CFW permanent" : "Update CFW",
	         col_alpha(C_TEXT, a), ALIGN_LEFT);
	snprintf(v, sizeof v, "This starts %s %s. It changes the", it->tool, it->version);
	const char *generic[5] = {
		v,
		"PSP's system files. If the power is cut while it",
		"works, the PSP may no longer start.",
		"Follow its screens: it asks again before it",
		"writes. Keep the memory stick in.",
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
	if (dev.battery_percent >= 0) snprintf(v, sizeof v, "Battery %d %%", dev.battery_percent);
	else snprintf(v, sizeof v, "Battery unknown");
	gfx_text(FACE_M, 56, baseline_top(FACE_M, y), v, col_alpha(lvl ? C_OK : C_WARN, a), ALIGN_LEFT);
	gfx_text(FACE_M, 196, baseline_top(FACE_M, y), chg ? "Charger: connected" : "Charger: not connected",
	         col_alpha(chg ? C_OK : C_WARN, a), ALIGN_LEFT);
	if (!ok) {
		if (!chg && !lvl) snprintf(v, sizeof v, "Plug in the charger and charge to at least %d %%.", it->min_battery);
		else if (!chg) snprintf(v, sizeof v, "Plug in the charger (the battery level is fine).");
		else if (dev.battery_percent < 0) snprintf(v, sizeof v, "The battery level can't be read.");
		else snprintf(v, sizeof v, "Charge to at least %d %% (the charger is in).", it->min_battery);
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
	card(40, 20, 439, 251, 0xF2706B, a, rise);
	snprintf(v, sizeof v, "Start %s from the PSP menu", name);
	gfx_text(FACE_L, 56, baseline_top(FACE_L, 32 + rise), text_fit(FACE_L, v, 368, fit, sizeof fit), col_alpha(C_TEXT, a), ALIGN_LEFT);
	char l2[120];
	const char *lines[6];
	int n = 0;
	if (staged_is_updater(it)) {
		/* Infinity steps, as confirmed on hardware (PSP Street, PRO, 6.60) */
		snprintf(l2, sizeof l2, "2. Game \xC2\xBB Memory Stick \xC2\xBB %s: installs it.", name);
		lines[n++] = "1. Run PRO Update (your CFW's installer) first.";
		lines[n++] = l2;
		lines[n++] = "3. Start it again. In Configuration, pick PRO";
		lines[n++] = "    with Cross.";
		lines[n++] = "4. Turn the PSP fully off and on.";
		lines[n++] = "It runs without Fast Recovery.";
	} else {
		snprintf(l2, sizeof l2, "Game \xC2\xBB Memory Stick \xC2\xBB %s", name);
		lines[n++] = "The launcher can't start it from here. In the";
		lines[n++] = "PSP menu open";
		lines[n++] = l2;
		lines[n++] = "and follow its screens.";
	}
	float y = 60 + rise;
	for (int i = 0; i < n; i++, y += 18)
		gfx_text(FACE_S, 56, baseline_top(FACE_S, y), text_fit(FACE_S, lines[i], 372, fit, sizeof fit),
		         col_alpha(i < 5 ? C_TEXT : C_TEXT2, a), ALIGN_LEFT);
	snprintf(v, sizeof v, "Charger in, battery at least %d %%.", it->min_battery);
	gfx_text(FACE_S, 56, baseline_top(FACE_S, 172 + rise), v, col_alpha(C_WARN, a), ALIGN_LEFT);
	if (howto_why[0])
		gfx_text(FACE_S, 56, baseline_top(FACE_S, 194 + rise), text_fit(FACE_S, howto_why, 368, fit, sizeof fit), col_alpha(C_MUTED, a), ALIGN_LEFT);
	hint(ICON_CIRCLE, 352, 230 + rise, "Back", a);
}

static void draw_panel(void) {
	float a = panel_alpha();
	float rise = 12 * (1 - a);
	gfx_rect(0, 0, SCR_W, SCR_H, HEX(0, (int)(140 * a)));
	const Game *g = cur_game();
	unsigned acc = g ? game_rgb(g) : 0xE6E8EC;
	char buf[200], fit[200];
	if (panel == P_DETAILS) {
		card(40, 32, 439, 247, acc, a, rise);
		gfx_text(FACE_S, 56, baseline_mid(FACE_S, 50 + rise), "SORT BY", col_alpha(C_MUTED, a), ALIGN_LEFT);
		gfx_text(FACE_S, 232, baseline_mid(FACE_S, 50 + rise), "DETAILS", col_alpha(C_MUTED, a), ALIGN_LEFT);
		static const char *S4[] = {"Recently played", "Title", "Recently added", "System"};
		for (int i = 0; i < SORT_COUNT; i++) {
			float y = 68 + i * 28 + rise;
			if (i == panel_row) {
				gfx_rect(52, y, 160, 26, HEX(0xFFFFFF, (int)(31 * a)));
				gfx_rect(52, y + 4, 4, 18, with_alpha(acc, a));
			}
			gfx_text(FACE_M, 66, baseline_mid(FACE_M, y + 13), S4[i], col_alpha(i == panel_row ? C_TEXT : C_TEXT2, a), ALIGN_LEFT);
		}
		if (g) {
			gfx_text(FACE_L, 232, baseline_top(FACE_L, 68 + rise), text_fit(FACE_L, g->title, 196, fit, sizeof fit), col_alpha(C_TEXT, a), ALIGN_LEFT);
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
	} else if (panel == P_SETTINGS) {
		card(40, 32, 439, 247, acc, a, rise);
		gfx_text(FACE_S, 56, baseline_mid(FACE_S, 50 + rise), "SETTINGS", col_alpha(C_MUTED, a), ALIGN_LEFT);
		static const char *ROWS[SETTINGS_ROWS] = {"Show system badges", "Reload library", "System"};
		for (int i = 0; i < SETTINGS_ROWS; i++) {
			float y = 64 + i * 28 + rise;
			if (i == panel_row) {
				gfx_rect(52, y, 376, 26, HEX(0xFFFFFF, (int)(31 * a)));
				gfx_rect(52, y + 4, 4, 18, with_alpha(acc, a));
			}
			gfx_text(FACE_M, 66, baseline_mid(FACE_M, y + 13), ROWS[i], col_alpha(i == panel_row ? C_TEXT : C_TEXT2, a), ALIGN_LEFT);
			if (i == 0) gfx_text(FACE_M, 416, baseline_mid(FACE_M, y + 13), st.badges ? "On" : "Off", col_alpha(C_MUTED, a), ALIGN_RIGHT);
			if (i == 2) gfx_text(FACE_M, 416, baseline_mid(FACE_M, y + 13), device_model_name(dev.model), col_alpha(C_MUTED, a), ALIGN_RIGHT);
		}
		gfx_text(FACE_S, 56, baseline_mid(FACE_S, 160 + rise), "ABOUT", col_alpha(C_MUTED, a), ALIGN_LEFT);
		int nsys = 0;
		for (int f = 0; f < SYS_COUNT; f++) nsys += filter_count(f) > 0;
		char l0[64], l3[64];
		snprintf(l0, sizeof l0, "TUPRP Launcher %s", TUPRP_VERSION);
		snprintf(l3, sizeof l3, "Library  \xC2\xB7  %d game%s, %d system%s", lib.count, lib.count == 1 ? "" : "s", nsys, nsys == 1 ? "" : "s");
		const char *lines[3] = {l0, ms_free, l3};
		for (int i = 0; i < 3; i++)
			if (lines[i][0]) gfx_text(FACE_M, 56, baseline_top(FACE_M, 172 + 20 * i + rise), lines[i], col_alpha(i ? C_TEXT2 : C_TEXT, a), ALIGN_LEFT);
		hint(ICON_CIRCLE, 360, 230 + rise, "Close", a);
	} else if (panel == P_SYSTEM) {
		draw_system_panel(a, rise, acc);
	} else if (panel == P_CONFIRM) {
		draw_confirm_panel(a, rise, acc);
	} else if (panel == P_HOWTO) {
		draw_howto_panel(a, rise);
	} else if (panel == P_ERROR) {
		card(40, 76, 439, 195, acc, a, rise);
		gfx_text(FACE_L, 56, baseline_top(FACE_L, 88 + rise), text_fit(FACE_L, err_title, 368, fit, sizeof fit), col_alpha(C_TEXT, a), ALIGN_LEFT);
		gfx_text(FACE_M, 56, baseline_top(FACE_M, 120 + rise), err_what, col_alpha(C_TEXT2, a), ALIGN_LEFT);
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
	if (sceIoDevctl("ms0:", 0x02425818, &p, sizeof p, NULL, 0) < 0) return;
	double cl = (double)info.sector_size * info.sectors_per_cluster;
	double fr = info.free_clusters * cl / (1024.0 * 1024 * 1024), tot = info.max_clusters * cl / (1024.0 * 1024 * 1024);
	snprintf(ms_free, sizeof ms_free, "Memory Stick  \xC2\xB7  %.1f GB free of %.1f GB", fr, tot);
}

/* ---------------------------------------------------------------- launching */
static void open_panel(int p, int row) {
	panel = p;
	panel_closing = 0;
	panel_row = row;
	panel_t0 = now_ms;
}
static void close_panel(void) {
	if (!panel || panel_closing) return;
	panel_closing = 1;
	panel_t0 = now_ms;
}

static void show_error(const Game *g, const char *what, const char *path) {
	logf_("error %s: %s %s", g->id, what, path ? path : "");
	snprintf(err_title, sizeof err_title, "Can't start %s", g->title);
	snprintf(err_what, sizeof err_what, "%s", what);
	snprintf(err_path, sizeof err_path, "%s", path ? path : "");
	open_panel(P_ERROR, 0);
}

static void try_start(void) {
	Game *g = cur_game();
	if (!g) return;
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

static void do_launch(void) {
	Game *g = cur_game();
	g->played = (unsigned)time(NULL);
	snprintf(st.last, sizeof st.last, "%s", g->id);
	state_save(&st, &lib, state_path);
	/* the display freezes during LoadExec: both buffers hold the final frame */
	for (int i = 0; i < 2; i++) { gfx_begin(0xFF000000); draw_home(); gfx_end(); }
	covers_shutdown();
	const char *argv[MAX_ARGS + 2];
	int argc = 0;
	argv[argc++] = g->argv0;
	for (int i = 0; i < g->nargs; i++) argv[argc++] = g->args[i];
	argv[argc++] = own_eboot;
	logf_("launch %s: %s argv0=%s arg1=%s return=%s", g->id, g->eboot, argv[0], g->nargs ? g->args[0] : "-", own_eboot);
	char err[300];
	launch_eboot(own_dir, g->eboot, argv, argc, err, sizeof err);
	/* only here on failure */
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
		launch_eboot(own_dir, it->eboot, (const char *const[]){it->eboot}, 1, err, sizeof err);
		logf_("installer failed: %s", err);
		snprintf(howto_why, sizeof howto_why, "(It did not start from the launcher.)");
	}
	covers_init(&lib, lib_dir);
	open_panel(P_HOWTO, 0);
}

/* ---------------------------------------------------------------- input */
typedef struct { unsigned held, pressed; int rep_lr, rep_ud; } Input;
static unsigned lr_t0, lr_next, ud_next;

static void read_input(Input *in) {
	static unsigned prev;
	SceCtrlData pad;
	sceCtrlPeekBufferPositive(&pad, 1);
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
		if (panel == P_SYSTEM) {
			if (nsys_actions && in->rep_ud) panel_row = (panel_row + in->rep_ud + nsys_actions) % nsys_actions;
			if (in->pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_START)) { open_panel(P_SETTINGS, 2); return; }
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
		int rows = panel == P_DETAILS ? SORT_COUNT : SETTINGS_ROWS;
		if (in->rep_ud) panel_row = (panel_row + in->rep_ud + rows) % rows;
		if (in->pressed & PSP_CTRL_CIRCLE) close_panel();
		if (panel == P_DETAILS) {
			if (in->pressed & PSP_CTRL_TRIANGLE) close_panel();
			if (in->pressed & PSP_CTRL_CROSS) {
				if (panel_row != st.sort) {
					int keep = nview ? view[sel] : -1;
					st.sort = panel_row;
					rebuild_view(keep);
					state_save(&st, &lib, state_path);
				}
				close_panel();
			}
		} else {
			if (in->pressed & PSP_CTRL_START) close_panel();
			if (panel_row == 0 && ((in->pressed & PSP_CTRL_CROSS) || in->rep_lr)) {
				st.badges = !st.badges;
				state_save(&st, &lib, state_path);
			}
			if (panel_row == 1 && (in->pressed & PSP_CTRL_CROSS)) {
				covers_shutdown();
				load_library();
				covers_init(&lib, lib_dir);
				close_panel();
			}
			if (panel_row == 2 && (in->pressed & PSP_CTRL_CROSS)) {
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
	if (in->pressed & PSP_CTRL_CROSS) { try_start(); return; }
	unsigned rep = now_ms - lr_t0 > 1200 ? 45 : 90;
	if (in->rep_lr) {
		int s = sel + in->rep_lr;
		if (s >= 0 && s < nview) set_selection(s, (in->pressed & (PSP_CTRL_LEFT | PSP_CTRL_RIGHT)) ? 180 : rep);
	}
	if (in->rep_ud) {
		int s = sel + 10 * in->rep_ud;
		if (s < 0) s = 0;
		if (s >= nview) s = nview - 1;
		if (s != sel) set_selection(s, 180);
	}
}

/* ---------------------------------------------------------------- main */
int main(int argc, char *argv[]) {
	scePowerSetClockFrequency(333, 333, 166);
	pspSdkDisableFPUExceptions();
	SceUID th = sceKernelCreateThread("tuprp callbacks", callback_thread, 0x11, 0x1000, PSP_THREAD_ATTR_USER, NULL);
	if (th >= 0) sceKernelStartThread(th, 0, NULL);

	snprintf(own_eboot, sizeof own_eboot, "%s", argc > 0 && argv[0] ? argv[0] : "ms0:/PSP/GAME/TUPRP/EBOOT.PBP");
	snprintf(own_dir, sizeof own_dir, "%s", own_eboot);
	char *s = strrchr(own_dir, '/');
	if (s) *s = 0;
	snprintf(state_path, sizeof state_path, "%s/state.txt", own_dir);

	snprintf(log_path, sizeof log_path, "%s/launcher.log", own_dir);
	{
		FILE *f = fopen(log_path, "r");
		long n = 0;
		if (f) { fseek(f, 0, SEEK_END); n = ftell(f); fclose(f); }
		if (n > 32 * 1024) remove(log_path);
	}
	const char *ret_tag = argc > 1 && argv[1] && !strncmp(argv[1], "tuprp-return=", 13) ? argv[1] + 13 : NULL;
	if (ret_tag && !strcmp(ret_tag, "home")) ignore_exit_until_ms = ms_now() + 15000;
	logf_("boot %s argv0=%s argc=%d%s%s", TUPRP_VERSION, own_eboot, argc, ret_tag ? " return=" : "", ret_tag ? ret_tag : "");
	state_defaults(&st);
	state_load(&st, NULL, state_path);
	now_ms = ms_now();
	load_library();
	logf_("library %d (0 ok, -1 missing, -2 bad, -3 no memory): %d games, last=%s", lib_status, lib.count, st.last);
	if (!ret_tag) {   /* back from a RetroArch core (no tag) shortly after a launch: same guard, 10 s */
		for (int i = 0; i < lib.count; i++)
			if (!strcmp(lib.games[i].id, st.last) && lib.games[i].played && time(NULL) - (time_t)lib.games[i].played < 12 * 3600) {
				if (!ignore_exit_until_ms) ignore_exit_until_ms = ms_now() + 10000;
				break;
			}
	}
	covers_init(&lib, lib_dir);
	refresh_device();

	sceCtrlSetSamplingCycle(0);
	sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
	gfx_init();
	boot_t0 = ms_now();

	int ignored_logged = 0;
	while (!exit_requested) {
		now_ms = ms_now();
		if (exit_ignored != ignored_logged) {
			ignored_logged = exit_ignored;
			logf_("exit request ignored (%d), left over from the game's HOME quit", ignored_logged);
		}
		covers_frame();
		Input in;
		read_input(&in);
		handle_input(&in);
		/* System / confirm screens: battery and charger live, not as they were when the screen opened */
		if ((panel == P_SYSTEM || panel == P_CONFIRM) && now_ms - power_t0 >= 500) {
			int was = confirm_item ? battery_ok(confirm_item) : 0;
			device_poll_power(&dev);
			power_t0 = now_ms;
			if (panel == P_CONFIRM && confirm_item && battery_ok(confirm_item) != was)
				logf_("power: battery %d, ac %d, charging %d -> %s", dev.battery_percent, dev.ac_power,
				      dev.battery_charging, was ? "not ready" : "ready");
		}
		if (panel && panel_closing && now_ms - panel_t0 >= 120) panel = panel_closing = 0;

		/* covers: selected first, then outwards to +-3 */
		if (nview) {
			int c = (int)(pos + 0.5f);
			for (int d = 0; d <= 3; d++) {
				if (c + d < nview && cover_request(view[c + d])) break;
				if (d && c - d >= 0 && cover_request(view[c - d])) break;
			}
		}
		/* saves_hint: once per selection, after the row has settled for 250 ms */
		Game *g = cur_game();
		if (g && save_checked_for != view[sel] && now_ms - settle_t0 > 250 && !starting) {
			g->save_state = saves_present(g->saves_hint);
			save_checked_for = view[sel];
		}

		gfx_begin(HEX(BG_BOTTOM, 255));
		if (lib_status == LIB_MISSING || lib_status == LIB_BAD || lib_status == LIB_NOMEM)
			draw_message("Library not found", "Sync this Memory Stick with TUPRP on your computer");
		else if (!lib.count)
			draw_message("No games yet", "Add games with TUPRP on your computer");
		else
			draw_home();
		if (panel) draw_panel();
		unsigned bt = now_ms - boot_t0;
		if (bt < 300) gfx_rect(0, 0, SCR_W, SCR_H, HEX(0, (int)(255 * (1 - bt / 300.0f))));
		gfx_end();

		if (starting && now_ms - start_t0 >= 260) do_launch();
	}
	if (lib.count) state_save(&st, &lib, state_path);
	logf_("exit (HOME)");
	covers_shutdown();
	gfx_term();
	sceKernelExitGame();
	return 0;
}
