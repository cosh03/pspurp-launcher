/* Memory Stick write guard for the launcher (2026-12-05, "lost free space" hunt; pspurp-menu src/cardio.c has the
 * full story). Every card write call of the launcher (its own code, newlib's FILE I/O, lodepng: all linked with
 * --wrap) goes through here:
 *  - not below CARDIO_USER_FLOOR_KB of free user memory (a write that runs short of memory inside the FAT driver
 *    left every free cluster in one orphaned chain: HW 2026-12-04 lowmem2, and the HOME-menu case of 2026-12-05);
 *  - under the PSPURP card lock: the menu plugin's (library PspurpCard, weak import: shared with the menu and
 *    pspurp-link) when it is linked, else a local one. Held for one call at a time (open-for-write, write, close
 *    of a written file, remove, rename, mkdir, rmdir), never across idle time.
 * A refused call returns CARDIO_ERR_MEM / CARDIO_ERR_BUSY (callers already handle failed opens / writes). */
#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <pspsysmem.h>
#include <string.h>
#include <strings.h>
#include "cardio.h"

int cw_pspurpCardLock(int ms);
void cw_pspurpCardUnlock(void);
int cw_pspurpCardState(int coop);

#define STUB(name) \
	"	.globl " #name "\n	.type " #name ", @function\n	.ent " #name ", 0\n" #name ":\n" \
	"	jr $ra\n	nop\n	.end " #name "\n	.size " #name ", .-" #name "\n"
/* a weak import (0x40090000): the launcher starts without the menu plugin (PPSSPP, no plugin installed) */
__asm__(
	"	.set push\n"
	"	.pushsection .rodata.sceResident, \"a\"\n	.word 0\n"
	"__cwstub_modulestr:\n	.asciz \"PspurpCard\"\n	.align 2\n	.popsection\n"
	"	.pushsection .lib.stub, \"a\", @progbits\n"
	"	.word __cwstub_modulestr\n	.word 0x40090000\n	.word 0x00030005\n"
	"	.word __cwstub_idtable\n	.word __cwstub_text\n	.popsection\n"
	"	.pushsection .rodata.sceNid, \"a\"\n__cwstub_idtable:\n"
	"	.word 0xECEBE5EA\n	.word 0xE660E958\n	.word 0xAE40D396\n	.popsection\n"
	"	.pushsection .sceStub.text, \"ax\", @progbits\n__cwstub_text:\n	.set noreorder\n"
	STUB(cw_pspurpCardLock) STUB(cw_pspurpCardUnlock) STUB(cw_pspurpCardState)
	"	.popsection\n	.set pop\n");

static int stub_linked(void *fn) {
	volatile const unsigned *w = (const unsigned *)fn;
	unsigned a = w[0], b = w[1];
	if ((a >> 26) == 2) return 1;
	if ((b & 0xFC00003F) == 0x0000000C) {
		unsigned code = (b >> 6) & 0xFFFFF;
		return code != 0x15 && code != 0 && code != 0xFFFFF;
	}
	return 0;
}
int cardio_menu_linked(void) { return stub_linked((void *)cw_pspurpCardLock) && stub_linked((void *)cw_pspurpCardUnlock); }

static SceUID lsema = -1, main_thid = -1, try_thid = -1;
static volatile SceUID lowner;
static int ldepth, gtaken;
volatile unsigned cardio_refused_mem, cardio_refused_busy;
volatile unsigned cardio_low_kb;   /* the lowest free user memory a refused write saw */

void cardio_init(void) {
	if (lsema < 0) lsema = sceKernelCreateSema("pspurp cardio", 0, 1, 1, NULL);
	main_thid = sceKernelGetThreadId();
}
void cardio_set_try_thread(SceUID thid) { try_thid = thid; }

int cardio_lock(int ms) {
	SceUID me = sceKernelGetThreadId();
	if (lowner == me) { ldepth++; return 1; }
	if (lsema >= 0) {
		int r;
		if (ms == 0) r = sceKernelPollSema(lsema, 1);
		else if (ms < 0) r = sceKernelWaitSema(lsema, 1, NULL);
		else { SceUInt to = ms * 1000; r = sceKernelWaitSema(lsema, 1, &to); }
		if (r < 0) return 0;
	}
	lowner = me; ldepth = 1; gtaken = 0;
	if (cardio_menu_linked()) {
		if (!cw_pspurpCardLock(ms)) { lowner = 0; ldepth = 0; if (lsema >= 0) sceKernelSignalSema(lsema, 1); return 0; }
		gtaken = 1;
	}
	return 1;
}
void cardio_unlock(void) {
	if (lowner != sceKernelGetThreadId() || ldepth <= 0) return;
	if (--ldepth) return;
	if (gtaken) cw_pspurpCardUnlock();
	gtaken = 0;
	lowner = 0;
	if (lsema >= 0) sceKernelSignalSema(lsema, 1);
}

/* the menu plugin is open (bit 0) / a sleep is under way (bit 1); tells the menu we pause ourselves while it is open */
int cardio_menu_state(void) { return cardio_menu_linked() && stub_linked((void *)cw_pspurpCardState) ? cw_pspurpCardState(1) : 0; }
/* the same without telling the menu we cooperate (any thread but the main loop's per-frame check) */
int cardio_menu_peek(void) { return cardio_menu_linked() && stub_linked((void *)cw_pspurpCardState) ? cw_pspurpCardState(0) : 0; }

unsigned cardio_user_free_kb(void) { return sceKernelTotalFreeMemSize() / 1024; }
int cardio_mem_ok(void) {
	unsigned kb = cardio_user_free_kb();
	if (kb >= CARDIO_USER_FLOOR_KB) return 1;
	if (!cardio_low_kb || kb < cardio_low_kb) cardio_low_kb = kb;
	return 0;
}

static int wait_ms(void) {
	SceUID me = sceKernelGetThreadId();
	if (me == try_thid) return 0;   /* the power callback: never waits */
	return me == main_thid ? 1500 : 500;
}

SceUID __real_sceIoOpen(const char *file, int flags, SceMode mode);
int __real_sceIoClose(SceUID fd);
int __real_sceIoWrite(SceUID fd, const void *data, SceSize size);
int __real_sceIoRemove(const char *file);
int __real_sceIoRename(const char *oldname, const char *newname);
int __real_sceIoMkdir(const char *dir, SceMode mode);
int __real_sceIoRmdir(const char *path);

static int is_card(const char *p) {
	return p && strncasecmp(p, "host", 4) && strncasecmp(p, "flash", 5) && strncasecmp(p, "disc", 4) &&
	       strncasecmp(p, "umd", 3) && strncasecmp(p, "tty", 3);
}
#define NFD 16
static volatile SceUID wfd[NFD];
static void fd_add(SceUID fd) { for (int i = 0; i < NFD; i++) if (!wfd[i]) { wfd[i] = fd; return; } }
static int fd_has(SceUID fd) { if (fd <= 0) return 0; for (int i = 0; i < NFD; i++) if (wfd[i] == fd) return 1; return 0; }
static void fd_del(SceUID fd) { for (int i = 0; i < NFD; i++) if (wfd[i] == fd) wfd[i] = 0; }

/* The main thread waits for the lock for as long as the HOME menu is open or a sleep is under way: it is paused
 * then anyway (the menu holds the lock until it has closed), and a write it refused there was a lost state.txt /
 * journal line, or a file cut off between its open and its write (2026-12-05 review of the "lock busy" lines:
 * those were all launcher.log flushes of the log thread, kept in its ring and written after the close). */
static int lock_for_write(void) {
	int w = wait_ms();
	for (;;) {
		if (cardio_lock(w)) return 1;
		if (!w || sceKernelGetThreadId() != main_thid || !(cardio_menu_peek() & 3)) return 0;
	}
}
static int begin(int mem) {
	if (mem && !cardio_mem_ok()) { cardio_refused_mem++; return (int)CARDIO_ERR_MEM; }
	if (!lock_for_write()) { cardio_refused_busy++; return (int)CARDIO_ERR_BUSY; }
	return 0;
}

SceUID __wrap_sceIoOpen(const char *file, int flags, SceMode mode) {
	if (!is_card(file) || !(flags & (PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC | PSP_O_APPEND)))
		return __real_sceIoOpen(file, flags, mode);
	int e = begin(1);
	if (e) return e;
	SceUID fd = __real_sceIoOpen(file, flags, mode);
	if (fd > 0) fd_add(fd);
	cardio_unlock();
	return fd;
}
int __wrap_sceIoWrite(SceUID fd, const void *data, SceSize size) {
	if (!fd_has(fd)) return __real_sceIoWrite(fd, data, size);
	int e = begin(0);   /* admitted at its open: not cut off for memory */
	if (e) return e;
	int r = __real_sceIoWrite(fd, data, size);
	cardio_unlock();
	return r;
}
int __wrap_sceIoClose(SceUID fd) {
	if (!fd_has(fd)) return __real_sceIoClose(fd);
	int got = lock_for_write();   /* a close must happen: done even without the lock */
	int r = __real_sceIoClose(fd);
	fd_del(fd);
	if (got) cardio_unlock();
	return r;
}
#define GUARD1(call) do { if (!is_card(a)) return call; int e = begin(1); if (e) return e; int r = call; cardio_unlock(); return r; } while (0)
int __wrap_sceIoRemove(const char *a) { GUARD1(__real_sceIoRemove(a)); }
int __wrap_sceIoRename(const char *a, const char *b) { GUARD1(__real_sceIoRename(a, b)); }
int __wrap_sceIoMkdir(const char *a, SceMode m) { GUARD1(__real_sceIoMkdir(a, m)); }
int __wrap_sceIoRmdir(const char *a) { GUARD1(__real_sceIoRmdir(a)); }
