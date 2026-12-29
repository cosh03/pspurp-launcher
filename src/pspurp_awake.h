/* When the launcher keeps the PSP from auto sleeping, and how often a failed WiFi link start is tried again.
 * Pure rules, host-tested (tests/test_awake.c); main.c's awake_thread feeds them the live state once a second (its own
 * thread: the main loop skips its frame while the HOME menu is open and can wait on the card, and a copy goes on then).
 *
 * Why (2026-12-19, Slim dev runs): the PSP stayed awake only while developer mode was on with the link loaded, or a
 * PC answered on the link. The laptop hotspot turns itself off after 20 idle minutes; with no PC the Slim then hit
 * its auto sleep (after developer mode a sleep is a power-off, pspurp-menu) and never came back for the next run.
 * Now, while the PSP is in development use, it stays awake (the screen still dims and turns off: scePowerTick
 * SUSPEND resets only the sleep timer) and pspurp_wnet keeps scanning, so it rejoins when the hotspot is back.
 *
 * Why (2026-12-26, copies over USB): outside developer mode only a hello answered in the last 15 s counted as a
 * connected PC, but no hello is sent while a batch is copied (link_hook stays off host0: next to the bulk tunnel). So
 * from 15 s into every longer copy the auto sleep was allowed again. A running copy now counts by itself. */
#pragma once

/* a WiFi PC session ended this long ago still counts as development use (hotspot auto-off 20 min + its restart) */
#define AWAKE_PC_GRACE_MS (45u * 60u * 1000u)
/* the PC answered on the link this long ago: still in use (a hello every 10 s, late next to other link traffic) */
#define AWAKE_LINK_GRACE_MS 60000u
/* a copy that moved this long ago still runs: closing, syncing or reading back a big file moves nothing for a while */
#define AWAKE_COPY_GRACE_MS 120000u
#define WIFI_RETRY_FIRST_MS 30000u    /* a failed pspurp_wnet start: again after 30 s, doubling ... */
#define WIFI_RETRY_MAX_MS 300000u     /* ... up to every 5 min, for as long as the WiFi link is wanted */

typedef struct {
	int usb_mode;        /* USB storage: the PC owns the stick */
	int dev_on;          /* developer mode (dev.txt) */
	int link_loaded;     /* pspurp-link (or PSPLink) loaded */
	int link_up;         /* the cable is in, or a WiFi session is attached: 0 ends the two link rules at once */
	unsigned answer_t;   /* ms_now() when the PC last answered on host0: (0 = never since boot) */
	unsigned copy_t;     /* ms_now() when a running copy last moved (awake_copy; 0 = no copy runs) */
	int wifi_wanted;     /* "PC link when the cable is in" + link.ini wifi=1: the WiFi link should be up */
	unsigned pc_t;       /* ms_now() when a WiFi PC session was last up (0 = never since boot) */
	unsigned now;        /* ms_now() */
} AwakeIn;

/* why the PSP stays awake; AWAKE_NO = it may sleep */
enum { AWAKE_NO = 0, AWAKE_STORAGE, AWAKE_COPY, AWAKE_LINK, AWAKE_DEV, AWAKE_WIFI };
static inline const char *awake_why(int w) {
	static const char *const s[] = { "allowed", "held (USB storage)", "held (copy from the PC)", "held (PC connected)",
	                                 "held (developer mode)", "held (WiFi session just ended)" };
	return s[w];
}

/* t is a stamp less than `ms` old. signed: stamp and now come from the same clock, a wrapped counter must not read as
 * "long ago", nor a stamp ahead of now as recent */
static inline int awake_recent(unsigned t, unsigned now, unsigned ms) {
	return t && (int)(now - t) >= 0 && now - t < ms;
}

/* a running copy, from the link's transfer status (xfer_status.h): AwakeIn.copy_t. seq changes with every update. */
typedef struct { unsigned seq, t; } AwakeCopy;
static inline unsigned awake_copy(AwakeCopy *c, int active, unsigned seq, unsigned now) {
	if (!active) c->t = 0;
	else if (!c->t || seq != c->seq) c->t = now ? now : 1;
	c->seq = seq;
	return c->t;
}

/* not AWAKE_NO: tick the power timer (no auto sleep). USB storage, a copy or a connected PC on a link that is up,
 * developer mode with a link loaded or the WiFi link wanted (it is retrying), or the WiFi link wanted within
 * AWAKE_PC_GRACE_MS of the last WiFi session (the hotspot went away under a dev run: stay up so the link rejoins when
 * it is back). The tick only resets the idle timer: the POWER / HOLD switch and HOME -> Sleep work as always. */
static inline int awake_wanted(const AwakeIn *a) {
	if (a->usb_mode) return AWAKE_STORAGE;
	if (a->link_loaded && a->link_up) {
		if (awake_recent(a->copy_t, a->now, AWAKE_COPY_GRACE_MS)) return AWAKE_COPY;
		if (awake_recent(a->answer_t, a->now, AWAKE_LINK_GRACE_MS)) return AWAKE_LINK;
	}
	if (a->dev_on && (a->link_loaded || a->wifi_wanted)) return AWAKE_DEV;
	if (a->wifi_wanted && awake_recent(a->pc_t, a->now, AWAKE_PC_GRACE_MS)) return AWAKE_WIFI;
	return AWAKE_NO;
}

/* the wait before the next pspurp_wnet start after `fails` failed ones in a row (0 = start now) */
static inline unsigned wifi_retry_ms(int fails) {
	if (fails <= 0) return 0;
	unsigned ms = WIFI_RETRY_FIRST_MS;
	for (int i = 1; i < fails && ms < WIFI_RETRY_MAX_MS; i++) ms *= 2;
	return ms > WIFI_RETRY_MAX_MS ? WIFI_RETRY_MAX_MS : ms;
}
