/* Host unit tests for src/pspurp_controls.c:  make -C tests/controls  (cc, no PSP SDK) */
#include "../../src/pspurp_controls.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define CHECKS(a, b) do { checks++; if (strcmp((a), (b))) { fails++; printf("FAIL %s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, (a), (b)); } } while (0)

static void write_file(const char *path, const char *text) { FILE *f = fopen(path, "wb"); fputs(text, f); fclose(f); }

int main(void) {
    pspurp_controls c;
    pspurp_action a;
    char buf[512], dir[256];
    const char *p;

    /* flat parse: comments, spaces, CRLF, case-insensitive keys, mouse.* */
    pspurp_controls_clear(&c);
    CHECK(pspurp_controls_parse(&c, "# x\r\nversion = 1\r\nengine= love\n  cross =  pad:a key:space ~key:z  \nmouse.L=wheel:up\nfoo=bar\n[next]\nUP=key:w\n", 0) == 3);
    CHECKS(c.engine, "love");
    CHECKS(c.act[PCTL_CROSS], "pad:a key:space ~key:z");
    CHECKS(c.mouse_act[PCTL_L], "wheel:up");
    CHECKS(c.act[PCTL_UP], "");   /* a flat file stops at the first section */

    /* actions */
    p = c.act[PCTL_CROSS];
    CHECK(pspurp_action_next(&p, &a)); CHECKS(a.kind, "pad"); CHECKS(a.arg, "a"); CHECK(!a.quiet);
    CHECK(pspurp_action_next(&p, &a)); CHECKS(a.kind, "key"); CHECKS(a.arg, "space");
    CHECK(pspurp_action_next(&p, &a)); CHECKS(a.arg, "z"); CHECK(a.quiet);
    CHECK(!pspurp_action_next(&p, &a));
    p = "none"; CHECK(pspurp_action_next(&p, &a)); CHECKS(a.kind, "none"); CHECKS(a.arg, "");
    CHECK(pspurp_action_has("pad:a key:space", "key", "SPACE"));
    CHECK(pspurp_action_has("pad:a key:space", "pad", NULL));
    CHECK(!pspurp_action_has("pad:a key:space", "mouse", NULL));

    /* labels */
    pspurp_controls_label("pad:a key:space ~key:return", buf, sizeof buf); CHECKS(buf, "Pad A / Space");
    pspurp_controls_label("none", buf, sizeof buf); CHECKS(buf, "-");
    pspurp_controls_label("", buf, sizeof buf); CHECKS(buf, "-");
    pspurp_controls_label("mouse:1", buf, sizeof buf); CHECKS(buf, "Left click");
    pspurp_controls_label("click:right", buf, sizeof buf); CHECKS(buf, "Right click");
    pspurp_controls_label("wheel:down", buf, sizeof buf); CHECKS(buf, "Wheel down");
    pspurp_controls_label("key:w key:lshift key:kp5", buf, sizeof buf); CHECKS(buf, "W / Shift / Num 5");
    pspurp_controls_label("p8:o", buf, sizeof buf); CHECKS(buf, "O button");
    pspurp_controls_label("rpg:n1", buf, sizeof buf); CHECKS(buf, "Key 1");
    pspurp_controls_label("rpg:decision", buf, sizeof buf); CHECKS(buf, "Confirm");
    pspurp_controls_label("rpg:fast_forward_a", buf, sizeof buf); CHECKS(buf, "Fast forward");
    pspurp_controls_label("cursor:prev", buf, sizeof buf); CHECKS(buf, "Prev hotspot");
    pspurp_controls_label("pad:leftshoulder", buf, sizeof buf); CHECKS(buf, "Pad LB");
    pspurp_controls_label("tic:a", buf, sizeof buf); CHECKS(buf, "Button A");
    pspurp_controls_label("sys:stretch", buf, sizeof buf); CHECKS(buf, "Screen mode");
    pspurp_controls_label("key:space key:space key:space key:space key:space key:space key:space", buf, 12);
    CHECK(strlen(buf) == 11);   /* truncates, stays terminated */

    /* built-in presets: every engine default exists and maps all 12 inputs */
    {
        static const char *engines[] = { "love", "pico8", "tic80", "ags", "easyrpg", "rpgmaker", "bitsy", "retro" };
        for (unsigned e = 0; e < sizeof engines / sizeof *engines; e++) {
            pspurp_controls_clear(&c);
            CHECK(pspurp_controls_fill(&c, pspurp_controls_default_preset(engines[e]), NULL));
            for (int i = 0; i < PCTL_N; i++) if (!c.act[i][0]) { printf("  %s %s empty\n", engines[e], pspurp_ctl_names[i]); CHECK(0); }
            CHECK(c.name[0] && c.stick[0]);
        }
        static const char *ids[] = { "love-keyboard", "love-wasd", "pico8-classic" };
        for (unsigned e = 0; e < 3; e++) { pspurp_controls_clear(&c); CHECK(pspurp_controls_fill(&c, ids[e], NULL)); CHECK(c.act[PCTL_START][0]); }
        CHECK(!pspurp_controls_default_preset("nope"));
        pspurp_controls_clear(&c); CHECK(!pspurp_controls_fill(&c, "nope", NULL));
    }
    pspurp_controls_clear(&c); pspurp_controls_fill(&c, "pico8-classic", NULL);
    CHECKS(c.act[PCTL_CROSS], "p8:o"); CHECKS(c.engine, "pico8");

    /* fill keeps what the game set; card presets text wins over built-ins */
    pspurp_controls_clear(&c);
    pspurp_controls_parse(&c, "CROSS = key:j\n", 0);
    CHECK(pspurp_controls_fill(&c, "love-keyboard", "[love-keyboard]\nname = mine\nCIRCLE = key:k\n"));
    CHECKS(c.act[PCTL_CROSS], "key:j"); CHECKS(c.act[PCTL_CIRCLE], "key:k"); CHECKS(c.name, "mine");
    CHECKS(c.act[PCTL_UP], "");   /* the card's section replaces the built-in one entirely */
    pspurp_controls_clear(&c);
    CHECK(pspurp_controls_fill(&c, "my-preset", "[other]\nUP=key:x\n[my-preset]\nengine=love\nUP = key:i\n"));
    CHECKS(c.act[PCTL_UP], "key:i"); CHECKS(c.engine, "love");

    /* load: no file -> engine default (display only); file -> game source + preset fill */
    snprintf(dir, sizeof dir, "%s/pctl-test-%d", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", (int)getpid());
    snprintf(buf, sizeof buf, "mkdir -p '%s'", dir); CHECK(system(buf) == 0);
    CHECK(pspurp_controls_load(&c, dir, "ags") == 0);
    CHECK(c.source == PCTL_SRC_BUILTIN); CHECKS(c.preset, "ags-default"); CHECKS(c.act[PCTL_CROSS], "click:left");
    CHECK(pspurp_controls_load(&c, dir, NULL) == 0); CHECK(c.source == PCTL_SRC_NONE);
    snprintf(buf, sizeof buf, "%s/controls.cfg", dir);
    write_file(buf, "version = 1\nengine = pico8\npreset = pico8-symbols\nname = Custom\nCROSS = p8:o\nCIRCLE = p8:x\n");
    CHECK(pspurp_controls_load(&c, dir, "pico8") == 1);
    CHECK(c.source == PCTL_SRC_GAME); CHECKS(c.name, "Custom");
    CHECKS(c.act[PCTL_CROSS], "p8:o"); CHECKS(c.act[PCTL_START], "p8:pause"); CHECKS(c.stick, "dpad");
    {   char d2[300]; snprintf(d2, sizeof d2, "%s/", dir); CHECK(pspurp_controls_load(&c, d2, "pico8") == 1); }
    write_file(buf, "# empty\n");
    CHECK(pspurp_controls_load(&c, dir, "tic80") == 0); CHECK(c.source == PCTL_SRC_BUILTIN);
    snprintf(buf, sizeof buf, "rm -rf '%s'", dir); system(buf);

    /* system lines */
    {
        int n = 0; while (pspurp_controls_system("love", n)) n++;
        CHECK(n == 5);
        CHECK(pspurp_controls_system("rpgmaker", 2) && strstr(pspurp_controls_system("rpgmaker", 2), "quick save"));
        CHECK(pspurp_controls_system("bitsy", 2) == NULL);
        CHECK(pspurp_controls_system(NULL, 1) != NULL);
    }
    printf("%d/%d checks passed\n", checks - fails, checks);
    return fails != 0;
}
