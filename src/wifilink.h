#ifndef WIFILINK_H
#define WIFILINK_H
int wifilink_wanted(void);      /* link.ini wifi=1 (read once) */
int wifilink_loaded(void);
int wifilink_start(void);       /* < 0: error, see wifilink_error() */
void wifilink_stop(void);
const char *wifilink_error(void);
#endif
