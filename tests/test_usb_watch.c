/* host test of src/usb_watch.h: when the launcher re-plugs the PC link in software, and what it logs */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/usb_watch.h"

static UsbWatch w;
static unsigned t;
static int n[6];
static void run(int on, int cable, int att, unsigned ms) {   /* ms in 20 ms frames, events counted */
	for (unsigned i = 0; i < ms / 20; i++, t += 20) n[uw_step(&w, on, cable, att, t)]++;
}
static void none(void) { memset(n, 0, sizeof n); }
static void fresh(unsigned t0) { memset(&w, 0, sizeof w); none(); t = t0; }
static int events(void) { return n[1] + n[2] + n[3] + n[4] + n[5]; }

int main(void) {
	assert(uw_wait(0) == 5000 && uw_wait(1) == 10000 && uw_wait(3) == 40000 && uw_wait(4) == 60000 && uw_wait(99) == 60000);
	const unsigned starts[] = { 100000, 0xFFFFFFFFu - 25000, 0 };   /* the second: the ms counter wraps in here */
	for (int i = 0; i < 3; i++) {
		/* 3 h connected: two lines at the start, never touched */
		fresh(starts[i]);
		run(1, 1, 0, 3000); run(1, 1, 1, 3 * 3600000);
		assert(n[UW_CABLE_IN] == 1 && n[UW_BACK] == 1 && events() == 2);
		/* the PC gave up on the port: "lost" after 1 s, re-plugs after 5, 15, 35, 75... s, 8 in all, then quiet */
		none(); run(1, 1, 0, 900); assert(!events());
		run(1, 1, 0, 4000); assert(n[UW_LOST] == 1 && events() == 1);
		run(1, 1, 0, 200); assert(n[UW_REPLUG] == 1);
		run(1, 1, 0, 9800); assert(n[UW_REPLUG] == 1);
		run(1, 1, 0, 300); assert(n[UW_REPLUG] == 2);
		run(1, 1, 0, 3600000); assert(n[UW_REPLUG] == UW_TRIES && n[UW_LOST] == 1);
		/* back: how long it was gone; after 10 s a new loss starts at 5 s again */
		none(); run(1, 1, 1, 100); assert(n[UW_BACK] == 1 && w.gone_ms >= 3600000 && w.gone_ms < 3700000);
		run(1, 1, 1, 11000); assert(!w.tries);
		run(1, 1, 0, 5200); assert(n[UW_REPLUG] == 1);
	}
	/* our own re-plug: the state is empty for a moment (no cable bit), then the PC is back. No "cable out", and the
	 * tries go on counting when it does not help */
	fresh(5000);
	run(1, 1, 1, 20000); none();
	for (int i = 0; i < 30; i++) { run(1, 1, 0, 61000); run(1, 0, 0, 300); }
	assert(n[UW_REPLUG] == UW_TRIES && !n[UW_CABLE_OUT] && !n[UW_CABLE_IN]);
	/* the PC resets us itself within 5 s: only logged */
	fresh(5000);
	run(1, 1, 1, 20000); none(); run(1, 1, 0, 3000); run(1, 1, 1, 20000);
	assert(n[UW_LOST] == 1 && n[UW_BACK] == 1 && events() == 2);
	/* a blink: one line with its length */
	none(); run(1, 0, 0, 200); run(1, 1, 0, 200); run(1, 1, 1, 5000);
	assert(n[UW_BACK] == 1 && events() == 1 && w.gone_ms <= 400);
	/* up only for moments: the waits keep growing (no storm) */
	none();
	for (int i = 0; i < 200; i++) { run(1, 1, 0, 5500); run(1, 1, 1, 500); }
	assert(n[UW_REPLUG] <= UW_TRIES);
	/* a charger: two tries, then never again */
	fresh(5000);
	run(1, 1, 0, 3 * 3600000);
	assert(n[UW_REPLUG] == UW_TRIES_NEW && !n[UW_LOST]);
	/* cable out: no tries; a short wobble keeps "a PC was here", a long one is a new cable */
	fresh(5000);
	run(1, 1, 1, 20000); run(1, 0, 0, 3000); assert(n[UW_CABLE_OUT] == 1);
	run(1, 1, 0, 3600000); assert(n[UW_REPLUG] == UW_TRIES);
	fresh(5000);
	run(1, 1, 1, 20000); run(1, 0, 0, 90000); assert(!n[UW_REPLUG]);
	run(1, 1, 0, 3600000); assert(n[UW_REPLUG] == UW_TRIES_NEW);
	/* asleep, USB drive mode, a copy...: hands off however long; afterwards 2 s of nonsense bits are ignored */
	fresh(5000);
	run(1, 1, 1, 20000); none(); run(0, 1, 0, 3600000); assert(!events());
	run(1, 0, 0, 500); run(1, 1, 0, 1000); assert(!events());
	run(1, 1, 1, 5000); assert(!events());
	/* the PC went away during a copy: seen after it */
	run(0, 1, 0, 30000); run(1, 1, 0, 8000); assert(n[UW_LOST] == 1 && n[UW_REPLUG] == 1 && events() == 2);
	puts("test_usb_watch: ok");
	return 0;
}
