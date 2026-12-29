/* The game library (library/index.json) and the launcher state (state.txt). Platform-neutral C. MIT. */
#include "library.h"
#include "json.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const struct { const char *name; int sys; } SYSTEMS[] = {
	{"rpgmaker", SYS_RPGMAKER}, {"gba", SYS_GBA}, {"gb", SYS_GBGBC}, {"gbc", SYS_GBGBC},
	{"nes", SYS_NES}, {"pico8", SYS_PICO8}, {"bitsy", SYS_BITSY}, {"love", SYS_LOVE}, {"tic80", SYS_TIC80},
	{"ags", SYS_AGS}, {"renpy", SYS_RENPY}, {"godot", SYS_GODOT}, {"gamemaker", SYS_GAMEMAKER},
};
static const char *LABELS[SYS_COUNT] = {"RPG Maker", "GBA", "GB / GBC", "NES", "PICO-8", "Bitsy", "L\xC3\x96VE", "TIC-80", "AGS", "Ren'Py", "Godot", "GameMaker", "Other"};

int system_of(const char *name) {
	for (unsigned i = 0; i < sizeof SYSTEMS / sizeof SYSTEMS[0]; i++)
		if (!strcmp(name, SYSTEMS[i].name)) return SYSTEMS[i].sys;
	return SYS_OTHER;
}

const char *system_label(int sys) {
	return sys >= 0 && sys < SYS_COUNT ? LABELS[sys] : "All";
}

static char *arena_put(char **ap, char *end, const char *s, const jtok *k) {
	char *a = *ap;
	int room = (int)(end - a);
	if (room <= 1) return NULL;
	int l = json_str(s, k, a, room);
	*ap = a + l + 1;
	return a;
}

void library_free(Library *lib) {
	free(lib->games);
	free(lib->arena);
	free(lib->extra);
	memset(lib, 0, sizeof *lib);
}

int library_parse(Library *lib, const char *s, int len) {
	memset(lib, 0, sizeof *lib);
	int max = len / 2 + 16;
	jtok *t = malloc(sizeof(jtok) * max);
	if (!t) return LIB_NOMEM;
	int n = json_parse(s, len, t, max);
	if (n <= 0 || t[0].type != J_OBJ) { free(t); return n == JSON_NOMEM ? LIB_NOMEM : LIB_BAD; }
	int games = json_get(s, t, n, 0, "games");
	if (games < 0 || t[games].type != J_ARR) { free(t); return LIB_BAD; }
	int count = t[games].size;
	lib->games = calloc(count ? count : 1, sizeof(Game));
	lib->arena = malloc(len + 64);
	if (!lib->games || !lib->arena) { free(t); library_free(lib); return LIB_NOMEM; }
	char *ap = lib->arena, *aend = lib->arena + len + 64;
	static const char empty[] = "";
	int i = games + 1;
	for (int g = 0; g < count && i < n; g++, i = json_next(t, n, i)) {
		if (t[i].type != J_OBJ) continue;
		Game *G = &lib->games[lib->count];
		int k;
		memset(G, 0, sizeof *G);
		G->save_state = -1;
		if ((k = json_get(s, t, n, i, "id")) < 0) continue;
		json_str(s, &t[k], G->id, sizeof G->id);
		if (!G->id[0]) continue;
		if ((k = json_get(s, t, n, i, "system")) >= 0) json_str(s, &t[k], G->system, sizeof G->system);
		G->sys = system_of(G->system);
		/* display_title: the PC app's romanised title, written when the title has glyphs the font lacks (CJK ...) */
		G->title = (k = json_get(s, t, n, i, "display_title")) >= 0 ? arena_put(&ap, aend, s, &t[k]) : NULL;
		if (!G->title || !G->title[0]) G->title = (k = json_get(s, t, n, i, "title")) >= 0 ? arena_put(&ap, aend, s, &t[k]) : NULL;
		if (!G->title || !G->title[0]) G->title = G->id;
		G->cover = (k = json_get(s, t, n, i, "cover")) >= 0 ? arena_put(&ap, aend, s, &t[k]) : empty;
		G->saves_hint = (k = json_get(s, t, n, i, "saves_hint")) >= 0 ? arena_put(&ap, aend, s, &t[k]) : empty;
		G->info = (k = json_get(s, t, n, i, "info")) >= 0 ? arena_put(&ap, aend, s, &t[k]) : empty;
		if ((k = json_get(s, t, n, i, "added")) >= 0) G->added = (unsigned)json_int(s, &t[k], 0);
		int L = json_get(s, t, n, i, "launch");
		G->eboot = G->argv0 = empty;
		if (L >= 0 && t[L].type == J_OBJ) {
			if ((k = json_get(s, t, n, L, "eboot")) >= 0) G->eboot = arena_put(&ap, aend, s, &t[k]);
			if ((k = json_get(s, t, n, L, "argv0")) >= 0) G->argv0 = arena_put(&ap, aend, s, &t[k]);
			int A = json_get(s, t, n, L, "args");
			if (A >= 0 && t[A].type == J_ARR) {
				int j = A + 1;
				for (int m = 0; m < t[A].size && j < n; m++, j = json_next(t, n, j))
					if (G->nargs < MAX_ARGS && (t[j].type == J_STR || t[j].type == J_PRIM))
						G->args[G->nargs++] = arena_put(&ap, aend, s, &t[j]);
			}
		}
		if (!G->eboot) G->eboot = empty;
		if (!G->argv0 || !G->argv0[0]) G->argv0 = G->eboot;
		for (int m = 0; m < G->nargs; m++) if (!G->args[m]) G->args[m] = empty;
		if (!G->cover) G->cover = empty;
		if (!G->saves_hint) G->saves_hint = empty;
		if (!G->info) G->info = empty;
		lib->count++;
	}
	free(t);
	return LIB_OK;
}

int library_load(Library *lib, const char *path) {
	memset(lib, 0, sizeof *lib);
	FILE *f = fopen(path, "rb");
	if (!f) return LIB_MISSING;
	fseek(f, 0, SEEK_END);
	long len = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (len <= 0 || len > 4 * 1024 * 1024) { fclose(f); return LIB_BAD; }
	char *buf = malloc(len + 1);
	if (!buf) { fclose(f); return LIB_NOMEM; }
	long got = (long)fread(buf, 1, len, f);
	fclose(f);
	buf[got] = 0;
	int r = library_parse(lib, buf, (int)got);
	free(buf);
	if (r == LIB_OK) library_rebase(lib, path);
	return r;
}

/* The PC app writes ms0:/ paths into index.json. A PSPURP on another device (ef0: = a PSP Go's internal storage)
 * starts its players from there: every "ms0:" path (EBOOT, argv, saves hint) then names the device of `path`. */
static int rebase_one(const char **f, const char *dev, int dl, char **ap, char *end) {
	const char *s = *f;
	if (!s || strncasecmp(s, "ms0:", 4)) return 0;
	int l = (int)strlen(s) - 4 + dl + 1;
	if (*ap) {
		if (*ap + l > end) return 0;
		memcpy(*ap, dev, dl);
		strcpy(*ap + dl, s + 4);
		*f = *ap;
		*ap += l;
	}
	return l;
}
void library_rebase(Library *lib, const char *path) {
	char dev[8];
	int dl = 0;
	while (path && path[dl] && path[dl] != ':' && path[dl] != '/' && dl < 6) dl++;
	if (!path || !dl || path[dl] != ':') return;
	for (int i = 0; i < dl; i++) dev[i] = (char)tolower((unsigned char)path[i]);
	dev[dl++] = ':';
	dev[dl] = 0;
	if (!strcmp(dev, "ms0:")) return;
	for (int pass = 0; pass < 2; pass++) {
		char *ap = NULL, *end = NULL;
		if (pass) {
			if (!lib->extra) return;
			ap = lib->extra;
			end = lib->extra + (size_t)lib->extra_len;
		}
		int need = 0;
		for (int g = 0; g < lib->count; g++) {
			Game *G = &lib->games[g];
			int same = G->argv0 == G->eboot;
			need += rebase_one(&G->eboot, dev, dl, &ap, end);
			if (same && pass) G->argv0 = G->eboot;
			else need += rebase_one(&G->argv0, dev, dl, &ap, end);
			need += rebase_one(&G->cover, dev, dl, &ap, end);
			need += rebase_one(&G->saves_hint, dev, dl, &ap, end);
			for (int m = 0; m < G->nargs; m++) need += rebase_one(&G->args[m], dev, dl, &ap, end);
		}
		if (!pass) {
			if (!need) return;
			lib->extra = malloc(need);
			lib->extra_len = need;
		}
	}
}

/* ---- sorting ---- */

static const char *skip_article(const char *s) {
	if (!strncasecmp(s, "the ", 4)) return s + 4;
	if (!strncasecmp(s, "a ", 2)) return s + 2;
	return s;
}

const char *info_without_system(const char *info, const char *name) {
	size_t n = name ? strlen(name) : 0;
	if (!info || !n || strncasecmp(info, name, n)) return info;
	const char *r = info + n;
	if (*r && *r != ' ') return info;   /* "PICO-8cart", "GBA" for "GB": not the name */
	for (;;) {   /* spaces and middle dots ("·" U+00B7) between the name and the rest */
		if (*r == ' ') r++;
		else if ((unsigned char)r[0] == 0xC2 && (unsigned char)r[1] == 0xB7) r += 2;
		else break;
	}
	return r;
}

int title_cmp(const char *a, const char *b) {
	a = skip_article(a);
	b = skip_article(b);
	for (;; a++, b++) {
		int ca = tolower((unsigned char)*a), cb = tolower((unsigned char)*b);
		if (ca != cb || !ca) return ca - cb;
	}
}

static const Library *g_lib;
static int g_sort;

static int cmp(const void *pa, const void *pb) {
	const Game *a = &g_lib->games[*(const int *)pa], *b = &g_lib->games[*(const int *)pb];
	int r = 0;
	switch (g_sort) {
	case SORT_RECENT:
		if (a->played != b->played) return a->played > b->played ? -1 : 1;
		if (a->added != b->added) return a->added > b->added ? -1 : 1;
		break;
	case SORT_ADDED:
		if (a->added != b->added) return a->added > b->added ? -1 : 1;
		break;
	case SORT_SYSTEM:
		if (a->sys != b->sys) return a->sys - b->sys;
		break;
	}
	r = title_cmp(a->title, b->title);
	if (!r) r = strcmp(a->id, b->id);
	return r;
}

static const char *SORTS[SORT_COUNT] = {"Recently played", "Title A\xE2\x80\x93Z", "Recently added", "System"};
const char *sort_label(int sort) { return sort >= 0 && sort < SORT_COUNT ? SORTS[sort] : ""; }

int library_view(const Library *lib, int filter, int sort, int *out) {
	int n = 0;
	for (int i = 0; i < lib->count; i++)
		if (filter < 0 || lib->games[i].sys == filter) out[n++] = i;
	g_lib = lib;
	g_sort = sort;
	qsort(out, n, sizeof *out, cmp);
	return n;
}

/* ---- state.txt ----
 *   last=<id>
 *   filter=<-1..SYS_COUNT-1>
 *   sort=<n>
 *   badges=<0|1>
 *   usb_auto=<0|1>              (default 1; files before stver=2 had 0 as the old default -> becomes 1)
 *   sounds=<0|1>                (default 1)   grid=<0|1>   (home layout, default 0)
 *   sync_stamp=<stamp>          (last_sync.json already shown after a sync)
 *   debug=<0|1>                 (Detailed logs, default 0: ms0:/PSP/PSPURP/debug.txt)
 *   logo=<0|1>                  (phoenix in the top bar, default 1)
 *   link_auto=<0|1>             (PC link when the cable is plugged in, default 1)
 *   clock_sync=<0|1>            (the PC may set the clock + time zone over the link, default 1)
 *   stver=2                     (state version: from 2 on, a saved usb_auto=0 is the user's own choice)
 *   played=<id> <unix time>     (one line per game) */

void state_defaults(State *st) {
	memset(st, 0, sizeof *st);
	st->filter = -1;
	st->sort = SORT_RECENT;
	st->badges = 0;
	st->usb_auto = 1;
	st->sounds = 1;
	st->logo = 1;
	st->link_auto = 1;
	st->clock_sync = 1;
}

int state_load(State *st, Library *lib, const char *path) {
	state_defaults(st);
	FILE *f = fopen(path, "r");
	if (!f) return -1;
	char line[160];
	int ver = 0;
	while (fgets(line, sizeof line, f)) {
		char *e = line + strlen(line);
		while (e > line && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' ')) *--e = 0;
		char *eq = strchr(line, '=');
		if (!eq) continue;
		*eq = 0;
		const char *v = eq + 1;
		if (!strcmp(line, "last")) snprintf(st->last, sizeof st->last, "%s", v);
		else if (!strcmp(line, "filter")) { st->filter = atoi(v); if (st->filter < -1 || st->filter >= SYS_COUNT) st->filter = -1; }
		else if (!strcmp(line, "sort")) { st->sort = atoi(v); if (st->sort < 0 || st->sort >= SORT_COUNT) st->sort = 0; }
		else if (!strcmp(line, "badges")) st->badges = atoi(v) != 0;
		else if (!strcmp(line, "usb_auto")) st->usb_auto = atoi(v) != 0;
		else if (!strcmp(line, "stver")) ver = atoi(v);
		else if (!strcmp(line, "sounds")) st->sounds = atoi(v) != 0;
		else if (!strcmp(line, "grid")) st->grid = atoi(v) != 0;
		else if (!strcmp(line, "debug")) st->debug = atoi(v) != 0;
		else if (!strcmp(line, "logo")) st->logo = atoi(v) != 0;
		else if (!strcmp(line, "link_auto")) st->link_auto = atoi(v) != 0;
		else if (!strcmp(line, "clock_sync")) st->clock_sync = atoi(v) != 0;
		else if (!strcmp(line, "p8_primary")) st->p8_primary = atoi(v) != 0;
		else if (!strcmp(line, "sync_stamp")) snprintf(st->sync_stamp, sizeof st->sync_stamp, "%s", v);
		else if (!strcmp(line, "played") && lib) {
			char id[40];
			unsigned tm = 0;
			if (sscanf(v, "%39s %u", id, &tm) == 2)
				for (int i = 0; i < lib->count; i++)
					if (!strcmp(lib->games[i].id, id)) { lib->games[i].played = tm; break; }
		}
	}
	fclose(f);
	if (ver < 2) st->usb_auto = 1;   /* an Off saved before stver=2 was only the old default */
	return 0;
}

int state_save(const State *st, const Library *lib, const char *path) {
	FILE *f = fopen(path, "w");
	if (!f) return -1;
	fprintf(f, "stver=2\nlast=%s\nfilter=%d\nsort=%d\nbadges=%d\nusb_auto=%d\nsounds=%d\ngrid=%d\ndebug=%d\nsync_stamp=%s\np8_primary=%d\nlogo=%d\nlink_auto=%d\nclock_sync=%d\n",
	        st->last, st->filter, st->sort, st->badges, st->usb_auto, st->sounds, st->grid, st->debug, st->sync_stamp,
	        st->p8_primary, st->logo, st->link_auto, st->clock_sync);
	if (lib)
		for (int i = 0; i < lib->count; i++)
			if (lib->games[i].played) fprintf(f, "played=%s %u\n", lib->games[i].id, lib->games[i].played);
	int bad = ferror(f);
	if (fclose(f) != 0) bad = 1;
	return bad ? -2 : 0;   /* a refused / failed write: the caller tries again */
}

void when_text_at(unsigned t, long long now, char *out, int len, const char *prefix) {
	static const char *MON[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
	long days = (long)(now / 86400) - (long)(t / 86400);
	/* written before the launcher read the RTC (src/rtc_time.c: time() gave only the seconds of the day, date
	 * 1970-01-01), with the clock right now: the day is unknown */
	if (t < 946684800u && now >= 946684800LL) snprintf(out, len, "%s earlier", prefix);
	else if (days <= 0) snprintf(out, len, "%s today", prefix);
	else if (days == 1) snprintf(out, len, "%s yesterday", prefix);
	else if (days < 7) snprintf(out, len, "%s %ld days ago", prefix, days);
	else if (days < 14) snprintf(out, len, "%s last week", prefix);
	else {
		/* gmtime() returns one static buffer: copy each result before the next call */
		time_t tt = t, nt = (time_t)now;
		struct tm tm = *gmtime(&tt), now_tm = *gmtime(&nt);
		if (tm.tm_year == now_tm.tm_year) snprintf(out, len, "%s %d %s", prefix, tm.tm_mday, MON[tm.tm_mon]);
		else snprintf(out, len, "%s %d %s %d", prefix, tm.tm_mday, MON[tm.tm_mon], tm.tm_year + 1900);
	}
}
