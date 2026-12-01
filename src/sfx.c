/* Interface sounds player: one reserved mono channel, one thread that sleeps on a semaphore while idle.
 * The hardware volume buttons apply as for any sceAudio output. MIT. */
#include "sfx.h"
#include <pspkernel.h>
#include <pspaudio.h>
#include <stdlib.h>
#include <string.h>

#define CHUNK 512
static short *buf[SFX_COUNT];
static int len[SFX_COUNT];
static int ch = -1, enabled = 1;
static volatile int want = -1, quit;
static SceUID sema = -1, thr = -1;
static short out[2][CHUNK] __attribute__((aligned(64)));

static int sfx_thread(SceSize a, void *p) {
	int cur = -1, at = 0, k = 0;
	while (!quit) {
		if (cur < 0 && want < 0) { sceKernelWaitSema(sema, 1, NULL); continue; }
		if (want >= 0) { cur = want; want = -1; at = 0; }
		if (cur < 0) continue;
		int n = len[cur] - at;
		if (n > CHUNK) n = CHUNK;
		memcpy(out[k], buf[cur] + at, n * 2);
		if (n < CHUNK) memset(out[k] + n, 0, (CHUNK - n) * 2);
		at += n;
		if (at >= len[cur]) cur = -1;
		sceAudioOutputBlocking(ch, PSP_AUDIO_VOLUME_MAX * 3 / 4, out[k]);
		k ^= 1;
	}
	return 0;
}

int sfx_init(void) {
	if (ch >= 0) return 0;
	for (int i = 0; i < SFX_COUNT; i++) {
		if (!buf[i]) {
			buf[i] = malloc(44100 / 2 * 2);   /* <= 0.5 s each */
			if (!buf[i]) return -1;
			len[i] = sfx_render(i, buf[i], 44100 / 2);
		}
	}
	ch = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, CHUNK, PSP_AUDIO_FORMAT_MONO);
	if (ch < 0) return ch;
	quit = 0;
	want = -1;
	sema = sceKernelCreateSema("pspurp sfx", 0, 0, 1, NULL);
	thr = sceKernelCreateThread("pspurp sfx", sfx_thread, 0x12, 0x2000, PSP_THREAD_ATTR_USER, NULL);
	if (sema < 0 || thr < 0) { sfx_shutdown(); return -1; }
	sceKernelStartThread(thr, 0, NULL);
	return 0;
}

void sfx_shutdown(void) {
	if (thr >= 0) {
		quit = 1;
		sceKernelSignalSema(sema, 1);
		SceUInt to = 500000;
		sceKernelWaitThreadEnd(thr, &to);
		sceKernelDeleteThread(thr);
		thr = -1;
	}
	if (sema >= 0) { sceKernelDeleteSema(sema); sema = -1; }
	if (ch >= 0) { sceAudioChRelease(ch); ch = -1; }
}

void sfx_enable(int on) { enabled = on; }

void sfx_play(int id) {
	if (!enabled || ch < 0 || id < 0 || id >= SFX_COUNT || !len[id]) return;
	want = id;
	sceKernelSignalSema(sema, 1);
}
