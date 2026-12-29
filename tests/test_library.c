/* Host test (gcc): index.json parsing, views, state round trip. Run: tests/run.sh */
#include "../src/library.h"
#include "../src/syncsum.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *J =
"{ \"version\": 1, \"games\": [\n"
" {\"id\":\"yume-nikki\",\"title\":\"Yume Nikki\",\"system\":\"rpgmaker\",\"cover\":\"covers/yume-nikki.png\",\n"
"  \"launch\":{\"eboot\":\"ms0:/PSP/GAME/PSPURP/players/easyrpg/EBOOT.PBP\",\"args\":[\"ms0:/PSP/GAME/PSPURP/games/yume-nikki\"]},\n"
"  \"saves_hint\":\"ms0:/x/Save01.lsd\",\"added\":100,\"info\":\"RPG Maker 2003 \\u00b7 58 MB\"},\n"
" {\"id\":\"goodboy\",\"title\":\"The \\\"Goodboy\\\" Galaxy\",\"system\":\"gba\",\"cover\":\"covers/goodboy.png\",\n"
"  \"launch\":{\"eboot\":\"ms0:/PSP/GAME/RetroArch/cores/gpsp_libretro.PBP\",\"argv0\":\"ms0:/PSP/GAME/RetroArch/EBOOT.PBP\",\"args\":[\"ms0:/g.gba\"]},\n"
"  \"added\":300, \"extra\": {\"nested\": [1, 2, {\"a\": null}]}, \"flag\": true},\n"
" {\"id\":\"love1\",\"title\":\"L\\u00d6VE \\ud83d\\ude00 game\",\"system\":\"love\",\"launch\":{\"eboot\":\"e\",\"args\":[]},\"added\":200},\n"
" {\"id\":\"weird\",\"system\":\"dos\",\"launch\":{\"eboot\":\"x\",\"args\":[\"a\",\"b\"]}},\n"
" {\"title\":\"no id - skipped\"},\n"
" {\"id\":\"gbc1\",\"title\":\"a pocket game\",\"system\":\"gbc\",\"launch\":{\"eboot\":\"x\"}}\n"
"]}";

int main(void) {
	Library lib;
	int r = library_parse(&lib, J, (int)strlen(J));
	assert(r == LIB_OK);
	assert(lib.count == 5);
	Game *y = &lib.games[0], *g = &lib.games[1], *l = &lib.games[2], *w = &lib.games[3], *c = &lib.games[4];
	assert(!strcmp(y->id, "yume-nikki") && y->sys == SYS_RPGMAKER);
	assert(!strcmp(y->argv0, y->eboot));
	assert(y->nargs == 1 && !strcmp(y->args[0], "ms0:/PSP/GAME/PSPURP/games/yume-nikki"));
	assert(!strcmp(y->info, "RPG Maker 2003 \xC2\xB7 58 MB"));
	assert(!strcmp(g->title, "The \"Goodboy\" Galaxy"));
	assert(!strcmp(g->argv0, "ms0:/PSP/GAME/RetroArch/EBOOT.PBP") && g->added == 300);
	assert(!strcmp(l->title, "L\xC3\x96VE \xF0\x9F\x98\x80 game") && l->nargs == 0);
	assert(w->sys == SYS_OTHER && !strcmp(w->title, "weird") && w->nargs == 2);
	assert(c->sys == SYS_GBGBC && c->cover[0] == 0);

	/* PSP Go internal storage: ms0: paths of the index move to ef0: (and to a longer device name) */
	{
		Library e;
		assert(library_parse(&e, J, (int)strlen(J)) == LIB_OK);
		library_rebase(&e, "ms0:/PSP/GAME/PSPURP/library/index.json");
		assert(!e.extra && !strcmp(e.games[0].eboot, "ms0:/PSP/GAME/PSPURP/players/easyrpg/EBOOT.PBP"));
		library_rebase(&e, "host0:/x/index.json");
		assert(!strcmp(e.games[0].eboot, "host0:/PSP/GAME/PSPURP/players/easyrpg/EBOOT.PBP"));
		library_free(&e);
		assert(library_parse(&e, J, (int)strlen(J)) == LIB_OK);
		library_rebase(&e, "EF0:/PSP/GAME/PSPURP/library/index.json");
		Game *a = &e.games[0], *b = &e.games[1];
		assert(!strcmp(a->eboot, "ef0:/PSP/GAME/PSPURP/players/easyrpg/EBOOT.PBP") && a->argv0 == a->eboot);
		assert(!strcmp(a->args[0], "ef0:/PSP/GAME/PSPURP/games/yume-nikki"));
		assert(!strcmp(b->argv0, "ef0:/PSP/GAME/RetroArch/EBOOT.PBP") && !strcmp(b->args[0], "ef0:/g.gba"));
		assert(!strcmp(b->cover, "covers/goodboy.png") && !strcmp(e.games[2].eboot, "e"));
		library_free(&e);
		library_rebase(&e, "tests/index.json");   /* no device: nothing */
	}

	/* info lines of older libraries repeat the system name the home screen draws before them */
	assert(!strcmp(info_without_system("L\xC3\x96VE 11 \xC2\xB7 12 MB", "L\xC3\x96VE"), "11 \xC2\xB7 12 MB"));
	assert(!strcmp(info_without_system("RPG Maker 2003 \xC2\xB7 58 MB", "RPG Maker"), "2003 \xC2\xB7 58 MB"));
	assert(!strcmp(info_without_system("PICO-8 cart", "PICO-8"), "cart"));
	assert(!strcmp(info_without_system("Godot Engine", "Godot Engine"), ""));
	assert(!strcmp(info_without_system("GBA ROM", "GB"), "GBA ROM"));
	assert(!strcmp(info_without_system("58 MB", "AGS"), "58 MB") && !strcmp(info_without_system("", "AGS"), ""));
	assert(!strcmp(info_without_system("x", NULL), "x"));

	/* display_title (the PC app's romanised CJK title) wins over title; an empty one falls back */
	{
		static const char *D = "{\"games\":[{\"id\":\"jp\",\"title\":\"\\u3086\\u3081\",\"display_title\":\"Yume\",\"system\":\"rpgmaker\"},"
		                       "{\"id\":\"e\",\"title\":\"Plain\",\"display_title\":\"\",\"system\":\"ags\"},"
		                       "{\"id\":\"n\",\"display_title\":\"\",\"system\":\"ags\"}]}";
		Library d;
		assert(library_parse(&d, D, (int)strlen(D)) == LIB_OK && d.count == 3);
		assert(!strcmp(d.games[0].title, "Yume") && !strcmp(d.games[1].title, "Plain") && !strcmp(d.games[2].title, "n"));
		library_free(&d);
	}

	int idx[16], n;
	n = library_view(&lib, -1, SORT_TITLE, idx);
	assert(n == 5);
	/* "The Goodboy" sorts under G, "a pocket game" under p */
	const char *order[] = {"\"Goodboy\" Galaxy", "L", "pocket", "weird", "Yume"};
	(void)order;
	assert(!strcmp(lib.games[idx[0]].id, "goodboy"));
	assert(!strcmp(lib.games[idx[1]].id, "love1"));
	assert(!strcmp(lib.games[idx[2]].id, "gbc1"));
	assert(!strcmp(lib.games[idx[3]].id, "weird"));
	assert(!strcmp(lib.games[idx[4]].id, "yume-nikki"));
	n = library_view(&lib, SYS_GBA, SORT_TITLE, idx);
	assert(n == 1 && idx[0] == 1);
	n = library_view(&lib, -1, SORT_ADDED, idx);
	assert(idx[0] == 1 && idx[1] == 2 && idx[2] == 0);

	State st;
	state_defaults(&st);
	strcpy(st.last, "love1");
	st.filter = SYS_LOVE; st.sort = SORT_SYSTEM; st.badges = 0; st.usb_auto = 1;
	lib.games[2].played = 5000; lib.games[0].played = 4000;
	assert(state_save(&st, &lib, "/tmp/pspurp-state-test.txt") == 0);
	lib.games[2].played = lib.games[0].played = 0;
	State st2;
	assert(state_load(&st2, &lib, "/tmp/pspurp-state-test.txt") == 0);
	assert(!strcmp(st2.last, "love1") && st2.filter == SYS_LOVE && st2.sort == SORT_SYSTEM && st2.badges == 0 && st2.usb_auto == 1);
	/* usb_auto: an Off from before stver=2 was the old default (-> On); an Off saved since is kept */
	{
		FILE *f = fopen("/tmp/pspurp-state-test.txt", "w");
		fputs("last=love1\nusb_auto=0\n", f); fclose(f);
		assert(state_load(&st2, &lib, "/tmp/pspurp-state-test.txt") == 0 && st2.usb_auto == 1);
		st2.usb_auto = 0;
		assert(state_save(&st2, &lib, "/tmp/pspurp-state-test.txt") == 0);
		assert(state_load(&st2, &lib, "/tmp/pspurp-state-test.txt") == 0 && st2.usb_auto == 0);
		state_defaults(&st2);
		assert(st2.usb_auto == 1);
	}
	/* logo (phoenix in the top bar): default on (also for files without the key), an Off is kept */
	{
		FILE *f = fopen("/tmp/pspurp-state-test.txt", "w");
		fputs("stver=2\nlast=love1\n", f); fclose(f);
		assert(state_load(&st2, NULL, "/tmp/pspurp-state-test.txt") == 0 && st2.logo == 1);
		st2.logo = 0;
		assert(state_save(&st2, NULL, "/tmp/pspurp-state-test.txt") == 0);
		assert(state_load(&st2, NULL, "/tmp/pspurp-state-test.txt") == 0 && st2.logo == 0);
		assert(state_save(&st, &lib, "/tmp/pspurp-state-test.txt") == 0);
	}
	assert(lib.games[2].played == 5000 && lib.games[0].played == 4000);
	n = library_view(&lib, -1, SORT_RECENT, idx);
	assert(idx[0] == 2 && idx[1] == 0 && idx[2] == 1);

	/* AGS games: own system and filter label */
	assert(system_of("ags") == SYS_AGS && !strcmp(system_label(SYS_AGS), "AGS"));
	assert(system_of("renpy") == SYS_RENPY && !strcmp(system_label(SYS_RENPY), "Ren'Py"));
	assert(system_of("godot") == SYS_GODOT && !strcmp(system_label(SYS_GODOT), "Godot"));
	assert(system_of("gamemaker") == SYS_GAMEMAKER && !strcmp(system_label(SYS_GAMEMAKER), "GameMaker"));
	assert(!strcmp(system_label(SYS_OTHER), "Other") && system_of("godot4") == SYS_OTHER);
	{
		const char *ja = "{\"games\":[{\"id\":\"jammer\",\"title\":\"Jammer\",\"system\":\"ags\",\"launch\":{\"eboot\":\"ms0:/PSP/GAME/PSPURP/players/ags/EBOOT.PBP\",\"args\":[\"ms0:/PSP/GAME/PSPURP/games/jammer\"]}}]}";
		Library a;
		assert(library_parse(&a, ja, (int)strlen(ja)) == LIB_OK && a.count == 1 && a.games[0].sys == SYS_AGS);
		assert(a.games[0].nargs == 1 && library_view(&a, SYS_AGS, SORT_TITLE, idx) == 1);
		library_free(&a);
	}

	/* bad input never crashes */
	const char *bad[] = {"", "{", "[1,2", "{\"games\": 5}", "{\"games\": [", "}}}", "{\"games\":[{\"id\":\"x\"", "\"str"};
	for (unsigned i = 0; i < sizeof bad / sizeof *bad; i++) {
		Library b;
		r = library_parse(&b, bad[i], (int)strlen(bad[i]));
		assert(r != LIB_OK || b.count <= 1);
		library_free(&b);
	}
	/* 200 games */
	char *big = malloc(200 * 300 + 64), *p = big;
	p += sprintf(p, "{\"games\":[");
	for (int i = 0; i < 200; i++)
		p += sprintf(p, "%s{\"id\":\"g%d\",\"title\":\"Game %03d\",\"system\":\"nes\",\"cover\":\"covers/g%d.png\",\"launch\":{\"eboot\":\"e\",\"args\":[\"a%d\"]},\"added\":%d}",
		             i ? "," : "", i, 199 - i, i, i, i);
	p += sprintf(p, "]}");
	Library L2;
	assert(library_parse(&L2, big, (int)(p - big)) == LIB_OK && L2.count == 200);
	static int bigidx[200];
	n = library_view(&L2, SYS_NES, SORT_TITLE, bigidx);
	assert(n == 200 && !strcmp(L2.games[bigidx[0]].title, "Game 000") && !strcmp(L2.games[bigidx[0]].id, "g199"));
	library_free(&L2);
	free(big);
	library_free(&lib);
	/* last_sync.json summary */
	{
		const char *j = "{\"version\":1,\"stamp\":\"1764600000123-ab12\",\"time\":1764600000,"
		                "\"added\":[\"Dank Tomb\"],\"updated\":[\"Yume Nikki\",\"Ib\",\"Ako\"],\"removed\":[\"ALIVE\"],"
		                "\"imported\":[],\"saves_backed_up\":2,\"saves_pushed\":0,\"problems\":[],"
		                "\"free_before_mb\":512,\"free_after_mb\":410,\"notes\":[\"Launcher updated\"]}";
		SyncSummary sm;
		assert(syncsum_parse(j, (int)strlen(j), &sm) == 0);
		assert(!strcmp(sm.stamp, "1764600000123-ab12") && sm.added == 1 && sm.updated == 3 && sm.removed == 1);
		assert(sm.saves_backed_up == 2 && sm.free_after_mb == 410 && sm.nlines == 6);
		assert(strstr(sm.headline, "3 updated") && strstr(sm.headline, "Dank Tomb added") && strstr(sm.headline, "ALIVE removed"));
		assert(strstr(sm.headline, "saves backed up") && strstr(sm.headline, "410 MB free"));
		const char *gb = "{\"stamp\":\"y\",\"free_after_mb\":3584}";
		assert(syncsum_parse(gb, (int)strlen(gb), &sm) == 0 && strstr(sm.headline, "3.5 GB free"));
		const char *bad = "{\"added\":[]}";
		assert(syncsum_parse(bad, (int)strlen(bad), &sm) < 0);
		const char *nul = "{\"stamp\":\"x\",\"free_after_mb\":null}";
		assert(syncsum_parse(nul, (int)strlen(nul), &sm) == 0 && sm.free_after_mb == -1 && !strcmp(sm.headline, "Synced"));
	}
	/* when_text_at: older than two weeks names the day it was played, not today (gmtime's static buffer) */
	{
		char b[64];
		const long long now = 1765584000LL;   /* 2025-12-13 00:00 UTC */
		when_text_at((unsigned)(now - 3600), now, b, sizeof b, "Played"); assert(!strcmp(b, "Played yesterday"));
		when_text_at((unsigned)now + 100, now, b, sizeof b, "Played"); assert(!strcmp(b, "Played today"));
		when_text_at((unsigned)(now - 3 * 86400), now, b, sizeof b, "Played"); assert(!strcmp(b, "Played 3 days ago"));
		when_text_at((unsigned)(now - 10 * 86400), now, b, sizeof b, "Played"); assert(!strcmp(b, "Played last week"));
		when_text_at(1762300800u, now, b, sizeof b, "Played"); assert(!strcmp(b, "Played 5 Nov"));        /* 2025-11-05 */
		when_text_at(1731110400u, now, b, sizeof b, "Played"); assert(!strcmp(b, "Played 9 Nov 2024"));   /* 400 days ago */
		when_text_at(42998u, now, b, sizeof b, "Played"); assert(!strcmp(b, "Played earlier"));   /* pre-RTC-fix value */
		when_text_at(42998u, 43100, b, sizeof b, "Played"); assert(!strcmp(b, "Played today"));  /* no clock at all */
	}
	printf("test_library: ok\n");
	return 0;
}
