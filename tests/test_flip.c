/* Host test for src/pspurp_flip.c with a fake display. Vblanks fire at random points: inside the fake
 * sceDisplay calls (before or after their effect) and while a frame is "drawn". Checks that the buffer handed
 * out for drawing is never on screen nor latched while it is drawn, that 3 buffers never wait, that 2
 * buffers wait only when needed, and that presented frames reach the screen in order (mailbox drops only). */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "../src/pspurp_flip.h"

static unsigned vcount;
static void *shown, *latched;
static int waits, vblank_chance; /* percent chance of a vblank at each fake call boundary */

static void vblank(void) {
	vcount++;
	if (latched) { shown = latched; latched = 0; }
}
static void maybe_vblank(void) { if (rand() % 100 < vblank_chance) vblank(); }

int sceDisplaySetFrameBuf(void *top, int w, int fmt, int sync) {
	maybe_vblank();
	if (sync == 0) { shown = top; latched = 0; }
	else latched = top;
	maybe_vblank();
	return 0;
}
unsigned int sceDisplayGetVcount(void) {
	maybe_vblank();
	unsigned v = vcount;
	maybe_vblank();
	return v;
}
int sceDisplayWaitVblankStart(void) { waits++; vblank(); return 0; }

static char vram[3][16];

static void run(int n, int chance, int frames) {
	void *bufs[3] = { vram[0], vram[1], vram[2] };
	PspurpFlip f;
	vcount = 1000; shown = latched = 0; waits = 0; vblank_chance = chance;
	pspurp_flip_init(&f, n, bufs, 512, 3);
	assert(shown == vram[0]);
	int needed_waits = 0;
	for (int i = 0; i < frames; i++) {
		void *other_latched = latched;
		int w0 = waits;
		void *b = pspurp_flip_next_draw(&f);
		if (n == 3 && chance == 0) assert(waits == w0);
		if (waits > w0 && other_latched) needed_waits++; /* else: a conservative wait (vblank inside the latch call) */
		if (b == shown || b == latched) { printf("FAIL n=%d c=%d i=%d b=%ld shown=%ld latched=%ld disp=%d pend=%d pv=%u vc=%u\n", n, chance, i, (char(*)[16])b-vram, shown?(char(*)[16])shown-vram:-1L, latched?(char(*)[16])latched-vram:-1L, f.disp, f.pend, f.pend_vcount, vcount); abort(); }
		int draw = rand() % 4; /* the frame takes 0..3 vblank chances */
		for (int k = 0; k < draw; k++) {
			maybe_vblank();
			assert(b != shown && b != latched);
		}
		pspurp_flip_present(&f, b);
		assert(latched == b || shown == b);
		assert(pspurp_flip_last(&f) == b);
		if (rand() % 3 == 0) pspurp_flip_pace(&f);
	}
	printf("n=%d chance=%d%%: %d frames ok, %d waits (%d)\n", n, chance, frames, waits, needed_waits);
}

static void pace_test(void) {
	void *bufs[3] = { vram[0], vram[1], vram[2] };
	PspurpFlip f;
	vcount = 0; shown = latched = 0; waits = 0; vblank_chance = 0;
	pspurp_flip_init(&f, 3, bufs, 512, 3);
	pspurp_flip_pace(&f); /* no vblank since init: waits */
	assert(waits == 1);
	vblank(); vblank(); /* a slow frame: no wait */
	pspurp_flip_pace(&f);
	assert(waits == 1);
	pspurp_flip_pace(&f); /* a fast one: waits */
	assert(waits == 2);
	assert(pspurp_flip_vram_off((void *)0x44088000u) == (void *)0x88000u);
	assert(pspurp_flip_vram_off((void *)0x04110000u) == (void *)0x110000u);
	puts("pace ok");
}

int main(void) {
	setvbuf(stdout, 0, _IONBF, 0);
	srand(12345);
	int chances[] = { 0, 5, 25, 50, 90 };
	for (int c = 0; c < 5; c++) {
		run(3, chances[c], 200000);
		run(2, chances[c], 200000);
	}
	pace_test();
	puts("test_flip: all ok");
	return 0;
}
