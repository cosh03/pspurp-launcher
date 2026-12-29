/* Post-sync summary: reads PSP/PSPURP/last_sync.json, written by the PC app as the last step of a sync. MIT. */
#ifndef PSPURP_SYNCSUM_H
#define PSPURP_SYNCSUM_H

#define SYNCSUM_PATH "ms0:/PSP/PSPURP/last_sync.json"
#define SYNCSUM_LINES 48

enum { SL_ADDED, SL_UPDATED, SL_REMOVED, SL_IMPORTED, SL_PROBLEM, SL_NOTE };
typedef struct {
	char stamp[48];
	long time;
	int added, updated, removed, imported, saves_backed_up, saves_pushed, problems;
	long free_before_mb, free_after_mb;   /* -1 = unknown */
	char headline[200];                   /* "Synced · 3 updated · 1 added · ALIVE removed · ..." (UTF-8) */
	int nlines;
	struct { int kind; char text[160]; } line[SYNCSUM_LINES];   /* problems wrap to 2 rows: up to ~110 chars show */
} SyncSummary;

/* parses the JSON text; 0 ok, <0 bad */
int syncsum_parse(const char *s, int len, SyncSummary *out);
/* reads path; 0 ok, -1 missing, -2 bad */
int syncsum_load(const char *path, SyncSummary *out);
#endif
