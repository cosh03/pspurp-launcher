/* host test: pspurp_journal.c on a temp folder (ms0: -> ./tj/ms0) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include "pspkernel.h"
#include "../src/pspurp_journal.h"
static char base[256];
static void mp(const char *p, char *o) { snprintf(o, 512, "%s/%s", base, p); for (char *c = o + strlen(base); *c; c++) if (*c == ':') *c = '_'; }
SceUID sceIoOpen(const char *p, int f, SceMode m) { char o[512]; mp(p, o); int fl = (f & 3) == 1 ? O_RDONLY : (f & 3) == 2 ? O_WRONLY : O_RDWR;
	if (f & PSP_O_CREAT) fl |= O_CREAT;
	if (f & PSP_O_TRUNC) fl |= O_TRUNC;
	if (f & PSP_O_APPEND) fl |= O_APPEND;
	int fd = open(o, fl, 0666); return fd < 0 ? -1 : fd; }
int sceIoClose(SceUID fd) { return close(fd); }
int sceIoRead(SceUID fd, void *b, unsigned n) { return read(fd, b, n); }
int sceIoWrite(SceUID fd, const void *b, unsigned n) { return write(fd, b, n); }
SceOff sceIoLseek(SceUID fd, SceOff o, int w) { return lseek(fd, o, w == 2 ? SEEK_END : SEEK_SET); }
int sceIoGetstat(const char *p, SceIoStat *s) { char o[512]; mp(p, o); struct stat st; if (stat(o, &st)) return -1; s->st_size = st.st_size; return 0; }
int sceIoRemove(const char *p) { char o[512]; mp(p, o); return unlink(o); }
int sceIoRename(const char *a, const char *b) { char x[512], y[512]; mp(a, x); mp(b, y); return rename(x, y); }
int sceIoMkdir(const char *p, SceMode m) { char o[512]; mp(p, o); char c[600]; snprintf(c, sizeof c, "mkdir -p '%s'", o); return system(c); }
int sceIoSync(const char *d, unsigned u) { return 0; }
int sceRtcGetCurrentTick(u64 *t) { *t = 62135596800000000ULL + 1764800000ULL * 1000000ULL; return 0; }
#include "../src/pspurp_journal.c"
static char work[1 << 20];
static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
static void appendn(const char *s, int n) { char o[512]; mp("ms0:/PSP/PSPURP/journal.txt", o); FILE *f = fopen(o, "ab"); fwrite(s, 1, n, f); fclose(f); }
#define appendraw(s) appendn(s, sizeof(s) - 1)
int main(void) {
	snprintf(base, sizeof base, "/tmp/tj-%d", getpid());
	char f[200] = "";
	CHECK(pj_unix_now() == 1764800000u);
	CHECK(pj_head() == 0);
	pj_kv(f, sizeof f, "game", "abc def");
	pj_kv(f, sizeof f, "path", "ms0:/x%y*z=1");
	CHECK(!strcmp(f, " game=abc%20def path=ms0:/x%25y%2az%3d1"));
	CHECK(pj_append("save", f) == 1);
	CHECK(pj_append("play", " game=a secs=5") == 2);
	CHECK(pj_head() == 2);
	unsigned id = pj_id();
	CHECK(id == 1764800000u);
	/* torn tail: garbage without newline, then zeros */
	appendraw("3 1764800000 save game=torn *dead");
	pj_set_root("ms0:");   /* drop the cache */
	CHECK(pj_head() == 2);
	CHECK(pj_append("controls", " game=a") == 3);
	appendraw("\0\0\0\0");
	pj_set_root("ms0:");
	CHECK(pj_append("state", " sort=1") == 4);
	/* a valid-looking line with a wrong checksum is ignored */
	appendraw("9 1 save game=x *00000000\n");
	pj_set_root("ms0:");
	CHECK(pj_head() == 4);
	/* ack 2: 3 and 4 stay, base 2, same id */
	CHECK(pj_ack(2, work, sizeof work) == 2);
	CHECK(pj_head() == 4 && pj_base() == 2 && pj_id() == id);
	CHECK(pj_append("play", "") == 5);
	/* ack via file, everything */
	{ char o[512]; mp("ms0:/PSP/PSPURP/journal.ack", o); FILE *a = fopen(o, "w"); fputs("5\n", a); fclose(a); }
	CHECK(pj_ack_file(work, sizeof work) == 5);
	CHECK(pj_head() == 5 && pj_base() == 5);
	CHECK(pj_append("play", "") == 6);
	/* power loss after the remove in an ack rewrite: tmp alone is recovered */
	{ char a[512], b[512]; mp("ms0:/PSP/PSPURP/journal.txt", a); mp("ms0:/PSP/PSPURP/journal.tmp", b); rename(a, b); }
	pj_set_root("ms0:");
	CHECK(pj_head() == 6);
	/* trim */
	for (int i = 0; i < 400; i++) pj_append("save", " game=filler path=ms0:/PSP/GAME/PSPURP/games/filler/save/slot");
	int kept = pj_trim(16384, work, sizeof work);
	CHECK(kept > 0 && pj_size() < 0);
	CHECK(pj_head() == 406);
	{ char o[512]; mp("ms0:/PSP/PSPURP/journal.txt", o); struct stat st; stat(o, &st); CHECK(st.st_size <= 16384);
	  FILE *j = fopen(o, "r"); char h[200]; fgets(h, sizeof h, j); fclose(j); CHECK(strstr(h, " lost=") != NULL); printf("%s", h); }
	char c[600]; snprintf(c, sizeof c, "rm -rf %s", base); system(c);
	printf("journal: %s\n", fails ? "FAILED" : "ok");
	return fails != 0;
}
