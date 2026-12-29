/* "Connect to PC": USB mass storage from the launcher (the XMB's USB Connection, without leaving PSPURP). MIT. */
#ifndef PSPURP_USB_H
#define PSPURP_USB_H

/* sceUsbGetState bits */
#define USB_ST_ACTIVATED 0x200
#define USB_ST_CABLE 0x020
#define USB_ST_HOST 0x002

/* Loads the firmware USB storage modules and starts the bus + storage drivers (once; idempotent).
 * 0 or an error code; what failed is in usb_error(). */
int usb_prepare(void);
/* usb_prepare + activate the storage device (PID 0x1C8). From here until usb_disconnect the PSP must not
 * touch ms0:. If another USB device was active (PSPLink's usbhostfs, PID 0x1C9) it is deactivated and
 * brought back by usb_disconnect. */
int usb_connect(void);
void usb_disconnect(void);
int usb_state(void);              /* sceUsbGetState(), 0 when the drivers are not started */
int usb_state_raw(void);           /* sceUsbGetState() even before usb_prepare */
/* events the storage driver posted (sceUsbstorBootRegisterNotify), cleared on read; 0 = none */
unsigned usb_events(void);
const char *usb_error(void);
const char *usb_trace(void);   /* the driver steps of the last connect / disconnect with their codes */
int usb_prepared(void);
/* 1 when ms0: could not be assigned again after the export: nothing may touch ms0: (restart the PSP) */
int usb_ms_lost(void);

/* developer mode (PSPLink's usbhostfs on the bus) across a sleep: stop its link on suspend (from the power
 * callback: no waiting, no Memory Stick I/O), start it again ~1.2 s after the wake (out: the codes, for the log) */
int usb_dev_sleep(void);
int usb_dev_down(void);
/* a new plug for the PC, in software: the link off the bus, ~100 ms later on again. Main thread only (usb_connect and
 * usb_stop_all run there too). off: < 0 = refused, nothing touched. on: 0 = done, 1 = still / already on the bus,
 * < 0 = failed: the link is off the bus until a later try works. */
int usb_replug_off(void);
int usb_replug_on(void);
void usb_dev_wake(char *out, int len);

/* a clean USB restart point: every function deactivated, the storage, usbhostfs and bus drivers stopped,
 * then waits (up to timeout_ms) until no device is active. out: the codes and states, for the log.
 * Returns the final sceUsbGetState(). Used before the restart after an update and at boot when the bus was
 * left active (state 221 after an update restart: the next sleep never woke). */
int usb_stop_all(char *out, int len, int timeout_ms);
/* PSPLink's link on again (bus, usbhostfs, PID 0x1C9) after usb_stop_all when PSPLink was already resident */
void usb_hostfs_start(char *out, int len);

/* auto connect: watch the cable with the bus driver only (no storage modules until an actual connect); stopped
 * before a suspend (from the power callback's helper thread) and started again after the wake */
int usb_watch_start(void);
int usb_watching(void);
int usb_watch_sleep(void);   /* 1 = stopped */
int usb_watch_wake(void);    /* sceUsbStart's code, 0 when nothing was stopped */
int usb_mods_loaded(void);   /* the storage modules were loaded in this boot */

#endif
