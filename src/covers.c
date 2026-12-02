/* Cover cache: a fixed pool of 144x80 textures, filled lazily by a low-priority loader thread
 * (memory stick read + PNG decode never block the frame), least-recently-used slot evicted. MIT. */
#include "covers.h"
#include "lodepng.h"
#include <pspkernel.h>
#include <pspsdk.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
	Texture tex;
	int game;           /* game index or -1 */
	volatile int state; /* COVER_* */
	unsigned used;      /* frame stamp */
	unsigned seen_ms;   /* when the main thread first saw it ready (0 = not yet) */
} Slot;

static Slot slots[COVER_SLOTS];
static char base_dir[256];
static const Library *lib;
static unsigned frame;

/* one pending job at a time: the main thread fills it, the loader thread empties it */
static volatile int job_slot = -1;
static char job_path[320];
static SceUID job_sema = -1;
static volatile int quit;
static SceUID thread = -1;

static int read_file(const char *path, unsigned char **out, size_t *len) {
	FILE *f = fopen(path, "rb");
	if (!f) return -1;
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (n <= 0 || n > 512 * 1024) { fclose(f); return -1; }
	unsigned char *b = malloc(n);
	if (!b) { fclose(f); return -1; }
	*len = fread(b, 1, n, f);
	fclose(f);
	*out = b;
	return 0;
}

static int loader(SceSize args, void *argp) {
	pspSdkDisableFPUExceptions();
	while (!quit) {
		sceKernelWaitSema(job_sema, 1, NULL);
		if (quit) break;
		int s = job_slot;
		if (s < 0) continue;
		Slot *sl = &slots[s];
		unsigned char *png = NULL, *rgba = NULL;
		size_t len = 0;
		unsigned w = 0, h = 0;
		int ok = 0;
		if (read_file(job_path, &png, &len) == 0 && lodepng_decode32(&rgba, &w, &h, png, len) == 0 && w && h) {
			/* nearest-fit into the slot (covers should already be COVER_W x COVER_H) */
			uint32_t *dst = sl->tex.pixels;
			for (int y = 0; y < COVER_H; y++) {
				const uint32_t *src = (const uint32_t *)rgba + (size_t)(y * h / COVER_H) * w;
				for (int x = 0; x < COVER_W; x++) dst[y * sl->tex.stride + x] = src[x * w / COVER_W] | 0xFF000000u;
			}
			tex_flush(&sl->tex);
			ok = 1;
		}
		free(png);
		free(rgba);
		sl->state = ok ? COVER_READY : COVER_FAILED;
		job_slot = -1;
	}
	return 0;
}

void covers_init(const Library *l, const char *library_dir) {
	lib = l;
	quit = 0;
	job_slot = -1;
	snprintf(base_dir, sizeof base_dir, "%s", library_dir);
	for (int i = 0; i < COVER_SLOTS; i++) {
		slots[i].game = -1;
		slots[i].state = COVER_NONE;
		slots[i].seen_ms = 0;
		if (slots[i].tex.pixels) tex_free(&slots[i].tex);
		if (tex_alloc(&slots[i].tex, COVER_W, COVER_H) < 0) slots[i].state = COVER_FAILED;
	}
	job_sema = sceKernelCreateSema("covers", 0, 0, 1, NULL);
	thread = sceKernelCreateThread("cover loader", loader, 0x30, 0x10000, PSP_THREAD_ATTR_USER, NULL);
	if (thread >= 0) sceKernelStartThread(thread, 0, NULL);
}

void covers_shutdown(void) {
	quit = 1;
	if (job_sema >= 0) sceKernelSignalSema(job_sema, 1);
	if (thread >= 0) {
		SceUInt timeout = 500000;
		sceKernelWaitThreadEnd(thread, &timeout);
		sceKernelDeleteThread(thread);
		thread = -1;
	}
	if (job_sema >= 0) { sceKernelDeleteSema(job_sema); job_sema = -1; }
	for (int i = 0; i < COVER_SLOTS; i++) { slots[i].game = -1; slots[i].state = COVER_NONE; }
}

void covers_frame(void) { frame++; }

const Texture *cover_get(int game, int *state, unsigned *age_ms) {
	unsigned now = (unsigned)(sceKernelGetSystemTimeWide() / 1000);
	for (int i = 0; i < COVER_SLOTS; i++)
		if (slots[i].game == game) {
			slots[i].used = frame;
			if (state) *state = slots[i].state;
			if (slots[i].state != COVER_READY) return NULL;
			if (!slots[i].seen_ms) slots[i].seen_ms = now ? now : 1;
			if (age_ms) *age_ms = now - slots[i].seen_ms;
			return &slots[i].tex;
		}
	if (state) *state = COVER_NONE;
	return NULL;
}

int cover_request(int game) {
	if (game < 0 || !lib || game >= lib->count) return 0;
	for (int i = 0; i < COVER_SLOTS; i++)
		if (slots[i].game == game) { slots[i].used = frame; return 0; }
	if (job_slot >= 0 || thread < 0) return 0; /* loader busy */
	const Game *g = &lib->games[game];
	if (!g->cover[0]) return 0;
	/* evict the least recently used slot that is not being loaded */
	int best = -1;
	for (int i = 0; i < COVER_SLOTS; i++) {
		if (slots[i].state == COVER_LOADING || !slots[i].tex.pixels) continue;
		if (slots[i].game < 0) { best = i; break; }
		if (best < 0 || (int)(frame - slots[i].used) > (int)(frame - slots[best].used)) best = i;
	}
	if (best < 0) return 0;
	/* never evict something drawn this frame */
	if (slots[best].game >= 0 && slots[best].used == frame) return 0;
	slots[best].game = game;
	slots[best].state = COVER_LOADING;
	slots[best].seen_ms = 0;
	slots[best].used = frame;
	if (strchr(g->cover, ':')) snprintf(job_path, sizeof job_path, "%s", g->cover);
	else snprintf(job_path, sizeof job_path, "%s/%s", base_dir, g->cover);
	job_slot = best;
	sceKernelSignalSema(job_sema, 1);
	return 1;
}

int covers_busy(void) { return job_slot >= 0; }
/* after a sleep: covers whose read failed around it are loaded again */
void covers_retry_failed(void) {
	for (int i = 0; i < COVER_SLOTS; i++)
		if (slots[i].state == COVER_FAILED && slots[i].tex.pixels) { slots[i].game = -1; slots[i].state = COVER_NONE; }
}
