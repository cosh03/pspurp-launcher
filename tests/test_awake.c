/* host test: src/pspurp_awake.h (when the launcher holds off auto sleep, the WiFi start back-off).
 * Regression (Slim 2026-12-19): the laptop hotspot turned itself off after 20 idle minutes in a dev run; with no PC
 * connected and developer mode off the Slim auto-slept and never rejoined.
 * Regression (2026-12-26): no hello is sent during a batch copy, so 15 s into one the auto sleep was allowed again. */
#include <stdio.h>
#include "../src/pspurp_awake.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void) {
	AwakeIn a = {0};
	a.now = 1000000;
	CHECK(!awake_wanted(&a), "idle launcher sleeps");
	a.usb_mode = 1; CHECK(awake_wanted(&a), "USB storage"); a.usb_mode = 0;
	a.link_loaded = 1; CHECK(!awake_wanted(&a), "link loaded, no PC, no dev: sleeps");
	a.link_up = 1; CHECK(!awake_wanted(&a), "cable in (a charger, a PC without PSPURP): sleeps");
	a.answer_t = a.now - 9000; CHECK(awake_wanted(&a) == AWAKE_LINK, "PC connected");
	a.answer_t = a.now - AWAKE_LINK_GRACE_MS; CHECK(!awake_wanted(&a), "PC gone for a minute, cable still in: sleeps");
	a.answer_t = a.now - 9000; a.link_up = 0; CHECK(!awake_wanted(&a), "cable out: sleeps at once");
	a.answer_t = 0;
	a.dev_on = 1; CHECK(awake_wanted(&a) == AWAKE_DEV, "developer mode, link loaded");
	a.link_loaded = 0; CHECK(!awake_wanted(&a), "developer mode, no link, no WiFi: sleeps (nothing can connect)");
	a.wifi_wanted = 1; CHECK(awake_wanted(&a), "developer mode, WiFi link retrying (not loaded yet)");
	a.dev_on = 0; CHECK(!awake_wanted(&a), "WiFi wanted, no PC ever: normal sleep");
	/* the hotspot went away 20 min into a pause: still awake, until the grace ends */
	a.pc_t = a.now - 20u * 60u * 1000u; CHECK(awake_wanted(&a), "PC 20 min ago over WiFi: awake");
	a.pc_t = a.now - AWAKE_PC_GRACE_MS + 1; CHECK(awake_wanted(&a), "just inside the grace");
	a.pc_t = a.now - AWAKE_PC_GRACE_MS; CHECK(!awake_wanted(&a), "grace over: sleeps");
	a.pc_t = a.now - 1000; a.wifi_wanted = 0; CHECK(!awake_wanted(&a), "WiFi link off in Settings: grace does not apply");
	a.wifi_wanted = 1; a.pc_t = a.now + 5; CHECK(!awake_wanted(&a), "pc_t ahead of now (bad clock) is not 'recent'");
	/* ms counter wrap: pc_t just before the wrap, now just after */
	a.pc_t = 0xFFFFF000u; a.now = 0x00001000u; CHECK(awake_wanted(&a), "grace across the ms counter wrap");

	/* a 30 min copy over the cable, no hello since it began, no WiFi link, no developer mode */
	{
		AwakeCopy c = {0};
		AwakeIn u = {0};
		unsigned t0 = 0xFFFF0000u, seq = 10, end = 30u * 60u * 1000u;   /* across the ms counter wrap */
		int held = 1;
		u.link_loaded = u.link_up = 1; u.answer_t = t0 - 3000;
		for (unsigned el = 0; el < end; el += 1000) {
			u.now = t0 + el;
			if (el % 90000 < 5000) seq += 2;   /* moves in bursts: 85 s of closing / reading back in between */
			u.copy_t = awake_copy(&c, 1, seq, u.now);
			if (awake_wanted(&u) != AWAKE_COPY) held = 0;
		}
		CHECK(held, "held all through a long copy");
		u.usb_mode = 0; u.link_up = 0; CHECK(!awake_wanted(&u), "cable pulled in the middle of a copy: sleeps at once");
		u.link_up = 1;
		u.now += 1000; u.copy_t = awake_copy(&c, 0, seq + 2, u.now);
		CHECK(u.copy_t == 0 && !awake_wanted(&u), "copy done, PC app closed: sleeps");
		u.answer_t = u.now; CHECK(awake_wanted(&u) == AWAKE_LINK, "copy done, PC app still there");
		u.answer_t = 0;
		u.copy_t = awake_copy(&c, 1, seq + 4, u.now); CHECK(awake_wanted(&u) == AWAKE_COPY, "the next copy");
		for (unsigned el = 0; el <= AWAKE_COPY_GRACE_MS; el += 1000) { u.now += 1000; u.copy_t = awake_copy(&c, 1, seq + 4, u.now); }
		CHECK(!awake_wanted(&u), "a copy that hangs (PC crashed) does not hold it for ever");
		c.t = 0; CHECK(awake_copy(&c, 1, 1, 0) != 0, "a copy at ms 0 is still a copy");
	}
	for (int i = AWAKE_NO; i <= AWAKE_WIFI; i++) CHECK(awake_why(i) && awake_why(i)[0], "log text for reason %d", i);

	CHECK(wifi_retry_ms(0) == 0, "no failure: start now");
	CHECK(wifi_retry_ms(1) == 30000 && wifi_retry_ms(2) == 60000 && wifi_retry_ms(3) == 120000 && wifi_retry_ms(4) == 240000, "doubling");
	CHECK(wifi_retry_ms(5) == WIFI_RETRY_MAX_MS && wifi_retry_ms(1000) == WIFI_RETRY_MAX_MS, "capped at 5 min, keeps retrying");

	printf(fails ? "test_awake: %d FAILED\n" : "test_awake: ok\n", fails);
	return fails != 0;
}
