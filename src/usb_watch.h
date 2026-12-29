/* When the launcher takes the PC link off the USB bus and puts it back because the PC lost it, and which changes of the
 * cable are worth a log line. Pure rules, host-tested (tests/test_usb_watch.c); main.c's link_replug_watch feeds them
 * the live USB state from the main loop.
 *
 * Why (2026-12-29, Slim): a bad contact made the laptop's port give up ("unable to enumerate USB device"). Linux
 * then leaves the port alone until something on it is plugged in again, and the PSP, whose cable never left, kept
 * waiting: the link was dead until the cable was pulled. Off the bus and on again looks like a new plug to the PC.
 *
 * It runs in the launcher's main thread, not in pspurp-link: USB drive mode, restarts and game starts take the bus from
 * this same thread, so a re-plug can never fall into the middle of one. */
#pragma once

#define UW_SETTLE_MS 2000u      /* after a sleep, USB drive mode...: the state bits first say nonsense (211) */
#define UW_SURE_MS 1000u        /* a change shorter than this is no "cable out" / "lost" */
#define UW_FIRST_MS 5000u       /* the PC resets / looks for a lost device by itself first */
#define UW_MAX_MS 60000u        /* 5, 10, 20, 40, 60, 60... s between tries */
#define UW_TRIES 8              /* a PC had us on this cable: about 6 min of tries, then quiet until something changes */
#define UW_TRIES_NEW 2          /* never any PC on this cable: a charger, or a plug-in that failed at once */
#define UW_STABLE_MS 10000u     /* connected this long: the tries start at 5 s again */
#define UW_REPLUG_MS 60000u     /* cable gone shorter than this: still the same PC (a wobbly plug) */

typedef struct {
	int on, cable, up, seen;   /* seen: a PC had us on this cable */
	int down, told, tries;     /* down: no PC has us since down_t; told: UW_LOST was reported */
	int out;                   /* no power on the plug since out_t (not yet sure) */
	unsigned on_t, down_t, try_t, up_t, out_t;
	unsigned gone_ms;          /* UW_BACK: how long it was away (0 = first time on this cable) */
} UsbWatch;

enum { UW_NONE = 0, UW_CABLE_IN, UW_CABLE_OUT, UW_LOST, UW_BACK, UW_REPLUG };

static inline unsigned uw_wait(int tries) {
	unsigned ms = UW_FIRST_MS;
	while (tries-- > 0 && ms < UW_MAX_MS) ms *= 2;
	return ms > UW_MAX_MS ? UW_MAX_MS : ms;
}

/* on: the link is on the bus and ours to touch (no sleep, USB drive mode, restart, WiFi session, copy). cable: power on
 * the plug. attached: a PC has configured us. Returns one event; UW_REPLUG = do it now. */
static inline int uw_step(UsbWatch *w, int on, int cable, int attached, unsigned now) {
	/* `up` stays: a copy or a sleep that ends with the PC still there is no news */
	if (!on) { w->on = w->down = w->told = w->tries = w->out = 0; return UW_NONE; }
	if (!w->on) { w->on = 1; w->on_t = now; }
	if (now - w->on_t < UW_SETTLE_MS) return UW_NONE;
	if (!cable) {
		if (!w->cable) return UW_NONE;
		if (!w->out) { w->out = 1; w->out_t = now; }
		if (now - w->out_t < UW_SURE_MS) return UW_NONE;
		w->cable = w->out = w->up = w->down = w->told = w->tries = 0;
		return UW_CABLE_OUT;
	}
	w->out = 0;
	if (!w->cable) {
		w->cable = 1;
		if (now - w->out_t >= UW_REPLUG_MS) w->seen = 0;
		return UW_CABLE_IN;
	}
	if (attached) {
		w->seen = 1;
		if (!w->up) {
			w->up = 1; w->up_t = now;
			w->gone_ms = w->down ? now - w->down_t : 0;
			w->down = w->told = 0;
			return UW_BACK;
		}
		if (w->tries && now - w->up_t >= UW_STABLE_MS) w->tries = 0;
		return UW_NONE;
	}
	if (!w->down) { w->down = 1; w->told = !w->up; w->up = 0; w->down_t = w->try_t = now; }
	if (!w->told && now - w->down_t >= UW_SURE_MS) { w->told = 1; return UW_LOST; }
	if (w->tries >= (w->seen ? UW_TRIES : UW_TRIES_NEW) || now - w->try_t < uw_wait(w->tries)) return UW_NONE;
	w->tries++; w->try_t = now;
	return UW_REPLUG;
}
