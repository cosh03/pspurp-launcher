/* Host tests for the shared controls editor model (pspurp_ctl_edit.c): make -C tests/controls */
#include <stdio.h>
#include <string.h>
#include "../../src/pspurp_ctl_edit.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
enum { UP = 0x10, RIGHT = 0x20, DOWN = 0x40, LEFT = 0x80, L = 0x100, R = 0x200, CIRCLE = 0x2000, CROSS = 0x4000 };

static CtlEdit e;
static pspurp_controls c;
static char out[CE_OUT_MAX];

static void to_row(int row) {
	for (int i = 0; i < 8 && e.cur != row; i++) ce_key(&e, e.cur < row || e.cur < PCTL_N ? DOWN : UP);
}

int main(void) {
	/* LOVE game without controls.cfg, an actions file, seen keys, a card presets.cfg with another engine's preset */
	CHECK(pspurp_controls_load(&c, "/nonexistent-game", "love") == 0 && c.source == PCTL_SRC_BUILTIN);
	memset(&e, 0, sizeof e);
	strcpy(e.engine, "love");
	strcpy(e.presets, "[pico-mine]\nengine = pico8\nname = Mine\n\n[love-x]\nengine = love\nname = Card LOVE\nCROSS = key:x\n");
	e.presets_len = (int)strlen(e.presets);
	strcpy(e.actions, "# love actions\nkey:up\t\xE2\x86\x91 key\nkey:space\tSpace key\nkey:c\tC key\nkey:lshift\tLeft Shift key\n"
	       "pad:a\tGamepad A\r\nmouse:1\tLeft click\n");
	e.has_actions_file = 1;
	CHECK(ce_set_auto(&e, "version = 1\nengine = love\npreset = love-keyboard\nname = Auto\nCROSS = key:c\n") == 1);
	CHECK(!strcmp(e.autoc.act[PCTL_CROSS], "key:c") && e.autoc.act[PCTL_UP][0]);   /* filled from its preset */
	ce_set_seen(&e, "c\nLShift\n# x\nspace\n");
	ce_init(&e, &c);
	CHECK(e.n_act == 6 && !strcmp(e.actions + e.lab_off[4], "Gamepad A"));
	ce_action_text(&e, "pad:a", out, sizeof out);
	CHECK(!strcmp(out, "Gamepad A"));
	int card = -1, pico = 0;
	for (int k = 0; k < e.npl; k++) { if (!strcmp(e.pl[k].id, "love-x")) card = k; pico |= !strcmp(e.pl[k].id, "pico-mine"); }
	CHECK(card >= 0 && !pico && !strcmp(e.pl[card].name, "Card LOVE"));   /* only this engine's presets */
	CHECK(!strcmp(e.pl[e.pl_sel].id, "love-gamepad"));
	CHECK(e.n_seen_raw == 3 && e.n_seen == 3);

	/* map navigation + pick list: Nothing, the seen keys, then the actions (minus the seen ones) */
	CHECK(e.cur == PCTL_CROSS);
	ce_key(&e, UP);
	CHECK(e.cur == PCTL_TRIANGLE);
	ce_key(&e, DOWN);
	CHECK(ce_key(&e, CROSS) == CE_CHANGED && e.list == CE_LIST_PICK && e.list_btn == PCTL_CROSS);
	CHECK(e.pick[0] == CE_PICK_NOTHING && e.pick[1] == -2 && e.pick[2] == -3 && e.list_n == 1 + 3 + 3);
	CHECK(e.list_sel == 5);                         /* starts on the current action (pad:a) */
	int cur, seen;
	CHECK(ce_list_row(&e, 1, out, sizeof out, &cur, &seen) && seen && !cur);
	CHECK(ce_list_row(&e, 5, out, sizeof out, &cur, &seen) && cur && !seen && !strcmp(out, "Gamepad A"));
	CHECK(!ce_list_row(&e, e.list_n, out, sizeof out, &cur, &seen));
	ce_key(&e, L);                                  /* page up to Nothing, then down to "c" (seen) */
	CHECK(e.list_sel == 0);
	ce_key(&e, DOWN);
	ce_key(&e, CROSS);
	CHECK(!strcmp(c.act[PCTL_CROSS], "key:c") && e.edits == 1 && e.n_seen == 2 && e.list == CE_LIST_NONE);
	CHECK(c.source == PCTL_SRC_GAME && !strcmp(c.engine, "love"));
	ce_key(&e, CROSS);                              /* Circle cancels a list without a change */
	CHECK(ce_key(&e, CIRCLE) == CE_CHANGED && e.list == CE_LIST_NONE && e.edits == 1);

	/* stick mode */
	to_row(CE_ROW_STICK);
	CHECK(e.cur == CE_ROW_STICK);
	ce_key(&e, RIGHT);                              /* analog -> off */
	CHECK(!strcmp(c.stick, "off"));
	ce_key(&e, LEFT); ce_key(&e, LEFT);
	CHECK(!strcmp(c.stick, "mouse"));
	ce_key(&e, CROSS);
	CHECK(!strcmp(c.stick, "analog"));
	ce_key(&e, UP);
	CHECK(e.cur == PCTL_START || e.cur == PCTL_DOWN || e.cur == PCTL_CROSS);   /* back to the last button */

	/* preset row: cycle, apply the card preset */
	to_row(CE_ROW_PRESET);
	while (e.pl_sel != card) ce_key(&e, RIGHT);
	ce_key(&e, CROSS);
	CHECK(!strcmp(c.preset, "love-x") && !strcmp(c.act[PCTL_CROSS], "key:x") && strstr(e.msg, "Card LOVE"));

	/* save as new preset: appended to presets.cfg after a blank line */
	strcpy(c.stick, "off");
	to_row(CE_ROW_SAVE);
	ce_key(&e, CROSS);
	CHECK(e.saved_preset && !strcmp(c.preset, "user-psp-1") && !strcmp(c.name, "My preset 1"));
	CHECK(strstr(e.presets, "\n\n[user-psp-1]\nengine = love\nname = My preset 1\nstick = off\n") != NULL);
	CHECK(e.presets_len == (int)strlen(e.presets) && !strcmp(e.pl[e.pl_sel].id, "user-psp-1"));
	CHECK(!strcmp(e.msg, "Saved as My preset 1"));
	ce_key(&e, CROSS);
	CHECK(strstr(e.presets, "\n\n[user-psp-2]\n") != NULL && !strcmp(c.preset, "user-psp-2"));
	/* the appended text parses back as a preset of this engine */
	static pspurp_controls back;
	CHECK(pspurp_controls_parse(&back, e.presets, "user-psp-1") > 0 && !strcmp(back.engine, "love") && !strcmp(back.stick, "off"));

	/* reset: to the Auto mapping when there is one */
	to_row(CE_ROW_RESET);
	ce_key(&e, CROSS);
	CHECK(!strcmp(c.act[PCTL_CROSS], "key:c") && !strcmp(c.preset, "love-keyboard") && !strcmp(e.msg, "Back to the Auto mapping"));
	e.has_auto = 0;                                 /* ... else to the engine default */
	ce_key(&e, CROSS);
	CHECK(!strcmp(c.preset, "love-gamepad") && !strcmp(c.act[PCTL_CROSS], "pad:a") && !strcmp(c.stick, "analog"));

	/* system shortcuts: read-only list */
	to_row(CE_ROW_SYSTEM);
	ce_key(&e, CROSS);
	CHECK(e.list == CE_LIST_SYSTEM && e.list_n >= 4);
	CHECK(ce_list_row(&e, 0, out, sizeof out, &cur, &seen) && out[0]);
	ce_key(&e, CIRCLE);
	CHECK(e.list == CE_LIST_NONE && ce_key(&e, CIRCLE) == CE_BACK);

	/* controls.cfg output */
	int n = pspurp_controls_format(&c, 0, out, sizeof out);
	CHECK(n > 0 && strstr(out, "version = 1\nengine = love\npreset = love-gamepad\n") == out);

	/* presets.cfg full: no save */
	e.presets_full = 1;
	to_row(CE_ROW_SAVE);
	int len = e.presets_len;
	ce_key(&e, CROSS);
	CHECK(e.presets_len == len && e.msg_err && !strcmp(e.msg, "No room for more presets"));
	ce_key(&e, UP);   /* the next key clears the refusal */
	CHECK(!e.msg_err && !e.msg[0]);
	CHECK(!strcmp(ce_stick_label("dpad"), "D-pad") && !strcmp(ce_stick_label("ANALOG"), "Analog")
	      && !strcmp(ce_stick_label(""), "Default") && !strcmp(ce_stick_label("odd"), "odd"));

	/* PICO-8 without an actions file: the actions come from the presets */
	CHECK(pspurp_controls_load(&c, "/nonexistent-game", "pico8") == 0);
	memset(&e, 0, sizeof e);
	strcpy(e.engine, "pico8");
	ce_init(&e, &c);
	CHECK(e.n_act > 0 && e.npl > 0 && !e.has_auto);
	ce_key(&e, CROSS);
	CHECK(e.list == CE_LIST_PICK && e.list_n == 1 + e.n_act);

	/* RetroArch: .rmp list + text byte-identical to the app's rmp_text (pspurp/core/controls.py) */
	memset(&e, 0, sizeof e);
	strcpy(e.engine, "retro");
	ce_set_rmp(&e, "PSP/RETROARCH/CONFIG/gpSP/Game.rmp\r\n/PSP/RETROARCH/remaps/gpSP/Game.rmp\n# x\n");
	CHECK(e.n_rmp == 2 && !strcmp(e.rmp[1], "PSP/RETROARCH/remaps/gpSP/Game.rmp"));
	pspurp_controls_clear(&c);
	CHECK(pspurp_controls_parse(&c, "version = 1\nengine = retro\nstick = analog\nUP = retro:up\nDOWN = retro:down\n"
	      "LEFT = retro:left\nRIGHT = ~retro:RIGHT\nCROSS = ~retro:A retro:b\nCIRCLE = key:x retro:a\nSQUARE = retro:y\n"
	      "TRIANGLE = retro:x\nL = retro:l2\nR = retro:r3\nSTART = retro:start\nSELECT = none\n", 0) > 0);
	ce_rmp_text(&c, out, sizeof out);
	CHECK(!strcmp(out, "input_player1_btn_up = \"4\"\ninput_player1_btn_down = \"5\"\ninput_player1_btn_left = \"6\"\n"
	      "input_player1_btn_right = \"7\"\ninput_player1_btn_b = \"8\"\ninput_player1_btn_a = \"8\"\n"
	      "input_player1_btn_y = \"1\"\ninput_player1_btn_x = \"9\"\ninput_player1_btn_l = \"12\"\n"
	      "input_player1_btn_r = \"15\"\ninput_player1_btn_start = \"3\"\ninput_player1_btn_select = \"-1\"\n"
	      "input_player1_analog_dpad_mode = \"0\"\n"));

	/* TIC-80: seen lines as whole actions (the TIC-80 player), used actions (app detection) listed next, marked */
	pspurp_controls_clear(&c);
	CHECK(pspurp_controls_load(&c, "/nonexistent-game", "tic80") == 0);
	memset(&e, 0, sizeof e);
	strcpy(e.engine, "tic80");
	strcpy(e.actions, "tic:up\tUp\ntic:a\tA\ntic:b\tB\nkey:z\tZ key\nkey:w\tW key\nmouse:1\tLeft click\n");
	e.has_actions_file = 1;
	ce_set_seen(&e, "# PSPURP\ntic:a\nMouse:1\nj\n");
	ce_set_used(&e, "# PSPURP: actions the game reads\ntic:b\nmouse:1\nkey:w\ntic:b\nthis-line-is-far-too-long-to-keep\n");
	ce_init(&e, &c);
	CHECK(e.n_used_raw == 3 && e.n_seen_raw == 3 && e.n_seen == 2);    /* tic:a is on Cross: not "seen" */
	ce_seen_text(&e, 0, out, sizeof out);
	CHECK(!strcmp(out, "Left click"));
	ce_key(&e, CROSS);                              /* Cross's list: Nothing, mouse:1 j (seen), tic:b key:w (used), rest */
	int tag;
	CHECK(e.list == CE_LIST_PICK && e.list_n == 1 + 2 + 2 + 3);
	CHECK(ce_list_row(&e, 1, out, sizeof out, &cur, &tag) && tag == CE_TAG_SEEN && !strcmp(out, "Left click"));
	CHECK(ce_list_row(&e, 3, out, sizeof out, &cur, &tag) && tag == CE_TAG_USED && !strcmp(out, "B"));
	CHECK(ce_list_row(&e, 4, out, sizeof out, &cur, &tag) && tag == CE_TAG_USED && !strcmp(out, "W key"));
	CHECK(ce_list_row(&e, 5, out, sizeof out, &cur, &tag) && tag == CE_TAG_NONE && !strcmp(out, "Up"));
	CHECK(ce_list_row(&e, 6, out, sizeof out, &cur, &tag) && cur && !strcmp(out, "A"));
	CHECK(e.list_sel == 6);                         /* starts on tic:a; up to the used tic:b */
	ce_key(&e, UP); ce_key(&e, UP); ce_key(&e, UP);
	CHECK(e.list_sel == 3);
	ce_key(&e, CROSS);
	CHECK(!strcmp(c.act[PCTL_CROSS], "tic:b"));
	ce_key(&e, CROSS);                              /* tic:a now unsent: seen again, first */
	CHECK(e.n_seen == 3 && ce_list_row(&e, 1, out, sizeof out, &cur, &tag) && tag == CE_TAG_SEEN && !strcmp(out, "A"));

	/* the game view (Select): controls-game.txt rows + seen keys, buttons sending each, bind / unbind / d-pad */
	CHECK(pspurp_controls_load(&c, "/nonexistent-game", "love") == 0);
	memset(&e, 0, sizeof e);
	strcpy(e.engine, "love");
	strcpy(e.actions, "key:up\tUp key\nkey:space\tSpace key\nkey:x\tX key\nkey:j\tJ key\n");
	e.has_actions_file = 1;
	ce_set_game(&e, "# PSPURP: the game's controls\nkey:up key:down key:left key:right\tid\tArrow keys\tmove\r\n"
	                "key:z key:space\ti\tZ / Space\tjump\nkey:x\td\tX key\t\n\n");
	ce_set_seen(&e, "j\nspace\n");
	strcpy(c.act[PCTL_UP], "pad:dpup key:up");
	strcpy(c.act[PCTL_DOWN], "key:down");
	strcpy(c.act[PCTL_LEFT], "key:left");
	strcpy(c.act[PCTL_RIGHT], "none");
	strcpy(c.act[PCTL_CROSS], "pad:a key:space");
	strcpy(c.mouse_act[PCTL_SQUARE], "key:x");
	ce_init(&e, &c);
	CHECK(e.n_game == 4 && e.game[1].src == (CE_SRC_ITCH | CE_SRC_SEEN) && e.game[3].src == CE_SRC_SEEN);
	char nm[32], vb[32], bt[64];
	int src, st;
	CHECK(ce_game_row(&e, 0, nm, sizeof nm, vb, sizeof vb, bt, sizeof bt, &src, &st) && !strcmp(nm, "Arrow keys")
	      && !strcmp(vb, "move") && st == CE_GAME_PARTIAL && !strcmp(bt, "Up Down Left") && src == (CE_SRC_ITCH | CE_SRC_DETECTED));
	CHECK(ce_game_row(&e, 1, nm, sizeof nm, vb, sizeof vb, bt, sizeof bt, &src, &st) && st == CE_GAME_OK && !strcmp(bt, "Cross"));
	CHECK(ce_game_row(&e, 2, nm, sizeof nm, vb, sizeof vb, bt, sizeof bt, &src, &st) && st == CE_GAME_OK
	      && !strcmp(bt, "(mouse: Square)"));
	CHECK(ce_game_row(&e, 3, nm, sizeof nm, vb, sizeof vb, bt, sizeof bt, &src, &st) && st == CE_GAME_NONE && !bt[0]
	      && !strcmp(nm, "J key") && !vb[0]);
	CHECK(!ce_game_row(&e, 4, nm, sizeof nm, vb, sizeof vb, bt, sizeof bt, &src, &st) && ce_game_unmapped(&e) == 2);
	ce_key(&e, 0x1);                                /* Select: the game view */
	CHECK(e.view == CE_VIEW_GAME && e.g_sel == 0);
	ce_key(&e, CROSS);                              /* Arrow keys: D-pad first, then the 12 buttons, No button */
	CHECK(e.list == CE_LIST_BIND && e.list_n == 14 && e.pick[0] == CE_BIND_DPAD && e.list_sel == 1);
	CHECK(ce_list_row(&e, 1, out, sizeof out, &cur, &tag) && cur && !strncmp(out, "Up: ", 4));
	CHECK(ce_list_row(&e, 13, out, sizeof out, &cur, &tag) && !strcmp(out, "No button"));
	ce_key(&e, UP);
	ce_key(&e, CROSS);
	CHECK(!e.list && !strcmp(c.act[PCTL_RIGHT], "key:right") && !strcmp(c.act[PCTL_UP], "key:up") && e.edits);
	CHECK(ce_game_unmapped(&e) == 1);
	ce_key(&e, DOWN); ce_key(&e, DOWN); ce_key(&e, DOWN); ce_key(&e, DOWN);
	CHECK(e.g_sel == 3);
	ce_key(&e, CROSS);                              /* J key -> Triangle */
	CHECK(e.list_n == 13 && e.pick[0] == 0);
	for (int i = 0; i < 7; i++) ce_key(&e, DOWN);
	CHECK(e.pick[e.list_sel] == PCTL_TRIANGLE);
	ce_key(&e, CROSS);
	CHECK(!strcmp(c.act[PCTL_TRIANGLE], "key:j") && ce_game_unmapped(&e) == 0 && !strcmp(e.msg, "Now on Triangle"));
	ce_key(&e, UP);                                 /* X key (mouse layer) -> No button */
	ce_key(&e, CROSS);
	for (int i = 0; i < 20; i++) ce_key(&e, DOWN);
	ce_key(&e, CROSS);
	CHECK(!c.mouse_act[PCTL_SQUARE][0] && ce_game_unmapped(&e) == 1);
	ce_key(&e, UP);                                 /* Z / Space: unbinding leaves the button's other actions */
	ce_key(&e, CROSS);
	for (int i = 0; i < 20; i++) ce_key(&e, DOWN);
	ce_key(&e, CROSS);
	CHECK(!strcmp(c.act[PCTL_CROSS], "pad:a"));
	ce_key(&e, 0x1);
	CHECK(e.view == CE_VIEW_MAP && e.cur == PCTL_CROSS);
	/* no controls-game.txt: rows from the used + seen files */
	memset(&e, 0, sizeof e);
	strcpy(e.engine, "love");
	ce_set_used(&e, "key:a\nkey:b\n");
	ce_set_seen(&e, "b\nc\n");
	ce_init(&e, &c);
	CHECK(e.n_game == 3 && e.game[1].src == (CE_SRC_DETECTED | CE_SRC_SEEN) && e.game[2].src == CE_SRC_SEEN);

	/* Godot, preset godot-default (no inputs): the rows are mapped by the game's own map (controls-base.cfg, the
	 * converter's psp_map), not "not mapped" (Slim 12-17: Sokoban showed "3 not mapped" for D-pad, reset, back) */
	CHECK(pspurp_controls_load(&c, "/nonexistent-game", "godot") == 0 && !c.act[PCTL_UP][0]);
	strcpy(c.act[PCTL_TRIANGLE], "act:back");      /* the player's own change on top of the game's map */
	memset(&e, 0, sizeof e);
	strcpy(e.engine, "godot");
	ce_set_game(&e, "act:up act:down act:left act:right\td\tup / down / left\t\nact:reset\td\treset\t\n"
	            "act:back\td\tback\t\nact:jump\td\tjump\t\n");
	CHECK(ce_set_base(&e, "# the game's own map\nversion = 1\nengine = godot\nUP = act:up\nDOWN = act:down\n"
	                      "LEFT = act:left\nRIGHT = act:right\nSQUARE = act:reset\nCIRCLE = act:back act:reset\n") == 1);
	ce_init(&e, &c);
	CHECK(ce_value_is_base(&e, PCTL_UP) && !strcmp(ce_value(&e, PCTL_UP), "act:up") && !ce_value_is_base(&e, PCTL_TRIANGLE)
	      && !strcmp(ce_value(&e, PCTL_TRIANGLE), "act:back") && !ce_value(&e, PCTL_CROSS)[0]);
	CHECK(ce_game_row(&e, 0, nm, sizeof nm, vb, sizeof vb, bt, sizeof bt, &src, &st) && st == CE_GAME_OK && !strcmp(bt, "D-pad"));
	CHECK(ce_game_row(&e, 1, nm, sizeof nm, vb, sizeof vb, bt, sizeof bt, &src, &st) && st == CE_GAME_OK
	      && !strcmp(bt, "Circle Square"));
	CHECK(ce_game_row(&e, 2, nm, sizeof nm, vb, sizeof vb, bt, sizeof bt, &src, &st) && st == CE_GAME_OK);
	CHECK(ce_game_unmapped(&e) == 1);              /* only jump: nothing sends it */
	ce_key(&e, 0x1);                                /* game view: reset -> No button takes it off the game's map */
	ce_key(&e, DOWN);
	ce_key(&e, CROSS);
	for (int i = 0; i < 20; i++) ce_key(&e, DOWN);
	ce_key(&e, CROSS);
	CHECK(!strcmp(c.act[PCTL_SQUARE], "none") && !strcmp(c.act[PCTL_CIRCLE], "act:back") && !c.act[PCTL_UP][0]);
	CHECK(ce_game_unmapped(&e) == 2);
	/* no controls-base.cfg (a game the app did not install): as before */
	memset(&e, 0, sizeof e);
	strcpy(e.engine, "godot");
	CHECK(ce_set_base(&e, "version = 1\nengine = godot\n") == 0);
	ce_set_game(&e, "act:reset\td\treset\t\n");
	pspurp_controls_load(&c, "/nonexistent-game", "godot");
	ce_init(&e, &c);
	CHECK(ce_game_unmapped(&e) == 1 && !ce_value_is_base(&e, PCTL_SQUARE));

	printf(fails ? "ctl_edit tests: %d FAILED\n" : "ctl_edit tests: all passed\n", fails);
	return fails != 0;
}
