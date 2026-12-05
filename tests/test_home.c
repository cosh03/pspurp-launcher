/* host test: pspurp_home.h (the <dev>:/PSP/PSPURP/home.txt contract) on a temp folder (ms0: -> <tmp>/ms0_),
 * plus the HOME menu plugin's boot-path matching (home_rel + "/EBOOT.PBP", case-insensitive). */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include "pspkernel.h"
#include "../src/pspurp_home.h"
static char base[256];
static void mp(const char *p, char *o) { snprintf(o, 512, "%s/%s", base, p); for (char *c = o + strlen(base); *c; c++) if (*c == ':') *c = '_'; }
SceUID sceIoOpen(const char *p, int f, SceMode m) { char o[512]; mp(p, o); return open(o, O_RDONLY); }
int sceIoClose(SceUID fd) { return close(fd); }
int sceIoRead(SceUID fd, void *b, unsigned n) { return read(fd, b, n); }

static void put(const char *dev, const char *content) {
	char d[600], f[700];
	snprintf(d, sizeof d, "mkdir -p '%s/%s_/PSP/PSPURP'", base, dev);
	assert(system(d) == 0);
	snprintf(f, sizeof f, "%s/%s_/PSP/PSPURP/home.txt", base, dev);
	if (!content) { unlink(f); return; }
	FILE *fp = fopen(f, "wb");
	fwrite(content, 1, strlen(content), fp);
	fclose(fp);
}
static void expect(const char *from, const char *content, const char *want, int want_file) {
	char dev[8], h[PSPURP_HOME_MAX];
	pspurp_home_dev(from, dev);
	dev[strlen(dev) - 1] = 0;
	put(dev, content);
	int r = pspurp_home_get(from, h, sizeof h);
	if (strcmp(h, want) || r != want_file) {
		printf("FAIL from=%s content=%s -> %s (%d), want %s (%d)\n", from, content ? content : "(none)", h, r, want, want_file);
		exit(1);
	}
}
/* the menu plugin: boot_file is the launcher when it contains home_rel + "/EBOOT.PBP" (any case) */
static int menu_in_launcher(const char *home, const char *boot_file) {
	const char *c = home;
	while (*c && *c != ':') c++;
	char rel[PSPURP_HOME_MAX + 24];
	snprintf(rel, sizeof rel, "%s/EBOOT.PBP", *c ? c + 1 : home);
	for (const char *h = boot_file; *h; h++) if (!strncasecmp(h, rel, strlen(rel))) return 1;
	return 0;
}

int main(void) {
	snprintf(base, sizeof base, "%s/pspurp-test-home-%d", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", (int)getpid());
	const char *D = "ms0:/PSP/GAME/PSPURP";
	expect("ms0:", NULL, D, 0);                                                                /* old launcher: no file */
	expect("ms0:", "ms0:/PSP/GAME/CAT_Ports/PSPURP\n", "ms0:/PSP/GAME/CAT_Ports/PSPURP", 1);
	expect("ms0:/PSP/GAME/X/EBOOT.PBP", "ms0:/PSP/GAME/CAT_Ports/PSPURP\r\n", "ms0:/PSP/GAME/CAT_Ports/PSPURP", 1);
	expect("ms0", "ms0:/PSP/GAME/CAT_Ports/PSPURP/\n", "ms0:/PSP/GAME/CAT_Ports/PSPURP", 1);   /* trailing slash */
	expect("ms0:", "ms0:/PSP/GAME/CAT_Ports/PSPURP", "ms0:/PSP/GAME/CAT_Ports/PSPURP", 1);     /* no newline */
	expect("ms0:", "MS0:/psp/game/CAT_Ports/PSPURP\n", "MS0:/psp/game/CAT_Ports/PSPURP", 1);   /* case kept */
	expect("ms0:", "ms0:/PSP/GAME/PSPURP\n", D, 1);
	expect("ms0:", "", D, 0);
	expect("ms0:", "\n", D, 0);
	expect("ms0:", "ef0:/PSP/GAME/CAT_Ports/PSPURP\n", D, 0);                                  /* other device */
	expect("ms0:", "host0:/PSP/GAME/PSPURP\n", D, 0);
	expect("ms0:", "ms0:/PSP/SAVEDATA/X\n", D, 0);                                             /* not under GAME */
	expect("ms0:", "ms0:/PSP/GAME/\n", D, 0);                                                  /* no folder name */
	expect("ms0:", "ms0:/PSP/GAME/../GAME/PSPURP\n", D, 0);
	expect("ms0:", "ms0:/PSP/GAME/CAT_A//PSPURP\n", D, 0);
	expect("ms0:", "ms0:/PSP/GAME/CAT_A\\PSPURP\n", D, 0);
	expect("ms0:", "ms0:/PSP/GAME/CAT_A/PS\x01URP\n", D, 0);
	expect("ms0:", "  ms0:/PSP/GAME/CAT_A/PSPURP\n", D, 0);                                     /* leading junk */
	{   /* a line longer than PSPURP_HOME_MAX */
		char big[400] = "ms0:/PSP/GAME/";
		while (strlen(big) < 300) strcat(big, "a");
		strcat(big, "\n");
		expect("ms0:", big, D, 0);
	}
	expect("ef0:", "ef0:/PSP/GAME/CAT_Go/PSPURP\n", "ef0:/PSP/GAME/CAT_Go/PSPURP", 1);
	expect("ef0:", NULL, "ef0:/PSP/GAME/PSPURP", 0);
	expect("", NULL, D, 0);                                                                    /* no device = ms0: */
	/* the menu's matching */
	assert(menu_in_launcher("ms0:/PSP/GAME/CAT_Ports/PSPURP", "ms0:/PSP/GAME/CAT_Ports/PSPURP/EBOOT.PBP"));
	assert(menu_in_launcher("ms0:/PSP/GAME/CAT_Ports/PSPURP", "MS0:/PSP/GAME/cat_ports/pspurp/eboot.pbp"));
	assert(!menu_in_launcher("ms0:/PSP/GAME/CAT_Ports/PSPURP", "ms0:/PSP/GAME/PSPURP/EBOOT.PBP"));
	assert(!menu_in_launcher("ms0:/PSP/GAME/CAT_Ports/PSPURP", "ms0:/PSP/GAME/CAT_Ports/PSPURP/players/bitsy/EBOOT.PBP"));
	assert(menu_in_launcher("ms0:/PSP/GAME/PSPURP", "ms0:/PSP/GAME/PSPURP/EBOOT.PBP"));
	char c[600];
	snprintf(c, sizeof c, "rm -rf '%s'", base);
	system(c);
	printf("test_home: ok\n");
	return 0;
}
