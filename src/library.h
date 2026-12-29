/* The game library (library/index.json) and the launcher state (state.txt). Platform-neutral C. MIT. */
#ifndef PSPURP_LIBRARY_H
#define PSPURP_LIBRARY_H

#define MAX_ARGS 6

enum { SYS_RPGMAKER, SYS_GBA, SYS_GBGBC, SYS_NES, SYS_PICO8, SYS_BITSY, SYS_LOVE, SYS_TIC80, SYS_AGS, SYS_RENPY, SYS_GODOT, SYS_GAMEMAKER, SYS_OTHER, SYS_COUNT };

typedef struct {
	char id[40];
	char system[16];   /* raw name from the file (gb and gbc both map to SYS_GBGBC) */
	int sys;           /* SYS_* */
	const char *title, *cover, *eboot, *argv0, *saves_hint, *info;
	const char *args[MAX_ARGS];
	int nargs;
	unsigned added;    /* unix time */
	unsigned played;   /* unix time from state.txt, 0 = never */
	int save_state;    /* -1 unknown, 0 none, 1 present (checked lazily) */
} Game;

typedef struct {
	Game *games;
	int count;
	char *arena;       /* all strings */
	char *extra;       /* paths moved to another device (library_load) */
	int extra_len;
} Library;

enum { LIB_OK = 0, LIB_MISSING = -1, LIB_BAD = -2, LIB_NOMEM = -3 };

/* Parses index.json text (len bytes). Returns LIB_*. */
int library_parse(Library *lib, const char *text, int len);
int library_load(Library *lib, const char *path);   /* + library_rebase(lib, path) */
/* "ms0:" paths of the games (EBOOT, argv, cover) moved to the device of `path` when that is not ms0: (ef0:) */
void library_rebase(Library *lib, const char *path);
void library_free(Library *lib);
int system_of(const char *name);
const char *system_label(int sys);     /* "RPG Maker", "GBA", ... */

/* Sorting / filtering into an index list. */
enum { SORT_RECENT, SORT_TITLE, SORT_ADDED, SORT_SYSTEM, SORT_COUNT };
const char *sort_label(int sort);
/* Writes the indices of games matching filter (-1 = all) in sort order into out; returns count. */
int library_view(const Library *lib, int filter, int sort, int *out);

/* state.txt */
typedef struct {
	char last[40];
	int filter;   /* -1 all, else SYS_* */
	int sort;
	int badges;   /* settings: show system badges on covers */
	int usb_auto; /* old setting (USB storage when the cable is plugged in): kept in state.txt, no longer used */
	int link_auto; /* settings: the PC link (pspurp-link) when the cable is plugged in (default 1) */
	int clock_sync; /* settings: the PC may set the PSP's clock + time zone over the link (default 1) */
	int sounds;   /* settings: interface sounds (default 1) */
	int grid;     /* home layout: 0 covers row, 1 two-row grid (Square) */
	char sync_stamp[48]; /* stamp of the last_sync.json already shown */
	int p8_primary; /* settings: PICO-8 buttons: 0 match symbols (Cross = X), 1 Cross = O */
	int debug;    /* settings: Detailed logs (the user's choice; developer mode forces it on) */
	int logo;     /* settings: phoenix next to the top-bar wordmark (default 1; 0 = wordmark alone at the phoenix's x) */
} State;
void state_defaults(State *st);
/* Reads state and the per-game played times into lib (lib may be NULL). */
int state_load(State *st, Library *lib, const char *path);
int state_save(const State *st, const Library *lib, const char *path);

/* Case-insensitive, article-aware title compare ("The Mountain" sorts under M). */
int title_cmp(const char *a, const char *b);
/* info minus a leading system name (the home screen draws the system's name right before the info: older
 * libraries wrote "LÖVE 11 · 12 MB"): "11 · 12 MB"; only a whole-word match, else info itself */
const char *info_without_system(const char *info, const char *name);

/* "<prefix> today / yesterday / N days ago / last week / 3 Mar / 3 Mar 2025" for unix time t seen at now (UTC days) */
void when_text_at(unsigned t, long long now, char *out, int len, const char *prefix);

#endif
