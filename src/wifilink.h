#ifndef WIFILINK_H
#define WIFILINK_H
int wifilink_wanted(void);      /* link.ini wifi=1 (read once) */
int wifilink_loaded(void);
int wifilink_connected(void);   /* pspurp_wnet has a relay session attached to the link (host0: over WiFi) */
int wifilink_start(void);       /* < 0: error, see wifilink_error() */
void wifilink_stop(void);       /* blocking, <= 10 s */
void wifilink_stop_async(void); /* ask; wifilink_poll() each frame finishes it */
int wifilink_poll(void);        /* 1 = still stopping */
const char *wifilink_error(void);
int wifilink_set(int on);       /* Settings: link.ini wifi= rewrite, at once (Off stops wnet) */
int wifilink_gone(void);        /* 1 once: pspurp_wnet was stopped from outside (menu plugin, system HOME dialog) */
int wifilink_gen(void);         /* bumped by wifilink_set: wifi_watch retries after a failure */
int wifilink_phase(void);       /* pspurp_wnet's phase: 0 unknown/old wnet, 1 loading net modules, 2 running, 3 stopping, 4 ended by itself */
int wifilink_ended(void);       /* 1: pspurp_wnet's main thread ended on its own (no stop asked): wifi_watch restarts it */
int wifilink_stuck(void);       /* 1: a stop has run > 10 s and is still not done (wifilink_error says why) */
#endif
