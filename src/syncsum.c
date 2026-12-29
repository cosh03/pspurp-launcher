/* Post-sync summary parser (pure C + stdio, host-tested in tests/test_library.c). MIT. */
#include "syncsum.h"
#include "json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DOT " \xC2\xB7 "

static int list(const char *s, const jtok *t, int n, const char *key, int kind, SyncSummary *o) {
	int a = json_get(s, t, n, 0, key);
	if (a < 0 || t[a].type != J_ARR) return 0;
	int cnt = t[a].size, i = a + 1;
	for (int k = 0; k < cnt && i < n; k++, i = json_next(t, n, i)) {
		if (o->nlines < SYNCSUM_LINES && (t[i].type == J_STR || t[i].type == J_PRIM)) {
			o->line[o->nlines].kind = kind;
			json_str(s, &t[i], o->line[o->nlines].text, sizeof o->line[o->nlines].text);
			o->nlines++;
		}
	}
	return cnt;
}

static long num(const char *s, const jtok *t, int n, const char *key, long def) {
	int k = json_get(s, t, n, 0, key);
	if (k < 0 || t[k].type != J_PRIM || s[t[k].start] == 'n') return def;   /* null */
	return json_int(s, &t[k], def);
}

/* one headline part: "<n> <verb>", or "<title> <verb>" when exactly one short title */
static void part(char *h, int hl, int n, const SyncSummary *o, int kind, const char *verb) {
	if (n <= 0) return;
	const char *one = NULL;
	if (n == 1)
		for (int i = 0; i < o->nlines; i++)
			if (o->line[i].kind == kind) { one = o->line[i].text; break; }
	size_t l = strlen(h);
	if (one && strlen(one) <= 16) snprintf(h + l, hl - l, DOT "%s %s", one, verb);
	else snprintf(h + l, hl - l, DOT "%d %s", n, verb);
}

int syncsum_parse(const char *s, int len, SyncSummary *o) {
	memset(o, 0, sizeof *o);
	o->free_before_mb = o->free_after_mb = -1;
	jtok *t = malloc(sizeof(jtok) * 1024);
	if (!t) return -1;
	int n = json_parse(s, len, t, 1024);
	if (n <= 0 || t[0].type != J_OBJ) { free(t); return -2; }
	int k = json_get(s, t, n, 0, "stamp");
	if (k < 0) { free(t); return -2; }
	json_str(s, &t[k], o->stamp, sizeof o->stamp);
	o->time = num(s, t, n, "time", 0);
	o->added = list(s, t, n, "added", SL_ADDED, o);
	o->updated = list(s, t, n, "updated", SL_UPDATED, o);
	o->removed = list(s, t, n, "removed", SL_REMOVED, o);
	o->imported = list(s, t, n, "imported", SL_IMPORTED, o);
	o->problems = list(s, t, n, "problems", SL_PROBLEM, o);
	list(s, t, n, "notes", SL_NOTE, o);
	o->saves_backed_up = (int)num(s, t, n, "saves_backed_up", 0);
	o->saves_pushed = (int)num(s, t, n, "saves_pushed", 0);
	o->free_before_mb = num(s, t, n, "free_before_mb", -1);
	o->free_after_mb = num(s, t, n, "free_after_mb", -1);
	free(t);

	char *h = o->headline;
	int hl = sizeof o->headline;
	snprintf(h, hl, o->problems ? "Synced with problems" : "Synced");
	part(h, hl, o->updated, o, SL_UPDATED, "updated");
	part(h, hl, o->added, o, SL_ADDED, "added");
	part(h, hl, o->removed, o, SL_REMOVED, "removed");
	part(h, hl, o->imported, o, SL_IMPORTED, "to PC");
	size_t l = strlen(h);
	if (o->saves_backed_up > 0) { snprintf(h + l, hl - l, DOT "saves backed up"); l = strlen(h); }
	if (o->saves_pushed > 0) { snprintf(h + l, hl - l, DOT "saves sent"); l = strlen(h); }
	/* as the launcher's card_mb_text: whole MB below 1 GB ("410 MB free", not "0.4 GB free") */
	if (o->free_after_mb >= 1024) snprintf(h + l, hl - l, DOT "%.1f GB free", o->free_after_mb / 1024.0);
	else if (o->free_after_mb >= 0) snprintf(h + l, hl - l, DOT "%.0f MB free", (double)o->free_after_mb);
	return 0;
}

int syncsum_load(const char *path, SyncSummary *o) {
	FILE *f = fopen(path, "rb");
	if (!f) return -1;
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (n <= 0 || n > 64 * 1024) { fclose(f); return -2; }
	char *b = malloc(n + 1);
	if (!b) { fclose(f); return -2; }
	int got = (int)fread(b, 1, n, f);
	fclose(f);
	b[got] = 0;
	int r = syncsum_parse(b, got, o);
	free(b);
	return r < 0 ? -2 : 0;
}
