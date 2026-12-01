/* Interface sound synthesis: square / triangle notes with a linear decay, 44.1 kHz mono. Our own sounds,
 * no samples. Pure C (host-testable). MIT. */
#include "sfx.h"

#define RATE 44100
typedef struct { int hz, ms, wave, duty; } Note;   /* wave 0 square (duty /8), 1 triangle; hz 0 = rest */
#define N(h, m, w, d) {h, m, w, d}
static const Note SEQ[SFX_COUNT][5] = {
	[SFX_MOVE] = {N(1568, 22, 0, 2)},
	[SFX_SELECT] = {N(880, 34, 0, 4), N(1319, 60, 0, 4)},
	[SFX_BACK] = {N(784, 34, 0, 4), N(523, 60, 0, 4)},
	[SFX_FILTER] = {N(1175, 26, 1, 0), N(1568, 40, 1, 0)},
	[SFX_OPEN] = {N(659, 30, 1, 0), N(988, 50, 1, 0)},
	[SFX_CLOSE] = {N(988, 30, 1, 0), N(659, 50, 1, 0)},
	[SFX_ERROR] = {N(196, 70, 0, 4), N(0, 30, 0, 0), N(185, 110, 0, 4)},
	[SFX_CONNECT] = {N(523, 50, 1, 0), N(659, 50, 1, 0), N(784, 50, 1, 0), N(1047, 110, 1, 0)},
	[SFX_TOGGLE] = {N(1047, 28, 0, 2), N(1397, 36, 0, 2)},
};

int sfx_render(int id, short *out, int max) {
	if (id < 0 || id >= SFX_COUNT) return 0;
	int n = 0;
	const int amp = 5200;   /* soft: about -16 dBFS before the channel volume */
	for (int k = 0; k < 5 && SEQ[id][k].ms; k++) {
		const Note *t = &SEQ[id][k];
		int len = RATE * t->ms / 1000;
		unsigned ph = 0, inc = t->hz ? (unsigned)(((unsigned long long)t->hz << 32) / RATE) : 0;
		for (int i = 0; i < len && n < max; i++, n++) {
			if (!t->hz) { out[n] = 0; continue; }
			int env = amp * (len - i) / len;                   /* linear decay */
			if (i < 44) env = env * i / 44;                     /* 1 ms attack: no click */
			int s;
			if (t->wave == 0) s = (ph >> 29) < (unsigned)t->duty ? env : -env;
			else { int tri = (int)(ph >> 16) - 32768; tri = tri < 0 ? -tri : tri; s = (int)((long long)env * (2 * tri - 32768) / 32768); }
			out[n] = (short)s;
			ph += inc;
		}
	}
	return n;
}
