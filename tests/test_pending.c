/* host test: src/pspurp_pending.h (pending self-update files) on a temp folder (ms0: -> <tmp>/ms0_).
 * sceIoRename fails on an existing destination (as FAT on the PSP); "power cut" after N card operations: every
 * later sceIo* call fails, then pending_old_recover runs as the next boot would. */
#include <dirent.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <sys/stat.h>
typedef int SceUID; typedef int64_t SceOff; typedef unsigned SceMode;
typedef struct { unsigned st_mode; unsigned st_attr; SceOff st_size; } SceIoStat;
typedef struct { SceIoStat d_stat; char d_name[256]; } SceIoDirent;
#define FIO_S_IFDIR 0x1000
#define FIO_S_ISDIR(m) (((m) & 0xF000) == FIO_S_IFDIR)
#define PSP_O_RDONLY 1
#define PSP_O_WRONLY 2
#define PSP_O_CREAT 0x200
#define PSP_O_TRUNC 0x400
static char base[256];
static int ops_left = -1;   /* < 0: no cut */
static int rename_fail_src;   /* 1: renames out of pending/ fail (copy path) */
static int up(void) { if (ops_left == 0) return 0; if (ops_left > 0) ops_left--; return 1; }
static void mp(const char *p, char *o) { snprintf(o, 512, "%s/%s", base, p); for (char *c = o + strlen(base); *c; c++) if (*c == ':') *c = '_'; }
SceUID sceIoOpen(const char *p, int f, SceMode m) { if (!up()) return -1; char o[512]; mp(p, o);
	int fl = (f & 3) == 1 ? O_RDONLY : O_WRONLY; if (f & PSP_O_CREAT) fl |= O_CREAT; if (f & PSP_O_TRUNC) fl |= O_TRUNC;
	return open(o, fl, 0666); }
int sceIoClose(SceUID fd) { close(fd); return up() ? 0 : -1; }
int sceIoRead(SceUID fd, void *b, unsigned n) { return up() ? read(fd, b, n) : -1; }
int sceIoWrite(SceUID fd, const void *b, unsigned n) { return up() ? write(fd, b, n) : -1; }
int sceIoGetstat(const char *p, SceIoStat *s) { if (!up()) return -1; char o[512]; mp(p, o); struct stat st; if (stat(o, &st)) return -1;
	s->st_size = st.st_size; s->st_mode = S_ISDIR(st.st_mode) ? FIO_S_IFDIR : 0; return 0; }
int sceIoRemove(const char *p) { if (!up()) return -1; char o[512]; mp(p, o); return unlink(o); }
int sceIoRename(const char *a, const char *b) { if (!up()) return -1; char x[512], y[512]; mp(a, x); mp(b, y);
	struct stat st; if (!stat(y, &st)) return -0x7ffefffd;   /* exists */
	if (rename_fail_src && strstr(a, "/pending/")) return -1;
	return rename(x, y); }
static DIR *dirs[64]; static int ndirs;
SceUID sceIoDopen(const char *p) { if (!up()) return -1; char o[512]; mp(p, o); DIR *d = opendir(o); if (!d) return -1; int i = ndirs++ % 64; dirs[i] = d; return i; }
int sceIoDread(SceUID d, SceIoDirent *e) { if (!up()) return -1; struct dirent *de = readdir(dirs[d]); if (!de) return 0;
	snprintf(e->d_name, sizeof e->d_name, "%.200s", de->d_name); e->d_stat.st_mode = de->d_type == DT_DIR ? FIO_S_IFDIR : 0; return 1; }
int sceIoDclose(SceUID d) { closedir(dirs[d]); return 0; }
static int logs;
#define PENDING_LOG(...) (logs++, printf("  log: " __VA_ARGS__), printf("\n"))
#include "../src/pspurp_pending.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
#define OWN "ms0:/PSP/GAME/PSPURP"
#define PEND "ms0:/PSP/PSPURP/pending"
static void put(const char *p, const char *content) { char o[512]; mp(p, o); FILE *f = fopen(o, "wb"); fputs(content, f); fclose(f); }
static int is(const char *p, const char *content) {   /* content NULL: missing */
	char o[512], b[256] = ""; mp(p, o); FILE *f = fopen(o, "rb"); if (!f) return content == NULL;
	size_t n = fread(b, 1, sizeof b - 1, f); fclose(f); b[n] = 0; return content && !strcmp(b, content); }
static void fresh(void) {
	char c[700]; snprintf(c, sizeof c, "rm -rf '%s' && mkdir -p '%s/ms0_/PSP/GAME/PSPURP' '%s/ms0_/PSP/PSPURP/pending'", base, base, base);
	if (system(c)) exit(2);
	ops_left = -1; rename_fail_src = 0;
	put(OWN "/kernel_functions.prx", "old-kf"); put(OWN "/EBOOT.PBP", "old-eb");
	put(PEND "/kernel_functions.prx", "new-kf"); put(PEND "/EBOOT.PBP", "new-eb");
}

int main(void) {
	snprintf(base, sizeof base, "/tmp/tpend-%d", getpid());
	/* plain apply: non-EBOOT .old gone, EBOOT.PBP.old kept */
	for (int copy = 0; copy < 2; copy++) {
		fresh(); rename_fail_src = copy;
		CHECK(pending_put(PEND "/kernel_functions.prx", OWN "/kernel_functions.prx", 0) == 0);
		CHECK(pending_put(PEND "/EBOOT.PBP", OWN "/EBOOT.PBP", 1) == 0);
		CHECK(is(OWN "/kernel_functions.prx", "new-kf") && is(OWN "/kernel_functions.prx.upd-old", NULL));
		CHECK(is(OWN "/EBOOT.PBP", "new-eb") && is(OWN "/EBOOT.PBP.old", "old-eb"));
		CHECK(is(PEND "/kernel_functions.prx", NULL) && is(OWN "/kernel_functions.prx.new", NULL));
		CHECK(pending_old_recover(OWN) == 0 && is(OWN "/EBOOT.PBP.old", "old-eb"));
	}
	/* dev backups (*.old other than EBOOT.PBP.old) are never touched; a leftover .upd-old next to its file goes */
	fresh(); put(OWN "/dev.txt", "d"); put(OWN "/dev.txt.old", "d0"); put(OWN "/gone.txt.old", "g0"); put(OWN "/kernel_functions.prx.upd-old", "k0");
	CHECK(pending_old_recover(OWN) == 0);
	CHECK(is(OWN "/dev.txt.old", "d0") && is(OWN "/gone.txt.old", "g0") && is(OWN "/gone.txt", NULL) && is(OWN "/kernel_functions.prx.upd-old", NULL));
	/* new file (nothing to put aside) */
	fresh(); put(PEND "/extra.txt", "x");
	CHECK(pending_put(PEND "/extra.txt", OWN "/extra.txt", 0) == 0 && is(OWN "/extra.txt", "x") && is(OWN "/extra.txt.old", NULL));
	/* failed move (source missing): the old one is back, nothing aside */
	fresh();
	CHECK(pending_put(PEND "/nope.prx", OWN "/kernel_functions.prx", 0) < 0);
	CHECK(is(OWN "/kernel_functions.prx", "old-kf") && is(OWN "/kernel_functions.prx.upd-old", NULL));
	/* power cut after every possible number of card operations (rename path and copy path): after recovery the
	 * file is always the old or the new one in full, never missing, no .old left (except EBOOT.PBP.old), and
	 * applying the pending file again ends with the new one */
	for (int copy = 0; copy < 2; copy++)
		for (int cut = 0; cut < 40; cut++) {
			fresh(); rename_fail_src = copy; ops_left = cut;
			int r = pending_put(PEND "/kernel_functions.prx", OWN "/kernel_functions.prx", 0);
			int was_cut = ops_left == 0;
			ops_left = -1;   /* next boot */
			pending_old_recover(OWN);
			int ok_old = is(OWN "/kernel_functions.prx", "old-kf"), ok_new = is(OWN "/kernel_functions.prx", "new-kf");
			if (!(ok_old || ok_new)) printf("  copy=%d cut=%d r=%d: file neither old nor new\n", copy, cut, r);
			CHECK(ok_old || ok_new);
			CHECK(is(OWN "/kernel_functions.prx.upd-old", NULL));
			if (ok_old) {   /* the pending file must still be there to try again */
				CHECK(is(PEND "/kernel_functions.prx", "new-kf"));
				CHECK(pending_put(PEND "/kernel_functions.prx", OWN "/kernel_functions.prx", 0) == 0 && is(OWN "/kernel_functions.prx", "new-kf"));
			}
			if (!was_cut && cut > 0) break;
		}
	/* EBOOT cut right after it was put aside: recovery brings it back */
	fresh(); ops_left = 3;   /* getstat, remove old .old, rename aside */
	pending_put(PEND "/EBOOT.PBP", OWN "/EBOOT.PBP", 1);
	ops_left = -1;
	CHECK(is(OWN "/EBOOT.PBP", NULL) && is(OWN "/EBOOT.PBP.old", "old-eb"));
	CHECK(pending_old_recover(OWN) == 1 && is(OWN "/EBOOT.PBP", "old-eb") && is(OWN "/EBOOT.PBP.old", NULL));
	char c[300]; snprintf(c, sizeof c, "rm -rf '%s'", base); system(c);
	printf(fails ? "test_pending: %d FAILED\n" : "test_pending: ok\n", fails);
	return fails != 0;
}
